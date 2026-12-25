import AppKit
import QuartzCore

/// One host per display (and, only while visible, one preview). The same renderer
/// produces both. No underlying system wallpaper preference is ever touched.
@MainActor
final class SceneHost: NSView {
    private(set) var current: Surface?
    private(set) var artwork: Artwork?
    private(set) var activePolicy: RuntimePolicy?
    private var currentLook: Look?
    private let shade = CALayer()
    private let margin = CAGradientLayer()
    private let overlay = PassThroughView()
    private var revealTimeout: DispatchWorkItem?
    private var previous: Surface?
    var failure: ((String) -> Void)?
    var ready: (() -> Void)?
    private(set) var failed = false
    private(set) var generation:UInt64=0

    private final class PassThroughView: NSView {
        override func hitTest(_ point: NSPoint) -> NSView? { nil }
    }

    init() {
        super.init(frame: .zero)
        wantsLayer = true
        autoresizingMask = [.width,.height]
        layer?.backgroundColor = NSColor.black.cgColor
        layer?.masksToBounds = true
        overlay.wantsLayer = true
        overlay.autoresizingMask = [.width,.height]
        overlay.frame = bounds
        addSubview(overlay)
        shade.backgroundColor = NSColor.black.cgColor
        shade.opacity = 0
        margin.startPoint = CGPoint(x: 0.47, y: 0.5)
        margin.endPoint = CGPoint(x: 1, y: 0.5)
        margin.colors = [NSColor.black.withAlphaComponent(0).cgColor, NSColor.black.withAlphaComponent(0.08).cgColor, NSColor.black.withAlphaComponent(0.86).cgColor]
        margin.locations = [0,0.42,1]
        margin.opacity = 0
        overlay.layer?.addSublayer(shade)
        overlay.layer?.addSublayer(margin)
    }
    required init?(coder: NSCoder) { nil }

    override func layout() {
        super.layout()
        withoutActions { shade.frame = bounds; margin.frame = bounds }
    }

    /// Preserve only a frame that somebody has actually seen. A failed
    /// constructor, a late decoder error and a normal switch all use the same
    /// cancellation path, including when two selections arrive in one turn.
    private func parkLastFrame() {
        revealTimeout?.cancel();revealTimeout=nil
        if let outgoing=current {
            outgoing.reportFailure=nil
            outgoing.onFirstFrame=nil
            if outgoing.rendered==0 {
                outgoing.retire()
                outgoing.removeFromSuperview()
            } else {
                previous?.retire()
                previous?.removeFromSuperview()
                previous=outgoing
                outgoing.layer?.removeAnimation(forKey:"opacity")
                outgoing.alphaValue=1
                outgoing.park()
            }
            current=nil
        }
    }

    private func showFailure(_ problem:String) {
        parkLastFrame()
        failed=true
        activePolicy?.paused=true
        activePolicy?.muted=true
        failure?(problem)
    }

    func show(_ item: Artwork, directory: URL, look: Look, policy: RuntimePolicy, retry:Bool=false) {
        // Updating a SwiftUI state label is not another attempt to load a
        // broken file. An explicit retry can reload the same URL in-place.
        if failed && !retry && artwork==item {return}
        if artwork == item, let current, !failed {
            if activePolicy != policy || currentLook != look {
                activePolicy = policy; currentLook = look
                current.apply(look: look, policy: policy)
                updateOverlays(look)
                awaitFirstImage()
            }
            return
        }
        generation &+= 1
        let url = item.assetURL(in: directory)
        do {
            if item.kind != .orbit, !FileManager.default.fileExists(atPath: url.path) {
                throw CocoaError(.fileNoSuchFile)
            }
            let fresh: Surface
            switch item.kind {
            case .orbit: fresh = OrbitView(engine: try OrbitEngine.shared.get())
            case .video: fresh = MovieView(url: url)
            case .image: fresh = PhotoView(url:url)
            case .animated: fresh = try AnimatedImageView(url: url)
            case .web: fresh = WebSurface(url:url)
            case .studio: fresh = try StudioSurface(url: url)
            }
            parkLastFrame()
            failed = false; artwork = item; current = fresh
            activePolicy = policy; currentLook = look
            fresh.reportFailure = { [weak self,weak fresh] text in
                guard let self, self.current === fresh else { return }
                self.showFailure(text)
            }
            fresh.onFirstFrame = { [weak self, weak fresh] in
                guard let self, self.current === fresh else { return }
                self.reveal()
                self.ready?()
            }
            fresh.frame = bounds
            fresh.alphaValue = previous == nil ? 1 : 0
            // Attaching a clocked layer can submit its first frame
            // synchronously. Its very first pixel must use the user's look,
            // mute flag and actual display resolution budget, not defaults.
            fresh.apply(look:look,policy:policy)
            guard current === fresh else {return}
            updateOverlays(look)
            addSubview(fresh, positioned:.below,relativeTo:overlay)
            guard current === fresh else {return}
            awaitFirstImage()
        } catch {
            artwork=item;activePolicy=policy;currentLook=look
            showFailure(error.localizedDescription)
        }
    }

    /// Never reveal an empty decoder just because two seconds elapsed.
    /// This watchdog is only for a visible, actively playing window. Sleep,
    /// explicit pause and occlusion must not silently skip the playlist.
    private func awaitFirstImage() {
        guard let fresh=current, fresh.rendered==0, !failed, activePolicy?.paused==false else {
            revealTimeout?.cancel();revealTimeout=nil
            return
        }
        guard revealTimeout==nil else {return}
        let task=DispatchWorkItem { [weak self,weak fresh] in
            guard let self,let fresh,self.current===fresh,fresh.rendered==0,!self.failed else {return}
            self.revealTimeout=nil
            guard self.activePolicy?.paused==false else {return}
            guard let window=self.window,window.isVisible,window.occlusionState.contains(.visible),
                  window.isOnActiveSpace,self.bounds.width>1,self.bounds.height>1 else {
                self.awaitFirstImage()
                return
            }
            fresh.fail(tr("等待第一帧超时。请检查这份作品后重试。","No first frame arrived. Check this artwork and try again."))
        }
        revealTimeout=task
        DispatchQueue.main.asyncAfter(deadline:.now()+12,execute:task)
    }

    private func updateOverlays(_ look: Look) {
        withoutActions { shade.opacity = Float(look.dim); margin.opacity = Float(look.margin) }
    }

    private func reveal() {
        revealTimeout?.cancel(); revealTimeout = nil
        guard let current, let retiring = previous else { return }
        let duration = NSWorkspace.shared.accessibilityDisplayShouldReduceMotion ? 0.0 : 0.32
        NSAnimationContext.runAnimationGroup { context in
            context.duration = duration
            context.timingFunction = CAMediaTimingFunction(name: .easeInEaseOut)
            current.animator().alphaValue = 1
        } completionHandler: { [weak self,weak current,weak retiring] in
            Task { @MainActor in
                guard let self,let current,let retiring,self.current===current,self.previous===retiring else {return}
                retiring.retire(); retiring.removeFromSuperview(); self.previous = nil
            }
        }
    }

    func clear() {
        generation &+= 1
        revealTimeout?.cancel(); revealTimeout = nil
        previous?.retire(); previous?.removeFromSuperview(); previous = nil
        current?.retire(); current?.removeFromSuperview(); current = nil
        artwork = nil; activePolicy = nil; currentLook = nil; failed = false
    }
}
