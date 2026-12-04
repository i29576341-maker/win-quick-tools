#pragma once

#include "core_logic.h"

namespace wqt {

struct UiStrings {
    const wchar_t* windowTitle;
    const wchar_t* appSubtitle;
    const wchar_t* badgeAdmin;
    const wchar_t* badgeNonAdmin;
    const wchar_t* btnRefresh;
    const wchar_t* btnLang;
    const wchar_t* btnElevate;

    // Windows Update Card
    const wchar_t* wuTitle;
    const wchar_t* wuDesc;
    const wchar_t* wuStatusDisabled;
    const wchar_t* wuStatusPartial;
    const wchar_t* wuStatusEnabled;
    const wchar_t* wuStatusUnknown;
    const wchar_t* btnWuDisable;
    const wchar_t* btnWuEnable;

    // RDP Clipboard Card
    const wchar_t* rdpTitle;
    const wchar_t* rdpDesc;
    const wchar_t* rdpStatusRunning;
    const wchar_t* rdpStatusStopped;
    const wchar_t* btnRdpRestart;
    const wchar_t* btnClipClear;

    // Activity Log & Footer
    const wchar_t* logHeader;
    const wchar_t* btnCopyLog;
    const wchar_t* btnClearLog;
    const wchar_t* btnTray;
    const wchar_t* statusWorking;
    const wchar_t* statusReady;

    // Tray Menu
    const wchar_t* trayOpen;
    const wchar_t* trayRdpRestart;
    const wchar_t* trayWuDisable;
    const wchar_t* trayWuEnable;
    const wchar_t* trayExit;
    const wchar_t* trayTip;
    const wchar_t* trayBalloonTitle;
    const wchar_t* trayBalloonBody;
};

inline const UiStrings& GetStrings(Lang lang) {
    static const UiStrings kKo = {
        L"WinQuickTools - Windows 관리 도구",
        L"Windows 업데이트 제어 · RDP 클립보드 관리",
        L"관리자 권한",
        L"일반 권한",
        L"새로고침",
        L"EN",
        L"관리자 실행",

        L"Windows 업데이트 제어",
        L"wuauserv · UsoSvc 서비스, 자동업데이트 정책 및 예약 작업을 일괄 제어합니다.",
        L"꺼짐 (차단됨)",
        L"일부 차단됨",
        L"켜짐 (활성)",
        L"상태 확인 불가",
        L"업데이트 끄기",
        L"업데이트 켜기 (복원)",

        L"RDP 클립보드 (rdpclip.exe)",
        L"현재 세션의 rdpclip.exe만 안전하게 종료 후 재시작하여 복사/붙여넣기를 복구합니다.",
        L"실행 중",
        L"중지됨",
        L"rdpclip 재시작",
        L"클립보드 비우기",

        L"작업 로그",
        L"복사",
        L"지우기",
        L"트레이로 숨기기",
        L"작업 실행 중...",
        L"준비됨",

        L"창 열기",
        L"rdpclip 재시작",
        L"Windows 업데이트 끄기",
        L"Windows 업데이트 켜기",
        L"종료",
        L"WinQuickTools (우클릭: 빠른 실행)",
        L"WinQuickTools",
        L"시스템 트레이로 최소화되었습니다. 트레이 아이콘을 우클릭해 빠르게 실행할 수 있습니다."
    };

    static const UiStrings kEn = {
        L"WinQuickTools - Windows Admin Utility",
        L"Windows Update Control · RDP Clipboard Utility",
        L"Administrator",
        L"Standard User",
        L"Refresh",
        L"한국어",
        L"Elevate",

        L"Windows Update Control",
        L"Controls wuauserv & UsoSvc services, auto-update Group Policies, and scheduled tasks.",
        L"Disabled (OFF)",
        L"Partially Blocked",
        L"Enabled (ON)",
        L"Unknown",
        L"Disable Update",
        L"Enable Update (Restore)",

        L"RDP Clipboard (rdpclip.exe)",
        L"Safely restarts rdpclip.exe in your current session to restore RDP copy & paste.",
        L"Running",
        L"Stopped",
        L"Restart rdpclip",
        L"Clear Clipboard",

        L"Activity Log",
        L"Copy",
        L"Clear",
        L"Hide to Tray",
        L"Working...",
        L"Ready",

        L"Open Window",
        L"Restart rdpclip",
        L"Disable Windows Update",
        L"Enable Windows Update",
        L"Exit",
        L"WinQuickTools (Right-click for quick actions)",
        L"WinQuickTools",
        L"Minimized to system tray. Right-click the tray icon for quick actions."
    };

    return (lang == Lang::Ko) ? kKo : kEn;
}

}  // namespace wqt
