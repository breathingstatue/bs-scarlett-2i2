#include "usb_audio.h"
#include <iostream>

int main() {
    using namespace scarlett;
    constexpr auto inf = L"usbaudio2.inf";
    constexpr auto id = L"{1}.USB\\VID_1235&PID_8210&MI_00\\test";
    if (!matchesInterface(L"Focusrite USB Audio", L"", L"oem1.inf", L"") ||
        !matchesInterface(L"", L"FocusriteUSB\\Audio&Adapter", L"", L"") ||
        !matchesInterface(L"", L"", L"USBAUDIO2.INF", id) ||
        !matchesInterface(L"", L"", inf, L"{1}.usb\\vid_1235&pid_8210&mi_00\\other") ||
        matchesInterface(L"Scarlett 2i2 USB", L"", inf, L"") ||
        matchesInterface(L"", L"", inf, L"{1}.USB\\VID_1235&PID_8211&MI_00\\test") ||
        matchesInterface(L"", L"", inf, L"{1}.USB\\VID_1235&PID_8210&MI_01\\test") ||
        matchesInterface(L"", L"", L"other.inf", id)) return 1;

    // Independent byte fixtures include both signed extrema, -1, zero and unequal channels.
    const unsigned char packed[]{0,0,128,255,255,127, 255,255,255,0,0,0, 1,2,3,4,5,6};
    const unsigned char padded[]{0,0,0,128,0,255,255,127, 0,255,255,255,0,0,0,0, 0,1,2,3,0,4,5,6};
    for (bool wide : {false,true}) {
        const auto src = wide ? padded : packed;
        const auto stride = wide ? 8 : 6;
        for (int i=0; i<3; ++i) {
            const auto frame = readStereo(src + i*stride, wide);
            if (std::memcmp(&frame, packed + i*6, 6)) return 2;
            unsigned char bytes[9];
            std::memset(bytes, 0x55, sizeof(bytes));
            writeStereo(bytes, frame, wide);
            if (std::memcmp(bytes, src + i*stride, stride) || bytes[stride] != 0x55) return 3;
        }
    }
    std::cout << "Device matching and stereo 24-bit conversion passed\n";
}
