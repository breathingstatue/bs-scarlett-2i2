#include "early_start.h"
#include <iostream>

int main() {
    using namespace scarlett;
    const std::wstring exe = L"D:\\Audio Tools\\BS Scarlett 2i2\\ScarlettWindows.exe";
    const auto quoted = L"\"" + exe + L"\"";
    if (!approvedState(2) || !approvedState(6) || approvedState(3) || approvedState(7) || approvedState(0)) return 1;
    for (const auto& path : {exe, quoted}) {
        if (startupMode(path + L" --first-run", exe, true, false) != Startup::first ||
            startupMode(path + L" --run", exe, true, false) != Startup::normal) return 2;
        for (auto arg : {L" --first-run", L" --run"}) {
            if (startupMode(path + arg, exe, false, false) != Startup::skip ||
                startupMode(path + arg, exe, true, true) != Startup::skip ||
                startupMode(path + arg, exe + L".other", true, false) != Startup::skip) return 3;
        }
        for (auto arg : {L"", L" --uninstall", L" --run extra", L" --early-start", L" --first-run extra"})
            if (startupMode(path + arg, exe, true, false) != Startup::skip) return 4;
    }
    std::cout << "First sign-in, normal startup, changed commands, disabled and duplicate launches passed\n";
}
