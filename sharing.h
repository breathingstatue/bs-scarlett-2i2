#pragma once
#include "common.h"

namespace scarlett {
// The ASIO worker keeps the request object alive from before opening WASAPI
// until after releasing it. A terminated host leaves no persistent mute flag.
inline constexpr wchar_t exclusiveRequest[] = L"Local\\BSScarlett2i2.Exclusive";
inline constexpr wchar_t renderLock[] = L"Local\\BSScarlett2i2.Playback";
inline bool exclusiveRequested() {
    Handle request(OpenEventW(SYNCHRONIZE, FALSE, exclusiveRequest));
    return request.value != nullptr;
}

struct PlaybackLock {
    Handle mutex{CreateMutexW(nullptr, FALSE, renderLock)};
    bool held{};
    bool acquire(DWORD timeout) {
        DWORD wait = WaitForSingleObject(mutex.value, timeout);
        held = wait == WAIT_OBJECT_0 || wait == WAIT_ABANDONED;
        return held;
    }
    ~PlaybackLock() { if (held) ReleaseMutex(mutex.value); }
};
}
