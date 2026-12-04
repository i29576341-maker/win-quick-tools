#pragma once

#include <windows.h>

#include <cstdint>
#include <string>

namespace wqt {

bool IsRunningAsAdmin();
uint32_t GetCurrentSessionId();
bool IsRemoteSession();
std::wstring GetSystemDirPath();
std::wstring FormatWin32Error(DWORD errorCode);

bool RelaunchAsAdmin(HWND hwnd);
bool RunSystemExecutableSilent(
    const std::wstring& exeName,
    const std::wstring& args,
    DWORD timeoutMs,
    DWORD& outExitCode);

bool CopyTextToClipboard(HWND hwnd, const std::wstring& text);
bool ClearSystemClipboard(HWND hwnd, DWORD& outError);

}  // namespace wqt
