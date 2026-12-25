import AppKit
import Metal
import QuartzCore

@MainActor
final class OrbitView: ClockedSurface {
    private let engine: OrbitEngine
    private let metal = CAMetalLayer()
    private var storage: OrbitSurface?
    init(engine: OrbitEngine) {
        self.engine = engine
        super.init(start: 14)
        metal.device = engine.device
        metal.pixelFormat = .bgra8Unorm
        metal.colorspace = CGColorSpace(name: CGColorSpace.sRGB)
        metal.framebufferOnly = true
        metal.isOpaque = true
        metal.maximumDrawableCount = 2
        metal.allowsNextDrawableTimeout = true
        layer = metal
        wantsLayer = true
    }
    required init?(coder: NSCoder) { nil }
    override func layout() {
        super.layout()
        resizeIfNeeded()
    }
    override func viewDidChangeBackingProperties() {
        super.viewDidChangeBackingProperties()
        resizeIfNeeded()
    }
    override func apply(look: Look, policy: RuntimePolicy) {
        let needsResize = self.policy.resolutionLimit != policy.resolutionLimit
        super.apply(look: look, policy: policy)
        if needsResize { resizeIfNeeded() }
    }
    private func resizeIfNeeded() {
        guard !retired, let window, bounds.width > 1, bounds.height > 1 else { return }
        let dpi = window.backingScaleFactor
        let cap = sqrt(Double(policy.resolutionLimit) / (bounds.width * bounds.height))
        let k = min(dpi, cap)
        let width = max(2, Int((bounds.width * k).rounded()))
        let height = max(2, Int((bounds.height * k).rounded()))
        guard width != storage?.width || height != storage?.height else { return }
        do {
            storage = try OrbitSurface(device: engine.device, samples: engine.sampleCount, width: width, height: height)
            withoutActions {
                metal.contentsScale = dpi
                metal.drawableSize = CGSize(width: width, height: height)
            }
            refresh()
        } catch { fail(error.localizedDescription) }
    }
    override func renderPosition(_ position: Double) {
        guard let storage else { resizeIfNeeded(); return }
        guard let drawable = metal.nextDrawable() else { return }
        guard drawable.texture.width == storage.width, drawable.texture.height == storage.height else {
            // A drawable from the previous resize can arrive one frame late.
            // Do not recursively allocate another drawable on the same stack.
            self.storage = nil
            needsLayout = true
            return
        }
        if engine.present(pass: storage.pass(for: drawable.texture), drawable: drawable, look: look, seconds: position) {
            framePresented()
        }
    }
    override func retire() { storage = nil; super.retire() }
}
