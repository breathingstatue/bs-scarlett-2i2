#pragma once
#include "history.h"
#include <iomanip>

namespace scarlett {
inline void logFailure(Failure e) noexcept {
    try {
        SYSTEMTIME time{};
        GetLocalTime(&time);
        auto folder = localFolder();
        std::filesystem::create_directories(folder);
        std::ofstream(folder / L"bridge-error.txt") << std::setfill('0') << time.wYear
            << '-' << std::setw(2) << time.wMonth << '-' << std::setw(2) << time.wDay
            << ' ' << std::setw(2) << time.wHour << ':' << std::setw(2) << time.wMinute
            << ':' << std::setw(2) << time.wSecond << " " << e.operation
            << " (0x" << std::hex << static_cast<unsigned long>(e.code) << ")\n";
    } catch (...) {} // An inaccessible diagnostics directory must not stop retries.
}

// Each attempt owns its streams and playback lock. Release both before
// saving measurements and letting the physical endpoint settle.
template<class Attempt>
void runRecovery(HANDLE stop, HANDLE reconnect, Attempt attempt) {
    HANDLE controls[]{stop, reconnect};
    Failure lastFailure{nullptr, S_OK};
    ULONGLONG retryAfter{};
    PlaybackHistory history;
    while (WaitForSingleObject(stop, 0) == WAIT_TIMEOUT) {
        DWORD delay = 100;
        history.count = history.last = 0;
        try {
            if (attempt(history)) {
                history.save(L"bridge-reconnect.txt", "Requested reconnect");
                delay = 650;
            }
            lastFailure = {nullptr, S_OK};
            retryAfter = 0;
        } catch (Failure e) {
            const auto now = GetTickCount64();
            if (now >= retryAfter || lastFailure.code != e.code || lastFailure.operation != e.operation) {
                logFailure(e);
                history.save(L"bridge-stall.txt", e.operation);
                lastFailure = e;
            }
            delay = now >= retryAfter ? 650 : 1500;
            retryAfter = now + 5000;
        }
        WaitForMultipleObjects(2, controls, FALSE, delay);
    }
}
}
