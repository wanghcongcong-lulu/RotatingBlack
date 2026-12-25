import Metal
import Foundation

/// A Float timeline loses more than a frame of precision after days of use.
/// Fold the long part in Double, once per eight seconds per surface. Each
/// immutable 6.25 KiB buffer survives the GPU work that references it. Only
/// the short local time travels in the frame uniforms.
struct StudioPhases {
    static let capacity=400
    static let span=8.0
    static func seed(_ index:UInt32) -> Float {
        var z=index
        z=((z>>16)^z) &* 0x7feb352d
        z=((z>>15)^z) &* 0x846ca68b
        return Float((z>>16)^z)/4294967296
    }
    static func speed(_ i:Int) -> Float {0.45+seed(UInt32(i*4+3))}
    static func vertical(_ style:Float) -> Double {
        style>2.5 ? 0.62 : (style>1.5 ? 0.075 : -0.035)
    }
    static func boundary(_ time:Double) -> Double {floor(time/span)*span}
    static func local(_ time:Double) -> Float {Float(time-boundary(time))}
    private var base:Double?
    private var style:Float=0
    private var resource:MTLBuffer?
    mutating func buffer(device:MTLDevice,time:Double,style:Float) throws -> MTLBuffer {
        let start=Self.boundary(time)
        if base==start,self.style==style,let resource {return resource}
        let vy=Self.vertical(style)
        let turn=2*Double.pi
        @inline(__always) func cycle(_ t:Double) -> Float {Float(t-floor(t))}
        var samples=[SIMD4<Float>]()
        samples.reserveCapacity(Self.capacity)
        for i in 0..<Self.capacity {
            let speed=Self.speed(i)
            let p=Double(speed)*start
            samples.append(SIMD4(cycle(p*0.42/turn),cycle(p*vy),cycle(2*p/turn),speed))
        }
        guard let buffer=device.makeBuffer(bytes:samples,length:samples.count*MemoryLayout<SIMD4<Float>>.stride,options:.storageModeShared) else {throw OrbitError.allocation}
        buffer.label="Rotating Black · Studio particle phases"
        resource=buffer
        base=start
        self.style=style
        return buffer
    }
}
