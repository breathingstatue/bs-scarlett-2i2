#include "theme.h"
#include <algorithm>
#include <commctrl.h>
#include <dwmapi.h>
#include <objidl.h>
#include <shlwapi.h>
#include <memory>
#include <wrl/client.h>
#include "resource.h"

// The Windows SDK graphics headers expect these names with NOMINMAX.
using std::min;
using std::max;
#include <gdiplus.h>

namespace {
using namespace Gdiplus;
constexpr COLORREF background = RGB(16, 23, 27), surface = RGB(30, 42, 49), edge = RGB(54, 70, 77);
constexpr COLORREF ink = RGB(231, 241, 239), muted = RGB(161, 181, 188), mint = RGB(126, 229, 179);
constexpr COLORREF selected = RGB(24, 58, 51), hover = RGB(40, 54, 61);
Color color(COLORREF c) { return Color(GetRValue(c), GetGValue(c), GetBValue(c)); }

struct Theme {
    ULONG_PTR token{};
    HWND hot{};
    Microsoft::WRL::ComPtr<IStream> stream;
    std::unique_ptr<Bitmap> logo;

    void loadLogo(HINSTANCE module) {
        auto res = FindResourceW(module, MAKEINTRESOURCEW(IDR_SYMBOL), RT_RCDATA);
        if (!res) return;
        auto bytes = static_cast<const BYTE*>(LockResource(LoadResource(module, res)));
        if (!bytes) return;
        stream.Attach(SHCreateMemStream(bytes, SizeofResource(module, res)));
        if (stream) logo.reset(Bitmap::FromStream(stream.Get()));
    }
    ~Theme() {
        logo.reset();
        stream.Reset();
        if (token) GdiplusShutdown(token);
    }
};

void rounded(Graphics& g, RectF b, float radius, COLORREF fill, COLORREF outline) {
    GraphicsPath path;
    float d = radius * 2;
    path.AddArc(b.X, b.Y, d, d, 180.f, 90.f);
    path.AddArc(b.GetRight() - d, b.Y, d, d, 270.f, 90.f);
    path.AddArc(b.GetRight() - d, b.GetBottom() - d, d, d, 0.f, 90.f);
    path.AddArc(b.X, b.GetBottom() - d, d, d, 90.f, 90.f);
    path.CloseFigure();
    SolidBrush brush(color(fill));
    g.FillPath(&brush, &path);
    Pen pen(color(outline), 1.f);
    g.DrawPath(&pen, &path);
}

void symbol(Graphics& g, int id, float scale, COLORREF tint) {
    auto state = g.Save();
    g.ScaleTransform(scale, scale);
    g.TranslateTransform(13.f, 11.f);
    Pen pen(color(tint), 1.8f);
    pen.SetLineCap(LineCapRound, LineCapRound, DashCapRound);
    SolidBrush brush(color(tint));
    if (id == IDC_PRESET_RECORD) {
        g.DrawEllipse(&pen, 1, 1, 22, 22);
        g.FillEllipse(&brush, 7, 7, 10, 10);
    } else if (id == IDC_PRESET_SYNTH) {
        g.DrawRectangle(&pen, 0, 3, 26, 18);
        for (int x : {7, 13, 19}) {
            g.DrawLine(&pen, x, 12, x, 21);
            g.FillRectangle(&brush, x - 2, 4, 4, 9);
        }
    } else {
        for (int i = 0; i < 3; ++i) {
            int x = 3 + i * 9, y = 8 + (i == 1 ? 9 : i * 2);
            g.DrawLine(&pen, x, 2, x, y - 3);
            g.DrawLine(&pen, x, y + 3, x, 22);
            g.DrawEllipse(&pen, x - 3, y - 3, 6, 6);
        }
    }
    g.Restore(state);
}

void label(HDC dc, RECT bounds, const wchar_t* text, int size, int weight, COLORREF tint, UINT flags) {
    HFONT font = CreateFontW(-size, 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                             OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    auto old = SelectObject(dc, font);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, tint);
    DrawTextW(dc, text, -1, &bounds, flags | DT_SINGLELINE | DT_VCENTER);
    SelectObject(dc, old);
    DeleteObject(font);
}

void draw(HWND control, HDC dc, const Theme& theme, int w, int h) {
    const int id = GetDlgCtrlID(control);
    const bool header = id == IDC_HEADING;
    const bool title = id == IDC_BUFFER_LABEL || id == IDC_HELPER_LABEL;
    const bool preset = id >= IDC_PRESET_RECORD && id <= IDC_PRESET_MIX;
    const bool toggle = id == IDC_SHARE_OUTPUT || id == IDC_RECORDING_RESERVE || id == IDC_KEEP_ACTIVE;
    const bool primary = id == IDOK || (id == IDCANCEL && GetDlgItem(GetParent(control), IDC_SOUND));
    const bool enabled = IsWindowEnabled(control) != FALSE;
    const bool hot = enabled && theme.hot == control;
    const bool checked = !header && !title && SendMessageW(control, BM_GETCHECK, 0, 0) == BST_CHECKED;
    const bool pressed = !header && !title && (SendMessageW(control, BM_GETSTATE, 0, 0) & BST_PUSHED);
    const auto cues = SendMessageW(control, WM_QUERYUISTATE, 0, 0);
    const bool focus = GetFocus() == control && !(cues & UISF_HIDEFOCUS);
    const UINT align = (cues & UISF_HIDEACCEL) ? DT_HIDEPREFIX : 0;
    RECT metrics{0, 0, 4, 8};
    MapDialogRect(GetParent(control), &metrics);
    const auto px = [&](int v) { return MulDiv(v, metrics.bottom, 16); };
    const float scale = metrics.bottom / 16.f;
    wchar_t text[192]{};
    GetWindowTextW(control, text, ARRAYSIZE(text));
    {
        Graphics g(dc);
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.Clear(color(background));
        if (header) {
            int side = h - px(16);
            if (theme.logo) {
                g.SetInterpolationMode(InterpolationModeHighQualityBicubic);
                g.DrawImage(theme.logo.get(), 0, px(3), side, side);
            }
            Pen pen(color(edge));
            g.DrawLine(&pen, 0, h - 1, w, h - 1);
        } else if (toggle) {
            float x = w - 42 * scale, y = h / 2.f - 10 * scale;
            auto track = !enabled ? edge : checked ? mint : hot ? RGB(96, 123, 134) : RGB(66, 83, 91);
            rounded(g, {x, y, 40 * scale, 20 * scale}, 10 * scale, track, focus ? ink : track);
            SolidBrush dot(color(!enabled ? muted : checked ? background : ink));
            g.FillEllipse(&dot, x + (checked ? 23 : 3) * scale, y + 3 * scale, 14 * scale, 14 * scale);
        } else if (!title) {
            auto fill = pressed ? RGB(65, 110, 97) : primary ? (hot ? RGB(159, 245, 204) : mint)
                      : checked ? selected : hot ? hover : surface;
            auto outline = focus ? ink : checked || primary ? mint : hot ? muted : edge;
            rounded(g, {1.f, 1.f, w - 3.f, h - 3.f}, (preset ? 9 : 6) * scale, fill, outline);
            if (preset) symbol(g, id, scale, mint);
        }
    }
    if (header) {
        int left = theme.logo ? h - px(3) : 0;
        label(dc, {left, px(6), w, h / 2 + px(6)}, L"BS Scarlett 2i2", px(25), FW_BOLD, ink, DT_LEFT);
        label(dc, {left, h / 2, w, h - px(10)}, L"B R E A T H I N G   S T A T U E", px(10), FW_BOLD, mint, DT_LEFT);
        label(dc, {0, 0, w, h - px(10)}, text, px(15), FW_SEMIBOLD, muted, DT_RIGHT);
    } else if (preset) {
        auto count = id == IDC_PRESET_RECORD ? L"512 samples" :
                     id == IDC_PRESET_SYNTH ? L"256 samples" : L"1024 samples";
        label(dc, {0, px(8), w - px(13), px(37)}, count, px(13), FW_SEMIBOLD, checked ? mint : muted, DT_RIGHT);
        // Use the same type size for all cards, even when dialog-unit rounding differs by a pixel.
        const int size = min<int>(px(14), (111 * metrics.right / 4 - px(22)) * 14 / 181);
        label(dc, {px(13), h / 2, w - px(9), h - px(6)}, text, size, FW_SEMIBOLD, ink, DT_LEFT | align);
    } else {
        auto tint = !enabled ? muted : primary && !pressed ? background : checked && !toggle ? mint : ink;
        label(dc, {0, 0, w, h}, text, px(toggle || title ? 15 : 14), FW_SEMIBOLD, tint, (toggle || title ? DT_LEFT : DT_CENTER) | align);
    }
    if (focus) {
        RECT rect{2, 2, w - 2, h - 2};
        DrawFocusRect(dc, &rect);
    }
}

// Keep Windows' button class for radio groups, keyboard navigation and accessibility.
LRESULT CALLBACK paintControl(HWND window, UINT msg, WPARAM w, LPARAM l, UINT_PTR key, DWORD_PTR data) {
    auto& theme = *reinterpret_cast<Theme*>(data);
    if (msg == WM_ERASEBKGND) return TRUE;
    if (msg == WM_PAINT || msg == WM_PRINTCLIENT) {
        PAINTSTRUCT paint{};
        HDC target = msg == WM_PAINT ? BeginPaint(window, &paint) : reinterpret_cast<HDC>(w);
        RECT r{};
        GetClientRect(window, &r);
        HDC dc = CreateCompatibleDC(target);
        auto bmp = CreateCompatibleBitmap(target, r.right, r.bottom);
        auto old = SelectObject(dc, bmp);
        draw(window, dc, theme, r.right, r.bottom);
        BitBlt(target, 0, 0, r.right, r.bottom, dc, 0, 0, SRCCOPY);
        SelectObject(dc, old);
        DeleteObject(bmp);
        DeleteDC(dc);
        if (msg == WM_PAINT) EndPaint(window, &paint);
        return 0;
    }
    if (msg == WM_MOUSEMOVE && theme.hot != window) {
        TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, window, 0};
        TrackMouseEvent(&track);
        theme.hot = window;
        InvalidateRect(window, nullptr, FALSE);
    }
    if (msg == WM_MOUSELEAVE && theme.hot == window) theme.hot = nullptr;
    if (msg == WM_NCDESTROY) RemoveWindowSubclass(window, paintControl, key);
    auto result = DefSubclassProc(window, msg, w, l);
    switch (msg) {
        case WM_MOUSELEAVE: case BM_SETCHECK: case BM_SETSTATE: case WM_SETFOCUS:
        case WM_KILLFOCUS: case WM_UPDATEUISTATE: case WM_SETTEXT: case WM_ENABLE:
            InvalidateRect(window, nullptr, FALSE);
    }
    return result;
}

LRESULT CALLBACK paintPanel(HWND window, UINT msg, WPARAM w, LPARAM l, UINT_PTR key, DWORD_PTR data) {
    auto theme = reinterpret_cast<Theme*>(data);
    if (msg == WM_CTLCOLORDLG || msg == WM_CTLCOLORSTATIC || msg == WM_CTLCOLORBTN) {
        auto dc = reinterpret_cast<HDC>(w);
        auto id = GetDlgCtrlID(reinterpret_cast<HWND>(l));
        SetBkColor(dc, background);
        SetTextColor(dc, muted);
        SetDCBrushColor(dc, id == IDC_DIVIDER ? edge : background);
        return reinterpret_cast<LRESULT>(GetStockObject(DC_BRUSH));
    }
    if (msg == WM_NCDESTROY) {
        RemoveWindowSubclass(window, paintPanel, key);
        delete theme;
    }
    return DefSubclassProc(window, msg, w, l);
}
}

void stylePanel(HWND window, HINSTANCE module) {
    setScarlettIcons(window, module);
    HIGHCONTRASTW contrast{sizeof(contrast)};
    if (SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(contrast), &contrast, 0)
        && (contrast.dwFlags & HCF_HIGHCONTRASTON)) return;
    auto theme = std::make_unique<Theme>();
    Gdiplus::GdiplusStartupInput input;
    if (Gdiplus::GdiplusStartup(&theme->token, &input, nullptr) != Gdiplus::Ok) return;
    theme->loadLogo(module);
    auto ptr = reinterpret_cast<DWORD_PTR>(theme.get());
    if (!SetWindowSubclass(window, paintPanel, 1, ptr)) return;
    theme.release(); // Freed on WM_NCDESTROY, including for panels hosted by the ASIO DLL.
    BOOL dark = TRUE;
    DwmSetWindowAttribute(window, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
    DwmSetWindowAttribute(window, DWMWA_CAPTION_COLOR, &background, sizeof(background));
    for (auto child = GetWindow(window, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
        wchar_t name[32]{};
        GetClassNameW(child, name, ARRAYSIZE(name));
        auto id = GetDlgCtrlID(child);
        if (id == IDC_HEADING || id == IDC_BUFFER_LABEL || id == IDC_HELPER_LABEL || !lstrcmpiW(name, L"Button"))
            SetWindowSubclass(child, paintControl, 1, ptr);
    }
}

void showHelperSettings(HWND window, bool active, bool keepActive) {
    SetDlgItemTextW(window, IDC_TOGGLE, active ? L"Disable helper" : L"Enable helper");
    SetDlgItemTextW(window, IDC_HELPER_HINT, active
        ? L"Routes Windows audio through VB-CABLE from sign-in. Disabling the helper frees the cable."
        : L"Enable the helper to start it at sign-in and route Windows audio through VB-CABLE.");
    CheckDlgButton(window, IDC_KEEP_ACTIVE, keepActive ? BST_CHECKED : BST_UNCHECKED);
    EnableWindow(GetDlgItem(window, IDC_KEEP_ACTIVE), active);
}
