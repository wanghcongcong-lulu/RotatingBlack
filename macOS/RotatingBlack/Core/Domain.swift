import Foundation

enum Copy {
    static let chinese = (Locale.preferredLanguages.first ?? "en").lowercased().hasPrefix("zh")
}

@inline(__always) func tr(_ zh: String, _ en: String) -> String { Copy.chinese ? zh : en }

enum MediaKind: String, Codable, Hashable {
    case orbit, video, image, animated, web, studio
    var name: String {
        switch self {
        case .orbit: return tr("实时光影", "Live metal")
        case .video: return tr("视频", "Video")
        case .image: return tr("静态图片", "Still")
        case .animated: return tr("动图", "Animated")
        case .web: return tr("网页场景", "Web scene")
        case .studio: return tr("创作", "Studio")
        }
    }
    var icon: String {
        switch self {
        case .orbit: return "circle.hexagongrid"
        case .video: return "film"
        case .image: return "photo"
        case .animated: return "photo.stack"
        case .web: return "globe"
        case .studio: return "wand.and.stars"
        }
    }
    var allowsSpeed: Bool { self == .orbit || self == .video || self == .animated }
    var allowsFraming: Bool { self == .video || self == .image || self == .animated }
}

struct Artwork: Identifiable, Equatable, Codable {
    let id: String
    var title: String
    var englishTitle: String?
    let kind: MediaKind
    let asset: String
    let poster: String?
    var detail: String?
    var sourceID: String?
    var sourceVersion: Int?
    var sha256: String?
    var added: Date?
    var displayName: String { Copy.chinese ? title : (englishTitle ?? title) }
    var isBuiltIn: Bool { id.hasPrefix("stock-") }
    var badge: String {
        if kind == .orbit { return "Metal" }
        if kind == .studio { return detail ?? tr("我的创作", "My work") }
        return detail ?? kind.name
    }

    func assetURL(in directory: URL) -> URL {
        let root = isBuiltIn ? (Bundle.main.resourceURL ?? Bundle.main.bundleURL).appendingPathComponent("Scenes") : directory.appendingPathComponent(id)
        return root.appendingPathComponent(asset)
    }
    func posterURL(in directory: URL) -> URL? {
        guard let poster else { return nil }
        let root = isBuiltIn ? (Bundle.main.resourceURL ?? Bundle.main.bundleURL).appendingPathComponent("Scenes") : directory.appendingPathComponent(id)
        return root.appendingPathComponent(poster)
    }

    static let signature = Artwork(id: "stock-orbit", title: "曜环", englishTitle: "Nocturne", kind: .orbit, asset: "Orbit.msl", poster: nil, detail: "Metal")
    static let builtIn = [signature]
}

struct Choice: Equatable, Codable {
    var id: String = Artwork.signature.id
    var look: Look = .original
}

struct Preset: Identifiable, Equatable, Codable {
    var id = UUID()
    var name: String
    var choice: Choice
}

struct Playlist: Codable, Equatable {
    var ids: [String] = []
    var interval = 15
    var random = false
    var running = false

    func next(after selected: String, reverse: Bool = false, excluding skipped: Set<String> = []) -> String? {
        guard !ids.isEmpty else {return nil}
        if random && ids.count > 1 {
            let other = ids.filter{$0 != selected && !skipped.contains($0)}
            if let next=other.randomElement() {return next}
            return ids.contains(selected) && !skipped.contains(selected) ? selected : nil
        }
        guard let i=ids.firstIndex(of:selected) else {return ids.first{!skipped.contains($0)}}
        // One bounded pass even when every item is unreadable.
        for step in 1...ids.count {
            let candidate = ids[(i + ids.count + (reverse ? -step : step)) % ids.count]
            if !skipped.contains(candidate) {return candidate}
        }
        return nil
    }

    mutating func clean(allowed: Set<String>) {
        var seen = Set<String>()
        ids = ids.filter { allowed.contains($0) && seen.insert($0).inserted }
        interval = interval.clamped(to: 1...1440)
        running = running && ids.count >= 2
    }
}

struct DisplayPlan: Codable, Equatable {
    var enabled = false
    var choice = Choice()
    var queue = Playlist()
    var paused = false
    /// A one-item playlist is an explicit play action only if it would
    /// change the desktop. Never translate "next" into "resume" by accident.
    var canPlayFromQueue: Bool {queue.ids.contains { !enabled || choice.id != $0 }}
    // Optional during the schema-1 transition. Each display owns its recipes.
    var looks: [String: Look]?
}

struct RemovedArtwork: Codable, Equatable, Identifiable {
    var item: Artwork
    var date: Date
    var favorite: Bool
    var presets: [Preset]
    var previousLook: Look?
    var byDisplay: [String: Look]
    var id: String { item.id }
}

struct Options: Codable, Equatable {
    var fps = 30
    var fullResolution = false
    var conserveEnergy = true
    var pauseOnBattery = false
    var pauseOccluded = true
    var muted = true
    var volume = 0.32
}

struct Profile: Codable, Equatable {
    var schema = 1
    var userMedia: [Artwork] = []
    var favorites: Set<String> = []
    var recent: [String] = []
    var presets: [Preset] = []
    var plans: [String: DisplayPlan] = [:]
    var lastLooks: [String: Look] = [:]
    // Absent in older profiles. The media stays in the app-owned UUID folder
    // until an explicit permanent delete. Removal is a single atomic index edit.
    private var removals: [RemovedArtwork]?
    var removed: [RemovedArtwork] {
        get { removals ?? [] }
        set { removals = newValue.isEmpty ? nil : newValue }
    }
    var options = Options()
    var paused = false
    var firstRun = true
    var lastScreen: String?
    var catalog: [Artwork] { Artwork.builtIn + userMedia }
    func item(_ id: String) -> Artwork? { catalog.first(where: { $0.id == id }) }

    /// A still does not consume playback time unless it is in a timed
    /// rotation. Never offer a pause button for a static-only display.
    func canPause(_ display:String) -> Bool {
        guard let p=plans[display],p.enabled,let item=item(p.choice.id) else {return false}
        return item.kind != .image || p.queue.running
    }

    /// A long library should not push a just-imported favorite off the only
    /// menu available while the control panel is closed. Keep each item once.
    func quickChoices(playing: String?, limit: Int = 25) -> [Artwork] {
        guard limit > 0 else { return [] }
        let all=catalog
        var byID=[String: Artwork]()
        for item in all { byID[item.id]=item }
        var result=[Artwork]()
        func take(_ id: String) {
            guard result.count < limit, let item=byID.removeValue(forKey:id) else {return}
            result.append(item)
        }
        if let playing {take(playing)}
        for id in recent where favorites.contains(id) {take(id)}
        for item in all where favorites.contains(item.id) {take(item.id)}
        for id in recent {take(id)}
        for item in all {take(item.id)}
        return result
    }

    func choice(for itemID: String, on display: String) -> Choice {
        let plan = plans[display]
        if let plan, plan.choice.id == itemID { return plan.choice }
        // Old profiles recorded only a shared look. Consult it as a fallback,
        // never write another display’s current look into that shared value.
        return Choice(id:itemID, look:plan?.looks?[itemID] ?? lastLooks[itemID] ?? .original)
    }

    mutating func remember(_ choice: Choice, on display: String) {
        guard var plan = plans[display] else {return}
        if plan.looks == nil { plan.looks = [:] }
        plan.looks?[choice.id] = choice.look
        plans[display] = plan
    }

    mutating func record(_ choice: Choice, on display: String? = nil) {
        if let display { remember(choice, on:display) }
        else { lastLooks[choice.id] = choice.look }
        recent.removeAll { $0 == choice.id }
        recent.insert(choice.id, at: 0)
        recent = Array(recent.prefix(24))
    }

    mutating func stopDisplay(_ id:String) {
        guard !id.isEmpty, var state=plans[id] else {return}
        state.enabled=false
        state.paused=false
        state.queue.running=false
        plans[id]=state
        if !plans.values.contains(where: { $0.enabled }) {paused=false}
    }

    mutating func stopEverything() {
        for id in Array(plans.keys) { stopDisplay(id) }
        paused=false
    }

    /// Resuming a single display during a global pause must not wake every
    /// other screen. Convert the global hold into per-display holds first.
    mutating func resumeDisplay(_ id:String) {
        guard plans[id]?.enabled==true else {return}
        if paused {
            for key in Array(plans.keys) where plans[key]?.enabled == true { plans[key]?.paused=true }
            paused=false
        }
        plans[id]?.paused=false
    }
    mutating func resumeEverything() {
        paused=false
        for id in Array(plans.keys) { plans[id]?.paused=false }
    }

    /// Use before normalization drops unknown references. A screen's live
    /// selection is newer than the cached recipe for the same artwork.
    func displayLooks(for id:String) -> [String:Look] {
        plans.compactMapValues { plan in
            guard var value=plan.choice.id==id ? plan.choice.look : plan.looks?[id] else {return nil}
            value.sanitize()
            return value
        }
    }
    mutating func moveToRemoved(_ id: String, at date: Date = Date()) {
        guard UUID(uuidString:id) != nil,
              let item = userMedia.first(where:{$0.id == id}),
              !removed.contains(where:{$0.id == id}) else {return}
        let recipes=displayLooks(for:id)
        let entry = RemovedArtwork(item:item, date:date, favorite:favorites.contains(id),
                                   presets:presets.filter{$0.choice.id == id},
                                   previousLook:lastLooks[id], byDisplay:recipes)
        removed.insert(entry,at:0)
        userMedia.removeAll{$0.id == id}
        normalize()
    }

    mutating func restoreRemoved(_ id: String) {
        guard let entry = removed.first(where:{$0.id == id}), item(id) == nil else {return}
        removed.removeAll{$0.id == id}
        userMedia.insert(entry.item, at:0)
        if entry.favorite { favorites.insert(id) }
        if let prior = entry.previousLook { lastLooks[id] = prior }
        for (screen,look) in entry.byDisplay {
            remember(Choice(id:id,look:look),on:screen)
        }
        for preset in entry.presets where preset.choice.id == id && !presets.contains(where:{$0.id == preset.id}) {
            presets.append(preset)
        }
        // Never restart a display or modify a playlist on restore.
        normalize()
    }

    /// Derive every cross-reference from validated durable media. Never trust
    /// filesystem paths from a damaged settings file.
    mutating func normalize() {
        var seen = Set<String>()
        func accept(_ item: Artwork) -> Bool {
            guard let uuid=UUID(uuidString: item.id), !item.title.isEmpty, item.kind != .orbit else {return false}
            for path in [item.asset,item.poster].compactMap({ $0 }) {
                guard !path.isEmpty, !path.hasPrefix("/"), !path.contains("\\"), !path.contains("\0"),
                      path.split(separator: "/", omittingEmptySubsequences: false).allSatisfy({ $0 != ".." && $0 != "." && !$0.isEmpty }) else { return false }
            }
            // UUIDs are case-insensitive on commonly configured Mac volumes.
            return seen.insert(uuid.uuidString).inserted
        }
        userMedia = userMedia.filter(accept)
        removed = removed.filter { accept($0.item) }
        let allowed = Set(catalog.map(\.id))
        favorites.formIntersection(allowed)
        seen.removeAll()
        recent = Array(recent.filter { allowed.contains($0) && seen.insert($0).inserted }.prefix(24))
        presets = presets.filter { allowed.contains($0.choice.id) && !$0.name.isEmpty }
        for i in presets.indices { presets[i].choice.look.sanitize() }
        lastLooks = lastLooks.filter { allowed.contains($0.key) }
        for key in lastLooks.keys { lastLooks[key]?.sanitize() }
        if ![24, 30, 60].contains(options.fps) { options.fps = 30 }
        options.volume = options.volume.clamped(to: 0...1)
        for key in plans.keys {
            guard var plan = plans[key] else { continue }
            if !allowed.contains(plan.choice.id) {
                // A removed item is not permission to overwrite this screen's
                // Nocturne finish with the default one on the next enable.
                let fallback=Artwork.signature.id
                plan.choice=Choice(id:fallback,look:plan.looks?[fallback] ?? lastLooks[fallback] ?? .original)
                plan.enabled=false
            }
            plan.choice.look.sanitize()
            if let known = plan.looks {
                plan.looks = known.filter { allowed.contains($0.key) }.mapValues { previous in
                    var l=previous; l.sanitize(); return l
                }
            }
            plan.queue.clean(allowed: allowed)
            if !plan.enabled {plan.paused=false;plan.queue.running=false}
            plans[key] = plan
        }
        if !plans.values.contains(where: { $0.enabled }) {paused=false}
    }
}

/// Kept outside persisted state. Time advances only while the corresponding
/// display actually plays. Sleeping through a deadline does not skip artwork.
struct PlaylistClock {
    private var last: Double?
    private(set) var elapsed: Double = 0
    private var advancing = false
    /// A read-only clock face for the playlist. Querying it cannot consume
    /// elapsed time, draw a random item or trigger a switch.
    func remaining(at now:Double,interval:Int) -> Int {
        let delta = advancing ? max(0,now-(last ?? now)) : 0
        return max(0,Int(ceil(Double(interval.clamped(to:1...1440))*60-elapsed-delta)))
    }
    static func durationLabel(_ seconds:Int) -> String {
        let s=seconds.clamped(to:0...86400)
        if s>=3600 {return String(format:"%d:%02d:%02d",s/3600,s/60%60,s%60)}
        return String(format:"%d:%02d",s/60,s%60)
    }
    mutating func reset() { last = nil; elapsed = 0; advancing = false }
    mutating func update(now: Double, active: Bool, interval: Int) -> Bool {
        if let last, advancing {
            let delta = max(0, now - last)
            elapsed += delta
        }
        last = now
        advancing = active
        if active && elapsed >= Double(max(1,interval)) * 60 {
            elapsed = 0
            return true
        }
        return false
    }
}

struct RuntimePolicy: Equatable {
    var fps: Int
    var paused: Bool
    var resolutionLimit: Int
    var muted: Bool
    var volume: Float
    var reference:CGSize? = nil

    static func make(options: Options, paused: Bool, occluded: Bool, battery: Bool, lowPower: Bool, hot: Bool, refresh: Int, preview: Bool, reference:CGSize?=nil) -> RuntimePolicy {
        let conserve = options.conserveEnergy && (battery || lowPower || hot)
        let cap = hot ? 15 : (conserve ? 24 : 60)
        let maxPixels = preview ? 1_750_000 : (conserve ? 2_000_000 : (options.fullResolution ? 16_777_216 : 4_100_000))
        return RuntimePolicy(
            fps: min(max(refresh, 1), options.fps, cap),
            paused: paused || ((preview || options.pauseOccluded) && occluded) || (!preview && options.pauseOnBattery && battery),
            resolutionLimit: maxPixels,
            muted: preview || options.muted,
            volume: Float(options.volume),reference:reference
        )
    }
}
