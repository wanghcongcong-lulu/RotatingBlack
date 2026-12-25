import AppKit
import ImageIO
import AVFoundation
import QuartzCore

@MainActor
final class MovieView: Surface {
    private let layerPlayer: AVPlayerLayer
    private let queue: AVQueuePlayer
    private var looper: AVPlayerLooper?
    private var observing: NSKeyValueObservation?
    private var looping: NSKeyValueObservation?
    private var playback: NSKeyValueObservation?

    init(url: URL) {
        let player = AVQueuePlayer()
        player.isMuted = true
        player.automaticallyWaitsToMinimizeStalling = false
        player.preventsDisplaySleepDuringVideoPlayback = false
        queue = player
        layerPlayer = AVPlayerLayer(player: player)
        super.init()
        layerPlayer.backgroundColor = NSColor.black.cgColor
        layerPlayer.videoGravity = .resizeAspectFill
        layer = layerPlayer
        wantsLayer = true
        let item = AVPlayerItem(url: url)
        item.audioTimePitchAlgorithm = .timeDomain
        let loop = AVPlayerLooper(player: queue, templateItem: item)
        looper = loop
        observing = layerPlayer.observe(\.isReadyForDisplay, options: [.initial,.new]) { [weak self] layer, _ in
            guard layer.isReadyForDisplay else { return }
            DispatchQueue.main.async { self?.framePresented() }
        }
        looping = loop.observe(\.status, options: [.initial,.new]) { [weak self] loop, _ in
            guard loop.status == .failed else { return }
            let reason = loop.error?.localizedDescription
            DispatchQueue.main.async { self?.fail(reason ?? tr("无法循环这段视频。", "This movie could not be looped.")) }
        }
        playback = player.observe(\.status, options: [.initial,.new]) { [weak self] player, _ in
            guard player.status == .failed else { return }
            let reason = player.error?.localizedDescription
            DispatchQueue.main.async { self?.fail(reason ?? tr("此视频无法播放。", "This movie could not be played.")) }
        }
    }
    required init?(coder: NSCoder) { nil }
    override func apply(look: Look, policy: RuntimePolicy) {
        super.apply(look: look, policy: policy)
        queue.isMuted = policy.muted
        queue.volume = policy.volume
        switch look.framing {
        case .fill: layerPlayer.videoGravity = .resizeAspectFill
        case .fit: layerPlayer.videoGravity = .resizeAspect
        case .stretch: layerPlayer.videoGravity = .resize
        }
        if policy.paused { queue.pause() }
        else {
            queue.defaultRate = Float(look.speed)
            queue.playImmediately(atRate: Float(look.speed))
        }
    }
    override func retire() {
        queue.pause()
        observing = nil; looping = nil; playback = nil
        looper?.disableLooping(); looper = nil
        queue.removeAllItems()
        layerPlayer.player = nil
        super.retire()
    }
}

enum RasterProblem: LocalizedError {
    case unreadable, tooLarge
    var errorDescription: String? {
        switch self {
        case .unreadable: return tr("图片损坏或格式不受支持。", "This image is damaged or unsupported.")
        case .tooLarge: return tr("图片过大，请先缩小尺寸。", "Please reduce the image size first.")
        }
    }
}

enum ImageCodec {
    static func source(_ url: URL) throws -> CGImageSource {
        let options = [kCGImageSourceShouldCache: false] as CFDictionary
        guard let source = CGImageSourceCreateWithURL(url as CFURL, options), CGImageSourceGetCount(source) >= 1 else { throw RasterProblem.unreadable }
        return source
    }

    static func thumbnail(_ source: CGImageSource, maxEdge: Int, index: Int = 0) throws -> CGImage {
        let options = [kCGImageSourceCreateThumbnailFromImageAlways: true,
                       kCGImageSourceCreateThumbnailWithTransform: true,
                       kCGImageSourceShouldCacheImmediately: true,
                       kCGImageSourceThumbnailMaxPixelSize: maxEdge] as CFDictionary
        guard let image = CGImageSourceCreateThumbnailAtIndex(source, index, options) else { throw RasterProblem.unreadable }
        return image
    }

    static func metadata(_ source: CGImageSource) throws -> (width: Int, height: Int, count: Int) {
        guard let dict = CGImageSourceCopyPropertiesAtIndex(source, 0, nil) as? [CFString: Any],
              let width = dict[kCGImagePropertyPixelWidth] as? Int,
              let height = dict[kCGImagePropertyPixelHeight] as? Int,
              width > 0, height > 0 else { throw RasterProblem.unreadable }
        let count = CGImageSourceGetCount(source)
        guard width <= 32_768, height <= 32_768, width * height <= 150_000_000,
              count <= 4000, count == 1 || width * height <= 16_777_216 else { throw RasterProblem.tooLarge }
        return (width,height,count)
    }
}

/// Managed artwork is immutable: each import or edit receives a new UUID.
/// Use this only for content owned by a live, immutable library entry, never
/// for a source file the user can edit in place. Weak entries share pixels
/// across preview/displays, without retaining anything after the last view.
actor ManagedAssetLoader<Asset:AnyObject & Sendable> {
    private final class Entry {
        weak var asset:Asset?
        init(_ value:Asset) {asset=value}
    }
    private var active:[URL:Entry]=[:]
    private let decode:@Sendable (URL) throws -> Asset
    init(decode:@escaping @Sendable (URL) throws -> Asset) {self.decode=decode}

    /// One serial executor for each media type bounds work while browsing.
    /// In-flight ImageIO decoding can finish, but queued work is cancellable.
    func read(_ url:URL) throws -> Asset {
        try Task.checkCancellation()
        if let ready=active[url]?.asset {return ready}
        active=active.filter{$0.value.asset != nil}
        let decoded=try autoreleasepool {try decode(url)}
        try Task.checkCancellation()
        active[url]=Entry(decoded)
        return decoded
    }
}

private final class StillAsset: @unchecked Sendable {
    let image:CGImage
    init(_ value:CGImage) {image=value}
    static let decoder=ManagedAssetLoader<StillAsset> {url in
        let source=try ImageCodec.source(url)
        _=try ImageCodec.metadata(source)
        return StillAsset(try ImageCodec.thumbnail(source,maxEdge:5120))
    }
}

@MainActor
final class PhotoView: Surface {
    private let contentsLayer=CALayer()
    private var retained:StillAsset?
    private var loading:Task<Void,Never>?

    init(url:URL) {
        super.init()
        contentsLayer.backgroundColor=NSColor.black.cgColor
        layer=contentsLayer
        wantsLayer=true
        loading=Task { [weak self] in
            do {
                let asset=try await StillAsset.decoder.read(url)
                guard !Task.isCancelled,let self,!self.retired else {return}
                self.retained=asset
                withoutActions { self.contentsLayer.contents=asset.image }
                self.framePresented()
            } catch {
                guard !Task.isCancelled else {return}
                self?.fail(error.localizedDescription)
            }
        }
    }
    required init?(coder:NSCoder) {nil}

    override func apply(look:Look,policy:RuntimePolicy) {
        super.apply(look:look,policy:policy)
        withoutActions { contentsLayer.contentsGravity=look.framing.gravity }
    }

    override func retire() {
        loading?.cancel();loading=nil
        withoutActions { contentsLayer.contents=nil }
        retained=nil
        super.retire()
    }
}

@MainActor
final class AnimatedImageView: ClockedSurface {
    private actor Decoder {
        private let url: URL
        private var source: CGImageSource?
        init(url: URL) { self.url = url }
        func frame(at i: Int) -> CGImage? {
            if source == nil { source = try? ImageCodec.source(url) }
            guard let source else { return nil }
            return CGImageSourceCreateImageAtIndex(source, i, [kCGImageSourceShouldCacheImmediately: true] as CFDictionary)
        }
    }
    /// The wallpaper and its live inspector often show the same GIF. Share
    /// decoded immutable images, not frame cursors. A 24 MiB per-view LRU
    /// previously evicted every 640 × 360 frame before a three-second loop.
    @MainActor private final class SequenceBank {
        static let shared=NSMapTable<NSURL,SequenceBank>(keyOptions:.strongMemory,valueOptions:.weakMemory)
        let decoder:Decoder
        let frames=NSCache<NSNumber,CGImage>()
        var pending=[Int:Task<CGImage?,Never>]()
        private(set) var misses=0
        init(url:URL,estimated:Int64) {
            decoder=Decoder(url:url)
            let mb=1024*1024
            let cap=estimated<=Int64(52*mb) ? 54*mb : 20*mb
            frames.totalCostLimit=cap
            frames.countLimit=512
        }
        static func acquire(url:URL,width:Int,height:Int,count:Int) -> SequenceBank {
            if let bank=shared.object(forKey:url as NSURL) {return bank}
            let estimate=Int64((width*4+63)/64*64)*Int64(height)*Int64(count)
            let bank=SequenceBank(url:url,estimated:estimate)
            shared.setObject(bank,forKey:url as NSURL)
            return bank
        }
        func fetch(_ i:Int) async -> CGImage? {
            let key=NSNumber(value:i)
            if let cached=frames.object(forKey:key) {return cached}
            if let active=pending[i] {return await active.value}
            misses+=1
            let work=Task { [decoder] in await decoder.frame(at:i) }
            pending[i]=work
            let result=await work.value
            pending[i]=nil
            if let image=result {frames.setObject(image,forKey:key,cost:image.bytesPerRow*image.height)}
            return result
        }
    }
    private let contentsLayer = CALayer()
    private let bank: SequenceBank
    private let cumulative: [Double]
    private var displaying = -1
    private var decoding = false

    init(url: URL) throws {
        let src = try ImageCodec.source(url)
        let info = try ImageCodec.metadata(src)
        var ends: [Double] = []
        var total = 0.0
        for i in 0..<info.count {
            let properties = CGImageSourceCopyPropertiesAtIndex(src, i, nil) as? [CFString:Any]
            let gif = properties?[kCGImagePropertyGIFDictionary] as? [CFString:Any]
            let raw = (gif?[kCGImagePropertyGIFUnclampedDelayTime] as? NSNumber)?.doubleValue ??
                      (gif?[kCGImagePropertyGIFDelayTime] as? NSNumber)?.doubleValue ?? 0.1
            total += raw < 0.011 ? 0.1 : raw
            ends.append(total)
        }
        guard total > 0 else { throw RasterProblem.unreadable }
        cumulative = ends
        bank=SequenceBank.acquire(url:url,width:info.width,height:info.height,count:info.count)
        super.init(start: 0)
        contentsLayer.backgroundColor = NSColor.black.cgColor
        layer = contentsLayer
        wantsLayer = true
    }
    required init?(coder: NSCoder) { nil }
    override func apply(look: Look, policy: RuntimePolicy) {
        contentsLayer.contentsGravity = look.framing.gravity
        super.apply(look: look, policy: policy)
    }
    override func renderPosition(_ position: Double) {
        guard !decoding, let duration = cumulative.last else { return }
        let elapsed = position.truncatingRemainder(dividingBy: duration)
        let t = elapsed < 0 ? elapsed + duration : elapsed
        var low = 0, high = cumulative.count - 1
        while low < high {
            let mid = (low+high)/2
            if t < cumulative[mid] { high = mid } else { low = mid + 1 }
        }
        let i = low
        guard i != displaying else { return }
        if let cached = bank.frames.object(forKey: NSNumber(value: i)) {
            show(cached, index: i)
            return
        }
        decoding = true
        Task { [weak self, bank] in
            let frame = await bank.fetch(i)
            guard let self, !self.retired else { return }
            self.decoding = false
            guard let frame else { self.fail(RasterProblem.unreadable.localizedDescription); return }
            self.show(frame, index: i)
        }
    }
    private func show(_ image: CGImage, index: Int) {
        withoutActions { contentsLayer.contents = image }
        displaying = index
        framePresented()
    }
    override func retire() {
        contentsLayer.contents=nil
        super.retire()
    }
}
