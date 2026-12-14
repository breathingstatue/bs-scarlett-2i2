#pragma once
#include "endpoints.h"
#include "watchdog.h"
#include <audioclient.h>
#include <algorithm>

namespace scarlett {
using Microsoft::WRL::ComPtr;
inline ComPtr<IAudioClient> activate(IMMDevice* device) {
    ComPtr<IAudioClient> client;
    check(device->Activate(__uuidof(IAudioClient), CLSCTX_INPROC_SERVER, nullptr, &client), "Activate audio device");
    return client;
}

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
    ULONGLONG lastPacket{}, lastAdjustment{};
    bool started{};

    Playback(IMMDevice* output, WAVEFORMATEX* format) : client(activate(output)) {
        DWORD flags = AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY |
                      AUDCLNT_STREAMFLAGS_RATEADJUST;
        check(client->Initialize(AUDCLNT_SHAREMODE_SHARED, flags, 1000000, 0, format, nullptr),
              "Open shared Focusrite playback");
        check(client->GetBufferSize(&capacity), "Read playback buffer size");
        check(client->GetService(IID_PPV_ARGS(&render)), "Get playback service");
        check(client->GetService(IID_PPV_ARGS(&clock)), "Get playback rate control");
        check(client->GetService(IID_PPV_ARGS(&position)), "Get playback position");
        // Optional raw hardware position, separate from the shared mixer.
        if (SUCCEEDED(position.As(&deviceClock))) deviceStatus = E_PENDING;
        target = std::min<UINT>(capacity / 2, format->nSamplesPerSec * 30 / 1000);
    }

    void submit(BYTE* data, UINT frames, DWORD flags, const WAVEFORMATEX& format) {
        if (!frames) return;
        UINT queued{};
        check(client->GetCurrentPadding(&queued), "Read playback queue");
        lastQueued = queued;
        const auto now = GetTickCount64();
        DWORD silent = flags & AUDCLNT_BUFFERFLAGS_SILENT;
        const bool fits = queued <= capacity && frames <= capacity - queued;
        if (!silent) {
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
        if (now - lastAdjustment >= 250) {
            // The virtual and USB clocks drift. Keep the queue near 30 ms.
            float error = (static_cast<float>(queued) - target) / format.nSamplesPerSec;
            float ratio = 1.f + std::clamp(error * 0.1f, -0.003f, 0.003f);
            check(clock->SetSampleRate(format.nSamplesPerSec * ratio), "Match playback clock");
            lastAdjustment = now;
        }
        BYTE* dest{};
        check(render->GetBuffer(frames, &dest), "Acquire playback packet");
        if (!silent) memcpy(dest, data, size_t(frames) * format.nBlockAlign);
        check(render->ReleaseBuffer(frames, silent), "Submit Windows audio");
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
