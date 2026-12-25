import AppKit
import CoreGraphics
import IOKit.ps

struct DisplayInfo: Identifiable, Equatable {
    let id: String
    let name: String
    let bounds: CGRect
    let scale: CGFloat
    let refresh: Int
    let primary: Bool
    var resolution: String {
        "\(Int(bounds.width * scale)) × \(Int(bounds.height * scale))"
    }
    @MainActor init(_ screen: NSScreen) {
        let deviceKey = NSDeviceDescriptionKey("NSScreenNumber")
        let displayID = (screen.deviceDescription[deviceKey] as? NSNumber)?.uint32Value ?? CGMainDisplayID()
        if let uuid = CGDisplayCreateUUIDFromDisplayID(displayID)?.takeRetainedValue() {
            self.id = CFUUIDCreateString(nil, uuid) as String
        } else { self.id = "display-\(displayID)" }
        name = screen.localizedName
        bounds = screen.frame
        scale = screen.backingScaleFactor
        refresh = screen.maximumFramesPerSecond > 0 ? screen.maximumFramesPerSecond : 60
        primary = displayID == CGMainDisplayID()
    }
}

struct EnergyState: Equatable {
    var battery = false
    var lowPower = false
    var hot = false
    var sleeping = false
    var displaysAsleep = false
    var sessionInactive = false
    var suspended: Bool { sleeping || displaysAsleep || sessionInactive }

    mutating func refresh() {
        if let data = IOPSCopyPowerSourcesInfo()?.takeRetainedValue(),
           let source = IOPSGetProvidingPowerSourceType(data)?.takeUnretainedValue() {
            battery = (source as String) == kIOPSBatteryPowerValue
        } else { battery = false }
        let process = ProcessInfo.processInfo
        lowPower = process.isLowPowerModeEnabled
        hot = process.thermalState == .serious || process.thermalState == .critical
    }
}

@MainActor
final class WallpaperWindow: NSWindow {
    let host = SceneHost()
    let displayID: String
    override var canBecomeKey: Bool { false }
    override var canBecomeMain: Bool { false }

    init(screen: NSScreen, id: String) {
        displayID = id
        // The five-argument Objective-C initializer redispatches to the four-
        // argument selector on subclasses. Use the designated initializer
        // directly: no recursive unavailable Swift initializer on recent AppKit.
        super.init(contentRect: screen.frame, styleMask: [.borderless], backing: .buffered, defer: false)
        isReleasedWhenClosed = false
        isOpaque = true
        backgroundColor = .black
        hasShadow = false
        isMovable = false
        ignoresMouseEvents = true
        isExcludedFromWindowsMenu = true
        hidesOnDeactivate = false
        canHide = false
        animationBehavior = .none
        collectionBehavior = [.canJoinAllSpaces, .stationary, .ignoresCycle]
        level = .init(rawValue: Int(CGWindowLevelForKey(.desktopWindow)) + 1)
        contentView = host
        setFrame(screen.frame, display: false)
        setAccessibilityElement(false)
    }
    func tearDown() {
        host.clear()
        orderOut(nil)
        contentView = nil
        close()
    }
}

@MainActor
final class DesktopFleet {
    private(set) var surfaces: [String: WallpaperWindow] = [:]
    private var monitors: [String: NSScreen] = [:]
    private var observerTokens: [(NotificationCenter,NSObjectProtocol)] = []
    private var powerTimer: Timer?
    private var switchTimer: Timer?
    private var clock: [String: PlaylistClock] = [:]
    private var lastQueues: [String: Playlist] = [:]
    private var pendingRefresh: DispatchWorkItem?
    private var applying = false
    private var stopped = false
    private(set) var energy = EnergyState()
    private(set) var displays: [DisplayInfo] = []
    private var profile = Profile()
    private let directory: URL
    var onChange: (() -> Void)?
    var onFailure: ((String,String) -> Void)?
    var onAdvance: ((String) -> Void)?
    var onQueueTick: ((Double) -> Void)?
    func remaining(for display:String,at now:Double) -> Int? {
        guard let plan=profile.plans[display],plan.enabled,plan.queue.running,
              let value=clock[display] else {return nil}
        return value.remaining(at:now,interval:plan.queue.interval)
    }

    init(directory: URL) {
        self.directory = directory
        energy.refresh()
        inspect()
    }
    func start(workspaceEvents:NotificationCenter?=nil) {
        guard observerTokens.isEmpty,!stopped else {return}
        let ws = workspaceEvents ?? NSWorkspace.shared.notificationCenter
        let nc = NotificationCenter.default
        func observe(_ name: Notification.Name, _ center: NotificationCenter, _ handler: @escaping @MainActor (DesktopFleet,Notification) -> Void) {
            let token = center.addObserver(forName: name, object: nil, queue: .main) { [weak self] note in
                MainActor.assumeIsolated {
                    guard let self, !self.stopped else { return }
                    handler(self,note)
                }
            }
            observerTokens.append((center,token))
        }
        observe(NSWorkspace.willSleepNotification,ws) { fleet,_ in fleet.energy.sleeping = true; fleet.signal() }
        observe(NSWorkspace.didWakeNotification,ws) { fleet,_ in fleet.energy.sleeping = false; fleet.signal(); fleet.rescan() }
        observe(NSWorkspace.screensDidSleepNotification,ws) { fleet,_ in fleet.energy.displaysAsleep = true; fleet.signal() }
        observe(NSWorkspace.screensDidWakeNotification,ws) { fleet,_ in fleet.energy.displaysAsleep = false; fleet.signal(); fleet.rescan() }
        observe(NSWorkspace.sessionDidResignActiveNotification,ws) { fleet,_ in fleet.energy.sessionInactive = true; fleet.signal() }
        observe(NSWorkspace.sessionDidBecomeActiveNotification,ws) { fleet,_ in fleet.energy.sessionInactive = false; fleet.signal(); fleet.rescan() }
        observe(NSWorkspace.activeSpaceDidChangeNotification,ws) { fleet,_ in fleet.rescan() }
        observe(NSApplication.didChangeScreenParametersNotification,nc) { fleet,_ in fleet.rescan() }
        observe(ProcessInfo.thermalStateDidChangeNotification,nc) { fleet,_ in fleet.power() }
        observe(.NSProcessInfoPowerStateDidChange,nc) { fleet,_ in fleet.power() }
        observe(NSWindow.didChangeOcclusionStateNotification,nc) { fleet,note in
            guard let w = note.object as? WallpaperWindow, fleet.surfaces[w.displayID] === w else { return }
            fleet.queueVisibilityCheck()
        }
        // IOPS is cheap; this low-frequency fallback catches AC changes on systems
        // where the low-power notification does not accompany a cable change.
        let t = Timer(timeInterval: 30, repeats: true) { [weak self] _ in
            MainActor.assumeIsolated { self?.power() }
        }
        t.tolerance = 4
        RunLoop.main.add(t, forMode: .common)
        powerTimer = t
    }

    private func power() {
        let previous = energy
        energy.refresh()
        if previous != energy { signal() }
    }

    private func inspect() {
        var dict: [String:NSScreen] = [:]
        var list: [DisplayInfo] = []
        for screen in NSScreen.screens {
            let descriptor = DisplayInfo(screen)
            guard dict[descriptor.id] == nil else { continue }
            dict[descriptor.id] = screen
            list.append(descriptor)
        }
        monitors = dict; displays = list
    }
    func rescan() {
        guard !stopped else { return }
        pendingRefresh?.cancel()
        let task = DispatchWorkItem { [weak self] in
            guard let self, !self.stopped else { return }
            self.inspect()
            self.energy.refresh()
            self.sync(self.profile, reposition: true)
            self.onChange?()
        }
        pendingRefresh = task
        DispatchQueue.main.asyncAfter(deadline: .now()+0.28, execute: task)
    }

    private var visibilityQueued = false
    private func queueVisibilityCheck() {
        guard !visibilityQueued, !stopped else { return }
        visibilityQueued = true
        DispatchQueue.main.asyncAfter(deadline: .now()+0.10) { [weak self] in
            guard let self, !self.stopped else { return }
            self.visibilityQueued = false
            self.signal()
        }
    }
    private func signal() {
        guard !stopped else { return }
        sync(profile)
        onChange?()
    }

    func sync(_ state: Profile, reposition: Bool = false) {
        guard !stopped, !applying else { return }
        applying = true
        defer { applying = false }
        profile = state
        for id in Array(surfaces.keys) where monitors[id] == nil || state.plans[id]?.enabled != true {
            surfaces.removeValue(forKey: id)?.tearDown()
            clock.removeValue(forKey: id)
            lastQueues.removeValue(forKey: id)
        }
        var needsTimer = false
        for display in displays {
            let id = display.id
            guard let screen = monitors[id], let plan = state.plans[id], plan.enabled,
                  let item = state.item(plan.choice.id) else { continue }
            let fresh = surfaces[id] == nil
            let window = surfaces[id] ?? WallpaperWindow(screen: screen, id: id)
            if fresh {
                surfaces[id] = window
                window.host.failure = { [weak self,weak window] problem in
                    let failedID=self?.profile.plans[id]?.choice.id
                    DispatchQueue.main.async { [weak self,weak window] in
                        guard let self, let window, self.surfaces[id] === window, window.host.failed, self.profile.plans[id]?.choice.id==failedID else { return }
                        self.onFailure?(id, problem)
                    }
                }
            }
            if reposition || fresh {
                if window.frame != screen.frame { window.setFrame(screen.frame, display: false) }
                if !window.isVisible { window.orderBack(nil) }
            }
            let policy = policy(for: display, plan: plan, window: window, fresh: fresh)
            let switched = window.host.artwork?.id != item.id
            window.host.show(item, directory: directory, look: plan.choice.look, policy: policy)
            if switched || lastQueues[id] != plan.queue {
                clock[id] = PlaylistClock()
                lastQueues[id] = plan.queue
            }
            if plan.queue.running && plan.queue.ids.count >= 2 {
                needsTimer = needsTimer || !policy.paused
                tick(id: id, active: !policy.paused, interval: plan.queue.interval)
            }
            if fresh { queueVisibilityCheck() }
        }
        if needsTimer && switchTimer == nil {
            let t = Timer(timeInterval: 1, repeats: true) { [weak self] _ in
                MainActor.assumeIsolated { self?.tickQueues() }
            }
            t.tolerance = 0.2
            RunLoop.main.add(t, forMode: .common)
            switchTimer = t
        } else if !needsTimer {
            switchTimer?.invalidate(); switchTimer = nil
        }
    }

    private func policy(for display: DisplayInfo, plan: DisplayPlan, window: WallpaperWindow, fresh: Bool) -> RuntimePolicy {
        let hidden = !fresh && (!window.occlusionState.contains(.visible) || !window.isOnActiveSpace)
        return .make(options: profile.options,
                     paused: profile.paused || plan.paused || energy.suspended,
                     occluded: hidden, battery: energy.battery, lowPower: energy.lowPower,
                     hot: energy.hot, refresh: display.refresh, preview: false, reference:display.bounds.size)
    }

    private func tickQueues() {
        for (id,window) in surfaces {
            guard let plan = profile.plans[id], plan.queue.running else { continue }
            tick(id: id, active: window.host.activePolicy?.paused == false, interval: plan.queue.interval)
        }
        onQueueTick?(ProcessInfo.processInfo.systemUptime)
    }
    private func tick(id: String, active: Bool, interval: Int) {
        var c = clock[id] ?? PlaylistClock()
        let due = c.update(now: ProcessInfo.processInfo.systemUptime, active: active, interval: interval)
        clock[id] = c
        if due,let expected=profile.plans[id] {
            // A selection, playlist edit or a newly installed window in the
            // same run-loop turn takes precedence over the old timer.
            DispatchQueue.main.async { [weak self,weak anchor=surfaces[id]] in
                guard let self,let anchor,self.surfaces[id] === anchor,
                      let plan=self.profile.plans[id],plan.enabled,
                      plan.choice.id==expected.choice.id,plan.queue.running,plan.queue==expected.queue,
                      self.surfaces[id]?.host.activePolicy?.paused == false else { return }
                self.onAdvance?(id)
            }
        }
    }

    func shutDown() {
        stopped = true
        pendingRefresh?.cancel()
        for (center, token) in observerTokens { center.removeObserver(token) }
        observerTokens.removeAll()
        powerTimer?.invalidate(); powerTimer = nil
        switchTimer?.invalidate(); switchTimer = nil
        for (_,window) in surfaces { window.tearDown() }
        surfaces.removeAll()
        monitors.removeAll()
    }
}
