import AppKit
import QuartzCore
import Metal
import CoreGraphics

final class StudioRenderer {
    struct Uniforms {
        var frame,motion,optics,touches,tint:SIMD4<Float>
    }
    let device: MTLDevice
    let queue: MTLCommandQueue
    let scene,dots: MTLRenderPipelineState
    private let throttle=DispatchSemaphore(value:3)
    static let shared: Result<StudioRenderer,Error> = Result {
        guard let url=Bundle.main.url(forResource:"Studio",withExtension:"msl",subdirectory:"Scenes") else {throw OrbitError.shaderMissing}
        return try StudioRenderer(source:url)
    }
    init(source:URL) throws {
        guard let device=MTLCreateSystemDefaultDevice(),let queue=device.makeCommandQueue() else { throw OrbitError.noDevice }
        self.device=device; self.queue=queue
        let lib=try device.makeLibrary(source:String(contentsOf:source,encoding:.utf8),options:nil)
        func pipeline(_ vertex:String,_ fragment:String,blend:Bool) throws -> MTLRenderPipelineState {
            let p=MTLRenderPipelineDescriptor()
            p.label="Rotating Black · \(fragment)"
            p.vertexFunction=lib.makeFunction(name:vertex)
            p.fragmentFunction=lib.makeFunction(name:fragment)
            let color=p.colorAttachments[0]!
            color.pixelFormat = .bgra8Unorm
            color.isBlendingEnabled=blend
            color.sourceRGBBlendFactor = .sourceAlpha
            color.destinationRGBBlendFactor = .oneMinusSourceAlpha
            color.sourceAlphaBlendFactor = .one
            color.destinationAlphaBlendFactor = .oneMinusSourceAlpha
            return try device.makeRenderPipelineState(descriptor:p)
        }
        scene=try pipeline("studioVertex","studioFragment",blend:false)
        dots=try pipeline("studioParticle","studioDot",blend:true)
    }

    func photoTexture(_ image:CGImage) throws -> MTLTexture {
        let source=try StudioDocument.standardRGB(image)
        let d=MTLTextureDescriptor.texture2DDescriptor(pixelFormat:.rgba8Unorm,width:source.width,height:source.height,mipmapped:false)
        d.usage = .shaderRead
        d.storageMode = device.hasUnifiedMemory ? .shared : .managed
        guard let texture=device.makeTexture(descriptor:d),let raw=source.dataProvider?.data,
              let ptr=CFDataGetBytePtr(raw),CFDataGetLength(raw)>=source.bytesPerRow*source.height else {throw OrbitError.allocation}
        texture.replace(region:MTLRegionMake2D(0,0,source.width,source.height),mipmapLevel:0,withBytes:ptr,bytesPerRow:source.bytesPerRow)
        return texture
    }

    func maskTexture(_ mask:MotionMask) throws -> MTLTexture {
        let d=MTLTextureDescriptor.texture2DDescriptor(pixelFormat:.rgba8Unorm,width:mask.width,height:mask.height,mipmapped:false)
        d.usage = .shaderRead
        d.storageMode = device.hasUnifiedMemory ? .shared : .managed
        guard let t=device.makeTexture(descriptor:d) else {throw OrbitError.allocation}
        mask.pixels.withUnsafeBytes { bytes in
            if let ptr=bytes.baseAddress {
                t.replace(region:MTLRegionMake2D(0,0,mask.width,mask.height),mipmapLevel:0,withBytes:ptr,bytesPerRow:mask.width*4)
            }
        }
        return t
    }

    @discardableResult func present(_ target:CAMetalDrawable,photo:MTLTexture,mask:MTLTexture,uniforms:Uniforms,phases:MTLBuffer?,count:Int) -> Bool {
        guard throttle.wait(timeout:.now()) == .success else { return false }
        let pass=MTLRenderPassDescriptor()
        pass.colorAttachments[0].texture=target.texture
        pass.colorAttachments[0].loadAction = .dontCare
        pass.colorAttachments[0].storeAction = .store
        guard let cmd=queue.makeCommandBuffer(),let encoder=cmd.makeRenderCommandEncoder(descriptor:pass) else { throttle.signal();return false }
        var u=uniforms
        encoder.setRenderPipelineState(scene)
        encoder.setFragmentTexture(photo,index:0)
        encoder.setFragmentTexture(mask,index:1)
        encoder.setFragmentBytes(&u,length:MemoryLayout<Uniforms>.stride,index:0)
        encoder.drawPrimitives(type:.triangle,vertexStart:0,vertexCount:3)
        if count>0,let phases {
            encoder.setRenderPipelineState(dots)
            encoder.setVertexBuffer(phases,offset:0,index:1)
            encoder.setVertexBytes(&u,length:MemoryLayout<Uniforms>.stride,index:0)
            encoder.drawPrimitives(type:.triangleStrip,vertexStart:0,vertexCount:4,instanceCount:min(StudioPhases.capacity,count))
        }
        encoder.endEncoding()
        cmd.addCompletedHandler { [throttle] _ in
            throttle.signal()
        }
        cmd.present(target); cmd.commit()
        return true
    }
}

/// The player holds only immutable, shader-readable textures. Editor strokes
/// always allocate their own textures and never mutate these shared assets.
private final class StudioPlayAsset: @unchecked Sendable {
    let photo,mask:MTLTexture
    let settings:StudioOptions
    init(_ document:StudioDocument) throws {
        let renderer=try StudioRenderer.shared.get()
        settings=document.options
        photo=try renderer.photoTexture(document.photo)
        mask=try renderer.maskTexture(document.mask)
    }
    static let decoder=ManagedAssetLoader<StudioPlayAsset> {url in
        let doc=try StudioDocument.load(url:url)
        try Task.checkCancellation()
        return try StudioPlayAsset(doc)
    }
}

@MainActor
final class StudioSurface: ClockedSurface {
    private let renderer:StudioRenderer
    private let film=CAMetalLayer()
    private let numerals=CATextLayer()
    private var photo,mask:MTLTexture?
    private var retained:StudioPlayAsset?
    private var loading:Task<Void,Never>?
    private var phases=StudioPhases()
    private var settings:StudioOptions
    private var maskVersion:UInt64=0
    private var guide:MotionLayer?
    private var sourcePolicy:RuntimePolicy?
    private var sourceLook=Look()
    private var lastMinute = -1
    private var lastMoment=0.0
    private var cursor=SIMD2<Float>(0,0)
    private var desiredCursor=SIMD2<Float>(0,0)
    private var ripple=SIMD2<Float>(0,0)
    private var age:Float=10
    private var tracking:NSTrackingArea?
    let identity:UUID

    init(url:URL) throws {
        renderer=try StudioRenderer.shared.get()
        identity=UUID()
        settings=StudioOptions()
        super.init(start:0)
        prepareLayers()
        loading=Task { [weak self] in
            do {
                let media=try await StudioPlayAsset.decoder.read(url)
                guard !Task.isCancelled,let self,!self.retired else {return}
                self.retained=media
                self.settings=media.settings
                self.photo=media.photo
                self.mask=media.mask
                self.apply(look:self.sourceLook,policy:self.sourcePolicy ?? self.policy)
            } catch {
                guard !Task.isCancelled else {return}
                self?.fail(error.localizedDescription)
            }
        }
    }

    init(document:StudioDocument) throws {
        let renderer=try StudioRenderer.shared.get()
        self.renderer=renderer
        self.identity=document.identity
        self.settings=document.options
        self.photo=try renderer.photoTexture(document.photo)
        self.mask=try renderer.maskTexture(document.mask)
        super.init(start:0)
        prepareLayers()
    }
    private func prepareLayers() {
        film.device=renderer.device
        film.isOpaque=true
        film.pixelFormat = .bgra8Unorm
        film.colorspace=CGColorSpace(name:CGColorSpace.sRGB)
        film.maximumDrawableCount=2
        film.framebufferOnly=true
        layer=film; wantsLayer=true
        numerals.alignmentMode = .center
        numerals.shadowColor=NSColor.black.cgColor
        numerals.shadowOpacity=0.55
        numerals.shadowRadius=7
        numerals.shadowOffset=CGSize(width:0,height:-1)
        film.addSublayer(numerals)
    }
    required init?(coder:NSCoder) { nil }
    override func layout() {
        super.layout()
        prepare()
        refresh()
    }
    override func viewDidChangeBackingProperties() {
        super.viewDidChangeBackingProperties()
        prepare(); refresh()
    }
    private func prepare() {
        guard let window,bounds.width>1,bounds.height>1,!retired else { return }
        let density=window.backingScaleFactor
        let scale=min(density*settings.quality,sqrt(Double(policy.resolutionLimit)/(bounds.width*bounds.height)))
        let size=CGSize(width:max(2,(bounds.width*scale).rounded()),height:max(2,(bounds.height*scale).rounded()))
        withoutActions {
            if film.drawableSize != size { film.drawableSize=size }
            film.contentsScale=density
            numerals.contentsScale=density
            numerals.isHidden = !settings.clock || guide != nil
            let h=bounds.height*0.095
            numerals.font=NSFont.monospacedDigitSystemFont(ofSize:h,weight:.light)
            numerals.fontSize=h
            let rgb=settings.rgb
            numerals.foregroundColor=NSColor(srgbRed:CGFloat(rgb.x),green:CGFloat(rgb.y),blue:CGFloat(rgb.z),alpha:1).cgColor
            numerals.frame=CGRect(x:0,y:bounds.height*0.75,width:bounds.width,height:h*1.4)
        }
    }

    func update(_ document:StudioDocument,version:UInt64,guide:MotionLayer?,policy:RuntimePolicy) throws {
        guard !retired else {return}
        let maskChanged=version != maskVersion
        guard maskChanged || settings != document.options || self.guide != guide || sourcePolicy != policy else { return }
        if maskChanged {
            // A different texture per edit avoids modifying an in-flight frame.
            mask=try renderer.maskTexture(document.mask)
            maskVersion=version
        }
        settings=document.options
        self.guide=guide
        apply(look:.original,policy:policy)
    }
    override func apply(look:Look,policy:RuntimePolicy) {
        sourceLook=look;sourcePolicy=policy
        var runtime=policy
        runtime.fps=min(runtime.fps,settings.fps)
        if guide != nil || photo==nil {runtime.paused=true}
        var adjusted=look
        adjusted.speed=settings.speed*look.speed
        super.apply(look:adjusted,policy:runtime)
    }
    override func prepareForRefresh() {prepare()}

    override func updateTrackingAreas() {
        super.updateTrackingAreas()
        if let tracking { removeTrackingArea(tracking); self.tracking=nil }
        guard let window,!(window is WallpaperWindow) else { return }
        let area=NSTrackingArea(rect:bounds,options:[.mouseMoved,.mouseEnteredAndExited,.activeInKeyWindow,.inVisibleRect],owner:self,userInfo:nil)
        addTrackingArea(area);tracking=area
    }

    override func mouseMoved(with event:NSEvent) { point(event,click:false) }
    override func mouseDown(with event:NSEvent) { point(event,click:true) }
    override func mouseExited(with event:NSEvent) { desiredCursor = .zero }
    private func point(_ event:NSEvent,click:Bool) {
        guard bounds.width>0,bounds.height>0,guide==nil,!policy.paused else { return }
        let p=convert(event.locationInWindow,from:nil)
        let uv=SIMD2<Float>(Float(p.x/bounds.width),Float(1-p.y/bounds.height))
        desiredCursor=uv*2-1
        if click && settings.ripple { ripple=uv; age=0 }
    }

    override func renderPosition(_ position:Double) {
        guard let photo,let mask,window != nil,bounds.width>1,bounds.height>1 else { return }
        if film.drawableSize.width < 2 { prepare() }
        guard let drawable=film.nextDrawable() else { return }
        let dt=Float(min(0.1,abs(position-lastMoment)/max(0.01,abs(look.speed))))
        lastMoment=position
        if !policy.paused {
            age=min(10,age+dt)
            cursor+=(desiredCursor-cursor)*(1-exp(-dt*7))
        }
        if settings.clock && guide==nil {
            let date=Date()
            let minute=Int(date.timeIntervalSince1970/60)
            if minute != lastMinute {
                lastMinute=minute
                let local=Calendar.autoupdatingCurrent.dateComponents([.hour,.minute],from:date)
                withoutActions { numerals.string=String(format:"%02d:%02d",local.hour ?? 0,local.minute ?? 0) }
            }
        }
        let t=position.truncatingRemainder(dividingBy:200*Double.pi)
        let u=StudioRenderer.Uniforms(
            frame:SIMD4(Float(drawable.texture.width),Float(drawable.texture.height),Float(t),Float(photo.width)/Float(photo.height)),
            motion:SIMD4(Float(settings.wind),Float(settings.water),Float(settings.breath),Float(settings.depth))/100,
            optics:SIMD4(Float(settings.glow/100),age,cursor.x,cursor.y),
            touches:SIMD4(ripple.x,ripple.y,Float((guide?.rawValue ?? -1)+1),settings.particles.code),
            tint:SIMD4(settings.rgb,StudioPhases.local(position)))
        let count=guide != nil || settings.particles == .none ? 0 : settings.count
        do {
            let buffer = count>0 ? try phases.buffer(device:renderer.device,time:position,style:settings.particles.code) : nil
            if renderer.present(drawable,photo:photo,mask:mask,uniforms:u,phases:buffer,count:count) {framePresented()}
        } catch {fail(error.localizedDescription)}
    }

    override func retire() {
        loading?.cancel();loading=nil;retained=nil;photo=nil;mask=nil
        if let tracking { removeTrackingArea(tracking); self.tracking=nil }
        super.retire()
    }
}
