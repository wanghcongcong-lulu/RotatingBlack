import AppKit
import SwiftUI
import ServiceManagement
import Combine

enum SectionID: String, CaseIterable, Identifiable {
    case gallery, discover, favorites, recent, studio, queue, screens, removed, preferences
    var id: String { rawValue }
    var name: String {
        switch self {
        case .discover: return tr("探索","Discover")
        case .gallery: return tr("壁纸库","Library")
        case .favorites: return tr("收藏","Favorites")
        case .recent: return tr("最近使用","Recently used")
        case .studio: return tr("创作室","Studio")
        case .queue: return tr("轮播","Playlist")
        case .screens: return tr("显示器","Displays")
        case .removed: return tr("最近移除","Removed")
        case .preferences: return tr("设置","Settings")
        }
    }
    var icon: String {
        switch self {
        case .discover: return "globe"
        case .gallery: return "square.grid.2x2"
        case .favorites: return "heart"
        case .recent: return "clock"
        case .studio: return "paintpalette"
        case .queue: return "rectangle.stack"
        case .screens: return "display.2"
        case .removed: return "trash"
        case .preferences: return "gearshape"
        }
    }
    var isCollection: Bool { self == .gallery || self == .favorites || self == .recent }
}

struct PlaybackIssue: Identifiable {
    let id = UUID()
    let screen: String
    let subject: Choice
    let name: String
    let reason: String
    let rotating: Bool
    let skipped: Bool
    var title:String {
        if skipped {return tr("已跳过「\(name)」","Skipped “\(name)”")}
        return tr("无法播放「\(name)」","Can’t play “\(name)”")
    }
}

/// Unapplied artwork is scoped to its destination. If a running screen is
/// simply following its playlist, return to its *current* choice, not a stale
/// snapshot taken when the inspector moved to another display.
struct DisplayPreviews {
    private struct Entry { let choice:Choice?;let paused:Bool }
    private var edits:[String:Entry]=[:]
    // Never mutate a saved playback recipe just by browsing a second tile.
    // These values contain only scalar look settings, not views or media.
    private var looks:[String:[String:Look]]=[:]
    func pending(_ item:String,on display:String) -> Look? { looks[display]?[item] }
    mutating func stage(_ value:Choice,on display:String,relativeTo saved:Choice) {
        guard !display.isEmpty else {return}
        if value == saved { clearLook(value.id,on:display);return }
        looks[display,default:[:]][value.id]=value.look
    }
    mutating func clearLook(_ item:String,on display:String) {
        looks[display]?[item]=nil
        if looks[display]?.isEmpty == true { looks[display]=nil }
    }
    mutating func remove(_ item:String) {
        for screen in Array(looks.keys) {clearLook(item,on:screen)}
        edits=edits.filter{$0.value.choice?.id != item}
    }
    mutating func switchDisplay(from old:String,to id:String,profile:Profile,draft:Choice,paused:Bool) -> (Choice,Bool) {
        guard old != id else {return (draft,paused)}
        if !old.isEmpty {
            let base=profile.plans[old]?.choice ?? Choice()
            edits[old]=Entry(choice:base==draft ? nil:draft,paused:paused)
        }
        let saved=edits.removeValue(forKey:id)
        if let pending=saved?.choice,profile.item(pending.id) != nil {return (pending,saved?.paused ?? false)}
        return (profile.plans[id]?.choice ?? Choice(),saved?.paused ?? false)
    }
    mutating func clear(_ id:String) {edits[id]=nil}
}

/// A foreground playback command takes precedence over an older save in
/// progress. Ordinary navigation, timer ticks and other screens do not.
struct PlaybackOrders {
    private var serial:UInt64=0
    private var all:UInt64=0
    private var last:[String:UInt64]=[:]
    mutating func record(_ screen:String?=nil) {
        serial &+= 1
        if let screen {last[screen]=serial} else {all=serial}
    }
    func marker(_ screen:String)->UInt64 {max(all,last[screen] ?? 0)}
}

@MainActor
final class Controller: ObservableObject {
    private var previews=DisplayPreviews()
    private(set) var orders=PlaybackOrders()
    @Published private(set) var profile: Profile
    @Published private(set) var target: String {
        didSet {if oldValue != target {studio.cancelPendingLibraryOpen()}}
    }
    @Published private(set) var draft: Choice
    @Published private(set) var screens: [DisplayInfo]
    @Published private(set) var energy: EnergyState
    @Published var section: SectionID = .gallery {
        didSet {if oldValue != section {studio.cancelPendingLibraryOpen()}}
    }
    @Published var previewPaused = false
    @Published var enlarged=false
    @Published var guideOpen=false
    @Published var guidePage:GuidePage = .desktop
    func showGuide() {
        guard !guideOpen else {return}
        guidePage=GuidePage(section:section)
        guideOpen=true
    }
    func togglePreviewSize() {
        guard section.isCollection else {return}
        enlarged.toggle()
    }
    @Published var windowVisible = true
    @Published var search = ""
    let searchFocus=LibrarySearchFocus()
    func requestSearch() {searchFocus.request()}
    @Published var alert: String?
    @Published var message: String?
    @Published var login = SMAppService.mainApp.status
    @Published var importing = false
    // A warning is scoped to one screen and one failure. A stale button can
    // never retry a later error or alter another display's playback.
    @Published private var playbackIssues: [String:PlaybackIssue] = [:]
    var playbackIssue:PlaybackIssue? {playbackIssues[target]}
    var menuIssue:PlaybackIssue? {
        playbackIssue ?? screens.lazy.compactMap { self.playbackIssues[$0.id] }.first
    }
    func currentIssue(_ issue:PlaybackIssue) -> Bool {
        playbackIssues[issue.screen]?.id==issue.id
    }
    func issueTitle(_ issue:PlaybackIssue) -> String {
        let name=screens.first(where:{$0.id == issue.screen})?.name ?? tr("显示器未连接","Display disconnected")
        return name+" · "+issue.title
    }
    func dismiss(_ issue:PlaybackIssue) {
        guard currentIssue(issue) else {return}
        retireFailure(on:issue.screen)
    }
    private func retireFailure(on id:String) {
        guard playbackIssues[id] != nil else {return}
        playbackIssues[id]=nil
        didChange?()
    }
    var importJob: Task<Bool,Never>?
    private(set) var ending = false
    private var failedItems: [String:Set<String>] = [:]

    /// Piggyback on the existing one-second rotation clock. Only a visible
    /// timing label receives pulses, never the entire grid or another timer.
    let queuePulse=PassthroughSubject<Double,Never>()
    let studio = StudioDesk()
    let updates = AppUpdates()
    let discovery:Discovery
    let store: ProfileStore
    let fleet: DesktopFleet
    var didChange: (() -> Void)?
    private var saveWork: DispatchWorkItem?
    private var flashWork: DispatchWorkItem?
    private var pendingWrite = false
    private(set) var saveIssue:String?

    init(store: ProfileStore = ProfileStore()) {
        self.store = store
        self.discovery=Discovery(store:store)
        let fleet = DesktopFleet(directory: store.directory)
        self.fleet = fleet
        let state: Profile
        var readError: String?
        do { state = try store.read() }
        catch { state = Profile(); readError = error.localizedDescription }
        profile = state
        let displays = fleet.displays
        screens = displays
        energy = fleet.energy
        let id = displays.first { $0.id == state.lastScreen }?.id ?? displays.first?.id ?? ""
        target = id
        draft = state.plans[id]?.choice ?? Choice()
        alert = readError
        studio.onExport = { [weak self] filename in
            self?.inform(tr("已导出「\(filename)」","Exported “\(filename)”"))
        }
        fleet.onChange = { [weak self] in self?.systemChanged() }
        fleet.onQueueTick = { [weak self] now in
            guard let self,self.windowVisible,self.section == .queue,self.plan.queue.running,
                  !self.effectivePause else {return}
            self.queuePulse.send(now)
        }
        fleet.onAdvance = { [weak self] id in self?.advance(id:id, automatic:true) }
        fleet.onFailure = { [weak self] id, problem in
            self?.handleFailure(on:id,reason:problem)
        }
    }

    func start(workspaceEvents:NotificationCenter?=nil) {
        fleet.start(workspaceEvents:workspaceEvents)
        fleet.sync(profile)
        didChange?()
    }
    var transactionsPending:Bool { importing || discovery.needsDrain }
    func finishTransactions() async -> Bool {
        ending=true
        let job=importJob
        await discovery.cancelAndDrain()
        let completed=await job?.value ?? true
        ending=false
        return completed
    }

    func finish(save:Bool=true) {
        saveWork?.cancel(); flashWork?.cancel()
        discovery.disconnect()
        fleet.shutDown()
        if save {flush(report:false)}
        store.cleanTransientMedia()
    }
    var catalog: [Artwork] { profile.catalog }
    var collection:[Artwork] {
        let values:[Artwork]
        switch section {
        case .favorites: values=catalog.filter{profile.favorites.contains($0.id)}
        case .recent: values=profile.recent.compactMap{profile.item($0)}
        default: values=catalog
        }
        let term=search.trimmingCharacters(in:.whitespacesAndNewlines)
        guard !term.isEmpty else {return values}
        return values.filter {item in
            [item.title,item.englishTitle ?? "",item.kind.name].joined(separator:" ").localizedCaseInsensitiveContains(term)
        }
    }
    func browse(_ direction:Int) {
        guard section.isCollection else {return}
        let values=collection
        guard !values.isEmpty else {return}
        if direction==0 {choose(values[0].id);return}
        let at=values.firstIndex(where:{$0.id==draft.id}) ?? (direction>0 ? -1:0)
        let next=(at+values.count+(direction>0 ? 1:-1))%values.count
        choose(values[next].id)
    }
    var selected: Artwork { profile.item(draft.id) ?? .signature }
    var display: DisplayInfo? { screens.first { $0.id == target } }
    var plan: DisplayPlan { profile.plans[target] ?? DisplayPlan() }
    var applied: Bool { plan.enabled && plan.choice == draft }
    var activeCount: Int { screens.filter { profile.plans[$0.id]?.enabled == true }.count }
    var hasTimedPlayback:Bool {screens.contains {profile.canPause($0.id)}}
    var allPaused:Bool {
        let timed=screens.filter {profile.canPause($0.id)}
        return !timed.isEmpty && (profile.paused || timed.allSatisfy {profile.plans[$0.id]?.paused==true})
    }
    var advanceLabel:String {
        if plan.queue.ids.count == 1 && plan.canPlayFromQueue {return tr("立即播放","Play now")}
        return tr("下一张","Next")
    }
    var upNext:String {
        let queue=plan.queue
        let unavailable=failedItems[target] ?? []
        let viable=queue.ids.filter{!unavailable.contains($0) && $0 != plan.choice.id}
        guard !viable.isEmpty else {return tr("没有其他可播放的作品","No other playable artwork")}
        if queue.random {return tr("下一张随机播放","Next: shuffle")}
        guard let next=queue.next(after:plan.choice.id,excluding:unavailable),let title=profile.item(next)?.displayName else {
            return tr("等待下一张","Waiting for next artwork")
        }
        return tr("下一张：","Next: ")+title
    }
    var activeItem: Artwork? { plan.enabled ? profile.item(plan.choice.id) : nil }
    var effectivePause: Bool { fleet.surfaces[target]?.host.activePolicy?.paused == true }
    var status: String {
        if !plan.enabled { return tr("未启用","Off") }
        if !profile.canPause(target) {return tr("已应用","Applied")}
        if profile.paused || plan.paused { return tr("已暂停","Paused") }
        if energy.suspended { return tr("休眠中","Sleeping") }
        if energy.battery && profile.options.pauseOnBattery { return tr("电池供电 · 暂停","On battery · paused") }
        if effectivePause { return tr("桌面被遮挡","Desktop hidden") }
        return tr("正在运行","Running")
    }

    // Reading the guide should not keep a second GPU scene busy. This is a
    // temporary hold, independent of manual pause and all desktop policies.
    func previewPolicy(manualPause:Bool?=nil) -> RuntimePolicy {
        .make(options: profile.options, paused: (manualPause ?? previewPaused) || guideOpen || energy.suspended,
              occluded: !windowVisible, battery: energy.battery, lowPower: energy.lowPower,
              hot: energy.hot, refresh: display?.refresh ?? 60, preview: true, reference:display?.bounds.size)
    }

    private func systemChanged() {
        if screens != fleet.displays { screens = fleet.displays }
        if energy != fleet.energy { energy = fleet.energy }
        if !screens.contains(where: { $0.id == target }), let fallback = screens.first {
            moveInspector(to:fallback.id)
        }
        objectWillChange.send()
        didChange?()
    }

    func change(_ edit: (inout Profile) -> Void) {
        var next = profile
        edit(&next)
        guard next != profile else { return }
        profile = next
        fleet.sync(next)
        scheduleWrite()
        didChange?()
    }
    /// Media ownership changes are different from a live slider edit. Never
    /// publish a new library index or report success before it reaches disk.
    func persist(_ edit: (inout Profile) -> Void) throws {
        guard !store.locked else { throw ImportIssue.locked }
        var next = profile
        edit(&next)
        guard next != profile else { return }
        try store.write(next)
        // A successful removal can also implicitly disable a playlist or
        // displace the currently playing item on any number of displays.
        for (screen,issue) in Array(playbackIssues) where
            next.item(issue.subject.id)==nil || next.plans[screen]?.enabled != profile.plans[screen]?.enabled ||
            next.plans[screen]?.choice != profile.plans[screen]?.choice ||
            next.plans[screen]?.queue != profile.plans[screen]?.queue {
            retireFailure(on:screen)
        }
        for (screen,old) in profile.plans where old.enabled && next.plans[screen]?.enabled != true {
            orders.record(screen)
        }
        noteSaved()
        profile=next
        fleet.sync(next)
        didChange?()
    }

    func adopt(_ item: Artwork) throws {
        guard UUID(uuidString:item.id) != nil,
              profile.item(item.id) == nil,
              !profile.removed.contains(where:{$0.id == item.id}) else {throw ImportIssue.noAccess}
        do { try persist { $0.userMedia.insert(item,at:0) } }
        catch {
            // Only a just-created, never-published UUID is eligible for rollback.
            try? FileManager.default.removeItem(at: store.directory.appendingPathComponent(item.id))
            throw error
        }
    }

    func changePlan(_ id: String, _ edit: (inout DisplayPlan) -> Void) {
        guard !id.isEmpty else { return }
        let priorQueue=profile.plans[id]?.queue
        change { p in
            var state = p.plans[id] ?? DisplayPlan()
            edit(&state)
            p.plans[id] = state
        }
        if profile.plans[id]?.queue != priorQueue {retireFailure(on:id)}
    }
    private func scheduleWrite() {
        guard !store.locked else { return }
        pendingWrite = true
        saveWork?.cancel()
        let task = DispatchWorkItem { [weak self] in self?.flush() }
        saveWork = task
        DispatchQueue.main.asyncAfter(deadline: .now()+0.35, execute: task)
    }
    private func noteSaved() {
        saveWork?.cancel();saveWork=nil
        pendingWrite=false
        if let saveIssue {
            if alert==saveIssue {alert=nil}
            self.saveIssue=nil
            didChange?()
        }
    }
    @discardableResult
    func flush(report:Bool=true) -> Bool {
        saveWork?.cancel();saveWork=nil
        guard pendingWrite else { return true }
        do { try store.write(profile);noteSaved();return true }
        catch {
            let problem=tr("更改尚未保存。","Changes haven't been saved. ")+error.localizedDescription
            saveIssue=problem
            if report && windowVisible {alert=problem}
            didChange?()
            return false
        }
    }

    func inform(_ text: String, duration: TimeInterval = 2.4) {
        flashWork?.cancel()
        message = text
        let task = DispatchWorkItem { [weak self] in self?.message = nil }
        flashWork = task
        DispatchQueue.main.asyncAfter(deadline: .now()+duration, execute: task)
    }
    func navigate(_ destination: SectionID) {
        if section == .studio && destination != .studio { studio.clearIfClean() }
        searchFocus.cancel()
        if enlarged {enlarged=false}
        section = destination; search = ""
    }
    func edit(_ item:Artwork) {
        guard let item=profile.item(item.id),item.kind == .studio || item.kind == .image else {return}
        studio.open(item.assetURL(in:store.directory),libraryID:item.kind == .studio ? item.id:nil,
                    photoTitle:item.kind == .image ? item.displayName:nil,sourceID:item.id) { [weak self] in
            self?.navigate(.studio)
        }
    }
    func stagedLook(_ id:String) -> Look? {previews.pending(id,on:target)}
    func choose(_ id: String) {
        guard profile.item(id) != nil else {return}
        let pending=stagedLook(id)
        guard id != draft.id || (pending != nil && pending != draft.look) else {return}
        draft=pending.map{Choice(id:id,look:$0)} ?? profile.choice(for:id,on:target)
        previewPaused=false
    }
    func showDesktopChoice() {
        guard plan.enabled else {return}
        navigate(.gallery)
        draft=plan.choice
        previewPaused=false
    }
    func discardAdjustments(for item:String,on screen:String) {
        guard screen==target,stagedLook(item) != nil else {return}
        previews.clearLook(item,on:screen)
        if item==draft.id {draft=profile.choice(for:item,on:screen)}
        else {objectWillChange.send()}
    }
    func forgetPreviews(for item:String) {previews.remove(item)}
    private func moveInspector(to id:String) {
        (draft,previewPaused)=previews.switchDisplay(from:target,to:id,profile:profile,draft:draft,paused:previewPaused)
        target=id
    }
    func selectDisplay(_ id: String) {
        guard id != target, screens.contains(where: { $0.id == id }) else { return }
        moveInspector(to:id)
        change { $0.lastScreen = id }
    }
    func setLook(_ look: Look) {
        var updated = look
        updated.sanitize()
        let wasApplied = applied
        draft.look = updated
        if !wasApplied {
            previews.stage(draft,on:target,relativeTo:profile.choice(for:draft.id,on:target))
        } else {
            previews.clearLook(draft.id,on:target)
            orders.record(target)
            change { p in
                p.plans[target]?.choice.look = updated
                p.remember(draft,on:target)
            }
        }
    }
    func applyTile(_ id:String) {
        guard profile.item(id) != nil else {return}
        choose(id)
        apply()
    }
    func setPreset(_ choice: Choice) {
        if choice.id != draft.id { choose(choice.id) }
        setLook(choice.look)
    }

    func setActiveLook(_ look:Look) {
        guard plan.enabled else {return}
        let editingActive=applied
        orders.record(target)
        var selected=plan.choice
        selected.look=look; selected.look.sanitize()
        if editingActive { draft=selected }
        change { p in
            p.plans[target]?.choice=selected
            p.remember(selected,on:target)
        }
    }

    func startDisplay(_ id:String) {
        let prior = profile.plans[id]?.choice ?? Choice()
        apply(prior,to:id,follow:draft == prior)
    }

    var otherDisplaysActive:Bool {activeCount > (plan.enabled ? 1 : 0)}

    func apply(_ selection: Choice? = nil, to id: String? = nil, announce: Bool = true, follow: Bool = true, automatic: Bool = false) {
        let displayID = id ?? target
        let chosen = selection ?? draft
        guard !displayID.isEmpty, let item = profile.item(chosen.id) else { return }
        if !automatic {
            orders.record(displayID)
            if follow && displayID != target {previews.clear(displayID)}
            failedItems[displayID]?.remove(chosen.id)
            retireFailure(on:displayID)
        }
        if previews.pending(chosen.id,on:displayID)==chosen.look {
            previews.clearLook(chosen.id,on:displayID)
        }
        if displayID == target && follow { draft = chosen }
        change { p in
            var plan = p.plans[displayID] ?? DisplayPlan()
            if plan.choice.id != chosen.id, plan.enabled || plan.looks == nil {
                if plan.looks == nil { plan.looks = [:] }
                plan.looks?[plan.choice.id] = plan.choice.look
            }
            plan.enabled = true
            if !automatic {plan.paused = false}
            plan.choice = chosen
            p.plans[displayID] = plan
            if !automatic {p.resumeDisplay(displayID)}
            p.record(chosen,on:displayID)
        }
        if announce {
            let label = screens.first { $0.id == displayID }?.name ?? ""
            inform(tr("已将「\(item.displayName)」应用到\(label)","\(item.displayName) applied to \(label)"))
        }
    }
    func applyToAll() {
        guard !screens.isEmpty else { return }
        for s in screens { apply(draft,to:s.id,announce:false) }
        inform(tr("已应用到全部显示器","Applied to all displays"))
    }
    func disable(_ id: String? = nil) {
        let screen=id ?? target
        orders.record(screen)
        retireFailure(on:screen)
        change { $0.stopDisplay(screen) }
    }
    func stopAll() {
        orders.record()
        playbackIssues=[:]
        change { $0.stopEverything() }
        didChange?()
    }
    func toggleAll() {
        orders.record()
        let resume=allPaused
        change { p in
            if resume {p.resumeEverything()}
            else if activeCount>0 {p.paused=true}
        }
    }
    func toggleTarget(_ id:String?=nil) {
        let screen=id ?? target
        orders.record(screen)
        if profile.paused { change { $0.resumeDisplay(screen) } }
        else { changePlan(screen) { if $0.enabled {$0.paused.toggle()} } }
    }
    func toggleFavorite(_ id: String) {
        change { p in
            if p.favorites.contains(id) { p.favorites.remove(id) }
            else { p.favorites.insert(id) }
        }
    }
    func toggleQueue(_ id: String) {
        failedItems[target]?.remove(id)
        changePlan(target) { state in
            if state.queue.ids.contains(id) { state.queue.ids.removeAll { $0 == id } }
            else { state.queue.ids.append(id) }
            if state.queue.ids.count < 2 { state.queue.running = false }
        }
    }
    func advance(id: String? = nil, reverse: Bool = false, automatic: Bool = false) {
        let key = id ?? target
        let p = profile.plans[key] ?? DisplayPlan()
        let fallback = Playlist(ids: catalog.map(\.id))
        let list = p.queue.ids.isEmpty ? fallback : p.queue
        let ignored = automatic ? failedItems[key] ?? [] : []
        guard let next = list.next(after:p.choice.id, reverse:reverse, excluding:ignored),
              !p.enabled || next != p.choice.id else {return}
        // A timer must never replace an unapplied preview or its parameters.
        apply(profile.choice(for:next,on:key),to:key,announce:false,follow:!automatic || applied,automatic:automatic)
    }
    /// A failed entry is quarantined only for the lifetime of this process.
    /// Retry, a manual selection or restarting the playlist clears it. Never
    /// remove an original or rewrite the user's playlist because a file failed.
    func handleFailure(on id:String, reason:String) {
        guard let state=profile.plans[id],state.enabled else {return}
        let subject=state.choice
        let name=profile.item(subject.id)?.displayName ?? tr("壁纸","Wallpaper")
        failedItems[id,default:[]].insert(subject.id)
        let next=state.queue.running ? state.queue.next(after:subject.id,excluding:failedItems[id] ?? []) : nil
        if let next {
            apply(profile.choice(for:next,on:id),to:id,announce:false,follow:applied,automatic:true)
        } else {change { $0.stopDisplay(id) }}
        playbackIssues[id]=PlaybackIssue(screen:id,subject:subject,name:name,reason:reason,
                                    rotating:state.queue.running,skipped:next != nil)
        didChange?()
    }
    func retryPlayback(_ issue:PlaybackIssue) {
        guard issue.screen==target,currentIssue(issue) else {return}
        guard screens.contains(where:{$0.id == issue.screen}) else {
            alert=tr("请先接回这块显示器。","Reconnect this display first.")
            return
        }
        guard profile.item(issue.subject.id) != nil else {dismiss(issue);return}
        orders.record(issue.screen)
        // For a skipped item, leave unrelated failures quarantined. After
        // total exhaustion, “Retry playlist” explicitly rechecks the entire
        // route: two restored files must be able to alternate again.
        if issue.rotating && !issue.skipped {failedItems[issue.screen]=nil}
        else {failedItems[issue.screen]?.remove(issue.subject.id)}
        dismiss(issue)
        apply(issue.subject,to:issue.screen,announce:false,follow:applied,automatic:true)
        if issue.rotating && !issue.skipped {
            changePlan(issue.screen) { if $0.queue.ids.count >= 2 {$0.queue.running=true} }
        }
    }
    func setRunning(_ enabled: Bool) {
        guard !enabled || plan.queue.ids.count >= 2 else { return }
        orders.record(target)
        retireFailure(on:target)
        if enabled {failedItems[target]=nil}
        if enabled, let first = plan.queue.ids.first, !plan.enabled || !plan.queue.ids.contains(plan.choice.id) {
            apply(profile.choice(for:first,on:target))
        }
        change { p in
            if enabled {p.resumeDisplay(target)}
            p.plans[target]?.queue.running = enabled
        }
    }
    @discardableResult
    func savePreset(name: String, replacing id: UUID? = nil, snapshot: Choice? = nil) -> Bool {
        let trimmed = String(name.trimmingCharacters(in: .whitespacesAndNewlines).prefix(40))
        let subject = snapshot ?? draft
        guard !trimmed.isEmpty,profile.item(subject.id) != nil else {return false}
        if let id,!profile.presets.contains(where:{$0.id == id}) {return false}
        do {
            try persist { p in
                if let id,let i=p.presets.firstIndex(where:{$0.id == id}) {p.presets[i].name=trimmed}
                else {p.presets.append(Preset(name:trimmed,choice:subject))}
            }
            inform(tr("已保存「\(trimmed)」","Saved “\(trimmed)”"))
            return true
        } catch { message=nil;alert=error.localizedDescription;return false }
    }
    @discardableResult
    func deletePreset(_ id:UUID) -> Bool {
        guard profile.presets.contains(where:{$0.id==id}) else {return false}
        do {
            try persist {$0.presets.removeAll{$0.id==id}}
            return true
        } catch { message=nil;alert=error.localizedDescription;return false }
    }
    func restoreLibraryIndex() {
        guard !transactionsPending,!studio.busy,!ending else {return}
        do {
            let rebuilt=try store.rebuildIndex()
            saveWork?.cancel();pendingWrite=false
            profile=rebuilt
            orders.record();previews=DisplayPreviews()
            draft=Choice();playbackIssues=[:];failedItems=[:];alert=nil
            fleet.sync(profile);didChange?()
            navigate(rebuilt.removed.isEmpty ? .gallery:.removed)
            inform(tr("索引已重建。未启动任何壁纸。","Library rebuilt. No wallpapers were started."))
        } catch {alert=error.localizedDescription}
    }

    func setLogin(_ enabled: Bool) {
        Task {
            do {
                if enabled { try SMAppService.mainApp.register() }
                else { try await SMAppService.mainApp.unregister() }
                login = SMAppService.mainApp.status
            } catch {
                login = SMAppService.mainApp.status
                alert = error.localizedDescription
            }
        }
    }

    func option<T>(_ key: WritableKeyPath<Options,T>) -> Binding<T> {
        Binding(get: { self.profile.options[keyPath:key] }, set: { value in self.change { $0.options[keyPath:key] = value } })
    }
    func parameter<T>(_ key: WritableKeyPath<Look,T>) -> Binding<T> {
        Binding(get: { self.draft.look[keyPath:key] }, set: { value in
            var look = self.draft.look; look[keyPath:key] = value; self.setLook(look)
        })
    }
}
