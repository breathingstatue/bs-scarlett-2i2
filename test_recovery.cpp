#include "playback.h"
#include "cable.h"
#include "recovery.h"
#include <wrl/implements.h>
#include <iostream>
#include <stdexcept>

namespace {
using namespace scarlett;
void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

void testWatchdogs() {
    require(isWideCable(L"VBAudioVACWDM", L"CABLE In 16 Ch", L""), "Pack 46 wide output");
    require(isWideCable(L"VBAudioVACWDM", L"CABLE In 16ch", L""), "Windows wide output");
    require(!isWideCable(L"VBAudioVACWDM", L"CABLE Input", L""), "Stereo output");
    require(!isWideCable(L"VBAudioVACWDM", L"BS Scarlett 2i2", L""), "Renamed stereo output");
    require(!isWideCable(L"Other", L"CABLE In 16 Ch", L""), "Wrong adapter");
    require(!isWideCable(L"VBAudioVACWDM", L"CABLE In 16ch",
                         L"{DFF21CE1-F70F-11D0-B917-00A0C9223196}"), "Mislabelled stereo output");
    PlaybackWatchdog render;
    ClockWatchdog clock;
    for (uint64_t t = 1000; t <= 5000; t += 100) {
        require(!render.blocked(t, t % 300 != 0), "Transient full queue");
        require(!clock.frozen(t, t * 48), "Advancing clock");
    }
    for (uint64_t t = 5100; t <= 5800; t += 100) {
        require(render.blocked(t, false) == (t == 5800), "Persistent full queue");
        require(clock.frozen(t, 5000 * 48) == (t == 5800) && clock.advanced, "Frozen clock");
    }
    require(!render.blocked(20000, false) && !clock.frozen(20000, 5000 * 48), "Resume after idle");
    ClockWatchdog hardware;
    for (uint64_t t = 1000; t <= 2000; t += 100) {
        require(!clock.frozen(t + 20000, t * 48), "Healthy mixer clock");
        const bool stalled = hardware.frozen(t, t < 1200 ? t * 48 : 57600);
        require((stalled && hardware.advanced) == (t == 2000), "Stalled device behind healthy mixer");
    }

    LoopbackWatchdog cable;
    cable.received(1000);
    for (uint64_t t = 1100; t <= 4000; t += 100)
        require(!cable.missing(t, 0), "Idle loopback");
    for (uint64_t t = 4100; t <= 6000; t += 100)
        require(!cable.missing(t, 0.3f), "Stale meter reading");
    cable.received(6000);
    for (uint64_t t = 6100; t <= 7000; t += 100)
        require(cable.missing(t, t % 200 ? 0.2f : 0.5f) == (t == 7000), "Missing loopback packets");
    cable.received(7010);
    require(!cable.missing(7110, 0.4f), "Packet clears missing loopback");
    OutputWatchdog signal;
    for (uint64_t t = 1000; t <= 4000; t += 200)
        require(!signal.lost(t, 0.3f, 0), "Unsupported output meter");
    require(!signal.lost(4200, 0.2f, 0.1f), "Healthy output signal");
    for (uint64_t t = 4400; t <= 8000; t += 200)
        require(!signal.lost(t, 0, 0), "Ordinary silence");
    for (uint64_t t = 8200; t <= 12000; t += 200)
        require(signal.lost(t, 0.2f, 0) == (t == 10000), "Output signal loss should trigger once");
    PlaybackHistory history;
    for (uint64_t t = 200; t <= 62000; t += 200)
        history.push(t, t - 10, nullptr, 0.2f, -1);
    require(history.readings[history.count % history.readings.size()].time == 2200 && history.last == 62000,
            "Rolling history did not retain the last minute");
    std::cout << "Playback and loopback watchdogs passed\n";
}

// Only this test executable substitutes a clock. The queue, stream position
// and replacement device clock all belong to real shared WASAPI clients.
struct FrozenClock final : Microsoft::WRL::RuntimeClass<
    Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>, IAudioClock2> {
    UINT64 frame{};
    HRESULT STDMETHODCALLTYPE GetDevicePosition(UINT64* deviceFrame, UINT64* stamp) override {
        *deviceFrame = frame;
        if (stamp) *stamp = 0;
        return S_OK;
    }
};

void testAutomaticRecovery(IMMDevice* output, WAVEFORMATEX& format) {
    auto profile = localFolder() / L"verification" / (L"recovery-" + std::to_wstring(ticks()));
    require(SetEnvironmentVariableW(L"USERPROFILE", profile.c_str()) != FALSE, "Set test profile");
    Handle stop(CreateEventW(nullptr, TRUE, FALSE, nullptr));
    Handle reconnect(CreateEventW(nullptr, FALSE, FALSE, nullptr));
    require(stop.value && reconnect.value, "Create isolated controls");
    int attempts = 0;
    ULONGLONG injected{}, detected{};
    runRecovery(stop.value, reconnect.value, [&](PlaybackHistory& history) {
        require(++attempts <= 2, "Unexpected extra recovery attempt");
        Playback stream(output, &format);
        BYTE zeros[480 * 8]{};
        const auto start = GetTickCount64();
        UINT64 mixerBefore{};
        while (GetTickCount64() - start < 3000) {
            try {
                stream.submit(zeros, 480, 0, format);
            } catch (Failure e) {
                require(injected && attempts == 1 && e.code == HRESULT_FROM_WIN32(ERROR_TIMEOUT) &&
                        std::string(e.operation) == "Focusrite hardware playback position stalled",
                        "Unexpected failure during device clock test");
                detected = GetTickCount64();
                require(stream.streamProgress.position > mixerBefore, "Mixer did not advance during injected stall");
                std::cout << "Hardware freeze detected in " << detected - injected
                          << " ms while mixer advanced from " << mixerBefore << " to " << stream.streamProgress.position << '\n';
                throw;
            }
            const auto now = GetTickCount64();
            if (now - history.last >= 200) history.push(now, stream.lastPacket, &stream, -1, -1);
            if (attempts == 1 && !injected && now - start > 600 && stream.deviceProgress.advanced) {
                auto frozen = Microsoft::WRL::Make<FrozenClock>();
                require(bool(frozen), "Create frozen test clock");
                frozen->frame = stream.deviceProgress.position;
                stream.deviceClock = frozen;
                mixerBefore = stream.streamProgress.position;
                injected = now;
            }
            if (attempts == 2 && detected && now - start > 1000 &&
                stream.streamProgress.advanced && stream.deviceProgress.advanced) {
                history.save(L"bridge-snapshot.txt", "After automatic recovery");
                std::cout << "Both clocks moving on replacement stream. Reopened after " << start - detected << " ms\n";
                SetEvent(stop.value);
                return false;
            }
            Sleep(10);
        }
        throw std::runtime_error("Missing device clock or automatic recovery timed out");
    });
    require(attempts == 2 && detected, "Expected exactly one automatic reopen");
    std::ifstream saved(localFolder() / L"bridge-stall.txt");
    std::string line;
    require(std::getline(saved, line) && line.find("hardware playback position stalled") != std::string::npos,
            "Missing saved stall reason");
    int lines = 0;
    while (std::getline(saved, line)) ++lines;
    require(lines >= 5, "Missing pre-recovery measurements");
    std::cout << "Automatic recovery passed. Test reports: " << localFolder() << '\n';
}

// Use a disposable shared stream. Never stop the installed bridge or touch
// the default device. Zero-valued audio exercises the normal submission path.
void testHardware() {
    ComPtr<IMMDeviceEnumerator> devices;
    check(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_INPROC_SERVER,
                           IID_PPV_ARGS(&devices)), "Enumerate outputs");
    auto output = findEndpoint(devices.Get(), eRender);
    WAVEFORMATEX format{WAVE_FORMAT_IEEE_FLOAT, 2, 48000, 384000, 8, 32, 0};
    BYTE zeros[480 * 8]{};
    auto send = [&](Playback& stream, int count) {
        for (int i = 0; i < count; ++i) {
            stream.submit(zeros, 480, 0, format);
            Sleep(10);
        }
    };
    {
        Playback stream(output.Get(), &format);
        send(stream, 120);
        std::cout << "Hardware clock available: " << bool(stream.deviceClock)
                  << ", advancing: " << stream.deviceProgress.advanced
                  << ", frame: " << stream.deviceProgress.position << '\n';
        UINT64 before{}, after{};
        check(stream.position->GetPosition(&before, nullptr), "Read initial position");
        for (int i = 0; i < 100; ++i) {
            stream.maintainSilence();
            Sleep(15);
        }
        check(stream.position->GetPosition(&after, nullptr), "Read idle position");
        require(after > before, "Clock stopped during keep-active");
        send(stream, 120);
        std::cout << "Keep-active and resume passed\n";
        check(stream.client->Stop(), "Simulate stopped render client");
        try {
            send(stream, 250);
            throw std::runtime_error("Missed stopped playback");
        } catch (Failure e) {
            if (e.code != HRESULT_FROM_WIN32(ERROR_TIMEOUT)) throw;
            std::cout << "Detected simulated stall: " << e.operation << '\n';
        }
    }
    testAutomaticRecovery(output.Get(), format);
}
}

int main(int argc, char** argv) {
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return 1;
    int result = 1;
    try {
        testWatchdogs();
        if (argc == 2 && std::string(argv[1]) == "--hardware") testHardware();
        result = 0;
    } catch (scarlett::Failure e) { std::cerr << e.operation << " 0x" << std::hex << e.code << '\n'; }
    catch (const std::exception& e) { std::cerr << e.what() << '\n'; }
    CoUninitialize();
    return result;
}
