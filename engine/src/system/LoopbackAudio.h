#pragma once
#include "system/Spectrum.h"
#include <mutex>
#include <thread>
#include <chrono>

namespace wcc {
class LoopbackAudio {
public:
    void SetEnabled(bool enabled);
    Spectrum::Bands Snapshot();
private:
    void Capture(std::stop_token stop);
    std::mutex mutex_;
    Spectrum::Bands bands_{};
    std::chrono::steady_clock::time_point updated_{};
    std::jthread worker_;
};
}
