#define IDI_SCARLETT 101
#define IDD_SETTINGS 102
#define IDD_OUTPUT 103
#define IDR_SYMBOL 104
#define IDC_HEADING 1001
#define IDC_SHARE_OUTPUT 1002
#define IDC_WINDOWS 1003
#define IDC_MODE 1004
#define IDC_SOUND 1005
#define IDC_TOGGLE 1006
#define IDC_DIVIDER 1007
#define IDC_BUFFER_LABEL 1008
#define IDC_KEEP_ACTIVE 1009
#define IDC_HELPER_LABEL 1010
#define IDC_HELPER_HINT 1011
#define IDC_RECORDING_RESERVE 1012
#define IDC_PRESET_RECORD 1013
#define IDC_PRESET_SYNTH 1014
#define IDC_PRESET_MIX 1015
#define IDC_BUFFER_HINT 1016
#define IDC_BUFFER_128 1020
#define IDC_BUFFER_256 1021
#define IDC_BUFFER_512 1022
#define IDC_BUFFER_1024 1023

#ifdef __cplusplus
inline void setScarlettIcons(HWND window, HINSTANCE module) {
    // Load from the dialog's own module, including when a DAW hosts the panel.
    for (int kind : {ICON_SMALL, ICON_BIG}) {
        int width = GetSystemMetrics(kind == ICON_SMALL ? SM_CXSMICON : SM_CXICON);
        int height = GetSystemMetrics(kind == ICON_SMALL ? SM_CYSMICON : SM_CYICON);
        auto icon = LoadImageW(module, MAKEINTRESOURCEW(IDI_SCARLETT), IMAGE_ICON, width, height, LR_SHARED);
        if (icon) SendMessageW(window, WM_SETICON, kind, reinterpret_cast<LPARAM>(icon));
    }
}
#endif
