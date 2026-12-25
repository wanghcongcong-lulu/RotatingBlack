import Foundation
import CoreGraphics

/// Small stills of the *actual* recipe. Render only when a visible thumbnail's
/// static inputs change, not when a clock ticks or an animation progresses.
/// The actor serializes GPU readback away from the control panel's main thread.
struct PosterRecipe: Hashable {
    enum Variant: Hashable {
        case sculpture(Finish,Double,Double,Double,Double)
    }
    let subject: Variant
    let x,y: Int

    init?(_ item:Artwork, _ look:Look?, _ display:CGSize?) {
        guard let look else {return nil}
        if item.kind == .orbit {
            subject = .sculpture(look.finish,look.scale,look.offset,look.luminance,look.relief)
        } else {return nil}
        let reference=display ?? CGSize(width:1600,height:900)
        guard reference.width.isFinite,reference.height.isFinite,reference.width>0,reference.height>0 else {return nil}
        let safety=min(1,8192/max(1,reference.width),8192/max(1,reference.height))
        x=Int(max(32,(reference.width*safety).rounded()))
        y=Int(max(32,(reference.height*safety).rounded()))
    }
    func draw() throws -> CGImage {
        let k=420.0/Double(max(x,y))
        let w=max(2,Int((Double(x)*k).rounded())),h=max(2,Int((Double(y)*k).rounded()))
        switch subject {
        case let .sculpture(finish,scale,offset,luminance,relief):
            var look=Look.original
            look.finish=finish;look.scale=scale;look.offset=offset
            look.luminance=luminance;look.relief=relief
            return try OrbitEngine.shared.get().still(width:w,height:h,look:look,seconds:14)
        }
    }
}

actor PosterAtelier {
    static let shared=PosterAtelier()
    // At most 10 × 420² × 4 bytes, usually 4 MiB. No disk cache or timer.
    private var images=[PosterRecipe:CGImage]()
    private var recent=[PosterRecipe]()
    func discardMemory() {
        recent.removeAll()
        images.removeAll()
    }
    func image(for request:PosterRecipe) -> CGImage? {
        guard !Task.isCancelled else {return nil}
        if let hit=images[request] {
            recent.removeAll{$0==request};recent.append(request)
            return hit
        }
        guard let image=try? request.draw(), !Task.isCancelled else {return nil}
        if recent.count >= 10 {images[recent.removeFirst()]=nil}
        recent.append(request);images[request]=image
        return image
    }
}
