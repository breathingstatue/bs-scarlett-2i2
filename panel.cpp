#include "common.h"
#include "resource.h"
#include "theme.h"
#include <shellapi.h>

extern "C" IMAGE_DOS_HEADER __ImageBase;

namespace {
struct Preset { int id; StreamSettings setting; };
constexpr Preset presets[]{
    {IDC_PRESET_RECORD, {512, false, true}},
    {IDC_PRESET_SYNTH, {256, false, false}},
    {IDC_PRESET_MIX, {1024, false, true}}
};

StreamSettings selection(HWND window) {
    long frames = 0;
    for (int i = 0; i < ARRAYSIZE(bufferSizes); ++i)
        if (IsDlgButtonChecked(window, IDC_BUFFER_128 + i) == BST_CHECKED) frames = bufferSizes[i];
    return {frames, IsDlgButtonChecked(window, IDC_SHARE_OUTPUT) == BST_CHECKED,
            IsDlgButtonChecked(window, IDC_RECORDING_RESERVE) == BST_CHECKED};
}

void showMode(HWND window) {
    const auto s = selection(window);
    for (const auto& preset : presets) {
        const auto& p = preset.setting;
        const bool match = s.frames == p.frames && s.shareOutput == p.shareOutput &&
                           s.recordingReserve == p.recordingReserve;
        CheckDlgButton(window, preset.id, match ? BST_CHECKED : BST_UNCHECKED);
    }
    SetDlgItemTextW(window, IDC_BUFFER_HINT, !s.recordingReserve
        ? L"Shorter delay for software instruments and live effects. Raise the buffer if you hear crackles."
        : s.frames == 1024
        ? L"More processing time for plug-ins. Transport and automation changes take longer to hear."
        : L"Use Direct Monitor on the Scarlett. Turn off track monitoring to avoid a delayed echo.");
    SetDlgItemTextW(window, IDC_MODE, s.shareOutput
        ? L"The DAW shares the Scarlett outputs with Windows. Inputs stay exclusive to the DAW."
        : L"Only the DAW plays through the Scarlett until it releases the output.");
}

void selectSettings(HWND window, const StreamSettings& s) {
    for (int i = 0; i < ARRAYSIZE(bufferSizes); ++i)
        if (s.frames == bufferSizes[i])
            CheckRadioButton(window, IDC_BUFFER_128, IDC_BUFFER_1024, IDC_BUFFER_128 + i);
    CheckDlgButton(window, IDC_SHARE_OUTPUT, s.shareOutput ? BST_CHECKED : BST_UNCHECKED);
    CheckDlgButton(window, IDC_RECORDING_RESERVE, s.recordingReserve ? BST_CHECKED : BST_UNCHECKED);
    showMode(window);
}
}

INT_PTR CALLBACK dialogProc(HWND window, UINT message, WPARAM command, LPARAM data) {
    if (message == WM_INITDIALOG) {
        stylePanel(window, reinterpret_cast<HINSTANCE>(&__ImageBase));
        auto setting = reinterpret_cast<StreamSettings*>(data);
        SetWindowLongPtrW(window, DWLP_USER, data);
        wchar_t module[32768]{};
        GetModuleFileNameW(reinterpret_cast<HINSTANCE>(&__ImageBase), module, ARRAYSIZE(module));
        if (!std::filesystem::is_regular_file(std::filesystem::path(module).parent_path() / L"ScarlettWindows.exe"))
            ShowWindow(GetDlgItem(window, IDC_WINDOWS), SW_HIDE);
        selectSettings(window, *setting);
        // Focusing an unchecked radio button can change the setting on open.
        SetFocus(GetDlgItem(window, IDOK));
        return FALSE;
    }
    if (message != WM_COMMAND) return FALSE;
    for (const auto& preset : presets) {
        if (LOWORD(command) == preset.id && HIWORD(command) == BN_CLICKED) {
            selectSettings(window, preset.setting);
            return TRUE;
        }
    }
    if (LOWORD(command) == IDC_SHARE_OUTPUT || LOWORD(command) == IDC_RECORDING_RESERVE ||
        (LOWORD(command) >= IDC_BUFFER_128 && LOWORD(command) <= IDC_BUFFER_1024 && HIWORD(command) == BN_CLICKED)) {
        showMode(window);
        return TRUE;
    }
    if (LOWORD(command) == IDC_WINDOWS) {
        wchar_t path[32768]{};
        GetModuleFileNameW(reinterpret_cast<HINSTANCE>(&__ImageBase), path, ARRAYSIZE(path));
        auto helper = std::filesystem::path(path).parent_path() / L"ScarlettWindows.exe";
        if (reinterpret_cast<INT_PTR>(ShellExecuteW(window, L"open", helper.c_str(), nullptr, nullptr, SW_SHOWNORMAL)) <= 32)
            MessageBoxW(window, L"Cannot start ScarlettWindows.exe. Reinstall BS Scarlett 2i2.", L"Windows output", MB_ICONERROR);
        return TRUE;
    }
    if (LOWORD(command) == IDOK) {
        auto setting = reinterpret_cast<StreamSettings*>(GetWindowLongPtrW(window, DWLP_USER));
        const auto value = selection(window);
        if (!value.frames) return TRUE;
        *setting = value;
    } else if (LOWORD(command) != IDCANCEL) return FALSE;
    EndDialog(window, LOWORD(command));
    return TRUE;
}

bool editSettings(HWND parent, StreamSettings& setting) {
    auto result = DialogBoxParamW(reinterpret_cast<HINSTANCE>(&__ImageBase), MAKEINTRESOURCEW(IDD_SETTINGS),
                                  parent, dialogProc, reinterpret_cast<LPARAM>(&setting));
    if (result == -1) throw std::runtime_error("Unable to open the audio settings window");
    return result == IDOK;
}
