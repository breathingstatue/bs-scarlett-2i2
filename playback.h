#pragma once
#include "endpoints.h"
#include "watchdog.h"
#include <audioclient.h>
#include <ks.h>
#include <ksmedia.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>

namespace scarlett {
using Microsoft::WRL::ComPtr;
inline ComPtr<IAudioClient> activate(IMMDevice* device) {
    ComPtr<IAudioClient> client;
    check(device->Activate(__uuidof(IAudioClient), CLSCTX_INPROC_SERVER, nullptr, &client), "Activate audio device");
    return client;
}

// The VB-CABLE endpoint meter can keep decaying long after the samples
// have reached zero. Check the actual mix, including unflagged silence.
inline bool packetHasSignal(const BYTE* data, UINT frames, DWORD flags, const WAVEFORMATEX& f) {
    if (!data || !frames || (flags & AUDCLNT_BUFFERFLAGS_SILENT)) return false;
    WORD tag = f.wFormatTag;
    if (tag == WAVE_FORMAT_EXTENSIBLE) {
        if (f.cbSize < sizeof(WAVEFORMATEXTENSIBLE) - sizeof(WAVEFORMATEX)) return false;
        const auto& subtype = reinterpret_cast<const WAVEFORMATEXTENSIBLE&>(f).SubFormat;
        if (subtype == KSDATAFORMAT_SUBTYPE_IEEE_FLOAT) tag = WAVE_FORMAT_IEEE_FLOAT;
        else if (subtype == KSDATAFORMAT_SUBTYPE_PCM) tag = WAVE_FORMAT_PCM;
        else return false;
    }
    const unsigned bytes = f.wBitsPerSample / 8;
    if (f.nChannels != 2 || f.nBlockAlign != 2 * bytes) return false;
    const size_t count = size_t(frames) * 2;
    if (tag == WAVE_FORMAT_IEEE_FLOAT && f.wBitsPerSample == 32) {
        for (size_t i = 0; i < count; ++i) {
            float value;
            std::memcpy(&value, data + i * sizeof(value), sizeof(value));
            if (std::abs(value) >= 0.001f) return true;
        }
    } else if (tag == WAVE_FORMAT_PCM && (bytes == 2 || bytes == 3 || bytes == 4)) {
        // The high 16 bits suffice for a roughly -60 dBFS threshold.
        for (size_t i = 0; i < count; ++i) {
            int16_t value;
            std::memcpy(&value, data + (i + 1) * bytes - 2, sizeof(value));
            if (value >= 33 || value <= -33) return true;
        }
    }
    return false;
}

struct PlaybackTiming {
    static constexpr REFERENCE_TIME bufferDuration = 1000000; // 100 ms in 100 ns units
    static UINT cushion(UINT capacity, UINT rate) {
        // Round the 22 ms Windows target to the nearest whole frame.
        return std::min(capacity / 2, (rate * 22 + 500) / 1000);
    }

    ULONGLONG lastAdjustment{};
    float filtered{}, applied{};

    // Smooth packet scheduling jitter before steering the USB/cable clock
    // difference. Avoid resetting the resampler for tiny rate changes.
    bool adjust(ULONGLONG now, UINT queued, UINT target, UINT rate) {
        if (now - lastAdjustment < 250) return false;
        lastAdjustment = now;
        const float error = (static_cast<float>(queued) - target) / rate;
        // With only 2 ms to spare over a 20 ms late wake, correct a
        // shrinking queue sooner. Keep the existing trim limit and smoothing.
        const float gain = error < 0 ? 0.3f : 0.1f;
        const float desired = std::clamp(error * gain, -0.003f, 0.003f);
        filtered += (desired - filtered) * 0.25f;
        if (std::abs(filtered - applied) < 0.00002f) return false;
        applied = filtered;
        return true;
    }
};

struct PacketGaps {
    using Clock = std::chrono::steady_clock;
    Clock::time_point last{};
    Clock::duration longest{};

    void observe(Clock::time_point now) {
        if (last != Clock::time_point{}) longest = std::max(longest, now - last);
        last = now;
    }

    double takeMilliseconds() {
        const auto ms = std::chrono::duration<double, std::milli>(longest).count();
        longest = {};
        return ms;
    }
};

// Keep Windows playback in a separate shared session. Never send virtual
// samples through ASIO, the Scarlett inputs or the system default device.
struct Playback {
    ComPtr<IAudioClient> client;
    ComPtr<IAudioRenderClient> render;
    ComPtr<IAudioClockAdjustment> clock;
    ComPtr<IAudioClock> position;
    ComPtr<IAudioClock2> deviceClock;
    PlaybackWatchdog watchdog;
    ClockWatchdog streamProgress, deviceProgress;
    UINT capacity{}, target{}, lastQueued{};
    HRESULT deviceStatus{E_NOINTERFACE};
    ULONGLONG lastPacket{}, droppedFrames{}, emptyQueues{}, discontinuities{};
    PlaybackTiming timing;
    PacketGaps gaps;
    bool started{}, packetSignal{};

    Playback(IMMDevice* output, WAVEFORMATEX* format) : client(activate(output)) {
        DWORD flags = AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY |
                      AUDCLNT_STREAMFLAGS_RATEADJUST;
        // Leave headroom for packets collected while the endpoint opens.
        check(client->Initialize(AUDCLNT_SHAREMODE_SHARED, flags, PlaybackTiming::bufferDuration, 0, format, nullptr),
              "Open shared Focusrite playback");
        check(client->GetBufferSize(&capacity), "Read playback buffer size");
        check(client->GetService(IID_PPV_ARGS(&render)), "Get playback service");
        check(client->GetService(IID_PPV_ARGS(&clock)), "Get playback rate control");
        check(client->GetService(IID_PPV_ARGS(&position)), "Get playback position");
        // Optional raw hardware position, separate from the shared mixer.
        if (SUCCEEDED(position.As(&deviceClock))) deviceStatus = E_PENDING;
        target = timing.cushion(capacity, format->nSamplesPerSec);
    }

    void submit(BYTE* data, UINT frames, DWORD flags, const WAVEFORMATEX& format) {
        if (!frames) return;
        gaps.observe(PacketGaps::Clock::now());
        UINT queued{};
        check(client->GetCurrentPadding(&queued), "Read playback queue");
        lastQueued = queued;
        const auto now = GetTickCount64();
        DWORD silent = flags & AUDCLNT_BUFFERFLAGS_SILENT;
        const bool fits = queued <= capacity && frames <= capacity - queued;
        if (started && (flags & AUDCLNT_BUFFERFLAGS_DATA_DISCONTINUITY)) ++discontinuities;
        if (!fits) droppedFrames += frames;
        if (!silent) {
            if (started && !queued && now - lastPacket < 250) ++emptyQueues;
            lastPacket = now;
            if (watchdog.blocked(now, fits))
                throw Failure{"Focusrite playback queue stopped draining", HRESULT_FROM_WIN32(ERROR_TIMEOUT)};
            if (started && now - streamProgress.lastProbe >= 100) {
                UINT64 current{};
                if (deviceClock) {
                    auto status = deviceStatus = deviceClock->GetDevicePosition(&current, nullptr);
                    if (status == AUDCLNT_E_DEVICE_INVALIDATED || status == AUDCLNT_E_SERVICE_NOT_RUNNING)
                        check(status, "Read Focusrite device position");
                    if (status == AUDCLNT_S_POSITION_STALLED) current = deviceProgress.position;
                    if ((status == S_OK || status == AUDCLNT_S_POSITION_STALLED) &&
                        deviceProgress.frozen(now, current) && deviceProgress.advanced)
                        throw Failure{"Focusrite hardware playback position stalled", HRESULT_FROM_WIN32(ERROR_TIMEOUT)};
                }
                auto hr = position->GetPosition(&current, nullptr);
                check(hr, "Read playback position");
                if (hr == S_OK && streamProgress.frozen(now, current))
                    throw Failure{"Focusrite playback clock stalled", HRESULT_FROM_WIN32(ERROR_TIMEOUT)};
            }
        }
        if (!fits) return;
        // Bound latency after stalls. Prime a short cushion after an idle gap.
        if (!queued && target && frames <= capacity - target) {
            BYTE* silence{};
            check(render->GetBuffer(target, &silence), "Prime playback");
            check(render->ReleaseBuffer(target, AUDCLNT_BUFFERFLAGS_SILENT), "Submit silence");
            queued = target;
        }
        if (timing.adjust(now, queued, target, format.nSamplesPerSec))
            check(clock->SetSampleRate(format.nSamplesPerSec * (1.f + timing.applied)), "Match playback clock");
        BYTE* dest{};
        check(render->GetBuffer(frames, &dest), "Acquire playback packet");
        if (!silent) memcpy(dest, data, size_t(frames) * format.nBlockAlign);
        check(render->ReleaseBuffer(frames, silent), "Submit Windows audio");
        if (!packetSignal) packetSignal = packetHasSignal(data, frames, flags, format);
        if (!started) {
            check(client->Start(), "Start Focusrite playback");
            started = true;
        }
    }
    // When the cable stops producing packets, top up only the usual cushion.
    // This leaves the same room and latency for the first sound after a pause.
    void maintainSilence() {
        if (!started) return;
        UINT queued{};
        check(client->GetCurrentPadding(&queued), "Read idle playback queue");
        if (queued >= target) return;
        const UINT frames = target - queued;
        BYTE* dest{};
        check(render->GetBuffer(frames, &dest), "Acquire idle playback packet");
        check(render->ReleaseBuffer(frames, AUDCLNT_BUFFERFLAGS_SILENT), "Keep Scarlett active");
    }

    ~Playback() { if (started) client->Stop(); }
};
}
