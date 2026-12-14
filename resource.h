#define IDI_SCARLETT 101
#define IDD_SETTINGS 102
#define IDD_OUTPUT 103
#define IDC_BUFFER 1001
#define IDC_SHARE_OUTPUT 1002
#define IDC_WINDOWS 1003
#define IDC_MODE 1004
#define IDC_SOUND 1005
#define IDC_TOGGLE 1006
#define IDC_STATUS 1007
#define IDC_RECONNECT 1008
#define IDC_KEEP_ACTIVE 1009
#define IDC_SNAPSHOT 1010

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
