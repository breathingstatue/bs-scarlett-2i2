#pragma once
#include <string>

namespace scarlett {
inline constexpr wchar_t runKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
inline constexpr wchar_t runValue[] = L"BS Scarlett 2i2 Windows Audio";

// BS Early Start only accepts the two arguments written by this application.
// Never pass the registry value itself to CreateProcess.
enum class Startup { skip, first, normal };
inline Startup startupMode(const std::wstring& command, const std::wstring& exe,
                           bool approved, bool running) {
    if (!approved || running || exe.empty()) return Startup::skip;
    for (auto arg : {L" --first-run", L" --run"}) {
        if (!_wcsicmp(command.c_str(), (L"\"" + exe + L"\"" + arg).c_str()) ||
            !_wcsicmp(command.c_str(), (exe + arg).c_str()))
            return !wcscmp(arg, L" --first-run") ? Startup::first : Startup::normal;
    }
    return Startup::skip;
}

inline bool approvedState(unsigned char state) { return state == 2 || state == 6; }
bool configureEarlyStart(const std::wstring& exe) noexcept; // Empty path removes our task.
int earlyStart(const std::wstring& exe);
}
