import QuartzCore
import Foundation
import Metal
import CoreGraphics
import ImageIO

enum OrbitError: LocalizedError {
    case noDevice, allocation, render, shaderMissing
    var errorDescription: String? {
        switch self {
        case .noDevice: return "Metal is unavailable on this Mac."
        case .allocation: return "The graphics device could not allocate a rendering surface."
        case .render: return "The graphics device could not finish a frame."
        case .shaderMissing: return "The bundled shader could not be read."
        }
    }
}

/// A single pipeline shared by the desktop, previews and the real offline poster renderer.
/// Built in memory from the signed bundle; no toolchain downloads, runtime plug-ins or remote code.
final class OrbitSurface {
    let width, height: Int
    let depth: MTLTexture
    let msaa: MTLTexture?
    init(device: MTLDevice, samples: Int, width: Int, height: Int) throws {
        self.width = width; self.height = height
        let d = MTLTextureDescriptor.texture2DDescriptor(pixelFormat: .depth32Float, width: width, height: height, mipmapped: false)
        d.usage = .renderTarget
        d.storageMode = device.supportsFamily(.apple4) ? .memoryless : .private
        d.sampleCount = samples
        d.textureType = samples > 1 ? .type2DMultisample : .type2D
        guard let z = device.makeTexture(descriptor: d) else { throw OrbitError.allocation }
        depth = z
        if samples > 1 {
            d.pixelFormat = .bgra8Unorm
            guard let c = device.makeTexture(descriptor: d) else { throw OrbitError.allocation }
            msaa = c
        } else { msaa = nil }
    }
    func pass(for target: MTLTexture) -> MTLRenderPassDescriptor {
        let pass = MTLRenderPassDescriptor()
        pass.colorAttachments[0].texture = msaa ?? target
        pass.colorAttachments[0].resolveTexture = msaa == nil ? nil : target
        pass.colorAttachments[0].loadAction = .dontCare
        pass.colorAttachments[0].storeAction = msaa == nil ? .store : .multisampleResolve
        pass.depthAttachment.texture = depth
        pass.depthAttachment.loadAction = .clear
        pass.depthAttachment.clearDepth = 1
        pass.depthAttachment.storeAction = .dontCare
        return pass
    }
}

final class OrbitEngine {
    private struct Uniforms {
        var sizeTime, placement, tint, pointer: SIMD4<Float>
    }
    let sampleCount: Int
    let device: MTLDevice
    let queue: MTLCommandQueue
    private let backdrop, satin: MTLRenderPipelineState
    private let depthTest: MTLDepthStencilState
    private let indices: MTLBuffer
    private let indexCount: Int
    private let inFlight = DispatchSemaphore(value: 2)
    static let shared: Result<OrbitEngine, Error> = Result {
        guard let source = Bundle.main.url(forResource: "Orbit", withExtension: "msl", subdirectory: "Scenes") else { throw OrbitError.shaderMissing }
        return try OrbitEngine(source: source)
    }

    init(source: URL) throws {
        guard let device = MTLCreateSystemDefaultDevice() else { throw OrbitError.noDevice }
        guard let queue = device.makeCommandQueue() else { throw OrbitError.allocation }
        let samples = device.supportsFamily(.apple4) && device.supportsTextureSampleCount(4) ? 4 : 1
        sampleCount = samples
        self.device = device
        self.queue = queue
        let msl = try String(contentsOf: source, encoding: .utf8)
        let library = try device.makeLibrary(source: msl, options: nil)
        func makePipeline(vertex: String, fragment: String) throws -> MTLRenderPipelineState {
            let d = MTLRenderPipelineDescriptor()
            d.label = "Rotating Black • \(fragment)"
            d.colorAttachments[0].pixelFormat = .bgra8Unorm
            d.rasterSampleCount = samples
            d.depthAttachmentPixelFormat = .depth32Float
            d.vertexFunction = library.makeFunction(name: vertex)
            d.fragmentFunction = library.makeFunction(name: fragment)
            return try device.makeRenderPipelineState(descriptor: d)
        }
        backdrop = try makePipeline(vertex: "fullscreen", fragment: "backdrop")
        satin = try makePipeline(vertex: "sculpture", fragment: "satin")
        let d = MTLDepthStencilDescriptor()
        d.depthCompareFunction = .less
        d.isDepthWriteEnabled = true
        guard let depth = device.makeDepthStencilState(descriptor: d) else { throw OrbitError.allocation }
        depthTest = depth

        let slices = 320, faces = 96
        var index: [UInt16] = []
        index.reserveCapacity(slices * faces * 6)
        for i in 0..<slices {
            for j in 0..<faces {
                let a = UInt16(i * (faces+1) + j), b = a + UInt16(faces+1)
                index.append(contentsOf: [a,b,b+1, a,b+1,a+1])
            }
        }
        indexCount = index.count
        guard let buffer = device.makeBuffer(bytes: index, length: index.count * MemoryLayout<UInt16>.stride, options: .storageModeShared) else { throw OrbitError.allocation }
        indices = buffer
    }

    private func encode(pass: MTLRenderPassDescriptor, cmd: MTLCommandBuffer, width: Int, height: Int, look: Look, seconds: Double) throws {
        guard let encoder = cmd.makeRenderCommandEncoder(descriptor: pass) else { throw OrbitError.render }
        defer { encoder.endEncoding() }
        var u = Uniforms(
            sizeTime: SIMD4(Float(width), Float(height), MotionClock.angle(seconds: seconds), Float(look.scale)),
            placement: SIMD4(Float(look.offset), Float(look.relief), Float(look.luminance), 0),
            tint: SIMD4(look.finish.color, 1),
            pointer: SIMD4(0.5, 0.5, 0, 0)
        )
        encoder.setVertexBytes(&u, length: MemoryLayout<Uniforms>.stride, index: 0)
        encoder.setFragmentBytes(&u, length: MemoryLayout<Uniforms>.stride, index: 0)
        encoder.setRenderPipelineState(backdrop)
        encoder.drawPrimitives(type: .triangle, vertexStart: 0, vertexCount: 3)
        encoder.setDepthStencilState(depthTest)
        encoder.setRenderPipelineState(satin)
        encoder.drawIndexedPrimitives(type: .triangle, indexCount: indexCount, indexType: .uint16, indexBuffer: indices, indexBufferOffset: 0)
    }

    /// Drop late frames; never queue work when the computer has no capacity.
    @discardableResult func present(pass: MTLRenderPassDescriptor, drawable: CAMetalDrawable, look: Look, seconds: Double) -> Bool {
        guard inFlight.wait(timeout: .now()) == .success else { return false }
        guard let command = queue.makeCommandBuffer() else { inFlight.signal(); return false }
        do {
            try encode(pass: pass, cmd: command, width: drawable.texture.width, height: drawable.texture.height, look: look, seconds: seconds)
        } catch { inFlight.signal(); return false }
        command.addCompletedHandler { [inFlight] _ in
            inFlight.signal()
        }
        command.present(drawable)
        command.commit()
        return true
    }

    /// Same render encoder as the live desktop. Used only for exported stills and regression tests.
    func still(width: Int, height: Int, look: Look, seconds: Double) throws -> CGImage {
        guard width > 0, height > 0, width <= 8192, height <= 8192 else { throw OrbitError.allocation }
        let fmt = MTLTextureDescriptor.texture2DDescriptor(pixelFormat: .bgra8Unorm, width: width, height: height, mipmapped: false)
        fmt.usage = .renderTarget
        fmt.storageMode = .shared
        guard let color = device.makeTexture(descriptor: fmt) else { throw OrbitError.allocation }
        let surface = try OrbitSurface(device: device, samples: sampleCount, width: width, height: height)
        let pass = surface.pass(for: color)
        guard let cmd = queue.makeCommandBuffer() else { throw OrbitError.allocation }
        try encode(pass: pass, cmd: cmd, width: width, height: height, look: look, seconds: seconds)
        cmd.commit()
        cmd.waitUntilCompleted()
        if let error = cmd.error { throw error }
        var bytes = Data(count: width * height * 4)
        bytes.withUnsafeMutableBytes { dest in
            color.getBytes(dest.baseAddress!, bytesPerRow: width*4, from: MTLRegionMake2D(0,0,width,height), mipmapLevel: 0)
        }
        let format = CGBitmapInfo(rawValue: CGImageAlphaInfo.premultipliedFirst.rawValue).union(.byteOrder32Little)
        guard let provider = CGDataProvider(data: bytes as CFData),
              let image = CGImage(width: width, height: height, bitsPerComponent: 8, bitsPerPixel: 32, bytesPerRow: width*4, space: CGColorSpace(name: CGColorSpace.sRGB)!, bitmapInfo: format, provider: provider, decode: nil, shouldInterpolate: true, intent: .defaultIntent)
        else { throw OrbitError.render }
        return image
    }
}
