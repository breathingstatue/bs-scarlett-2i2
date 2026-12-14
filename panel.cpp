#include "common.h"
#include "resource.h"
#include <shellapi.h>

extern "C" IMAGE_DOS_HEADER __ImageBase;

namespace {
void showMode(HWND window) {
    SetDlgItemTextW(window, IDC_MODE, IsDlgButtonChecked(window, IDC_SHARE_OUTPUT) == BST_CHECKED
        ? L"Live and Windows share the Scarlett outputs. Input stays exclusive."
        : L"Live takes exclusive control. Windows playback resumes when Live releases the Scarlett.");
}
INT_PTR CALLBACK dialogProc(HWND window, UINT message, WPARAM command, LPARAM data) {
    if (message == WM_INITDIALOG) {
        setScarlettIcons(window, reinterpret_cast<HINSTANCE>(&__ImageBase));
        auto setting = reinterpret_cast<StreamSettings*>(data);
        SetWindowLongPtrW(window, DWLP_USER, data);
        wchar_t module[32768]{};
        GetModuleFileNameW(reinterpret_cast<HINSTANCE>(&__ImageBase), module, ARRAYSIZE(module));
        if (!std::filesystem::is_regular_file(std::filesystem::path(module).parent_path() / L"ScarlettWindows.exe"))
            ShowWindow(GetDlgItem(window, IDC_WINDOWS), SW_HIDE);
        for (int i = 0; i < ARRAYSIZE(bufferSizes); ++i) {
            wchar_t label[8]{};
            _ltow_s(bufferSizes[i], label, ARRAYSIZE(label), 10);
            SendDlgItemMessageW(window, IDC_BUFFER, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label));
            if (setting->frames == bufferSizes[i]) SendDlgItemMessageW(window, IDC_BUFFER, CB_SETCURSEL, i, 0);
        }
        CheckDlgButton(window, IDC_SHARE_OUTPUT, setting->shareOutput ? BST_CHECKED : BST_UNCHECKED);
        showMode(window);
        return TRUE;
    }
    if (message != WM_COMMAND) return FALSE;
    if (LOWORD(command) == IDC_SHARE_OUTPUT) { showMode(window); return TRUE; }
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
        auto index = SendDlgItemMessageW(window, IDC_BUFFER, CB_GETCURSEL, 0, 0);
        if (index < 0 || index >= ARRAYSIZE(bufferSizes)) return TRUE;
        *setting = {bufferSizes[index], IsDlgButtonChecked(window, IDC_SHARE_OUTPUT) == BST_CHECKED};
    } else if (LOWORD(command) != IDCANCEL) return FALSE;
    EndDialog(window, LOWORD(command));
    return TRUE;
}
}

bool editSettings(HWND parent, StreamSettings& setting) {
    auto result = DialogBoxParamW(reinterpret_cast<HINSTANCE>(&__ImageBase), MAKEINTRESOURCEW(IDD_SETTINGS),
                                  parent, dialogProc, reinterpret_cast<LPARAM>(&setting));
    if (result == -1) throw std::runtime_error("Unable to open the audio settings window");
    return result == IDOK;
}
