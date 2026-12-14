#include "bridge.h"
#include "sharing.h"
#include "playback.h"
#include "recovery.h"
#include <avrt.h>
#include <endpointvolume.h>
#include <future>

namespace scarlett {
namespace {
using Microsoft::WRL::ComPtr;
constexpr wchar_t stopName[] = L"Local\\BSScarlett2i2.StopBridge";
constexpr wchar_t connectedName[] = L"Local\\BSScarlett2i2.Connected";
constexpr wchar_t reconnectName[] = L"Local\\BSScarlett2i2.Reconnect";
constexpr wchar_t snapshotName[] = L"Local\\BSScarlett2i2.Snapshot";

// Endpoint meters can show a signal even when the user has muted playback.
// Check volume only on suspected loss and leave uncertain cases alone.
bool audible(IMMDevice* device) {
    ComPtr<IAudioEndpointVolume> volume;
    BOOL muted{};
    float level{};
    return SUCCEEDED(device->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_INPROC_SERVER, nullptr, &volume))
        && SUCCEEDED(volume->GetMute(&muted)) && !muted
        && SUCCEEDED(volume->GetMasterVolumeLevelScalar(&level)) && level > 0;
}

bool sessionAudible(IAudioClient* client) {
    ComPtr<ISimpleAudioVolume> volume;
    BOOL muted{};
    float level{};
    return SUCCEEDED(client->GetService(IID_PPV_ARGS(&volume)))
        && SUCCEEDED(volume->GetMute(&muted)) && !muted
        && SUCCEEDED(volume->GetMasterVolume(&level)) && level > 0;
}

bool forward(IMMDeviceEnumerator* devices, HANDLE stop, HANDLE reconnect, HANDLE snapshot, PlaybackHistory& history) {
    const bool keepActive = keepOutputActive();
    auto source = findVirtualOutput(devices);
    auto destination = findEndpoint(devices, eRender);
    auto loop = activate(source.Get());
    WAVEFORMATEX* raw{};
    check(loop->GetMixFormat(&raw), "Read virtual playback format");
    std::unique_ptr<WAVEFORMATEX, decltype(&CoTaskMemFree)> format(raw, CoTaskMemFree);
    if (format->nChannels != 2) throw Failure{"Set BS Scarlett 2i2 to stereo in Windows Sound", E_INVALIDARG};
    Handle ready(CreateEventW(nullptr, FALSE, FALSE, nullptr));
    check(loop->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK | AUDCLNT_STREAMFLAGS_EVENTCALLBACK,
                           1000000, 0, format.get(), nullptr), "Open virtual playback loopback");
    check(loop->SetEventHandle(ready.value), "Set virtual audio event");
    ComPtr<IAudioCaptureClient> packets;
    check(loop->GetService(IID_PPV_ARGS(&packets)), "Get virtual playback packets");
    // Metering is optional. Losing it must never prevent playback.
    ComPtr<IAudioMeterInformation> meter, outputMeter;
    source->Activate(__uuidof(IAudioMeterInformation), CLSCTX_INPROC_SERVER, nullptr, &meter);
    destination->Activate(__uuidof(IAudioMeterInformation), CLSCTX_INPROC_SERVER, nullptr, &outputMeter);
    LoopbackWatchdog watchdog;
    OutputWatchdog signal;
    check(loop->Start(), "Start virtual playback");
    Handle connected(CreateEventW(nullptr, TRUE, TRUE, connectedName));
    HANDLE events[]{stop, reconnect, snapshot, ready.value};
    std::future<void> report;
    std::unique_ptr<Playback> playback;
    LoopTimings timings;
    while (!exclusiveRequested()) {
        const auto waiting = ticks();
        DWORD result = WaitForMultipleObjects(4, events, FALSE, keepActive && playback ? 15 : 50);
        if (result == WAIT_FAILED) throw Failure{"Wait for virtual playback", HRESULT_FROM_WIN32(GetLastError())};
        LoopTimings::elapsed(timings.wait, waiting);
        if (result == WAIT_TIMEOUT) ++timings.timeouts;
        if (result == WAIT_OBJECT_0 || exclusiveRequested()) break;
        if (result == WAIT_OBJECT_0 + 1) {
            loop->Stop();
            return true;
        }
        if (result == WAIT_OBJECT_0 + 2) {
            try {
                if (!report.valid() || report.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
                    report = std::async(std::launch::async, [history] {
                        history.save(L"bridge-snapshot.txt", "Live snapshot");
                    });
            } catch (...) {}
        }
        UINT batch{};
        for (;;) {
            BYTE* data{};
            UINT frames{};
            DWORD flags{};
            const auto reading = ticks();
            auto hr = packets->GetBuffer(&data, &frames, &flags, nullptr, nullptr);
            LoopTimings::elapsed(timings.read, reading);
            if (hr == AUDCLNT_S_BUFFER_EMPTY) break;
            check(hr, "Read virtual playback");
            try {
                watchdog.received(GetTickCount64());
                if (!playback && !(flags & AUDCLNT_BUFFERFLAGS_SILENT))
                    playback = std::make_unique<Playback>(destination.Get(), format.get());
                if (playback) {
                    const auto submitting = ticks();
                    playback->submit(data, frames, flags, *format);
                    LoopTimings::elapsed(timings.submit, submitting);
                }
            } catch (...) {
                packets->ReleaseBuffer(frames);
                throw;
            }
            check(packets->ReleaseBuffer(frames), "Release virtual playback");
            timings.batch = std::max(timings.batch, ++batch);
            if (!frames || exclusiveRequested()) break;
        }
        const auto now = GetTickCount64();
        if (playback && keepActive && now - watchdog.lastPacket >= 15) playback->maintainSilence();
        if (playback && !keepActive && now - playback->lastPacket > 1000) {
            playback.reset();
            signal = {};
        }
        if (meter && now - watchdog.lastPacket >= 100 && now - watchdog.lastProbe >= 100) {
            float peak{};
            if (SUCCEEDED(meter->GetPeakValue(&peak)) && watchdog.missing(now, peak))
                throw Failure{"Virtual output active but loopback packets stopped", HRESULT_FROM_WIN32(ERROR_TIMEOUT)};
        }
        if (now - history.last >= 200) {
            float input = -1, output = -1;
            if (meter && FAILED(meter->GetPeakValue(&input))) input = -1;
            if (playback && outputMeter && FAILED(outputMeter->GetPeakValue(&output))) output = -1;
            history.push(now, watchdog.lastPacket, playback.get(), input, output, timings);
            timings = {};
            const bool active = playback && playback->packetSignal && now - playback->lastPacket < 100;
            if (playback) playback->packetSignal = false;
            if (playback && signal.lost(now, input, output, active) &&
                audible(source.Get()) && audible(destination.Get()) &&
                sessionAudible(playback->client.Get()))
                throw Failure{"Virtual output active but Focusrite meter went silent", HRESULT_FROM_WIN32(ERROR_TIMEOUT)};
        }
    }
    loop->Stop();
    return false;
}

}

bool keepOutputActive() {
    auto file = localFolder() / L"settings.ini";
    return GetPrivateProfileIntW(L"Windows", L"KeepActive", 0, file.c_str()) != 0;
}

void setKeepOutputActive(bool active) {
    auto folder = localFolder();
    std::filesystem::create_directories(folder);
    auto file = folder / L"settings.ini";
    if (!WritePrivateProfileStringW(L"Windows", L"KeepActive", active ? L"1" : L"0", file.c_str()))
        throw std::runtime_error("Cannot save the Windows playback setting.");
    if (bridgeRunning()) reconnectBridge();
}

void reconnectBridge() {
    Handle event(OpenEventW(EVENT_MODIFY_STATE, FALSE, reconnectName));
    if (!event.value || !SetEvent(event.value))
        throw Failure{"Cannot reconnect. Restart the Windows playback helper.", HRESULT_FROM_WIN32(GetLastError())};
}

void snapshotBridge() {
    Handle event(OpenEventW(EVENT_MODIFY_STATE, FALSE, snapshotName));
    if (!event.value || !SetEvent(event.value))
        throw Failure{"Cannot reach the playback helper.", HRESULT_FROM_WIN32(GetLastError())};
}

void stopBridge() {
    {
        Handle stop(OpenEventW(EVENT_MODIFY_STATE, FALSE, stopName));
        if (stop.value) SetEvent(stop.value);
    }
    for (int i = 0; i < 100 && bridgeRunning(); ++i) Sleep(20);
}

bool bridgeRunning() {
    Handle stop(OpenEventW(SYNCHRONIZE, FALSE, stopName));
    return stop.value != nullptr;
}

bool bridgeConnected() {
    Handle connected(OpenEventW(SYNCHRONIZE, FALSE, connectedName));
    return connected.value != nullptr;
}

int runBridge() {
    Handle stop(CreateEventW(nullptr, TRUE, FALSE, stopName));
    if (!stop.value) return 1;
    if (GetLastError() == ERROR_ALREADY_EXISTS) return 0;
    Handle reconnect(CreateEventW(nullptr, FALSE, FALSE, reconnectName));
    Handle snapshot(CreateEventW(nullptr, FALSE, FALSE, snapshotName));
    if (!reconnect.value || !snapshot.value) return 1;
    DWORD task{};
    HANDLE priority = AvSetMmThreadCharacteristicsW(L"Audio", &task);
    runRecovery(stop.value, reconnect.value, [&](PlaybackHistory& history) {
        PlaybackLock lock;
        if (exclusiveRequested() || !lock.acquire(0) || exclusiveRequested()) return false;
        ComPtr<IMMDeviceEnumerator> devices;
        check(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_INPROC_SERVER,
                               IID_PPV_ARGS(&devices)), "Open device enumerator");
        return forward(devices.Get(), stop.value, reconnect.value, snapshot.value, history);
    });
    if (priority) AvRevertMmThreadCharacteristics(priority);
    return 0;
}
}
