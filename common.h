#pragma once
#include <windows.h>
#include <objbase.h>
#include <iasiodrv.h>
#include <array>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>

inline constexpr CLSID driverId = {0x106c2cfb,0x821b,0x4398,{0xab,0xc0,0x3e,0x89,0x71,0xab,0xca,0x61}};
inline constexpr char driverName[] = "BS Scarlett 2i2";
inline constexpr unsigned sampleRate = 44100;
inline constexpr long bufferSizes[]{128, 256, 512, 1024};
inline std::filesystem::path localFolder() {
    wchar_t profile[32768];
    DWORD size = GetEnvironmentVariableW(L"USERPROFILE", profile, ARRAYSIZE(profile));
    if (!size || size >= ARRAYSIZE(profile)) throw std::runtime_error("Cannot locate user profile");
    return std::filesystem::path(profile) / L"CodexLocal" / L"ScarlettDriver";
}
struct StreamSettings {
    long frames = 512;
    bool shareOutput = false;
    bool recordingReserve = false;
};
// Multiple of every supported block size. The host still receives its
// selected block size, including while it catches up after a late callback.
inline constexpr unsigned reserveFrames = 8192;
inline constexpr long outputEstimate(const StreamSettings& s) {
    return s.recordingReserve ? static_cast<long>(reserveFrames) : 3 * s.frames;
}
inline std::wstring settingText(StreamSettings setting) {
    auto text = (setting.shareOutput ? L"shared-output " : L"exclusive ") + std::to_wstring(setting.frames);
    if (setting.recordingReserve) text += L" reserve";
    return text;
}
inline StreamSettings readSettings() {
    auto file = localFolder() / L"settings.ini";
    wchar_t stream[32]{};
    GetPrivateProfileStringW(L"Audio", L"Stream", L"", stream, ARRAYSIZE(stream), file.c_str());
    for (bool shareOutput : {false, true}) {
        for (long frames : bufferSizes) {
            for (bool reserve : {false, true}) {
                StreamSettings setting{frames, shareOutput, reserve};
                if (settingText(setting) == stream) return setting;
            }
        }
    }
    // Preserve the buffer on upgrades from the exclusive-only driver.
    auto frames = GetPrivateProfileIntW(L"Audio", L"Buffer", 512, file.c_str());
    for (long size : bufferSizes) {
        if (frames == static_cast<UINT>(size)) return {size};
    }
    return {};
}
inline void saveSettings(StreamSettings setting) {
    auto folder = localFolder();
    std::filesystem::create_directories(folder);
    if (!WritePrivateProfileStringW(L"Audio", L"Stream", settingText(setting).c_str(), (folder / L"settings.ini").c_str()))
        throw std::runtime_error("Unable to save audio settings");
}
bool editSettings(HWND parent, StreamSettings& setting);
struct Handle {
    HANDLE value{};
    explicit Handle(HANDLE handle) : value(handle) {}
    ~Handle() { if (value) CloseHandle(value); }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
};
inline uint64_t ticks() {
    LARGE_INTEGER n;
    QueryPerformanceCounter(&n);
    return n.QuadPart;
}
inline uint64_t frequency() {
    LARGE_INTEGER n;
    QueryPerformanceFrequency(&n);
    return n.QuadPart;
}
inline uint64_t nanoseconds(uint64_t n, uint64_t hz) {
    return n / hz * 1000000000ULL + n % hz * 1000000000ULL / hz;
}
template<class T> void split64(T& value, uint64_t n) {
    value.hi = static_cast<unsigned long>(n >> 32);
    value.lo = static_cast<unsigned long>(n);
}
