import Foundation

/// Four calibrated metal finishes. Components are authored in presentation space.
enum Finish: String, Codable, CaseIterable, Identifiable {
    case obsidian, moonstone, champagne, abyss
    var id: String { rawValue }
    var color: SIMD3<Float> {
        switch self {
        case .obsidian: return SIMD3(0.76, 0.82, 0.88)
        case .moonstone: return SIMD3(0.71, 0.84, 1.00)
        case .champagne: return SIMD3(1.00, 0.73, 0.50)
        case .abyss: return SIMD3(0.33, 0.83, 0.84)
        }
    }
}

enum Framing: String, Codable, CaseIterable, Identifiable {
    case fill, fit, stretch
    var id: String { rawValue }
}

struct Look: Codable, Equatable {
    var speed: Double = 1
    var reversed = false
    var scale: Double = 1
    var offset: Double = 0
    var luminance: Double = 1
    var relief: Double = 0.64
    var finish: Finish = .obsidian
    var framing: Framing = .fill
    /// A feathered right margin for desktop labels. Never reads the user's desktop.
    var margin: Double = 0
    var dim: Double = 0

    mutating func sanitize() {
        speed = speed.clamped(to: 0.25...2)
        scale = scale.clamped(to: 0.60...1.5)
        offset = offset.clamped(to: -0.30...0.30)
        luminance = luminance.clamped(to: 0.40...1.70)
        relief = relief.clamped(to: 0...1)
        margin = margin.clamped(to: 0...1)
        dim = dim.clamped(to: 0...0.8)
    }

    var motion: Double { speed * (reversed ? -1 : 1) }
    static let original = Look()
    static let lunar = Look(speed: 0.55, reversed: true, scale: 1.06, offset: -0.035, luminance: 1.3, relief: 0.28, finish: .moonstone)
    static let tea = Look(speed: 0.75, scale: 0.96, offset: -0.035, luminance: 1.17, relief: 0.81, finish: .champagne, margin: 0.35)
    static let tide = Look(speed: 0.45, scale: 1.15, offset: -0.10, luminance: 1.05, relief: 0.88, finish: .abyss, margin: 0.7)
}

extension Comparable {
    func clamped(to bounds: ClosedRange<Self>) -> Self {
        min(max(self, bounds.lowerBound), bounds.upperBound)
    }
}

/// Integrate against monotonic time, never against frame count. Pauses and direction
/// changes settle the preceding segment first; a long stall is treated as sleep.
struct MotionClock {
    private(set) var position: Double
    private(set) var rate: Double = 1
    private(set) var paused: Bool = true
    private var last: Double?
    init(position: Double = 0) { self.position = position }
    mutating func update(now: Double, rate: Double, paused: Bool) {
        _ = sample(now: now)
        self.rate = rate
        self.paused = paused
        last = now
    }
    @discardableResult mutating func sample(now: Double) -> Double {
        if let prior = last, !paused {
            let dt = now - prior
            if dt > 0, dt < 1 { position += dt * rate }
        }
        last = now
        return position
    }
    /// Reduce in double precision before converting to the GPU's single precision.
    static func angle(seconds: Double, period: Double = 84) -> Float {
        let normalized = seconds.truncatingRemainder(dividingBy: period) / period
        return Float(normalized * Double.pi * 2)
    }
}
