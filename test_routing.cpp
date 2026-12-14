#include "test_host.h"
#include "sharing.h"
#include "playback.h"
#include <audiopolicy.h>
#include <iostream>
#include <future>

namespace {
using namespace scarlett;
std::atomic<int> callbacks{};
void onSwitch(long, ASIOBool) { ++callbacks; }
void rateChanged(ASIOSampleRate) {}
long message(long, long, void*, double*) { return 0; }

void require(bool ok, const char* messageText) {
    if (!ok) throw std::runtime_error(messageText);
}
ComPtr<IMMDevice> speakers() {
    ComPtr<IMMDeviceEnumerator> devices;
    check(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_INPROC_SERVER,
                            IID_PPV_ARGS(&devices)), "Enumerate devices");
    return findEndpoint(devices.Get(), eRender);
}
WAVEFORMATEX stereo{WAVE_FORMAT_IEEE_FLOAT, 2, 48000, 384000, 8, 32, 0};
bool activeSession(IMMDevice* device, DWORD pid) {
    ComPtr<IAudioSessionManager2> manager;
    check(device->Activate(__uuidof(IAudioSessionManager2), CLSCTX_INPROC_SERVER, nullptr, &manager), "Session manager");
    ComPtr<IAudioSessionEnumerator> sessions;
    check(manager->GetSessionEnumerator(&sessions), "Enumerate sessions");
    int count{};
    check(sessions->GetCount(&count), "Count sessions");
    for (int i = 0; i < count; ++i) {
        ComPtr<IAudioSessionControl> control;
        ComPtr<IAudioSessionControl2> details;
        DWORD owner{};
        AudioSessionState state{};
        if (SUCCEEDED(sessions->GetSession(i, &control)) && SUCCEEDED(control.As(&details)) &&
            SUCCEEDED(details->GetProcessId(&owner)) && owner == pid &&
            SUCCEEDED(control->GetState(&state)) && state == AudioSessionStateActive) return true;
    }
    return false;
}

void checkInstalled(IASIO* driver, DWORD helper) {
    ComPtr<IMMDeviceEnumerator> devices;
    check(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_INPROC_SERVER,
                            IID_PPV_ARGS(&devices)), "Enumerate outputs");
    auto cable = findVirtualOutput(devices.Get());
    auto output = speakers();
    ComPtr<IMMDevice> current;
    if (SUCCEEDED(devices->GetDefaultAudioEndpoint(eRender, eMultimedia, &current)))
        std::wcout << L"Windows default: " << endpointName(current.Get()) << L"\n";
    std::wcout << endpointName(cable.Get()) << L" -> " << endpointName(output.Get()) << L"\n";
    Playback sender(cable.Get(), &stereo);
    auto send = [&] {
        BYTE zeros[480 * 8]{};
        for (int i = 0; i < 80; ++i) {
            sender.submit(zeros, 480, 0, stereo);
            Sleep(10);
        }
    };
    for (bool share : {true, false}) {
        saveSettings({256, share});
        callbacks = 0;
        require(driver->start() == ASE_OK, "Start ASIO with Windows helper");
        send();
        require(callbacks > 10 && exclusiveRequested() != share, "ASIO mode mismatch");
        require(activeSession(output.Get(), helper) == share, "Unexpected helper state during ASIO");
        driver->stop();
        std::wcout << (share ? L"Simultaneous playback" : L"Exclusive playback") << L" passed\n";
    }
    send();
    require(activeSession(output.Get(), helper), "Helper did not resume after exclusive ASIO");
    std::wcout << L"Automatic recovery passed\n";
    driver->disposeBuffers();
}

void runTest(DWORD helper, bool local) {
    // Both the host and the adjacent DLL use disposable settings in this process only.
    auto profile = localFolder() / L"verification" / (L"route-" + std::to_wstring(ticks()));
    require(SetEnvironmentVariableW(L"USERPROFILE", profile.c_str()) != FALSE, "Set test profile");
    saveSettings({256, true});
    auto driver = loadDriver(local);
    require(driver->init(nullptr), "Initialize local ASIO driver");
    ASIOBufferInfo channels[] = {{0,0,{}},{0,1,{}}};
    ASIOCallbacks cb{onSwitch, rateChanged, message, nullptr};
    require(driver->createBuffers(channels, 2, 256, &cb) == ASE_OK, "Prepare ASIO");
    if (helper) return checkInstalled(driver.Get(), helper);
    auto start = [&] {
        if (driver->start() != ASE_OK) {
            char msg[124]{};
            driver->getErrorMessage(msg);
            throw std::runtime_error(msg);
        }
    };
    start();
    std::promise<void> playing;
    auto ready = playing.get_future();
    auto second = std::async(std::launch::async, [&] {
        check(CoInitializeEx(nullptr, COINIT_MULTITHREADED), "Initialize playback thread");
        struct Cleanup { ~Cleanup() { CoUninitialize(); } } cleanup;
        PlaybackLock lock;
        require(lock.acquire(500), "Close any running Windows bridge before this test");
        Playback sink(speakers().Get(), &stereo);
        BYTE silence[480 * 8]{};
        for (int i = 0; i < 400; ++i) {
            if (exclusiveRequested()) return;
            sink.submit(silence, 480, 0, stereo);
            if (i == 40) playing.set_value();
            Sleep(10);
        }
        throw std::runtime_error("No exclusive request received");
    });
    if (ready.wait_for(std::chrono::seconds(2)) != std::future_status::ready) {
        second.get();
        throw std::runtime_error("Playback did not start");
    }
    require(callbacks > 10 && !exclusiveRequested(), "Concurrent playback failed");
    std::cout << "Shared ASIO + 48 kHz Windows playback passed\n";
    driver->stop();
    saveSettings({256, false});
    callbacks = 0;
    start();
    second.get();
    Sleep(250);
    require(callbacks > 10 && exclusiveRequested(), "Exclusive handoff failed");
    try {
        Playback blocked(speakers().Get(), &stereo);
        throw std::runtime_error("Shared playback was allowed during exclusive ASIO");
    } catch (Failure e) { if (e.code != AUDCLNT_E_DEVICE_IN_USE) throw; }
    std::cout << "Exclusive ASIO blocked Windows playback\n";
    driver->stop();
    require(!exclusiveRequested(), "Exclusive request still active");
    PlaybackLock lock;
    require(lock.acquire(500), "Bridge lock was not released");
    Playback resumed(speakers().Get(), &stereo);
    resumed.submit(nullptr, 480, AUDCLNT_BUFFERFLAGS_SILENT, stereo);
    saveSettings({256, true});
    start();
    Sleep(250);
    driver->disposeBuffers();
    std::cout << "Playback resumed and shared ASIO restarted on the same buffers\n";
}
}
int main(int argc, char** argv) {
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 1;
    int result = 1;
    try {
        const bool local = argc == 3 && std::string(argv[1]) == "--local";
        require(argc <= 2 || local, "TestRouting [--local] [helper-pid]");
        const DWORD helper = argc == 1 ? 0 : std::stoul(argv[argc-1]);
        require(argc == 1 || helper, "Expected a nonzero helper PID");
        runTest(helper, local || !helper);
        result = 0;
    }
    catch (scarlett::Failure e) { std::cerr << e.operation << " 0x" << std::hex << e.code << '\n'; }
    catch (const std::exception& e) { std::cerr << e.what() << '\n'; }
    CoUninitialize();
    return result;
}
