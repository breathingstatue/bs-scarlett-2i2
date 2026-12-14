#pragma once
#include <windows.h>

namespace scarlett {
// A volatile machine key survives sign-out, but disappears at Windows restart.
// Both the x64 host and the installer helper use the same registry view.
inline constexpr wchar_t restartKey[] = L"SOFTWARE\\Breathing Statue\\BS Scarlett 2i2\\PendingRestart";
inline bool restartPending() {
    HKEY key{};
    const auto status = RegOpenKeyExW(HKEY_LOCAL_MACHINE, restartKey, 0,
                                      KEY_READ | KEY_WOW64_64KEY, &key);
    if (status == ERROR_SUCCESS) RegCloseKey(key);
    return status == ERROR_SUCCESS;
}
inline int requireRestart() {
    HKEY key{};
    const auto status = RegCreateKeyExW(HKEY_LOCAL_MACHINE, restartKey, 0, nullptr,
        REG_OPTION_VOLATILE, KEY_WRITE | KEY_WOW64_64KEY, nullptr, &key, nullptr);
    if (status == ERROR_SUCCESS) RegCloseKey(key);
    return status;
}
}
