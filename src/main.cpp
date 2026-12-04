#include <windows.h>
#include <commctrl.h>
#include <gdiplus.h>

#include "main_window.h"

namespace {

void EnableDpiAwareness() {
    using SetProcessDpiAwarenessContextFn = BOOL(WINAPI*)(HANDLE);
    using SetProcessDPIAwareFn = BOOL(WINAPI*)();
    HMODULE hUser = GetModuleHandleW(L"user32.dll");
    if (hUser) {
        auto fnV2 = reinterpret_cast<SetProcessDpiAwarenessContextFn>(
            reinterpret_cast<void*>(GetProcAddress(hUser, "SetProcessDpiAwarenessContext")));
        if (fnV2 && fnV2(reinterpret_cast<HANDLE>(static_cast<INT_PTR>(-4)))) {
            return;
        }
        auto fnLegacy = reinterpret_cast<SetProcessDPIAwareFn>(
            reinterpret_cast<void*>(GetProcAddress(hUser, "SetProcessDPIAware")));
        if (fnLegacy) {
            fnLegacy();
        }
    }
}

}  // namespace

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE /*hPrevInstance*/, PWSTR /*pCmdLine*/, int nCmdShow) {
    EnableDpiAwareness();

    // Single-instance check: activate existing window (including if hidden in tray)
    HANDLE hMutex = CreateMutexW(nullptr, TRUE, L"Local\\WinQuickTools_SingleInstance_v1");
    if (hMutex && GetLastError() == ERROR_ALREADY_EXISTS) {
        HWND existing = FindWindowW(wqt::kWindowClassName, nullptr);
        if (existing) {
            PostMessageW(existing, wqt::WM_APP_ACTIVATE, 0, 0);
        }
        CloseHandle(hMutex);
        return 0;
    }

    INITCOMMONCONTROLSEX icc{};
    icc.dwSize = sizeof(icc);
    icc.dwICC = ICC_STANDARD_CLASSES;
    InitCommonControlsEx(&icc);

    Gdiplus::GdiplusStartupInput gdipInput;
    ULONG_PTR gdipToken = 0;
    if (Gdiplus::GdiplusStartup(&gdipToken, &gdipInput, nullptr) != Gdiplus::Ok) {
        if (hMutex) {
            CloseHandle(hMutex);
        }
        return 1;
    }

    int exitCode = 0;
    {
        wqt::MainWindow window(hInstance);
        if (!window.Create()) {
            exitCode = 1;
        } else {
            window.Show(nCmdShow);
            MSG msg{};
            while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
            exitCode = static_cast<int>(msg.wParam);
        }
    }

    Gdiplus::GdiplusShutdown(gdipToken);
    if (hMutex) {
        CloseHandle(hMutex);
    }
    return exitCode;
}
