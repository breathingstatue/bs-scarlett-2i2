#include "common.h"
#include "test_host.h"
#include <cstdio>
#include <io.h>
#include <iostream>
#include <fstream>
#include <string>

namespace {
long block;
uint64_t workTicks{};
std::atomic<long> switches{}, faults{};
uint64_t lastPosition{}, lastTime{};
bool injectStalls{};
unsigned injected{};
void onSwitch(long half, ASIOBool) {
    if (half != (switches.load() & 1)) ++faults;
    ++switches;
    if (injectStalls && injected < 4 && static_cast<unsigned>(switches * block) >= (injected + 1) * sampleRate) {
        // Simulate a host that cannot return its buffer on time. This
        // test host never writes to the outputs or retains input samples.
        Sleep(injected++ % 2 ? 118 : 30);
    }
    if (workTicks) {
        const auto until = ticks() + workTicks;
        while (ticks() < until) YieldProcessor();
    }
}
ASIOTime* onTime(ASIOTime* info, long half, ASIOBool direct) {
    const auto& t = info->timeInfo;
    uint64_t position = (uint64_t(t.samplePosition.hi) << 32) | t.samplePosition.lo;
    uint64_t stamp = (uint64_t(t.systemTime.hi) << 32) | t.systemTime.lo;
    if (switches && (position != lastPosition + block || stamp <= lastTime)) ++faults;
    lastPosition = position;
    lastTime = stamp;
    onSwitch(half, direct);
    return nullptr;
}
long message(long selector, long, void*, double*) {
    if (selector == kAsioResetRequest) ++faults;
    return selector == kAsioSupportsTimeInfo ? 1 : 0;
}
void rateChanged(ASIOSampleRate) { ++faults; }
int test(bool local, unsigned seconds, unsigned loadPercent) {
    auto driver = loadDriver(local);
    if (!driver->init(nullptr)) throw std::runtime_error("Driver init failed");
    long min{}, max{}, step{};
    if (driver->getBufferSize(&min, &max, &block, &step) != ASE_OK) return 1;
    workTicks = frequency() * block * loadPercent / (100ULL * sampleRate);
    ASIOBufferInfo channels[] = {{1,0,{}},{1,1,{}},{0,0,{}},{0,1,{}}};
    ASIOCallbacks cb{onSwitch, rateChanged, message, onTime};
    if (driver->createBuffers(channels, 4, block, &cb) != ASE_OK) throw std::runtime_error("Buffer creation failed");
    if (driver->start() != ASE_OK) {
        char reason[124]{};
        driver->getErrorMessage(reason);
        throw std::runtime_error(reason);
    }
    // Output buffers stay silent. No captured samples are retained.
    Sleep(1000 * seconds);
    driver->stop();
    driver->disposeBuffers();
    const long expected = static_cast<long>(seconds * sampleRate / block);
    std::cout << "Frames/block: " << block << "  Callbacks: " << switches << "  Sequence faults: " << faults << "\n";
    auto file = localFolder() / (L"session-" + std::to_wstring(GetCurrentProcessId()) + L".txt");
    std::wcout << L"Report: " << file.c_str() << L"\n";
    std::ifstream report(file);
    bool cleanInput{}, cleanOutput{};
    std::string line;
    while (std::getline(report, line)) {
        std::cout << line << '\n';
        if (line == "Capture checks = PASS") cleanInput = true;
        if (line == "Render queue observed empty (after startup) = 0") cleanOutput = true;
    }
    if (injectStalls) std::cout << "Injected late callbacks: " << injected << '\n';
    return faults || !cleanInput || !cleanOutput || (injectStalls && injected != 4) ||
        std::abs(switches.load() - expected) > std::max(5L, expected / 20) ? 1 : 0;
}
int settings(std::wstring text) {
    for (long size : bufferSizes) {
        if (text == std::to_wstring(size)) {
            auto selection = readSettings();
            selection.frames = size;
            saveSettings(selection);
            std::wcout << L"Saved " << size << L" samples for the next time Live opens the driver.\n";
            return 0;
        }
    }
    std::wcerr << L"Choose 128, 256, 512, or 1024.\n";
    return 1;
}
}
int wmain(int argc, wchar_t** argv) {
    try {
        if (argc == 1) {
            SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
            auto selection = readSettings();
            if (editSettings(nullptr, selection)) saveSettings(selection);
            return 0;
        }
        // CLI diagnostics can use the caller's console. Preserve redirected streams.
        if (AttachConsole(ATTACH_PARENT_PROCESS)) {
            FILE* stream{};
            if (_fileno(stdout) < 0) _wfreopen_s(&stream, L"CONOUT$", L"w", stdout);
            if (_fileno(stderr) < 0) _wfreopen_s(&stream, L"CONOUT$", L"w", stderr);
        }
        std::wstring option = argv[1];
        if (option == L"--set" && argc == 3) return settings(argv[2]);
        injectStalls = option == L"--stress-local";
        if ((option == L"--test" || option == L"--test-local" || injectStalls) && argc <= 4) {
            int seconds = argc >= 3 ? std::stoi(argv[2]) : 10;
            int loadPercent = argc == 4 ? std::stoi(argv[3]) : 0;
            if (seconds < 1 || seconds > 600) throw std::runtime_error("Test duration must be 1 to 600 seconds");
            if (loadPercent < 0 || loadPercent > 95) throw std::runtime_error("Simulated callback load must be 0 to 95 percent");
            if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 1;
            if (injectStalls && seconds < 6) throw std::runtime_error("Stress test requires at least six seconds");
            int result = test(option != L"--test", seconds, loadPercent);
            CoUninitialize();
            return result;
        }
        std::wcerr << L"Use --set 128|256|512|1024 or --test, --test-local or --stress-local [seconds] [callback-load-percent].\n";
    } catch (const std::exception& e) {
        if (argc == 1) MessageBoxA(nullptr, e.what(), driverName, MB_OK | MB_ICONERROR);
        else std::cerr << e.what() << "\n";
    }
    return 1;
}
