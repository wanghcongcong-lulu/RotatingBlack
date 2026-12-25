#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <numbers>

namespace wcc {

// Hann-windowed radix-2 FFT. Bins are grouped more finely at low frequencies.
class Spectrum {
public:
    static constexpr int Samples = 1024;
    using Channel = std::array<float, Samples>;
    using Bands = std::array<float, 128>;

    static void Analyze(const Channel& samples, float* output) {
        constexpr float pi = std::numbers::pi_v<float>;
        std::array<std::complex<float>, Samples> data{};
        int reversed = 0;
        for (int i = 0; i < Samples; ++i) {
            float window = 0.5f - 0.5f * std::cos(2 * pi * i / (Samples - 1));
            data[reversed] = samples[i] * window;
            int bit = Samples / 2;
            while (bit && (reversed & bit)) {
                reversed ^= bit;
                bit >>= 1;
            }
            reversed ^= bit;
        }
        for (int size = 2; size <= Samples; size *= 2) {
            const auto step = std::polar(1.f, -2 * pi / size);
            for (int start = 0; start < Samples; start += size) {
                std::complex<float> phase{1, 0};
                for (int i = start; i < start + size / 2; ++i) {
                    auto even = data[i];
                    auto odd = data[i + size / 2] * phase;
                    data[i] = even + odd;
                    data[i + size / 2] = even - odd;
                    phase *= step;
                }
            }
        }
        int bin = 1;
        for (int i = 1; i <= 64; ++i) {
            int end = std::min(Samples / 2, 1 + i + 447 * i * i / 4096);
            float peak = 0;
            while (bin < end) peak = std::max(peak, std::abs(data[bin++]));
            output[i - 1] = std::min(1.f, std::sqrt(peak * 4 / Samples) * 1.8f);
        }
    }
};
} // namespace wcc
