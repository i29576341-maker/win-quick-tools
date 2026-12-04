#include "system_info.h"

#include <shellapi.h>

#include <sstream>
#include <vector>

namespace wqt {

bool IsRunningAsAdmin() {
    SID_IDENTIFIER_AUTHORITY ntAuthority = SECURITY_NT_AUTHORITY;
    PSID adminGroup = nullptr;
    BOOL isMember = FALSE;

    if (AllocateAndInitializeSid(
            &ntAuthority,
            2,
            SECURITY_BUILTIN_DOMAIN_RID,
            DOMAIN_ALIAS_RID_ADMINS,
            0, 0, 0, 0, 0, 0,
            &adminGroup)) {
        CheckTokenMembership(nullptr, adminGroup, &isMember);
        FreeSid(adminGroup);
    }
    return isMember == TRUE;
}

uint32_t GetCurrentSessionId() {
    DWORD sessionId = 0;
    if (ProcessIdToSessionId(GetCurrentProcessId(), &sessionId)) {
        return static_cast<uint32_t>(sessionId);
    }
    return 0;
}

bool IsRemoteSession() {
    return GetSystemMetrics(SM_REMOTESESSION) != 0;
}

std::wstring GetSystemDirPath() {
    std::vector<wchar_t> buf(MAX_PATH, L'\0');
    UINT len = GetSystemDirectoryW(buf.data(), static_cast<UINT>(buf.size()));
    if (len == 0) {
        return L"C:\\Windows\\System32";
    }
    if (len >= buf.size()) {
        buf.resize(len + 1, L'\0');
        len = GetSystemDirectoryW(buf.data(), static_cast<UINT>(buf.size()));
    }
    return std::wstring(buf.data(), len);
}

std::wstring FormatWin32Error(DWORD errorCode) {
    if (errorCode == 0) {
        return L"0";
    }
    std::wostringstream oss;
    oss << L"err=" << errorCode;
    if (errorCode == ERROR_ACCESS_DENIED) {
        oss << L" (Access Denied)";
    } else if (errorCode == ERROR_FILE_NOT_FOUND) {
        oss << L" (Not Found)";
    } else if (errorCode == ERROR_SERVICE_DOES_NOT_EXIST) {
        oss << L" (Service Not Found)";
    }
    return oss.str();
}

bool RelaunchAsAdmin(HWND hwnd) {
    std::vector<wchar_t> pathBuf(MAX_PATH, L'\0');
    DWORD len = GetModuleFileNameW(nullptr, pathBuf.data(), static_cast<DWORD>(pathBuf.size()));
    if (len == 0) {
        return false;
    }
    if (len >= pathBuf.size() - 1) {
        pathBuf.resize(32768, L'\0');
        len = GetModuleFileNameW(nullptr, pathBuf.data(), static_cast<DWORD>(pathBuf.size()));
        if (len == 0) {
            return false;
        }
    }

    HINSTANCE res = ShellExecuteW(
        hwnd,
        L"runas",
        pathBuf.data(),
        nullptr,
        nullptr,
        SW_SHOWNORMAL);
    return reinterpret_cast<INT_PTR>(res) > 32;
}

bool RunSystemExecutableSilent(
    const std::wstring& exeName,
    const std::wstring& args,
    DWORD timeoutMs,
    DWORD& outExitCode) {
    outExitCode = static_cast<DWORD>(-1);
    const std::wstring exePath = GetSystemDirPath() + L"\\" + exeName;
    if (GetFileAttributesW(exePath.c_str()) == INVALID_FILE_ATTRIBUTES) {
        return false;
    }

    std::wstring cmdLine = L"\"" + exePath + L"\" " + args;
    std::vector<wchar_t> mutableCmd(cmdLine.begin(), cmdLine.end());
    mutableCmd.push_back(L'\0');

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;

    PROCESS_INFORMATION pi{};
    BOOL ok = CreateProcessW(
        exePath.c_str(),
        mutableCmd.data(),
        nullptr,
        nullptr,
        FALSE,
        CREATE_NO_WINDOW,
        nullptr,
        nullptr,
        &si,
        &pi);
    if (!ok) {
        return false;
    }

    DWORD waitRes = WaitForSingleObject(pi.hProcess, timeoutMs);
    if (waitRes == WAIT_OBJECT_0) {
        GetExitCodeProcess(pi.hProcess, &outExitCode);
    } else {
        TerminateProcess(pi.hProcess, 1);
    }

    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return waitRes == WAIT_OBJECT_0;
}

bool CopyTextToClipboard(HWND hwnd, const std::wstring& text) {
    if (!OpenClipboard(hwnd)) {
        return false;
    }
    EmptyClipboard();
    const size_t bytes = (text.size() + 1) * sizeof(wchar_t);
    HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (!hMem) {
        CloseClipboard();
        return false;
    }
    void* dst = GlobalLock(hMem);
    if (!dst) {
        GlobalFree(hMem);
        CloseClipboard();
        return false;
    }
    memcpy(dst, text.c_str(), bytes);
    GlobalUnlock(hMem);

    if (!SetClipboardData(CF_UNICODETEXT, hMem)) {
        GlobalFree(hMem);
        CloseClipboard();
        return false;
    }
    CloseClipboard();
    return true;
}

bool ClearSystemClipboard(HWND hwnd, DWORD& outError) {
    outError = 0;
    if (!OpenClipboard(hwnd)) {
        outError = GetLastError();
        return false;
    }
    BOOL ok = EmptyClipboard();
    if (!ok) {
        outError = GetLastError();
    }
    CloseClipboard();
    return ok == TRUE;
}

}  // namespace wqt
