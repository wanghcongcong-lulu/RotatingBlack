#include "system/LoopbackAudio.h"
#include <windows.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <wrl/client.h>
#include <mmreg.h>
#include "utils/Logger.h"

namespace wcc {
using Microsoft::WRL::ComPtr;
using namespace std::chrono_literals;

void LoopbackAudio::SetEnabled(bool enabled) {
    if (enabled == worker_.joinable()) return;
    if (!enabled) {
        worker_.request_stop();
        worker_.join();
        return;
    }
    worker_ = std::jthread([this](std::stop_token stop) {
        if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return;
        while (!stop.stop_requested()) {
            Capture(stop);
            if (stop.stop_requested()) break;
            Logger::Warn("Audio loopback unavailable, retrying.");
            for (int i = 0; i < 100 && !stop.stop_requested(); ++i) Sleep(30);
        }
        CoUninitialize();
    });
}

Spectrum::Bands LoopbackAudio::Snapshot() {
    std::lock_guard lock(mutex_);
    if (std::chrono::steady_clock::now() - updated_ > 140ms) return {};
    return bands_;
}

void LoopbackAudio::Capture(std::stop_token stop) {
    ComPtr<IMMDeviceEnumerator> devices;
    ComPtr<IMMDevice> device;
    ComPtr<IAudioClient> client;
    ComPtr<IAudioCaptureClient> capture;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&devices)))) return;
    if (FAILED(devices->GetDefaultAudioEndpoint(eRender, eMultimedia, &device))) return;
    if (FAILED(device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr,
                                reinterpret_cast<void**>(client.GetAddressOf())))) return;
    WAVEFORMATEX format{};
    format.wFormatTag = WAVE_FORMAT_IEEE_FLOAT;
    format.nChannels = 2;
    format.nSamplesPerSec = 48000;
    format.wBitsPerSample = 32;
    format.nBlockAlign = 8;
    format.nAvgBytesPerSec = 48000 * 8;
    DWORD flags = AUDCLNT_STREAMFLAGS_LOOPBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM |
                  AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
    if (FAILED(client->Initialize(AUDCLNT_SHAREMODE_SHARED, flags, 1000000, 0, &format, nullptr))) return;
    if (FAILED(client->GetService(IID_PPV_ARGS(&capture))) || FAILED(client->Start())) return;

    Spectrum::Channel left{}, right{};
    int count = 0;
    auto checkDevice = std::chrono::steady_clock::now() + 2s;
    while (!stop.stop_requested()) {
        if (std::chrono::steady_clock::now() >= checkDevice) {
            ComPtr<IMMDevice> current;
            if (FAILED(devices->GetDefaultAudioEndpoint(eRender, eMultimedia, &current))) break;
            LPWSTR oldId = nullptr, newId = nullptr;
            bool same = SUCCEEDED(device->GetId(&oldId)) && SUCCEEDED(current->GetId(&newId)) &&
                        wcscmp(oldId, newId) == 0;
            CoTaskMemFree(oldId);
            CoTaskMemFree(newId);
            if (!same) break;
            checkDevice = std::chrono::steady_clock::now() + 2s;
        }
        UINT32 frames = 0;
        BYTE* data = nullptr;
        DWORD packetFlags = 0;
        HRESULT hr = capture->GetBuffer(&data, &frames, &packetFlags, nullptr, nullptr);
        if (hr == AUDCLNT_S_BUFFER_EMPTY) {
            Sleep(10);
            continue;
        }
        if (FAILED(hr)) break;
        const auto* pcm = reinterpret_cast<const float*>(data);
        const bool silent = !pcm || (packetFlags & AUDCLNT_BUFFERFLAGS_SILENT);
        for (UINT32 i = 0; i < frames; ++i) {
            left[count] = silent ? 0.f : pcm[i * 2];
            right[count] = silent ? 0.f : pcm[i * 2 + 1];
            if (++count == Spectrum::Samples) {
                count = 0;
                Spectrum::Bands spectrum{};
                Spectrum::Analyze(left, spectrum.data());
                Spectrum::Analyze(right, spectrum.data() + 64);
                std::lock_guard lock(mutex_);
                bands_ = spectrum;
                updated_ = std::chrono::steady_clock::now();
            }
        }
        if (FAILED(capture->ReleaseBuffer(frames))) break;
    }
    client->Stop();
}
} // namespace wcc
