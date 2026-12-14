#include "common.h"
#include "resource.h"
#include "theme.h"
#include <algorithm>
using std::min;
using std::max;
#include <gdiplus.h>
#include <iostream>

INT_PTR CALLBACK dialogProc(HWND, UINT, WPARAM, LPARAM);

namespace {
void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

// Capture the real controls on request without touching a live audio device.
void preview(HWND window, const std::filesystem::path& path) {
    RECT r{};
    GetClientRect(window, &r);
    auto screen = GetDC(nullptr);
    auto dc = CreateCompatibleDC(screen);
    auto bitmap = CreateCompatibleBitmap(screen, r.right, r.bottom);
    ReleaseDC(nullptr, screen);
    auto old = SelectObject(dc, bitmap);
    SendMessageW(window, WM_ERASEBKGND, reinterpret_cast<WPARAM>(dc), 0);
    for (auto child = GetWindow(window, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
        if (!(GetWindowLongW(child, GWL_STYLE) & WS_VISIBLE)) continue;
        RECT rect{};
        GetWindowRect(child, &rect);
        MapWindowPoints(nullptr, window, reinterpret_cast<POINT*>(&rect), 2);
        int state = SaveDC(dc);
        SetViewportOrgEx(dc, rect.left, rect.top, nullptr);
        IntersectClipRect(dc, 0, 0, rect.right - rect.left, rect.bottom - rect.top);
        SendMessageW(child, WM_PRINTCLIENT, reinterpret_cast<WPARAM>(dc), PRF_CLIENT | PRF_ERASEBKGND);
        RestoreDC(dc, state);
    }
    SelectObject(dc, old);
    DeleteDC(dc);
    const CLSID png{0x557cf406, 0x1a04, 0x11d3, {0x9a,0x73,0x00,0x00,0xf8,0x1e,0xf3,0x2e}};
    {
        Gdiplus::Bitmap image(bitmap, nullptr);
        require(image.Save(path.c_str(), &png) == Gdiplus::Ok, "Save preview");
    }
    DeleteObject(bitmap);
}

INT_PTR CALLBACK previewOutput(HWND window, UINT msg, WPARAM, LPARAM) {
    if (msg != WM_INITDIALOG) return FALSE;
    stylePanel(window, GetModuleHandleW(nullptr));
    showHelperSettings(window, true, true);
    return TRUE;
}

// Drive the real resource and dialog procedure without displaying the window.
struct Dialog {
    StreamSettings value;
    HWND window;
    explicit Dialog(StreamSettings initial) : value(initial), window(CreateDialogParamW(
        GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDD_SETTINGS), nullptr, dialogProc,
        reinterpret_cast<LPARAM>(&value))) {
        require(window != nullptr, "Create hardware panel");
    }
    ~Dialog() { DestroyWindow(window); }
    void click(int id) { SendDlgItemMessageW(window, id, BM_CLICK, 0, 0); }
    bool checked(int id) const { return IsDlgButtonChecked(window, id) == BST_CHECKED; }
    void finish(int id) { SendMessageW(window, WM_COMMAND, id, 0); }
};
}

int wmain(int argc, wchar_t** argv) {
    try {
        if (argc == 2) {
            SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
            std::filesystem::path folder(argv[1]);
            Dialog dialog({512, false, true});
            preview(dialog.window, folder / L"settings.png");
            dialog.click(IDC_SHARE_OUTPUT);
            preview(dialog.window, folder / L"shared.png");
        }
        auto output = CreateDialogParamW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDD_OUTPUT),
                                         nullptr, previewOutput, 0);
        require(output != nullptr, "Create Windows Output");
        auto usb = GetDlgItem(output, IDC_KEEP_ACTIVE);
        require(IsWindowEnabled(usb) && IsDlgButtonChecked(output, IDC_KEEP_ACTIVE) == BST_CHECKED,
                "USB option when helper is enabled");
        if (argc == 2) preview(output, std::filesystem::path(argv[1]) / L"output.png");
        showHelperSettings(output, false, false);
        require(!IsWindowEnabled(usb) && IsDlgButtonChecked(output, IDC_KEEP_ACTIVE) == BST_UNCHECKED,
                "USB option when helper is disabled");
        if (argc == 2) preview(output, std::filesystem::path(argv[1]) / L"disabled.png");
        DestroyWindow(output);
        const auto profile = localFolder() / L"verification" / (L"presets-" + std::to_wstring(ticks()));
        require(SetEnvironmentVariableW(L"USERPROFILE", profile.c_str()) != FALSE, "Test profile");
        const StreamSettings existing{512, true, false};
        for (int i = 0; i < ARRAYSIZE(bufferSizes); ++i) {
            Dialog dialog(existing);
            dialog.click(IDC_BUFFER_128 + i);
            dialog.finish(IDOK);
            require(dialog.value.frames == bufferSizes[i] && dialog.value.shareOutput, "Buffer selector");
        }
        require(settingText(existing) == L"shared-output 512", "Existing settings format");
        require(settingText({256, false}) == L"exclusive 256", "Existing exclusive settings");
        for (auto block : bufferSizes) for (bool share : {false,true}) for (bool reserve : {false,true}) {
            const StreamSettings settings{block, share, reserve};
            saveSettings(settings);
            require(settingText(settings) == settingText(readSettings()), "Persist settings");
            Dialog dialog(settings);
            dialog.finish(IDOK);
            require(settingText(dialog.value) == settingText(settings), "Manual values changed on open");
        }
        for (int id : {IDC_PRESET_RECORD, IDC_PRESET_SYNTH, IDC_PRESET_MIX}) {
            Dialog dialog(existing);
            dialog.click(id);
            require(dialog.checked(id) && !dialog.checked(IDC_SHARE_OUTPUT), "Preset selection");
            const bool reserve = id != IDC_PRESET_SYNTH;
            require(dialog.checked(IDC_RECORDING_RESERVE) == reserve, "Extra buffering checkbox");
            dialog.finish(IDOK);
            const long block = id == IDC_PRESET_RECORD ? 512 : id == IDC_PRESET_SYNTH ? 256 : 1024;
            require(dialog.value.frames == block && dialog.value.recordingReserve == reserve &&
                    !dialog.value.shareOutput, "Applied preset");
            require(outputEstimate(dialog.value) == (reserve ? 8192 : 768), "Output latency");
            Dialog restored(dialog.value);
            require(restored.checked(id), "Restored preset");
            restored.click(IDC_SHARE_OUTPUT);
            require(!restored.checked(id) && restored.checked(IDC_SHARE_OUTPUT), "Manual override");
            restored.finish(IDCANCEL);
            require(settingText(restored.value) == settingText(dialog.value), "Cancel changed setting");
        }
        std::cout << "Windows Output, hardware presets, manual overrides, cancel and saved settings passed\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
