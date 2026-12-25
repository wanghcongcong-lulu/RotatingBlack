import AppKit
import QuartzCore

@MainActor
class Surface: NSView {
    var reportFailure: ((String) -> Void)?
    var onFirstFrame: (() -> Void)?
    private(set) var rendered = 0
    private(set) var retired = false
    var look = Look()
    var policy = RuntimePolicy(fps: 30, paused: true, resolutionLimit: 4_100_000, muted: true, volume: 0)
    init() {
        super.init(frame: .zero)
        autoresizingMask = [.width,.height]
    }
    required init?(coder: NSCoder) { nil }
    func apply(look: Look, policy: RuntimePolicy) {
        self.look = look
        self.policy = policy
    }
    /// No more edits are delivered to the outgoing view. Media backends
    /// still need a real pause to stop their independent clocks and audio.
    func park() {
        var frozen=policy
        frozen.paused=true;frozen.muted=true
        if frozen != policy {apply(look:look,policy:frozen)}
    }
    func framePresented() {
        guard !retired else {return}
        rendered &+= 1
        if rendered == 1 { onFirstFrame?(); onFirstFrame = nil }
    }
    func fail(_ error: String) { guard !retired else { return }; reportFailure?(error) }
    func retire() {
        retired = true; reportFailure = nil; onFirstFrame = nil
    }
}

/// CADisplayLink retains its target; the weak trampoline lets window teardown
/// release the surface even after the display disconnects.
@MainActor
private final class FrameSink: NSObject {
    weak var owner: ClockedSurface?
    @objc func frame(_ link: CADisplayLink) { owner?.frame(link) }
}

@MainActor
class ClockedSurface: Surface {
    private let sink = FrameSink()
    private var link: CADisplayLink?
    private var clock: MotionClock
    private var nextFrame: Double = 0
    private var invalidated = true
    private var parked=false
    private(set) var lastPosition: Double
    init(start: Double) {
        clock = MotionClock(position: start)
        lastPosition = start
        super.init()
        sink.owner = self
    }
    required init?(coder: NSCoder) { nil }
    override func viewDidMoveToWindow() {
        super.viewDidMoveToWindow()
        link?.invalidate(); link = nil
        guard window != nil, !retired, !parked else { return }
        let displayLink = displayLink(target: sink, selector: #selector(FrameSink.frame(_:)))
        link = displayLink
        displayLink.isPaused = policy.paused
        limitRate()
        displayLink.add(to: .main, forMode: .common)
        prepareForRefresh()
        refresh()
    }
    override func apply(look: Look, policy: RuntimePolicy) {
        let wasPaused = self.policy.paused
        let fpsChanged = policy.fps != self.policy.fps
        super.apply(look: look, policy: policy)
        clock.update(now: CACurrentMediaTime(), rate: look.motion, paused: policy.paused)
        if fpsChanged { limitRate() }
        if wasPaused != policy.paused { nextFrame = 0; link?.isPaused = policy.paused }
        prepareForRefresh()
        refresh()
    }
    func prepareForRefresh() {}
    override func park() {
        // Keep the actually presented frame. Applying a "paused" recipe here
        // used to synchronously draw one more frame (two for a Studio scene).
        parked=true
        policy.paused=true;policy.muted=true
        link?.invalidate();link=nil
        clock.update(now:CACurrentMediaTime(),rate:look.motion,paused:true)
    }
    private func limitRate() {
        guard let link else { return }
        // A fixed 60 Hz panel cannot show exactly 24 equal intervals. Ask for
        // 60 Hz and phase-accumulate a 3:2 cadence rather than silently run at 20.
        let fps: Float = policy.fps == 24 ? 60 : Float(policy.fps)
        link.preferredFrameRateRange = CAFrameRateRange(minimum: min(15, fps), maximum: fps, preferred: fps)
        nextFrame = 0
    }
    func refresh() {
        invalidated = true
        if policy.paused || rendered == 0 { render(now: CACurrentMediaTime()) }
    }
    fileprivate func frame(_ link: CADisplayLink) {
        guard !policy.paused, window != nil, !retired else { return }
        let now = CACurrentMediaTime()
        if !invalidated && now + 0.001 < nextFrame { return }
        let step = 1 / Double(max(1, policy.fps))
        // A stream of parameter edits can invalidate at the display refresh
        // rate. Do not accumulate an ever-later deadline on such forced frames.
        nextFrame = nextFrame > now-step && nextFrame <= now+0.001 ? nextFrame+step : now+step
        render(now: now)
    }
    private func render(now: Double) {
        guard !retired, !parked, window != nil, bounds.width > 1, bounds.height > 1 else { return }
        lastPosition = clock.sample(now: now)
        invalidated = false
        renderPosition(lastPosition)
    }
    func renderPosition(_ position: Double) { assertionFailure("Override renderPosition in a concrete clocked surface") }
    override func retire() {
        link?.invalidate(); link = nil
        super.retire()
    }
}

extension Framing {
    var gravity: CALayerContentsGravity {
        switch self {
        case .fill: return .resizeAspectFill
        case .fit: return .resizeAspect
        case .stretch: return .resize
        }
    }
}

func withoutActions(_ changes: () -> Void) {
    CATransaction.begin()
    CATransaction.setDisableActions(true)
    changes()
    CATransaction.commit()
}
