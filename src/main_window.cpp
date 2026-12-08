#include "main_window.h"

#include <commctrl.h>
#include <dwmapi.h>
#include <gdiplus.h>
#include <shellapi.h>
#include <windowsx.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <sstream>

#include "../res/resource.h"
#include "i18n.h"
#include "rdpclip.h"
#include "system_info.h"
#include "windows_update.h"

#ifndef WM_DPICHANGED
#define WM_DPICHANGED 0x02E0
#endif

namespace wqt {
namespace {

constexpr int kBaseWidth = 580;
constexpr int kBaseHeight = 564;
constexpr UINT_PTR kAutoRefreshTimerId = 1001;
constexpr UINT kAutoRefreshIntervalMs = 15000;

// Fluent Dark Slate color palette
constexpr COLORREF kColBg = RGB(15, 23, 42);            // #0F172A
constexpr COLORREF kColHeaderBg = RGB(17, 24, 39);      // #111827
constexpr COLORREF kColCardBg = RGB(30, 41, 59);        // #1E293B
constexpr COLORREF kColCardBorder = RGB(51, 65, 85);    // #334155
constexpr COLORREF kColRecessedBg = RGB(11, 17, 32);    // #0B1120
constexpr COLORREF kColTextPrimary = RGB(248, 250, 252);// #F8FAFC
constexpr COLORREF kColTextSecondary = RGB(148, 163, 184);// #94A3B8
constexpr COLORREF kColTextDetail = RGB(203, 213, 225); // #CBD5E1

struct WorkerStartArg {
    HWND hwnd;
    WorkerTaskType taskType;
};

template <size_t N>
void CopyWideStr(wchar_t (&dst)[N], const wchar_t* src) {
    if (!src || N == 0) {
        return;
    }
    size_t i = 0;
    for (; i + 1 < N && src[i] != L'\0'; ++i) {
        dst[i] = src[i];
    }
    dst[i] = L'\0';
}

Gdiplus::Color ToGdip(COLORREF c, BYTE alpha = 255) {
    return Gdiplus::Color(alpha, GetRValue(c), GetGValue(c), GetBValue(c));
}

void AddRoundedRectPath(Gdiplus::GraphicsPath& path, float x, float y, float w, float h, float r) {
    float d = r * 2.0f;
    if (d > w) d = w;
    if (d > h) d = h;
    path.AddArc(x, y, d, d, 180.0f, 90.0f);
    path.AddArc(x + w - d, y, d, d, 270.0f, 90.0f);
    path.AddArc(x + w - d, y + h - d, d, d, 0.0f, 90.0f);
    path.AddArc(x, y + h - d, d, d, 90.0f, 90.0f);
    path.CloseFigure();
}

void FillAndStrokeRoundedRect(
    Gdiplus::Graphics& g,
    const RECT& rc,
    float radius,
    Gdiplus::Color fill,
    Gdiplus::Color border,
    float borderWidth = 1.0f) {
    Gdiplus::GraphicsPath path;
    float x = static_cast<float>(rc.left) + 0.5f;
    float y = static_cast<float>(rc.top) + 0.5f;
    float w = static_cast<float>(rc.right - rc.left) - 1.0f;
    float h = static_cast<float>(rc.bottom - rc.top) - 1.0f;
    if (w <= 1.0f || h <= 1.0f) {
        return;
    }
    AddRoundedRectPath(path, x, y, w, h, radius);
    Gdiplus::SolidBrush brush(fill);
    g.FillPath(&brush, &path);
    if (border.GetAlpha() > 0 && borderWidth > 0.0f) {
        Gdiplus::Pen pen(border, borderWidth);
        g.DrawPath(&pen, &path);
    }
}

void DrawShieldGlyph(Gdiplus::Graphics& g, float x, float y, float size, Gdiplus::Color color) {
    Gdiplus::PointF pts[6] = {
        {x + size * 0.50f, y + size * 0.12f},
        {x + size * 0.84f, y + size * 0.24f},
        {x + size * 0.80f, y + size * 0.60f},
        {x + size * 0.50f, y + size * 0.88f},
        {x + size * 0.20f, y + size * 0.60f},
        {x + size * 0.16f, y + size * 0.24f},
    };
    Gdiplus::Pen pen(color, (std::max)(1.5f, size * 0.09f));
    pen.SetLineJoin(Gdiplus::LineJoinRound);
    g.DrawPolygon(&pen, pts, 6);

    // Subtle slash or check inside shield
    Gdiplus::Pen innerPen(color, (std::max)(1.4f, size * 0.085f));
    innerPen.SetStartCap(Gdiplus::LineCapRound);
    innerPen.SetEndCap(Gdiplus::LineCapRound);
    g.DrawLine(&innerPen, x + size * 0.36f, y + size * 0.50f, x + size * 0.64f, y + size * 0.50f);
}

void DrawClipboardGlyph(Gdiplus::Graphics& g, float x, float y, float size, Gdiplus::Color color) {
    Gdiplus::Pen pen(color, (std::max)(1.5f, size * 0.085f));
    pen.SetLineJoin(Gdiplus::LineJoinRound);
    pen.SetStartCap(Gdiplus::LineCapRound);
    pen.SetEndCap(Gdiplus::LineCapRound);

    // Clipboard board outline
    Gdiplus::GraphicsPath board;
    AddRoundedRectPath(
        board,
        x + size * 0.22f,
        y + size * 0.22f,
        size * 0.56f,
        size * 0.64f,
        size * 0.10f);
    g.DrawPath(&pen, &board);

    // Top clip tab
    Gdiplus::GraphicsPath clip;
    AddRoundedRectPath(
        clip,
        x + size * 0.36f,
        y + size * 0.13f,
        size * 0.28f,
        size * 0.15f,
        size * 0.05f);
    Gdiplus::SolidBrush fillBg(Gdiplus::Color(255, 8, 51, 68));
    g.FillPath(&fillBg, &clip);
    g.DrawPath(&pen, &clip);

    // Two content lines inside clipboard
    g.DrawLine(&pen, x + size * 0.35f, y + size * 0.48f, x + size * 0.65f, y + size * 0.48f);
    g.DrawLine(&pen, x + size * 0.35f, y + size * 0.65f, x + size * 0.56f, y + size * 0.65f);
}

int CALLBACK EnumFontCheckProc(
    const LOGFONTW* /*lpelfe*/,
    const TEXTMETRICW* /*lpntme*/,
    DWORD /*FontType*/,
    LPARAM lParam) {
    *reinterpret_cast<bool*>(lParam) = true;
    return 0;
}

bool FontExists(HDC hdc, const wchar_t* faceName) {
    LOGFONTW lf{};
    lf.lfCharSet = DEFAULT_CHARSET;
    CopyWideStr(lf.lfFaceName, faceName);
    bool found = false;
    EnumFontFamiliesExW(hdc, &lf, EnumFontCheckProc, reinterpret_cast<LPARAM>(&found), 0);
    return found;
}

std::wstring ChooseBestUiFont(HWND hwnd) {
    HDC hdc = GetDC(hwnd);
    if (!hdc) {
        return L"Malgun Gothic";
    }
    const wchar_t* candidates[] = {
        L"Malgun Gothic",
        L"Noto Sans CJK KR",
        L"Segoe UI",
        L"Tahoma",
    };
    std::wstring chosen = L"Segoe UI";
    for (const wchar_t* name : candidates) {
        if (FontExists(hdc, name)) {
            chosen = name;
            break;
        }
    }
    ReleaseDC(hwnd, hdc);
    return chosen;
}

UINT QueryWindowDpi(HWND hwnd) {
    using GetDpiForWindowFn = UINT(WINAPI*)(HWND);
    HMODULE hUser = GetModuleHandleW(L"user32.dll");
    if (hUser) {
        auto fn = reinterpret_cast<GetDpiForWindowFn>(
            reinterpret_cast<void*>(GetProcAddress(hUser, "GetDpiForWindow")));
        if (fn) {
            UINT d = fn(hwnd);
            if (d >= 96) {
                return d;
            }
        }
    }
    HDC hdc = GetDC(hwnd);
    UINT dpi = 96;
    if (hdc) {
        dpi = static_cast<UINT>(GetDeviceCaps(hdc, LOGPIXELSX));
        ReleaseDC(hwnd, hdc);
    }
    return dpi >= 96 ? dpi : 96;
}

std::wstring FormatTimestamp() {
    SYSTEMTIME st{};
    GetLocalTime(&st);
    wchar_t buf[32]{};
    swprintf(buf, 32, L"%02u:%02u:%02u", st.wHour, st.wMinute, st.wSecond);
    return buf;
}

void DrawStatusPill(
    HDC hdc,
    Gdiplus::Graphics& g,
    HFONT font,
    int rightX,
    int topY,
    int height,
    const std::wstring& text,
    COLORREF bg,
    COLORREF border,
    COLORREF dot,
    COLORREF textColor,
    int scalePadX,
    int dotSize) {
    HFONT oldFont = static_cast<HFONT>(SelectObject(hdc, font));
    SIZE sz{};
    GetTextExtentPoint32W(hdc, text.c_str(), static_cast<int>(text.size()), &sz);

    const int gap = (std::max)(5, dotSize);
    const int pillW = scalePadX * 2 + dotSize + gap + sz.cx;
    RECT pillRc{rightX - pillW, topY, rightX, topY + height};

    FillAndStrokeRoundedRect(
        g,
        pillRc,
        static_cast<float>(height) * 0.5f,
        ToGdip(bg),
        ToGdip(border),
        1.0f);

    // Indicator dot
    Gdiplus::SolidBrush dotBrush(ToGdip(dot));
    float dotX = static_cast<float>(pillRc.left + scalePadX);
    float dotY = static_cast<float>(pillRc.top) + (static_cast<float>(height) - static_cast<float>(dotSize)) * 0.5f;
    g.FillEllipse(&dotBrush, dotX, dotY, static_cast<float>(dotSize), static_cast<float>(dotSize));

    // Pill label
    RECT textRc = pillRc;
    textRc.left = pillRc.left + scalePadX + dotSize + gap;
    textRc.right = pillRc.right - scalePadX + 2;
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, textColor);
    DrawTextW(hdc, text.c_str(), static_cast<int>(text.size()), &textRc,
              DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    SelectObject(hdc, oldFont);
}

}  // namespace

MainWindow::MainWindow(HINSTANCE hInstance)
    : hInstance_(hInstance) {
    statusFooterKo_ = L"초기 상태를 불러오는 중...";
    statusFooterEn_ = L"Loading system status...";
}

MainWindow::~MainWindow() {
    DestroyFonts();
    if (logBgBrush_) {
        DeleteObject(logBgBrush_);
        logBgBrush_ = nullptr;
    }
    if (appIconLarge_) {
        DestroyIcon(appIconLarge_);
        appIconLarge_ = nullptr;
    }
    if (appIconSmall_) {
        DestroyIcon(appIconSmall_);
        appIconSmall_ = nullptr;
    }
}

int MainWindow::S(int logicalPx) const {
    return MulDiv(logicalPx, static_cast<int>(dpi_), 96);
}

bool MainWindow::Create() {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = &MainWindow::StaticWndProc;
    wc.hInstance = hInstance_;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;
    wc.lpszClassName = kWindowClassName;
    wc.hIcon = static_cast<HICON>(LoadImageW(
        hInstance_, MAKEINTRESOURCEW(IDI_APP_ICON), IMAGE_ICON, 32, 32, LR_DEFAULTCOLOR));
    wc.hIconSm = static_cast<HICON>(LoadImageW(
        hInstance_, MAKEINTRESOURCEW(IDI_APP_ICON), IMAGE_ICON, 16, 16, LR_DEFAULTCOLOR));

    appIconLarge_ = wc.hIcon;
    appIconSmall_ = wc.hIconSm;

    RegisterClassExW(&wc);

    const DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    const DWORD exStyle = WS_EX_APPWINDOW;

    RECT rc{0, 0, kBaseWidth, kBaseHeight};
    AdjustWindowRectEx(&rc, style, FALSE, exStyle);

    const int winW = rc.right - rc.left;
    const int winH = rc.bottom - rc.top;
    const int screenW = GetSystemMetrics(SM_CXSCREEN);
    const int screenH = GetSystemMetrics(SM_CYSCREEN);
    const int posX = (std::max)(0, (screenW - winW) / 2);
    const int posY = (std::max)(0, (screenH - winH) / 2);

    const auto& str = GetStrings(lang_);
    hwnd_ = CreateWindowExW(
        exStyle,
        kWindowClassName,
        str.windowTitle,
        style,
        posX,
        posY,
        winW,
        winH,
        nullptr,
        nullptr,
        hInstance_,
        this);

    return hwnd_ != nullptr;
}

void MainWindow::Show(int nCmdShow) {
    if (hwnd_) {
        ShowWindow(hwnd_, nCmdShow);
        UpdateWindow(hwnd_);
    }
}

LRESULT CALLBACK MainWindow::StaticWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    MainWindow* self = nullptr;
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        self = reinterpret_cast<MainWindow*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->hwnd_ = hwnd;
    } else {
        self = reinterpret_cast<MainWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }

    if (self) {
        return self->HandleMessage(msg, wParam, lParam);
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT MainWindow::HandleMessage(UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_CREATE:
            OnCreate();
            return 0;

        case WM_DESTROY:
            OnDestroy();
            return 0;

        case WM_ERASEBKGND:
            return 1;

        case WM_PAINT:
            OnPaint();
            return 0;

        case WM_MOUSEMOVE:
            OnMouseMove(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
            return 0;

        case WM_MOUSELEAVE:
            OnMouseLeave();
            return 0;

        case WM_LBUTTONDOWN:
            OnLButtonDown(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
            return 0;

        case WM_LBUTTONUP:
            OnLButtonUp(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
            return 0;

        case WM_SETCURSOR:
            if (LOWORD(lParam) == HTCLIENT) {
                POINT pt{};
                GetCursorPos(&pt);
                ScreenToClient(hwnd_, &pt);
                ButtonId hit = HitTestButton(pt.x, pt.y);
                int idx = FindButtonIndex(hit);
                if (idx >= 0 && buttons_[idx].enabled) {
                    SetCursor(LoadCursorW(nullptr, IDC_HAND));
                    return TRUE;
                }
            }
            break;

        case WM_KEYDOWN:
            OnKeyDown(wParam);
            return 0;

        case WM_CTLCOLORSTATIC:
        case WM_CTLCOLOREDIT: {
            HWND ctrl = reinterpret_cast<HWND>(lParam);
            if (ctrl == logEdit_) {
                HDC hdc = reinterpret_cast<HDC>(wParam);
                SetTextColor(hdc, kColTextDetail);
                SetBkColor(hdc, kColRecessedBg);
                return reinterpret_cast<LRESULT>(logBgBrush_);
            }
            break;
        }

        case WM_DPICHANGED:
            OnDpiChanged(HIWORD(wParam), reinterpret_cast<const RECT*>(lParam));
            return 0;

        case WM_TIMER:
            if (wParam == kAutoRefreshTimerId && !isBusy_ && IsWindowVisible(hwnd_)) {
                StartWorkerTask(WorkerTaskType::RefreshOnly);
            }
            return 0;

        case WM_COMMAND:
            OnCommand(wParam);
            return 0;

        case WM_APP_TRAY:
            OnTrayCallback(lParam);
            return 0;

        case WM_APP_WORKER_DONE:
            OnWorkerDone(reinterpret_cast<WorkerResultPayload*>(lParam));
            return 0;

        case WM_APP_ACTIVATE:
            RestoreFromTray();
            return 0;

        default:
            break;
    }

    return DefWindowProcW(hwnd_, msg, wParam, lParam);
}

void MainWindow::OnCreate() {
    dpi_ = QueryWindowDpi(hwnd_);
    isAdmin_ = IsRunningAsAdmin();
    fontFamily_ = ChooseBestUiFont(hwnd_);
    logBgBrush_ = CreateSolidBrush(kColRecessedBg);

    ApplyDarkTitleBar();
    InitFonts();

    // Resize window cleanly for actual DPI
    const DWORD style = static_cast<DWORD>(GetWindowLongPtrW(hwnd_, GWL_STYLE));
    const DWORD exStyle = static_cast<DWORD>(GetWindowLongPtrW(hwnd_, GWL_EXSTYLE));
    RECT rc{0, 0, S(kBaseWidth), S(kBaseHeight)};
    AdjustWindowRectEx(&rc, style, FALSE, exStyle);
    const int winW = rc.right - rc.left;
    const int winH = rc.bottom - rc.top;
    const int screenW = GetSystemMetrics(SM_CXSCREEN);
    const int screenH = GetSystemMetrics(SM_CYSCREEN);
    SetWindowPos(
        hwnd_,
        nullptr,
        (std::max)(0, (screenW - winW) / 2),
        (std::max)(0, (screenH - winH) / 2),
        winW,
        winH,
        SWP_NOZORDER | SWP_NOACTIVATE);

    logEdit_ = CreateWindowExW(
        0,
        L"EDIT",
        L"",
        WS_CHILD | WS_VISIBLE | WS_VSCROLL | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL,
        0, 0, 100, 60,
        hwnd_,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDC_LOG_EDIT)),
        hInstance_,
        nullptr);
    if (logEdit_) {
        SendMessageW(logEdit_, WM_SETFONT, reinterpret_cast<WPARAM>(fontLog_), TRUE);
        SendMessageW(logEdit_, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN, MAKELPARAM(6, 6));

        // Enable native dark scrollbar on Windows 10 1903+ / Windows 11 when available
        using SetWindowThemeFn = HRESULT(WINAPI*)(HWND, LPCWSTR, LPCWSTR);
        HMODULE hUx = LoadLibraryW(L"uxtheme.dll");
        if (hUx) {
            auto setTheme = reinterpret_cast<SetWindowThemeFn>(
                reinterpret_cast<void*>(GetProcAddress(hUx, "SetWindowTheme")));
            if (setTheme) {
                setTheme(logEdit_, L"DarkMode_Explorer", nullptr);
            }
            FreeLibrary(hUx);
        }
    }

    UpdateLayout();
    RebuildButtons();

    AppendLogLine(
        lang_ == Lang::Ko
            ? L"WinQuickTools 시작됨. 현재 시스템 상태를 확인합니다..."
            : L"WinQuickTools started. Querying current system status...");

    SetTimer(hwnd_, kAutoRefreshTimerId, kAutoRefreshIntervalMs, nullptr);
    StartWorkerTask(WorkerTaskType::RefreshOnly);
}

void MainWindow::OnDestroy() {
    KillTimer(hwnd_, kAutoRefreshTimerId);
    RemoveTrayIcon();

    if (workerThread_) {
        WaitForSingleObject(workerThread_, 3000);
        CloseHandle(workerThread_);
        workerThread_ = nullptr;
    }

    // Drain any queued worker payloads to avoid leaks
    MSG msg{};
    while (PeekMessageW(&msg, hwnd_, WM_APP_WORKER_DONE, WM_APP_WORKER_DONE, PM_REMOVE)) {
        delete reinterpret_cast<WorkerResultPayload*>(msg.lParam);
    }

    PostQuitMessage(0);
}

void MainWindow::ApplyDarkTitleBar() {
    using DwmSetWindowAttributeFn = HRESULT(WINAPI*)(HWND, DWORD, LPCVOID, DWORD);
    HMODULE hDwm = LoadLibraryW(L"dwmapi.dll");
    if (!hDwm) {
        return;
    }
    auto fn = reinterpret_cast<DwmSetWindowAttributeFn>(
        reinterpret_cast<void*>(GetProcAddress(hDwm, "DwmSetWindowAttribute")));
    if (fn) {
        BOOL dark = TRUE;
        // DWMWA_USE_IMMERSIVE_DARK_MODE (20 on Win10 2004+/Win11, 19 on earlier Win10)
        if (FAILED(fn(hwnd_, 20, &dark, sizeof(dark)))) {
            fn(hwnd_, 19, &dark, sizeof(dark));
        }
        // DWMWA_CAPTION_COLOR (35 on Win11)
        COLORREF captionCol = kColHeaderBg;
        fn(hwnd_, 35, &captionCol, sizeof(captionCol));
    }
    FreeLibrary(hDwm);
}

void MainWindow::InitFonts() {
    DestroyFonts();
    auto makeFont = [&](int pt, int weight, bool mono = false) -> HFONT {
        const wchar_t* face = mono ? fontFamily_.c_str() : fontFamily_.c_str();
        int height = -MulDiv(pt, static_cast<int>(dpi_), 72);
        return CreateFontW(
            height, 0, 0, 0, weight, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
            CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, face);
    };

    fontTitle_ = makeFont(13, FW_BOLD);
    fontSubtitle_ = makeFont(8, FW_NORMAL);
    fontCardTitle_ = makeFont(11, FW_BOLD);
    fontBody_ = makeFont(8, FW_NORMAL);
    fontDetail_ = makeFont(8, FW_NORMAL);
    fontButton_ = makeFont(9, FW_SEMIBOLD);
    fontBadge_ = makeFont(8, FW_SEMIBOLD);
    fontLog_ = makeFont(8, FW_NORMAL, true);

    if (logEdit_) {
        SendMessageW(logEdit_, WM_SETFONT, reinterpret_cast<WPARAM>(fontLog_), TRUE);
    }
}

void MainWindow::DestroyFonts() {
    auto killFont = [](HFONT& f) {
        if (f) {
            DeleteObject(f);
            f = nullptr;
        }
    };
    killFont(fontTitle_);
    killFont(fontSubtitle_);
    killFont(fontCardTitle_);
    killFont(fontBody_);
    killFont(fontDetail_);
    killFont(fontButton_);
    killFont(fontBadge_);
    killFont(fontLog_);
}

void MainWindow::UpdateLayout() {
    if (logEdit_) {
        MoveWindow(
            logEdit_,
            S(30),
            S(438),
            S(520),
            S(70),
            TRUE);
    }
}

void MainWindow::RebuildButtons() {
    const auto& str = GetStrings(lang_);
    buttons_.clear();

    auto addBtn = [&](ButtonId id, ButtonStyle style, int x, int y, int w, int h,
                      const wchar_t* label, bool enabled = true, bool visible = true) {
        UiButton b;
        b.id = id;
        b.style = style;
        b.rect = RECT{S(x), S(y), S(x + w), S(y + h)};
        b.label = label;
        b.enabled = enabled;
        b.visible = visible;
        buttons_.push_back(std::move(b));
    };

    // Header right controls
    addBtn(ButtonId::LangToggle, ButtonStyle::SecondarySlate, 504, 20, 56, 28, str.btnLang, true, true);
    addBtn(ButtonId::Refresh, ButtonStyle::SecondarySlate, 424, 20, 72, 28, str.btnRefresh, !isBusy_, true);
    if (!isAdmin_) {
        addBtn(ButtonId::Elevate, ButtonStyle::WarningPill, 334, 20, 82, 28, str.btnElevate, !isBusy_, true);
    }

    // Card 1: Windows Update buttons
    addBtn(ButtonId::WuDisable, ButtonStyle::PrimaryBlue, 36, 186, 248, 34, str.btnWuDisable, !isBusy_, true);
    addBtn(ButtonId::WuEnable, ButtonStyle::SecondarySlate, 296, 186, 248, 34, str.btnWuEnable, !isBusy_, true);

    // Card 2: RDP Clipboard buttons
    addBtn(ButtonId::RdpRestart, ButtonStyle::PrimaryTeal, 36, 346, 318, 34, str.btnRdpRestart, !isBusy_, true);
    addBtn(ButtonId::ClipClear, ButtonStyle::SecondarySlate, 366, 346, 178, 34, str.btnClipClear, !isBusy_, true);

    // Card 3: Log controls
    addBtn(ButtonId::LogCopy, ButtonStyle::GhostSmall, 444, 412, 48, 20, str.btnCopyLog, true, true);
    addBtn(ButtonId::LogClear, ButtonStyle::GhostSmall, 498, 412, 50, 20, str.btnClearLog, true, true);

    // Footer: Hide to tray
    addBtn(ButtonId::HideToTray, ButtonStyle::GhostSmall, 456, 530, 104, 24, str.btnTray, true, true);
}

ButtonId MainWindow::HitTestButton(int x, int y) const {
    POINT pt{x, y};
    for (const auto& b : buttons_) {
        if (b.visible && PtInRect(&b.rect, pt)) {
            return b.id;
        }
    }
    return ButtonId::None;
}

int MainWindow::FindButtonIndex(ButtonId id) const {
    if (id == ButtonId::None) {
        return -1;
    }
    for (size_t i = 0; i < buttons_.size(); ++i) {
        if (buttons_[i].id == id) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

void MainWindow::OnPaint() {
    PAINTSTRUCT ps{};
    HDC screenDc = BeginPaint(hwnd_, &ps);

    RECT clientRc{};
    GetClientRect(hwnd_, &clientRc);
    const int cw = clientRc.right - clientRc.left;
    const int ch = clientRc.bottom - clientRc.top;

    // Double-buffered offscreen bitmap for flicker-free rendering
    HDC memDc = CreateCompatibleDC(screenDc);
    HBITMAP memBmp = CreateCompatibleBitmap(screenDc, cw, ch);
    HBITMAP oldBmp = static_cast<HBITMAP>(SelectObject(memDc, memBmp));

    // Fill main background
    HBRUSH bgBrush = CreateSolidBrush(kColBg);
    FillRect(memDc, &clientRc, bgBrush);
    DeleteObject(bgBrush);

    // Header band
    RECT headerRc{0, 0, cw, S(68)};
    HBRUSH hdrBrush = CreateSolidBrush(kColHeaderBg);
    FillRect(memDc, &headerRc, hdrBrush);
    DeleteObject(hdrBrush);

    // Header bottom divider
    RECT hdrLine{0, S(68), cw, S(69)};
    HBRUSH divBrush = CreateSolidBrush(RGB(30, 41, 59));
    FillRect(memDc, &hdrLine, divBrush);
    DeleteObject(divBrush);

    const auto& str = GetStrings(lang_);

    {
        Gdiplus::Graphics g(memDc);
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);

        // App icon in header
        if (appIconLarge_) {
            DrawIconEx(memDc, S(20), S(18), appIconLarge_, S(32), S(32), 0, nullptr, DI_NORMAL);
        }

        // Header title & subtitle
        SetBkMode(memDc, TRANSPARENT);
        HFONT oldFont = static_cast<HFONT>(SelectObject(memDc, fontTitle_));
        SetTextColor(memDc, kColTextPrimary);
        RECT titleRc{S(62), S(14), S(330), S(38)};
        DrawTextW(memDc, L"WinQuickTools", -1, &titleRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

        SelectObject(memDc, fontSubtitle_);
        SetTextColor(memDc, kColTextSecondary);
        RECT subRc{S(62), S(39), S(340), S(56)};
        DrawTextW(memDc, str.appSubtitle, -1, &subRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

        // Admin status pill (only drawn as non-interactive pill when admin; when non-admin it's an Elevate button)
        if (isAdmin_) {
            DrawStatusPill(
                memDc,
                g,
                fontBadge_,
                S(416),
                S(22),
                S(24),
                str.badgeAdmin,
                RGB(6, 78, 59),
                RGB(5, 150, 105),
                RGB(52, 211, 153),
                RGB(110, 231, 183),
                S(9),
                S(6));
        }

        // ============================================================
        // Card 1: Windows Update Control
        // ============================================================
        RECT card1{S(20), S(84), S(560), S(232)};
        FillAndStrokeRoundedRect(g, card1, static_cast<float>(S(12)), ToGdip(kColCardBg), ToGdip(kColCardBorder));

        // Shield badge icon
        RECT icon1{S(36), S(98), S(64), S(126)};
        FillAndStrokeRoundedRect(
            g, icon1, static_cast<float>(S(8)),
            Gdiplus::Color(255, 23, 37, 84),
            Gdiplus::Color(255, 37, 99, 235));
        DrawShieldGlyph(
            g,
            static_cast<float>(icon1.left + S(3)),
            static_cast<float>(icon1.top + S(3)),
            static_cast<float>(S(22)),
            Gdiplus::Color(255, 96, 165, 250));

        SelectObject(memDc, fontCardTitle_);
        SetTextColor(memDc, kColTextPrimary);
        RECT c1Title{S(74), S(100), S(390), S(124)};
        DrawTextW(memDc, str.wuTitle, -1, &c1Title, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

        // Windows Update status pill
        const wchar_t* wuBadgeText = str.wuStatusUnknown;
        COLORREF wuBg = RGB(30, 41, 59);
        COLORREF wuBorder = RGB(71, 85, 105);
        COLORREF wuDot = RGB(148, 163, 184);
        COLORREF wuTxt = RGB(203, 213, 225);
        switch (wuStatus_.overall) {
            case UpdateOverallState::Disabled:
                wuBadgeText = str.wuStatusDisabled;
                wuBg = RGB(6, 78, 59);
                wuBorder = RGB(5, 150, 105);
                wuDot = RGB(52, 211, 153);
                wuTxt = RGB(110, 231, 183);
                break;
            case UpdateOverallState::Partial:
                wuBadgeText = str.wuStatusPartial;
                wuBg = RGB(69, 26, 3);
                wuBorder = RGB(217, 119, 6);
                wuDot = RGB(251, 191, 36);
                wuTxt = RGB(252, 211, 77);
                break;
            case UpdateOverallState::Enabled:
                wuBadgeText = str.wuStatusEnabled;
                wuBg = RGB(30, 58, 138);
                wuBorder = RGB(59, 130, 246);
                wuDot = RGB(96, 165, 250);
                wuTxt = RGB(191, 219, 254);
                break;
            default:
                break;
        }
        DrawStatusPill(
            memDc, g, fontBadge_, S(544), S(100), S(24),
            wuBadgeText, wuBg, wuBorder, wuDot, wuTxt, S(10), S(6));

        // Card 1 description
        SelectObject(memDc, fontBody_);
        SetTextColor(memDc, kColTextSecondary);
        RECT c1Desc{S(36), S(130), S(544), S(148)};
        DrawTextW(memDc, str.wuDesc, -1, &c1Desc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

        // Card 1 live detail bar
        RECT c1DetailBox{S(36), S(152), S(544), S(178)};
        FillAndStrokeRoundedRect(
            g, c1DetailBox, static_cast<float>(S(6)),
            ToGdip(kColRecessedBg), Gdiplus::Color(255, 30, 41, 59));
        std::wstring wuDetail = FormatUpdateDetailLine(wuStatus_, lang_);
        SelectObject(memDc, fontDetail_);
        SetTextColor(memDc, kColTextDetail);
        RECT c1DetailTxt{S(46), S(152), S(536), S(178)};
        DrawTextW(memDc, wuDetail.c_str(), static_cast<int>(wuDetail.size()), &c1DetailTxt,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

        // ============================================================
        // Card 2: RDP Clipboard Control
        // ============================================================
        RECT card2{S(20), S(244), S(560), S(392)};
        FillAndStrokeRoundedRect(g, card2, static_cast<float>(S(12)), ToGdip(kColCardBg), ToGdip(kColCardBorder));

        RECT icon2{S(36), S(258), S(64), S(286)};
        FillAndStrokeRoundedRect(
            g, icon2, static_cast<float>(S(8)),
            Gdiplus::Color(255, 8, 51, 68),
            Gdiplus::Color(255, 2, 132, 199));
        DrawClipboardGlyph(
            g,
            static_cast<float>(icon2.left + S(3)),
            static_cast<float>(icon2.top + S(3)),
            static_cast<float>(S(22)),
            Gdiplus::Color(255, 56, 189, 248));

        SelectObject(memDc, fontCardTitle_);
        SetTextColor(memDc, kColTextPrimary);
        RECT c2Title{S(74), S(260), S(410), S(284)};
        DrawTextW(memDc, str.rdpTitle, -1, &c2Title, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

        const bool rdpRunning = !rdpStatus_.currentSessionPids.empty();
        DrawStatusPill(
            memDc, g, fontBadge_, S(544), S(260), S(24),
            rdpRunning ? str.rdpStatusRunning : str.rdpStatusStopped,
            rdpRunning ? RGB(6, 78, 59) : RGB(69, 10, 10),
            rdpRunning ? RGB(5, 150, 105) : RGB(220, 38, 38),
            rdpRunning ? RGB(52, 211, 153) : RGB(248, 113, 113),
            rdpRunning ? RGB(110, 231, 183) : RGB(252, 165, 165),
            S(10), S(6));

        SelectObject(memDc, fontBody_);
        SetTextColor(memDc, kColTextSecondary);
        RECT c2Desc{S(36), S(290), S(544), S(308)};
        DrawTextW(memDc, str.rdpDesc, -1, &c2Desc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

        RECT c2DetailBox{S(36), S(312), S(544), S(338)};
        FillAndStrokeRoundedRect(
            g, c2DetailBox, static_cast<float>(S(6)),
            ToGdip(kColRecessedBg), Gdiplus::Color(255, 30, 41, 59));
        std::wstring rdpDetail = FormatRdpDetailLine(rdpStatus_, lang_);
        SelectObject(memDc, fontDetail_);
        SetTextColor(memDc, kColTextDetail);
        RECT c2DetailTxt{S(46), S(312), S(536), S(338)};
        DrawTextW(memDc, rdpDetail.c_str(), static_cast<int>(rdpDetail.size()), &c2DetailTxt,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

        // ============================================================
        // Card 3: Activity Log container
        // ============================================================
        RECT card3{S(20), S(404), S(560), S(518)};
        FillAndStrokeRoundedRect(g, card3, static_cast<float>(S(12)), ToGdip(kColCardBg), ToGdip(kColCardBorder));

        SelectObject(memDc, fontBadge_);
        SetTextColor(memDc, kColTextDetail);
        RECT logHdrRc{S(34), S(412), S(260), S(432)};
        DrawTextW(memDc, str.logHeader, -1, &logHdrRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

        // Recessed frame around EDIT box
        RECT logFrame{S(29), S(437), S(551), S(509)};
        FillAndStrokeRoundedRect(
            g, logFrame, static_cast<float>(S(6)),
            ToGdip(kColRecessedBg), Gdiplus::Color(255, 51, 65, 85));

        // ============================================================
        // Custom Interactive Buttons
        // ============================================================
        for (const auto& b : buttons_) {
            if (!b.visible) {
                continue;
            }
            const bool hovered = (b.id == hoveredButton_) && b.enabled;
            const bool pressed = (b.id == pressedButton_) && b.enabled;
            const bool focused = keyboardFocusVisible_ && (b.id == focusedButton_) && b.enabled;

            COLORREF fill = RGB(51, 65, 85);
            COLORREF border = RGB(71, 85, 105);
            COLORREF txt = kColTextPrimary;
            float radius = static_cast<float>(S(7));
            HFONT btnFont = fontButton_;

            switch (b.style) {
                case ButtonStyle::PrimaryBlue:
                    if (!b.enabled) {
                        fill = RGB(30, 58, 95);
                        border = RGB(30, 58, 95);
                        txt = RGB(148, 163, 184);
                    } else if (pressed) {
                        fill = RGB(29, 78, 216);
                        border = RGB(59, 130, 246);
                    } else if (hovered) {
                        fill = RGB(59, 130, 246);
                        border = RGB(96, 165, 250);
                    } else {
                        fill = RGB(37, 99, 235);
                        border = RGB(59, 130, 246);
                    }
                    break;

                case ButtonStyle::PrimaryTeal:
                    if (!b.enabled) {
                        fill = RGB(12, 74, 110);
                        border = RGB(12, 74, 110);
                        txt = RGB(148, 163, 184);
                    } else if (pressed) {
                        fill = RGB(3, 105, 161);
                        border = RGB(14, 165, 233);
                    } else if (hovered) {
                        fill = RGB(14, 165, 233);
                        border = RGB(56, 189, 248);
                    } else {
                        fill = RGB(2, 132, 199);
                        border = RGB(14, 165, 233);
                    }
                    break;

                case ButtonStyle::SecondarySlate:
                    if (!b.enabled) {
                        fill = RGB(30, 41, 59);
                        border = RGB(51, 65, 85);
                        txt = RGB(100, 116, 139);
                    } else if (pressed) {
                        fill = RGB(30, 41, 59);
                        border = RGB(100, 116, 139);
                    } else if (hovered) {
                        fill = RGB(71, 85, 105);
                        border = RGB(100, 116, 139);
                    } else {
                        fill = RGB(51, 65, 85);
                        border = RGB(71, 85, 105);
                    }
                    break;

                case ButtonStyle::GhostSmall:
                    btnFont = fontBadge_;
                    radius = static_cast<float>(S(5));
                    if (pressed) {
                        fill = RGB(51, 65, 85);
                        border = RGB(71, 85, 105);
                    } else if (hovered) {
                        fill = RGB(51, 65, 85);
                        border = RGB(71, 85, 105);
                    } else {
                        fill = RGB(15, 23, 42);
                        border = RGB(51, 65, 85);
                    }
                    txt = kColTextDetail;
                    break;

                case ButtonStyle::WarningPill:
                    btnFont = fontBadge_;
                    radius = static_cast<float>(S(6));
                    if (pressed) {
                        fill = RGB(146, 64, 14);
                        border = RGB(245, 158, 11);
                    } else if (hovered) {
                        fill = RGB(180, 83, 9);
                        border = RGB(251, 191, 36);
                    } else {
                        fill = RGB(120, 53, 15);
                        border = RGB(217, 119, 6);
                    }
                    txt = RGB(254, 243, 199);
                    break;
            }

            if (focused) {
                border = RGB(147, 197, 253);
            }

            FillAndStrokeRoundedRect(
                g, b.rect, radius, ToGdip(fill), ToGdip(border), focused ? 1.8f : 1.0f);

            SelectObject(memDc, btnFont);
            SetTextColor(memDc, txt);
            RECT labelRc = b.rect;
            DrawTextW(memDc, b.label.c_str(), static_cast<int>(b.label.size()), &labelRc,
                      DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        }

        // ============================================================
        // Footer Status Strip
        // ============================================================
        COLORREF footDot = isBusy_
            ? RGB(251, 191, 36)
            : (lastOpSuccess_ ? RGB(52, 211, 153) : RGB(248, 113, 113));
        Gdiplus::SolidBrush fDotBrush(ToGdip(footDot));
        g.FillEllipse(
            &fDotBrush,
            static_cast<float>(S(24)),
            static_cast<float>(S(538)),
            static_cast<float>(S(8)),
            static_cast<float>(S(8)));

        SelectObject(memDc, fontBody_);
        SetTextColor(memDc, kColTextSecondary);
        const std::wstring& footText = isBusy_
            ? std::wstring(str.statusWorking)
            : (lang_ == Lang::Ko ? statusFooterKo_ : statusFooterEn_);
        RECT footRc{S(38), S(530), S(448), S(554)};
        DrawTextW(memDc, footText.c_str(), static_cast<int>(footText.size()), &footRc,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

        SelectObject(memDc, oldFont);
    }

    BitBlt(screenDc, 0, 0, cw, ch, memDc, 0, 0, SRCCOPY);
    SelectObject(memDc, oldBmp);
    DeleteObject(memBmp);
    DeleteDC(memDc);

    EndPaint(hwnd_, &ps);
}

void MainWindow::OnMouseMove(int x, int y) {
    if (!trackingMouse_) {
        TRACKMOUSEEVENT tme{};
        tme.cbSize = sizeof(tme);
        tme.dwFlags = TME_LEAVE;
        tme.hwndTrack = hwnd_;
        TrackMouseEvent(&tme);
        trackingMouse_ = true;
    }

    ButtonId hit = HitTestButton(x, y);
    if (hit != hoveredButton_) {
        hoveredButton_ = hit;
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void MainWindow::OnMouseLeave() {
    trackingMouse_ = false;
    if (hoveredButton_ != ButtonId::None || pressedButton_ != ButtonId::None) {
        hoveredButton_ = ButtonId::None;
        pressedButton_ = ButtonId::None;
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void MainWindow::OnLButtonDown(int x, int y) {
    SetFocus(hwnd_);
    keyboardFocusVisible_ = false;
    ButtonId hit = HitTestButton(x, y);
    int idx = FindButtonIndex(hit);
    if (idx >= 0 && buttons_[idx].enabled) {
        pressedButton_ = hit;
        focusedButton_ = hit;
        SetCapture(hwnd_);
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void MainWindow::OnLButtonUp(int x, int y) {
    if (GetCapture() == hwnd_) {
        ReleaseCapture();
    }
    ButtonId hit = HitTestButton(x, y);
    ButtonId wasPressed = pressedButton_;
    pressedButton_ = ButtonId::None;
    InvalidateRect(hwnd_, nullptr, FALSE);

    if (wasPressed != ButtonId::None && wasPressed == hit) {
        TriggerButton(wasPressed);
    }
}

void MainWindow::OnKeyDown(WPARAM vk) {
    if (vk == VK_F5) {
        if (!isBusy_) {
            StartWorkerTask(WorkerTaskType::RefreshOnly);
        }
        return;
    }

    if (vk == VK_TAB) {
        std::vector<ButtonId> focusable;
        for (const auto& b : buttons_) {
            if (b.visible && b.enabled) {
                focusable.push_back(b.id);
            }
        }
        if (focusable.empty()) {
            return;
        }
        const bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
        auto it = std::find(focusable.begin(), focusable.end(), focusedButton_);
        if (it == focusable.end()) {
            focusedButton_ = shift ? focusable.back() : focusable.front();
        } else {
            size_t idx = static_cast<size_t>(it - focusable.begin());
            if (shift) {
                idx = (idx == 0) ? (focusable.size() - 1) : (idx - 1);
            } else {
                idx = (idx + 1) % focusable.size();
            }
            focusedButton_ = focusable[idx];
        }
        keyboardFocusVisible_ = true;
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }

    if ((vk == VK_RETURN || vk == VK_SPACE) && focusedButton_ != ButtonId::None) {
        TriggerButton(focusedButton_);
        return;
    }

    if (vk == VK_ESCAPE && focusedButton_ != ButtonId::None) {
        focusedButton_ = ButtonId::None;
        keyboardFocusVisible_ = false;
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void MainWindow::OnDpiChanged(UINT newDpi, const RECT* suggestedRect) {
    dpi_ = newDpi >= 96 ? newDpi : 96;
    InitFonts();
    if (suggestedRect) {
        SetWindowPos(
            hwnd_,
            nullptr,
            suggestedRect->left,
            suggestedRect->top,
            suggestedRect->right - suggestedRect->left,
            suggestedRect->bottom - suggestedRect->top,
            SWP_NOZORDER | SWP_NOACTIVATE);
    }
    UpdateLayout();
    RebuildButtons();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void MainWindow::TriggerButton(ButtonId id) {
    switch (id) {
        case ButtonId::Elevate:
            if (RelaunchAsAdmin(hwnd_)) {
                DestroyWindow(hwnd_);
            } else {
                AppendLogLine(
                    lang_ == Lang::Ko
                        ? L"관리자 권한 실행이 취소되었거나 실패했습니다."
                        : L"Elevation was cancelled or failed.");
            }
            break;

        case ButtonId::Refresh:
            StartWorkerTask(WorkerTaskType::RefreshOnly);
            break;

        case ButtonId::LangToggle:
            lang_ = (lang_ == Lang::Ko) ? Lang::En : Lang::Ko;
            SetWindowTextW(hwnd_, GetStrings(lang_).windowTitle);
            RebuildButtons();
            InvalidateRect(hwnd_, nullptr, FALSE);
            break;

        case ButtonId::WuDisable:
            StartWorkerTask(WorkerTaskType::DisableWindowsUpdate);
            break;

        case ButtonId::WuEnable:
            StartWorkerTask(WorkerTaskType::EnableWindowsUpdate);
            break;

        case ButtonId::RdpRestart:
            StartWorkerTask(WorkerTaskType::RestartRdpClip);
            break;

        case ButtonId::ClipClear: {
            DWORD err = 0;
            if (ClearSystemClipboard(hwnd_, err)) {
                lastOpSuccess_ = true;
                statusFooterKo_ = L"시스템 클립보드를 비웠습니다.";
                statusFooterEn_ = L"System clipboard cleared.";
                AppendLogLine(lang_ == Lang::Ko ? statusFooterKo_ : statusFooterEn_);
            } else {
                lastOpSuccess_ = false;
                statusFooterKo_ = L"클립보드 비우기 실패 (" + FormatWin32Error(err) + L").";
                statusFooterEn_ = L"Failed to clear clipboard (" + FormatWin32Error(err) + L").";
                AppendLogLine(lang_ == Lang::Ko ? statusFooterKo_ : statusFooterEn_);
            }
            InvalidateRect(hwnd_, nullptr, FALSE);
            break;
        }

        case ButtonId::LogCopy: {
            std::wstring all;
            for (const auto& l : logLines_) {
                all += l + L"\r\n";
            }
            if (CopyTextToClipboard(hwnd_, all)) {
                statusFooterKo_ = L"작업 로그를 클립보드에 복사했습니다.";
                statusFooterEn_ = L"Activity log copied to clipboard.";
                lastOpSuccess_ = true;
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
            break;
        }

        case ButtonId::LogClear:
            logLines_.clear();
            RefreshLogControl();
            break;

        case ButtonId::HideToTray:
            ShowTrayIcon(true);
            ShowWindow(hwnd_, SW_HIDE);
            break;

        default:
            break;
    }
}

void MainWindow::StartWorkerTask(WorkerTaskType taskType) {
    if (isBusy_) {
        return;
    }
    if (workerThread_) {
        CloseHandle(workerThread_);
        workerThread_ = nullptr;
    }

    isBusy_ = true;
    RebuildButtons();
    InvalidateRect(hwnd_, nullptr, FALSE);

    auto* arg = new WorkerStartArg{hwnd_, taskType};
    workerThread_ = CreateThread(nullptr, 0, &MainWindow::WorkerThreadProc, arg, 0, nullptr);
    if (!workerThread_) {
        delete arg;
        isBusy_ = false;
        RebuildButtons();
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

DWORD WINAPI MainWindow::WorkerThreadProc(LPVOID param) {
    auto* arg = reinterpret_cast<WorkerStartArg*>(param);
    const HWND targetHwnd = arg->hwnd;
    const WorkerTaskType taskType = arg->taskType;
    delete arg;

    auto* payload = new WorkerResultPayload();
    payload->taskType = taskType;

    switch (taskType) {
        case WorkerTaskType::DisableWindowsUpdate:
            payload->opResult = DisableWindowsUpdate(payload->wuStatus);
            payload->hasOpResult = true;
            break;
        case WorkerTaskType::EnableWindowsUpdate:
            payload->opResult = EnableWindowsUpdate(payload->wuStatus);
            payload->hasOpResult = true;
            break;
        case WorkerTaskType::RestartRdpClip:
            payload->opResult = RestartRdpClip();
            payload->hasOpResult = true;
            break;
        case WorkerTaskType::RefreshOnly:
            break;
    }

    if (taskType == WorkerTaskType::RefreshOnly || taskType == WorkerTaskType::RestartRdpClip) {
        payload->wuStatus = QueryWindowsUpdateStatus();
    }
    payload->rdpStatus = QueryRdpClipStatus();

    if (!PostMessageW(targetHwnd, WM_APP_WORKER_DONE, 0, reinterpret_cast<LPARAM>(payload))) {
        delete payload;
    }
    return 0;
}

void MainWindow::OnWorkerDone(WorkerResultPayload* payload) {
    if (!payload) {
        return;
    }
    if (workerThread_) {
        CloseHandle(workerThread_);
        workerThread_ = nullptr;
    }

    isBusy_ = false;
    wuStatus_ = payload->wuStatus;
    rdpStatus_ = payload->rdpStatus;

    if (payload->hasOpResult) {
        lastOpSuccess_ = payload->opResult.success;
        statusFooterKo_ = payload->opResult.summaryKo;
        statusFooterEn_ = payload->opResult.summaryEn;
        for (const auto& entry : payload->opResult.logs) {
            AppendLogLine(lang_ == Lang::Ko ? entry.textKo : entry.textEn);
        }
    } else {
        lastOpSuccess_ = true;
        statusFooterKo_ = GetStrings(Lang::Ko).statusReady;
        statusFooterEn_ = GetStrings(Lang::En).statusReady;
    }

    delete payload;

    RebuildButtons();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void MainWindow::AppendLogLine(const std::wstring& line) {
    logLines_.push_back(L"[" + FormatTimestamp() + L"] " + line);
    if (logLines_.size() > 200) {
        logLines_.erase(logLines_.begin());
    }
    RefreshLogControl();
}

void MainWindow::RefreshLogControl() {
    if (!logEdit_) {
        return;
    }
    std::wstring combined;
    for (size_t i = 0; i < logLines_.size(); ++i) {
        if (i > 0) {
            combined += L"\r\n";
        }
        combined += logLines_[i];
    }
    SetWindowTextW(logEdit_, combined.c_str());
    const int len = static_cast<int>(combined.size());
    SendMessageW(logEdit_, EM_SETSEL, len, len);
    SendMessageW(logEdit_, EM_SCROLLCARET, 0, 0);
}

void MainWindow::ShowTrayIcon(bool showBalloon) {
    const auto& str = GetStrings(lang_);
    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = hwnd_;
    nid.uID = 1;
    nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    nid.uCallbackMessage = WM_APP_TRAY;
    nid.hIcon = appIconSmall_ ? appIconSmall_ : LoadIconW(nullptr, IDI_APPLICATION);
    CopyWideStr(nid.szTip, str.trayTip);

    if (showBalloon) {
        nid.uFlags |= NIF_INFO;
        CopyWideStr(nid.szInfoTitle, str.trayBalloonTitle);
        CopyWideStr(nid.szInfo, str.trayBalloonBody);
        nid.dwInfoFlags = NIIF_INFO;
    }

    if (!trayVisible_) {
        if (Shell_NotifyIconW(NIM_ADD, &nid)) {
            trayVisible_ = true;
        }
    } else {
        Shell_NotifyIconW(NIM_MODIFY, &nid);
    }
}

void MainWindow::RemoveTrayIcon() {
    if (!trayVisible_) {
        return;
    }
    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = hwnd_;
    nid.uID = 1;
    Shell_NotifyIconW(NIM_DELETE, &nid);
    trayVisible_ = false;
}

void MainWindow::RestoreFromTray() {
    ShowWindow(hwnd_, SW_SHOW);
    ShowWindow(hwnd_, SW_RESTORE);
    SetForegroundWindow(hwnd_);
    RemoveTrayIcon();
    if (!isBusy_) {
        StartWorkerTask(WorkerTaskType::RefreshOnly);
    }
}

void MainWindow::ShowTrayContextMenu() {
    const auto& str = GetStrings(lang_);
    HMENU hMenu = CreatePopupMenu();
    if (!hMenu) {
        return;
    }
    AppendMenuW(hMenu, MF_STRING, IDM_TRAY_OPEN, str.trayOpen);
    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(hMenu, MF_STRING, IDM_TRAY_RDPCLIP, str.trayRdpRestart);
    AppendMenuW(hMenu, MF_STRING, IDM_TRAY_WU_OFF, str.trayWuDisable);
    AppendMenuW(hMenu, MF_STRING, IDM_TRAY_WU_ON, str.trayWuEnable);
    AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(hMenu, MF_STRING, IDM_TRAY_EXIT, str.trayExit);
    SetMenuDefaultItem(hMenu, IDM_TRAY_OPEN, FALSE);

    POINT pt{};
    GetCursorPos(&pt);
    SetForegroundWindow(hwnd_);
    TrackPopupMenu(hMenu, TPM_RIGHTBUTTON | TPM_BOTTOMALIGN | TPM_LEFTALIGN, pt.x, pt.y, 0, hwnd_, nullptr);
    PostMessageW(hwnd_, WM_NULL, 0, 0);
    DestroyMenu(hMenu);
}

void MainWindow::OnTrayCallback(LPARAM lParam) {
    switch (LOWORD(lParam)) {
        case WM_LBUTTONDBLCLK:
            RestoreFromTray();
            break;
        case WM_RBUTTONUP:
        case WM_CONTEXTMENU:
            ShowTrayContextMenu();
            break;
        default:
            break;
    }
}

void MainWindow::OnCommand(WPARAM wParam) {
    switch (LOWORD(wParam)) {
        case IDM_TRAY_OPEN:
            RestoreFromTray();
            break;
        case IDM_TRAY_RDPCLIP:
            StartWorkerTask(WorkerTaskType::RestartRdpClip);
            break;
        case IDM_TRAY_WU_OFF:
            StartWorkerTask(WorkerTaskType::DisableWindowsUpdate);
            break;
        case IDM_TRAY_WU_ON:
            StartWorkerTask(WorkerTaskType::EnableWindowsUpdate);
            break;
        case IDM_TRAY_EXIT:
            DestroyWindow(hwnd_);
            break;
        default:
            break;
    }
}

}  // namespace wqt
