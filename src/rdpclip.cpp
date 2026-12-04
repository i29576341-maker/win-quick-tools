#include "rdpclip.h"

#include <windows.h>
#include <tlhelp32.h>

#include <cwchar>
#include <sstream>
#include <vector>

#include "system_info.h"

namespace wqt {
namespace {

std::vector<ProcessSessionEntry> EnumerateRdpClipProcesses() {
    std::vector<ProcessSessionEntry> entries;
    HANDLE hSnap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (hSnap == INVALID_HANDLE_VALUE) {
        return entries;
    }

    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);
    if (Process32FirstW(hSnap, &pe)) {
        do {
            if (_wcsicmp(pe.szExeFile, L"rdpclip.exe") == 0) {
                DWORD sid = 0;
                if (ProcessIdToSessionId(pe.th32ProcessID, &sid)) {
                    entries.push_back({
                        static_cast<uint32_t>(pe.th32ProcessID),
                        static_cast<uint32_t>(sid),
                    });
                }
            }
        } while (Process32NextW(hSnap, &pe));
    }

    CloseHandle(hSnap);
    return entries;
}

}  // namespace

RdpClipStatus QueryRdpClipStatus() {
    RdpClipStatus st;
    st.isRemoteSession = IsRemoteSession();
    st.currentSessionId = GetCurrentSessionId();

    const auto entries = EnumerateRdpClipProcesses();
    PartitionRdpClipProcesses(
        entries,
        st.currentSessionId,
        st.currentSessionPids,
        st.otherSessionCount);
    return st;
}

OperationResult RestartRdpClip() {
    OperationResult res;
    const RdpClipStatus before = QueryRdpClipStatus();

    // Step 1: Terminate existing rdpclip.exe instances in THIS session only
    if (before.currentSessionPids.empty()) {
        res.AddLog(
            L"현재 세션에서 실행 중인 rdpclip.exe가 없어 새로 시작합니다.",
            L"No running rdpclip.exe in current session; starting a fresh instance.");
    } else {
        int killed = 0;
        for (uint32_t pid : before.currentSessionPids) {
            HANDLE hProc = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, pid);
            if (!hProc) {
                DWORD err = GetLastError();
                std::wostringstream ko, en;
                ko << L"rdpclip.exe (PID " << pid << L") 종료 실패 (" << FormatWin32Error(err) << L").";
                en << L"Failed to open rdpclip.exe (PID " << pid << L") (" << FormatWin32Error(err) << L").";
                res.AddLog(ko.str(), en.str());
                continue;
            }
            if (TerminateProcess(hProc, 0)) {
                WaitForSingleObject(hProc, 5000);
                ++killed;
            } else {
                DWORD err = GetLastError();
                std::wostringstream ko, en;
                ko << L"rdpclip.exe (PID " << pid << L") 강제 종료 실패 (" << FormatWin32Error(err) << L").";
                en << L"TerminateProcess failed for PID " << pid << L" (" << FormatWin32Error(err) << L").";
                res.AddLog(ko.str(), en.str());
            }
            CloseHandle(hProc);
        }

        if (killed > 0) {
            std::wostringstream ko, en;
            ko << L"기존 rdpclip.exe " << killed << L"개 종료 완료 (세션 #" << before.currentSessionId << L").";
            en << L"Terminated " << killed << L" existing rdpclip.exe instance(s) in session #"
               << before.currentSessionId << L".";
            res.AddLog(ko.str(), en.str());
        }
        // Give RDP virtual channel (cliprdr) a short moment to release cleanly
        Sleep(250);
    }

    // Step 2: Locate System32\rdpclip.exe safely
    const std::wstring exePath = GetSystemDirPath() + L"\\rdpclip.exe";
    if (GetFileAttributesW(exePath.c_str()) == INVALID_FILE_ATTRIBUTES) {
        res.success = false;
        res.summaryKo = L"rdpclip.exe 파일을 찾을 수 없습니다.";
        res.summaryEn = L"Could not find rdpclip.exe in System32.";
        res.AddLog(
            L"경로 확인 실패: " + exePath,
            L"File not found: " + exePath);
        return res;
    }

    // Step 3: Spawn fresh rdpclip.exe in the current session
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};

    std::wstring cmdLine = L"\"" + exePath + L"\"";
    std::vector<wchar_t> mutableCmd(cmdLine.begin(), cmdLine.end());
    mutableCmd.push_back(L'\0');

    BOOL ok = CreateProcessW(
        exePath.c_str(),
        mutableCmd.data(),
        nullptr,
        nullptr,
        FALSE,
        0,
        nullptr,
        nullptr,
        &si,
        &pi);

    if (!ok) {
        DWORD err = GetLastError();
        res.success = false;
        res.summaryKo = L"rdpclip.exe 시작에 실패했습니다.";
        res.summaryEn = L"Failed to launch rdpclip.exe.";
        res.AddLog(
            L"CreateProcessW 실패 (" + FormatWin32Error(err) + L").",
            L"CreateProcessW failed (" + FormatWin32Error(err) + L").");
        return res;
    }

    const DWORD newPid = pi.dwProcessId;
    Sleep(400);

    DWORD exitCode = 0;
    bool stillRunning = (GetExitCodeProcess(pi.hProcess, &exitCode) && exitCode == STILL_ACTIVE);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);

    if (stillRunning) {
        res.success = true;
        std::wostringstream ko, en;
        ko << L"rdpclip.exe 재시작 완료 (새 PID: " << newPid << L").";
        en << L"rdpclip.exe restarted successfully (new PID: " << newPid << L").";
        res.summaryKo = ko.str();
        res.summaryEn = en.str();
        res.AddLog(ko.str(), en.str());
    } else if (!before.isRemoteSession) {
        res.success = true;
        res.summaryKo = L"rdpclip.exe를 실행했습니다 (로컬 세션에서는 자동 종료될 수 있음).";
        res.summaryEn = L"Launched rdpclip.exe (may exit automatically on a non-RDP console session).";
        res.AddLog(
            L"로컬 콘솔 세션 감지: rdpclip.exe가 실행 후 자동 종료되었습니다 (RDP 원격 접속 중에는 계속 유지됩니다).",
            L"Local console session detected: rdpclip.exe exited immediately (stays active in RDP sessions).");
    } else {
        res.success = false;
        std::wostringstream ko, en;
        ko << L"rdpclip.exe가 시작 직후 종료되었습니다 (종료 코드: " << exitCode << L").";
        en << L"rdpclip.exe exited immediately after launch (exit code: " << exitCode << L").";
        res.summaryKo = ko.str();
        res.summaryEn = en.str();
        res.AddLog(ko.str(), en.str());
    }

    return res;
}

}  // namespace wqt
