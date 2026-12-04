#pragma once

#include <windows.h>

#include <string>
#include <vector>

#include "core_logic.h"

namespace wqt {

constexpr wchar_t kWindowClassName[] = L"WinQuickToolsMainWindow";
constexpr UINT WM_APP_TRAY = WM_APP + 1;
constexpr UINT WM_APP_WORKER_DONE = WM_APP + 2;
constexpr UINT WM_APP_ACTIVATE = WM_APP + 3;

enum class ButtonId {
    None = 0,
    Elevate,
    Refresh,
    LangToggle,
    WuDisable,
    WuEnable,
    RdpRestart,
    ClipClear,
    LogCopy,
    LogClear,
    HideToTray,
};

enum class ButtonStyle {
    PrimaryBlue,
    PrimaryTeal,
    SecondarySlate,
    GhostSmall,
    WarningPill,
};

struct UiButton {
    ButtonId id = ButtonId::None;
    ButtonStyle style = ButtonStyle::SecondarySlate;
    RECT rect{};
    std::wstring label;
    bool enabled = true;
    bool visible = true;
};

enum class WorkerTaskType {
    RefreshOnly,
    DisableWindowsUpdate,
    EnableWindowsUpdate,
    RestartRdpClip,
};

struct WorkerResultPayload {
    WorkerTaskType taskType = WorkerTaskType::RefreshOnly;
    WindowsUpdateStatus wuStatus;
    RdpClipStatus rdpStatus;
    bool hasOpResult = false;
    OperationResult opResult;
};

class MainWindow {
public:
    explicit MainWindow(HINSTANCE hInstance);
    ~MainWindow();

    MainWindow(const MainWindow&) = delete;
    MainWindow& operator=(const MainWindow&) = delete;

    bool Create();
    void Show(int nCmdShow);
    HWND Handle() const { return hwnd_; }

private:
    static LRESULT CALLBACK StaticWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    static DWORD WINAPI WorkerThreadProc(LPVOID param);

    LRESULT HandleMessage(UINT msg, WPARAM wParam, LPARAM lParam);
    void OnCreate();
    void OnDestroy();
    void OnPaint();
    void OnMouseMove(int x, int y);
    void OnMouseLeave();
    void OnLButtonDown(int x, int y);
    void OnLButtonUp(int x, int y);
    void OnKeyDown(WPARAM vk);
    void OnDpiChanged(UINT newDpi, const RECT* suggestedRect);
    void OnTrayCallback(LPARAM lParam);
    void OnCommand(WPARAM wParam);
    void OnWorkerDone(WorkerResultPayload* payload);

    void InitFonts();
    void DestroyFonts();
    void ApplyDarkTitleBar();
    void UpdateLayout();
    void RebuildButtons();
    void TriggerButton(ButtonId id);
    void StartWorkerTask(WorkerTaskType taskType);
    void AppendLogLine(const std::wstring& line);
    void RefreshLogControl();
    void ShowTrayIcon(bool showBalloon);
    void RemoveTrayIcon();
    void RestoreFromTray();
    void ShowTrayContextMenu();

    int S(int logicalPx) const;
    ButtonId HitTestButton(int x, int y) const;
    int FindButtonIndex(ButtonId id) const;

    HINSTANCE hInstance_ = nullptr;
    HWND hwnd_ = nullptr;
    HWND logEdit_ = nullptr;
    HICON appIconLarge_ = nullptr;
    HICON appIconSmall_ = nullptr;
    HBRUSH logBgBrush_ = nullptr;

    UINT dpi_ = 96;
    std::wstring fontFamily_;
    HFONT fontTitle_ = nullptr;
    HFONT fontSubtitle_ = nullptr;
    HFONT fontCardTitle_ = nullptr;
    HFONT fontBody_ = nullptr;
    HFONT fontDetail_ = nullptr;
    HFONT fontButton_ = nullptr;
    HFONT fontBadge_ = nullptr;
    HFONT fontLog_ = nullptr;

    Lang lang_ = Lang::Ko;
    bool isAdmin_ = false;
    bool isBusy_ = false;
    bool trayVisible_ = false;
    bool trackingMouse_ = false;
    HANDLE workerThread_ = nullptr;

    WindowsUpdateStatus wuStatus_;
    RdpClipStatus rdpStatus_;
    std::wstring statusFooterKo_;
    std::wstring statusFooterEn_;
    bool lastOpSuccess_ = true;

    std::vector<std::wstring> logLines_;
    std::vector<UiButton> buttons_;
    ButtonId hoveredButton_ = ButtonId::None;
    ButtonId pressedButton_ = ButtonId::None;
    ButtonId focusedButton_ = ButtonId::None;
    bool keyboardFocusVisible_ = false;
};

}  // namespace wqt
