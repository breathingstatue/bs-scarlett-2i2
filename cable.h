#pragma once
#include <string>

namespace scarlett {
// Pack 46 exposes two playback pins on one adapter. Never disable the
// adapter, a capture pin, an ambiguously named device or another VB product.
inline bool isWideCable(const std::wstring& driver, const std::wstring& label,
                        const std::wstring& subtype) {
    if (_wcsicmp(driver.c_str(), L"VBAudioVACWDM")) return false;
    if (!_wcsicmp(subtype.c_str(), L"{DFF21CE1-F70F-11D0-B917-00A0C9223196}")) return false;
    return !_wcsicmp(label.c_str(), L"CABLE In 16 Ch") ||
           !_wcsicmp(label.c_str(), L"CABLE In 16ch");
}
}
