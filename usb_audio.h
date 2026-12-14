#pragma once
#include <cstring>
#include <string>

namespace scarlett {
// Match the adapter, never a user-editable speaker or microphone label.
inline bool matchesInterface(const std::wstring& adapter, const std::wstring& matchingId,
                             const std::wstring& inf, const std::wstring& parent) {
    if (!_wcsicmp(inf.c_str(), L"usbaudio2.inf")) {
        constexpr wchar_t prefix[] = L"{1}.USB\\VID_1235&PID_8210&MI_00\\";
        constexpr auto length = sizeof(prefix) / sizeof(wchar_t) - 1;
        return parent.size() > length && !_wcsnicmp(parent.c_str(), prefix, length);
    }
    return !_wcsicmp(adapter.c_str(), L"Focusrite USB Audio") ||
           !_wcsicmp(matchingId.c_str(), L"FocusriteUSB\\Audio&Adapter");
}

// ASIO always receives packed 24-bit PCM. WASAPI can also use 24 valid
// bits left-aligned in each little-endian 32-bit sample.
struct Frame { unsigned char channel[2][3]; };
static_assert(sizeof(Frame) == 6);

inline Frame readStereo(const unsigned char* src, bool wide) {
    Frame frame;
    if (wide) {
        std::memcpy(frame.channel[0], src + 1, 3);
        std::memcpy(frame.channel[1], src + 5, 3);
    } else std::memcpy(&frame, src, sizeof(frame));
    return frame;
}
inline void writeStereo(unsigned char* dst, const Frame& frame, bool wide) {
    if (wide) {
        dst[0] = dst[4] = 0;
        std::memcpy(dst + 1, frame.channel[0], 3);
        std::memcpy(dst + 5, frame.channel[1], 3);
    } else std::memcpy(dst, &frame, sizeof(frame));
}
}
