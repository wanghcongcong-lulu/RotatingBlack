import Foundation
import CoreGraphics
import AVFoundation
import ImageIO
import UniformTypeIdentifiers

enum StudioProblem: LocalizedError {
    case unsupported, noPhoto, missingPlayer, invalidMask, memory, incomplete
    case photoSize, projectSize, exportSize
    var errorDescription: String? {
        switch self {
        case .photoSize: return tr("这张照片超过创作室的 128 MB 上限，请先缩小。", "Reduce the photo to 128 MB or less for Studio.")
        case .projectSize: return tr("创作工程和可编辑网页不能超过 48 MB。", "Studio projects and editable pages must not exceed 48 MB.")
        case .exportSize: return tr("工程编码后达到 47 MB，请先缩小底图。", "The encoded project reached 47 MB. Reduce the source image first.")
        case .unsupported: return tr("不是可编辑的 Rotating Black v1 工程。","Not an editable Rotating Black v1 project.")
        case .noPhoto: return tr("请选择一张可以读取的照片。","Select a readable photo.")
        case .missingPlayer: return tr("找不到离线播放器。请重新安装应用。","Missing offline player. Reinstall the app.")
        case .invalidMask: return tr("工程蒙版损坏，原文件未改变。","The project mask is invalid. Your file has not changed.")
        case .memory: return tr("无法准备这张图片，请试试较小的尺寸。","Couldn’t prepare this image. Try a smaller image.")
        case .incomplete: return tr("正在准备画布，请稍候。","Preparing the canvas. Please wait.")
        }
    }
}

enum ParticleStyle: String, CaseIterable, Codable, Identifiable {
    case none, fireflies, snow, rain
    var id: String { rawValue }
    var name: String {
        switch self {
        case .none: return tr("无","None")
        case .fireflies: return tr("萤火","Fireflies")
        case .snow: return tr("落雪","Snow")
        case .rain: return tr("雨丝","Rain")
        }
    }
    var code: Float {
        switch self { case .none: return 0; case .fireflies: return 1; case .snow: return 2; case .rain: return 3 }
    }
}

enum MotionLayer: Int, CaseIterable, Identifiable {
    case wind, water, breath
    var id:Int { rawValue }
    var name:String {
        switch self { case .wind: return tr("微风","Breeze"); case .water: return tr("水波","Water"); case .breath: return tr("呼吸","Breath") }
    }
    var icon:String {
        switch self { case .wind: return "wind"; case .water: return "water.waves"; case .breath: return "lungs" }
    }
    var intensity: WritableKeyPath<StudioOptions,Double> {
        switch self { case .wind: return \.wind; case .water: return \.water; case .breath: return \.breath }
    }
}

struct StudioOptions: Codable, Equatable {
    var wind = 55.0, water = 48.0, breath = 40.0, depth = 38.0, glow = 35.0
    var speed = 1.0
    var ripple = true
    var particles: ParticleStyle = .fireflies
    var count = 85
    var tint = "#ffdfaa"
    var clock = false
    // Kept for .rbscene interoperability. The Mac app never captures system audio.
    var audio = false, bars = true
    var fps = 30
    var quality = 1.0

    init() {}
    // Version 1 uses the editor defaults for individual missing or malformed
    // optional settings. Keep the image, mask and version validation strict.
    init(from decoder:Decoder) throws {
        self.init()
        guard let values=try? decoder.container(keyedBy:CodingKeys.self) else {return}
        func read<T:Decodable>(_ key:CodingKeys,_ fallback:T) -> T {
            (try? values.decode(T.self,forKey:key)) ?? fallback
        }
        wind=read(.wind,wind);water=read(.water,water);breath=read(.breath,breath)
        depth=read(.depth,depth);glow=read(.glow,glow);speed=read(.speed,speed)
        ripple=read(.ripple,ripple);particles=read(.particles,particles);count=read(.count,count)
        tint=read(.tint,tint);clock=read(.clock,clock);audio=read(.audio,audio);bars=read(.bars,bars)
        fps=read(.fps,fps);quality=read(.quality,quality)
        sanitize()
    }

    var rgb: SIMD3<Float> {
        let raw=UInt32(tint.dropFirst(),radix:16) ?? 0xffdfaa
        return SIMD3(Float((raw>>16)&255),Float((raw>>8)&255),Float(raw&255))/255
    }
    mutating func sanitize() {
        wind=wind.clamped(to:0...100); water=water.clamped(to:0...100); breath=breath.clamped(to:0...100)
        depth=depth.clamped(to:0...100); glow=glow.clamped(to:0...100)
        count=count.clamped(to:0...400); speed=speed.clamped(to:0.1...3)
        if ![15,24,30,60].contains(fps) { fps=30 }
        if ![0.5,0.75,1.0].contains(quality) { quality=1 }
        if !tint.hasPrefix("#") || tint.count != 7 || UInt32(tint.dropFirst(),radix:16) == nil { tint="#ffdfaa" }
    }
}

/// RGB are three independent weights, not colors. Use a fixed sRGB buffer to
/// avoid device display profiles changing brush strengths on a round trip.
struct MotionMask {
    let width:Int
    let height:Int
    private(set) var pixels: [UInt8]
    private static let space = CGColorSpace(name: CGColorSpace.sRGB)!
    private static let format = CGImageAlphaInfo.premultipliedLast.rawValue | CGBitmapInfo.byteOrder32Big.rawValue

    init(width w:Int,height h:Int,source:CGImage?=nil,sea:Bool=false) throws {
        guard w>0,h>0 else { throw StudioProblem.invalidMask }
        let ratio=768.0/Double(max(w,h))
        let width=max(1,Int((Double(w)*ratio).rounded())),height=max(1,Int((Double(h)*ratio).rounded()))
        self.width=width; self.height=height
        var raw=[UInt8](repeating:0,count:width*height*4)
        for i in stride(from:3,to:raw.count,by:4) { raw[i]=255 }
        if let source {
            try raw.withUnsafeMutableBytes { ptr in
                guard let ctx=CGContext(data:ptr.baseAddress,width:width,height:height,bitsPerComponent:8,bytesPerRow:width*4,space:Self.space,bitmapInfo:Self.format) else { throw StudioProblem.memory }
                ctx.interpolationQuality = .high
                ctx.draw(source,in:CGRect(x:0,y:0,width:width,height:height))
            }
        } else if sea {
            for y in 0..<height {
                let weight=UInt8((255*((Double(y)/Double(height)-0.45)/0.23).clamped(to:0...1)).rounded())
                for x in 0..<width { raw[(y*width+x)*4+1]=weight }
            }
        }
        pixels=raw
    }

    /// The interoperable v1 file stores no editor selection. Reopen the
    /// broadest painted layer rather than presenting an empty Water mask.
    /// Run once on the decoding worker, not on each frame or pointer event.
    var openingLayer:MotionLayer {
        var breeze=0,water=0,breath=0
        for i in stride(from:0,to:pixels.count,by:4) {
            breeze += Int(pixels[i])
            water += Int(pixels[i+1])
            breath += Int(pixels[i+2])
        }
        if water>=breeze && water>=breath {return .water}
        return breeze>=breath ? .wind:.breath
    }

    mutating func fill(_ layer:MotionLayer,_ enabled:Bool) {
        for i in stride(from:layer.rawValue,to:pixels.count,by:4) { pixels[i]=enabled ? 255 : 0 }
    }

    /// Coordinates and brush radius are in mask pixels. Sample at 35% of the
    /// radius, preserving the feather and channel semantics of Studio 1.7.3.
    mutating func draw(from a:CGPoint,to b:CGPoint,radius raw:Double,layer:MotionLayer,erase:Bool) {
        let radius=raw.clamped(to:1...Double(max(width,height)))
        let dx=b.x-a.x,dy=b.y-a.y
        let steps=max(1,Int(ceil(hypot(dx,dy)/max(radius*0.35,1))))
        for step in 1...steps {
            let cx=a.x+dx*Double(step)/Double(steps),cy=a.y+dy*Double(step)/Double(steps)
            let x0=max(0,Int(floor(cx-radius))),x1=min(width-1,Int(ceil(cx+radius)))
            let y0=max(0,Int(floor(cy-radius))),y1=min(height-1,Int(ceil(cy+radius)))
            guard x1>=x0,y1>=y0 else { continue }
            for y in y0...y1 {
                for x in x0...x1 {
                    let r2=(Double(x)-cx)*(Double(x)-cx)+(Double(y)-cy)*(Double(y)-cy)
                    guard r2 < radius*radius else { continue }
                    let opacity=min(1,(1-sqrt(r2)/radius)*2)
                    let ink=UInt8((255*opacity).rounded())
                    let i=(y*width+x)*4+layer.rawValue
                    pixels[i]=erase ? min(pixels[i],255-ink) : max(pixels[i],ink)
                }
            }
        }
    }
    func image() throws -> CGImage {
        guard let data=CGDataProvider(data:Data(pixels) as CFData),
              let image=CGImage(width:width,height:height,bitsPerComponent:8,bitsPerPixel:32,bytesPerRow:width*4,space:Self.space,bitmapInfo:CGBitmapInfo(rawValue:Self.format),provider:data,decode:nil,shouldInterpolate:true,intent:.defaultIntent)
        else { throw StudioProblem.memory }
        return image
    }
}

struct StudioDocument {
    private struct Wire: Codable {
        var version:Int
        var title:String?
        var image:String
        var mask:String
        var options:StudioOptions?
    }
    static let marker = #"<script id="rb-project" type="application/json">"#
    var identity = UUID()
    var title:String
    let photo:CGImage
    var mask:MotionMask
    var options:StudioOptions
    private var originalDataURI:String?
    var savedTitle:String {
        let trimmed=title.trimmingCharacters(in:.whitespacesAndNewlines)
        return trimmed.isEmpty ? tr("我的动态壁纸","My wallpaper") : String(trimmed.prefix(60))
    }
    var filename:String {
        // A document title can contain “:” or “/”. These are unsuitable in
        // a Finder filename but must survive round-trips and library saves.
        let blocked=CharacterSet(charactersIn:"/:").union(.controlCharacters)
        let safe=savedTitle.components(separatedBy:blocked).joined(separator:" ").trimmingCharacters(in:.whitespacesAndNewlines)
        return safe.isEmpty ? tr("我的动态壁纸","My wallpaper") : safe
    }

    init(photo:CGImage,title:String,demo:Bool=false) throws {
        guard photo.width>0,photo.height>0,max(photo.width,photo.height)<=4096 else {throw StudioProblem.noPhoto}
        self.photo=photo
        self.title=String(title.prefix(60))
        self.mask=try MotionMask(width:photo.width,height:photo.height,sea:demo)
        self.options=StudioOptions()
        if demo { options.particles = .fireflies; options.count=44 }
    }

    static func demo(movie:URL) async throws -> StudioDocument {
        let reader=AVAssetImageGenerator(asset:AVURLAsset(url:movie))
        reader.appliesPreferredTrackTransform=true
        reader.maximumSize=CGSize(width:1920,height:1920)
        let frame=try await reader.image(at:CMTime(seconds:0.8,preferredTimescale:600)).image
        return try StudioDocument(photo:frame,title:tr("暮光试映","Afterglow"),demo:true)
    }

    static func load(url:URL) throws -> StudioDocument {
        guard url.isFileURL else { throw ImportIssue.offline }
        let scoped=url.startAccessingSecurityScopedResource()
        defer { if scoped { url.stopAccessingSecurityScopedResource() } }
        let props=try url.resourceValues(forKeys:[.fileSizeKey,.isSymbolicLinkKey,.isRegularFileKey])
        guard props.isRegularFile==true,props.isSymbolicLink != true else { throw ImportIssue.noAccess }
        guard let size=props.fileSize else {throw ImportIssue.noAccess}
        guard size>0 else {throw ImportIssue.empty}
        let ext=url.pathExtension.lowercased()
        if MediaLibrary.images.contains(ext) {
            guard size<=128_000_000 else {throw StudioProblem.photoSize}
            let src=try ImageCodec.source(url)
            _=try ImageCodec.metadata(src)
            return try StudioDocument(photo:ImageCodec.thumbnail(src,maxEdge:4096),title:url.deletingPathExtension().lastPathComponent)
        }
        guard size<=48_000_000 else {throw StudioProblem.projectSize}
        return try decode(try Data(contentsOf:url,options:.mappedIfSafe))
    }

    static func decode(_ data:Data) throws -> StudioDocument {
        guard data.count<=48_000_000 else {throw StudioProblem.projectSize}
        var json=data
        if let start=data.range(of:Data(marker.utf8)),
           let end=data.range(of:Data("</script>".utf8),in:start.upperBound..<data.endIndex) {
            json=data.subdata(in:start.upperBound..<end.lowerBound)
        }
        guard let project=try? JSONDecoder().decode(Wire.self,from:json),project.version==1 else { throw StudioProblem.unsupported }
        func bitmap(_ text:String,mask:Bool) throws -> CGImage {
            let png=text.hasPrefix("data:image/png;base64,")
            guard png || (!mask && text.hasPrefix("data:image/jpeg;base64,")),let delimiter=text.firstIndex(of:","),
                  let bytes=Data(base64Encoded:String(text[text.index(after:delimiter)...])),
                  let src=CGImageSourceCreateWithData(bytes as CFData,[kCGImageSourceShouldCache:false] as CFDictionary),
                  (CGImageSourceGetType(src) as String?) == (png ? UTType.png.identifier : UTType.jpeg.identifier) else { throw StudioProblem.unsupported }
            let info=try ImageCodec.metadata(src)
            guard info.count==1,max(info.width,info.height)<=(mask ? 4096 : 8192) else { throw StudioProblem.unsupported }
            return try ImageCodec.thumbnail(src,maxEdge:mask ? 768 : 4096)
        }
        let photo=try bitmap(project.image,mask:false)
        let matte=try bitmap(project.mask,mask:true)
        var loaded=try StudioDocument(photo:photo,title:project.title ?? tr("我的动态壁纸","My wallpaper"))
        loaded.originalDataURI=project.image
        loaded.options=project.options ?? StudioOptions()
        loaded.options.sanitize()
        loaded.mask=try MotionMask(width:photo.width,height:photo.height,source:matte)
        return loaded
    }

    static func standardRGB(_ image:CGImage) throws -> CGImage {
        // An AVFoundation frame can carry video color metadata or a half-float
        // pixel layout. Resolve it once into display-referred sRGB so JPEG and
        // the GPU receive exactly the same channel interpretation.
        let format=CGImageAlphaInfo.premultipliedLast.rawValue | CGBitmapInfo.byteOrder32Big.rawValue
        guard let space=CGColorSpace(name:CGColorSpace.sRGB),
              let context=CGContext(data:nil,width:image.width,height:image.height,bitsPerComponent:8,bytesPerRow:image.width*4,space:space,bitmapInfo:format) else {throw StudioProblem.memory}
        context.draw(image,in:CGRect(x:0,y:0,width:image.width,height:image.height))
        guard let output=context.makeImage() else {throw StudioProblem.memory}
        return output
    }
    static func encode(_ image:CGImage,as type:UTType,quality:Double=0.95) throws -> Data {
        let data=NSMutableData()
        guard let dest=CGImageDestinationCreateWithData(data,type.identifier as CFString,1,nil) else { throw StudioProblem.memory }
        let source=try type == .jpeg ? standardRGB(image) : image
        CGImageDestinationAddImage(dest,source,[kCGImageDestinationLossyCompressionQuality:quality] as CFDictionary)
        guard CGImageDestinationFinalize(dest) else { throw StudioProblem.memory }
        return data as Data
    }

    func encodeProject() throws -> Data {
        let photoData=try originalDataURI ?? ("data:image/jpeg;base64,"+Self.encode(photo,as:.jpeg).base64EncodedString())
        let maskData="data:image/png;base64,"+(try Self.encode(mask.image(),as:.png)).base64EncodedString()
        var adjusted=options; adjusted.sanitize()
        let wire=Wire(version:1,title:savedTitle,image:photoData,mask:maskData,options:adjusted)
        let encoder=JSONEncoder()
        encoder.outputFormatting=[.withoutEscapingSlashes,.sortedKeys]
        let bytes=try encoder.encode(wire)
        guard bytes.count<47_000_000 else {throw StudioProblem.exportSize}
        return bytes
    }

    func standaloneHTML(player:URL) throws -> Data {
        let source=try String(contentsOf:player,encoding:.utf8)
        let json=String(decoding:try encodeProject(),as:UTF8.self).replacingOccurrences(of:"<",with:"\\u003c")
        let html="""
        <!doctype html><html><meta charset="utf-8"><title>Rotating Black</title>
        <style>body,canvas{margin:0;width:100%;height:100%;position:absolute;inset:0;background:transparent;overflow:hidden}html{background:black}</style>
        <body><canvas class="surface"></canvas><canvas class="overlay"></canvas>
        \(Self.marker)\(json)</script>
        <script>\(source)
        runWallpaper().catch(e=>{document.body.textContent=e.message;document.body.style.color="white"})</script></body></html>
        """
        return Data(html.utf8)
    }
}
