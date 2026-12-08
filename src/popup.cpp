#include "popup.h"

#include <dwmapi.h>

#include <algorithm>

namespace {
constexpr wchar_t kClass[] = L"PodBridgePopup";
constexpr UINT_PTR kHideTimer = 1;
constexpr UINT kVisibleMs = 6000;
constexpr int kWidth = 340, kHeight = 150;

void DrawTextAt(HDC dc, const std::wstring& s, RECT r, HFONT f, COLORREF c, UINT fmt) {
    SelectObject(dc, f);
    SetTextColor(dc, c);
    DrawTextW(dc, s.c_str(), static_cast<int>(s.size()), &r, fmt | DT_NOPREFIX | DT_SINGLELINE);
}

HFONT MakeFont(int px, int weight) {
    return CreateFontW(-px, 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                       CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
}
}  // namespace

bool Popup::Create(HINSTANCE inst, std::function<void()> onClick) {
    onClick_ = std::move(onClick);
    WNDCLASSEXW wc{sizeof(wc)};
    wc.lpfnWndProc = WndProc;
    wc.hInstance = inst;
    wc.hCursor = LoadCursorW(nullptr, IDC_HAND);
    wc.lpszClassName = kClass;
    RegisterClassExW(&wc);
    hwnd_ = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE, kClass, L"PodBridge", WS_POPUP, 0,
                            0, kWidth, kHeight, nullptr, nullptr, inst, this);
    if (!hwnd_) return false;
    // Windows 11 rounded corners; harmless no-op on Windows 10.
    DWORD corner = 2;  // DWMWCP_ROUND
    DwmSetWindowAttribute(hwnd_, 33 /*DWMWA_WINDOW_CORNER_PREFERENCE*/, &corner, sizeof(corner));
    BOOL dark = TRUE;
    DwmSetWindowAttribute(hwnd_, 20 /*DWMWA_USE_IMMERSIVE_DARK_MODE*/, &dark, sizeof(dark));
    return true;
}

void Popup::Show(const PopupView& view) {
    view_ = view;
    // Bottom-right of the monitor that holds the taskbar / primary work area.
    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    POINT pt{work.right - 1, work.bottom - 1};
    HMONITOR mon = MonitorFromPoint(pt, MONITOR_DEFAULTTOPRIMARY);
    UINT dpiX = 96, dpiY = 96;
    using GetDpiForMonitorFn = HRESULT(WINAPI*)(HMONITOR, int, UINT*, UINT*);
    if (HMODULE shcore = LoadLibraryW(L"shcore.dll")) {
        if (auto fn = reinterpret_cast<GetDpiForMonitorFn>(GetProcAddress(shcore, "GetDpiForMonitor")))
            fn(mon, 0, &dpiX, &dpiY);
        FreeLibrary(shcore);
    }
    dpi_ = dpiX;
    const int w = S(kWidth), h = S(kHeight), margin = S(12);
    SetWindowPos(hwnd_, HWND_TOPMOST, work.right - w - margin, work.bottom - h - margin, w, h,
                 SWP_NOACTIVATE | SWP_SHOWWINDOW);
    // Rounded region fallback for Windows 10.
    HRGN rgn = CreateRoundRectRgn(0, 0, w + 1, h + 1, S(16), S(16));
    SetWindowRgn(hwnd_, rgn, TRUE);
    InvalidateRect(hwnd_, nullptr, FALSE);
    SetTimer(hwnd_, kHideTimer, kVisibleMs, nullptr);
}

void Popup::Update(const PopupView& view) {
    view_ = view;
    if (IsVisible()) InvalidateRect(hwnd_, nullptr, FALSE);
}

void Popup::Hide() {
    KillTimer(hwnd_, kHideTimer);
    ShowWindow(hwnd_, SW_HIDE);
}

bool Popup::IsVisible() const { return hwnd_ && IsWindowVisible(hwnd_); }

void Popup::Paint(HDC dc, const RECT& rc) {
    const COLORREF bg = RGB(28, 28, 30), fg = RGB(245, 245, 247), dim = RGB(152, 152, 157);
    HBRUSH bgBrush = CreateSolidBrush(bg);
    FillRect(dc, &rc, bgBrush);
    DeleteObject(bgBrush);
    SetBkMode(dc, TRANSPARENT);

    HFONT title = MakeFont(S(18), FW_SEMIBOLD), smallFont = MakeFont(S(12), FW_NORMAL),
          valueFont = MakeFont(S(14), FW_SEMIBOLD);
    HGDIOBJ oldFont = SelectObject(dc, title);

    DrawTextAt(dc, view_.title, {S(18), S(14), rc.right - S(18), S(40)}, title, fg, DT_LEFT | DT_END_ELLIPSIS);
    DrawTextAt(dc, view_.subtitle, {S(18), S(40), rc.right - S(18), S(60)}, smallFont, dim, DT_LEFT | DT_END_ELLIPSIS);

    struct Item {
        const wchar_t* label;
        std::optional<int> pct;
        bool charging;
    };
    Item items[3] = {{L"Left", view_.left, view_.leftCharging},
                     {L"Right", view_.right, view_.rightCharging},
                     {L"Case", view_.caseBattery, view_.caseCharging}};
    int count = 3;
    if (view_.singleUnit) {
        items[0] = {L"Battery", view_.left ? view_.left : view_.right, view_.leftCharging || view_.rightCharging};
        count = 1;
    }

    const int colW = (rc.right - S(36)) / count;
    for (int i = 0; i < count; ++i) {
        const int x = S(18) + i * colW;
        const int cx = x + colW / 2;
        DrawTextAt(dc, items[i].label, {x, S(70), x + colW, S(88)}, smallFont, dim, DT_CENTER);

        // Battery outline.
        const int bw = S(46), bh = S(20), bx = cx - bw / 2, by = S(92);
        HPEN pen = CreatePen(PS_SOLID, std::max(1, S(1)), dim);
        HGDIOBJ oldPen = SelectObject(dc, pen);
        HGDIOBJ oldBrush = SelectObject(dc, GetStockObject(NULL_BRUSH));
        RoundRect(dc, bx, by, bx + bw, by + bh, S(6), S(6));
        RECT nub{bx + bw + S(1), by + bh / 3, bx + bw + S(4), by + bh - bh / 3};
        HBRUSH dimBrush = CreateSolidBrush(dim);
        FillRect(dc, &nub, dimBrush);
        DeleteObject(dimBrush);
        if (items[i].pct) {
            const int p = *items[i].pct;
            const COLORREF fill = items[i].charging ? RGB(48, 209, 88) : (p <= 20 ? RGB(255, 69, 58) : fg);
            RECT f{bx + S(3), by + S(3), bx + S(3) + (bw - S(6)) * std::max(p, 5) / 100, by + bh - S(3)};
            HBRUSH fb = CreateSolidBrush(fill);
            FillRect(dc, &f, fb);
            DeleteObject(fb);
        }
        SelectObject(dc, oldBrush);
        SelectObject(dc, oldPen);
        DeleteObject(pen);

        std::wstring text = items[i].pct ? std::to_wstring(*items[i].pct) + L"%" : L"--";
        if (items[i].charging) text = L"⚡ " + text;
        DrawTextAt(dc, text, {x, S(116), x + colW, S(138)}, valueFont, fg, DT_CENTER);
    }

    SelectObject(dc, oldFont);
    DeleteObject(title);
    DeleteObject(smallFont);
    DeleteObject(valueFont);
}

LRESULT CALLBACK Popup::WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    auto* self = reinterpret_cast<Popup*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
        case WM_NCCREATE: {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
            break;
        }
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(hwnd, &ps);
            RECT rc;
            GetClientRect(hwnd, &rc);
            // Double buffer to avoid flicker while battery values update.
            HDC mem = CreateCompatibleDC(dc);
            HBITMAP bmp = CreateCompatibleBitmap(dc, rc.right, rc.bottom);
            HGDIOBJ old = SelectObject(mem, bmp);
            if (self) self->Paint(mem, rc);
            BitBlt(dc, 0, 0, rc.right, rc.bottom, mem, 0, 0, SRCCOPY);
            SelectObject(mem, old);
            DeleteObject(bmp);
            DeleteDC(mem);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_MOUSEACTIVATE:
            return MA_NOACTIVATE;
        case WM_MOUSEMOVE:
            // Keep the card open while the mouse is over it.
            if (self && !self->tracking_) {
                TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd, 0};
                TrackMouseEvent(&tme);
                self->tracking_ = true;
                KillTimer(hwnd, kHideTimer);
            }
            return 0;
        case WM_MOUSELEAVE:
            if (self) self->tracking_ = false;
            SetTimer(hwnd, kHideTimer, 2500, nullptr);
            return 0;
        case WM_LBUTTONUP:
            if (self) {
                self->Hide();
                if (self->onClick_) self->onClick_();
            }
            return 0;
        case WM_RBUTTONUP:
            if (self) self->Hide();
            return 0;
        case WM_TIMER:
            if (wp == kHideTimer && self) self->Hide();
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}
