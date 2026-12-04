#include "windows_update.h"

#include <windows.h>

#include <sstream>
#include <vector>

#include "system_info.h"

namespace wqt {
namespace {

constexpr wchar_t kPolicyWuKey[] = L"SOFTWARE\\Policies\\Microsoft\\Windows\\WindowsUpdate";
constexpr wchar_t kPolicyAuKey[] = L"SOFTWARE\\Policies\\Microsoft\\Windows\\WindowsUpdate\\AU";
constexpr wchar_t kServicesRoot[] = L"SYSTEM\\CurrentControlSet\\Services\\";

const wchar_t* const kScheduledTasks[] = {
    L"\\Microsoft\\Windows\\WindowsUpdate\\Scheduled Start",
    L"\\Microsoft\\Windows\\UpdateOrchestrator\\Schedule Scan",
    L"\\Microsoft\\Windows\\UpdateOrchestrator\\Schedule Scan Static Task",
    L"\\Microsoft\\Windows\\UpdateOrchestrator\\Reboot",
    L"\\Microsoft\\Windows\\UpdateOrchestrator\\USO_UxBroker",
};

ServiceStartMode MapStartType(DWORD startType) {
    switch (startType) {
        case SERVICE_AUTO_START:
        case SERVICE_BOOT_START:
        case SERVICE_SYSTEM_START:
            return ServiceStartMode::Auto;
        case SERVICE_DEMAND_START:
            return ServiceStartMode::Demand;
        case SERVICE_DISABLED:
            return ServiceStartMode::Disabled;
        default:
            return ServiceStartMode::Unknown;
    }
}

ServiceRunState MapCurrentState(DWORD state) {
    switch (state) {
        case SERVICE_RUNNING:
            return ServiceRunState::Running;
        case SERVICE_STOPPED:
            return ServiceRunState::Stopped;
        case SERVICE_START_PENDING:
        case SERVICE_STOP_PENDING:
        case SERVICE_CONTINUE_PENDING:
        case SERVICE_PAUSE_PENDING:
        case SERVICE_PAUSED:
            return ServiceRunState::Pending;
        default:
            return ServiceRunState::Unknown;
    }
}

bool ReadRegDword(HKEY root, const wchar_t* subkey, const wchar_t* valueName, DWORD& outVal) {
    HKEY hKey = nullptr;
    LONG rc = RegOpenKeyExW(root, subkey, 0, KEY_READ | KEY_WOW64_64KEY, &hKey);
    if (rc != ERROR_SUCCESS) {
        return false;
    }
    DWORD type = 0;
    DWORD size = sizeof(DWORD);
    DWORD data = 0;
    rc = RegQueryValueExW(hKey, valueName, nullptr, &type, reinterpret_cast<LPBYTE>(&data), &size);
    RegCloseKey(hKey);
    if (rc == ERROR_SUCCESS && type == REG_DWORD) {
        outVal = data;
        return true;
    }
    return false;
}

LONG WriteRegDword(HKEY root, const wchar_t* subkey, const wchar_t* valueName, DWORD val) {
    HKEY hKey = nullptr;
    LONG rc = RegCreateKeyExW(
        root,
        subkey,
        0,
        nullptr,
        REG_OPTION_NON_VOLATILE,
        KEY_SET_VALUE | KEY_WOW64_64KEY,
        nullptr,
        &hKey,
        nullptr);
    if (rc != ERROR_SUCCESS) {
        return rc;
    }
    rc = RegSetValueExW(
        hKey,
        valueName,
        0,
        REG_DWORD,
        reinterpret_cast<const BYTE*>(&val),
        sizeof(DWORD));
    RegCloseKey(hKey);
    return rc;
}

LONG DeleteRegValueIfPresent(HKEY root, const wchar_t* subkey, const wchar_t* valueName) {
    HKEY hKey = nullptr;
    LONG rc = RegOpenKeyExW(root, subkey, 0, KEY_SET_VALUE | KEY_WOW64_64KEY, &hKey);
    if (rc == ERROR_FILE_NOT_FOUND) {
        return ERROR_SUCCESS;
    }
    if (rc != ERROR_SUCCESS) {
        return rc;
    }
    rc = RegDeleteValueW(hKey, valueName);
    RegCloseKey(hKey);
    if (rc == ERROR_FILE_NOT_FOUND) {
        return ERROR_SUCCESS;
    }
    return rc;
}

ServiceSnapshot QueryServiceSnapshot(SC_HANDLE hScm, const wchar_t* serviceName) {
    ServiceSnapshot snap;
    snap.name = serviceName;

    if (hScm != nullptr) {
        SC_HANDLE hSvc = OpenServiceW(hScm, serviceName, SERVICE_QUERY_STATUS | SERVICE_QUERY_CONFIG);
        if (hSvc != nullptr) {
            snap.accessible = true;
            SERVICE_STATUS_PROCESS ssp{};
            DWORD bytesNeeded = 0;
            if (QueryServiceStatusEx(
                    hSvc,
                    SC_STATUS_PROCESS_INFO,
                    reinterpret_cast<LPBYTE>(&ssp),
                    sizeof(ssp),
                    &bytesNeeded)) {
                snap.runState = MapCurrentState(ssp.dwCurrentState);
            }

            DWORD cfgNeeded = 0;
            QueryServiceConfigW(hSvc, nullptr, 0, &cfgNeeded);
            if (cfgNeeded > 0) {
                std::vector<BYTE> buf(cfgNeeded);
                auto* cfg = reinterpret_cast<QUERY_SERVICE_CONFIGW*>(buf.data());
                if (QueryServiceConfigW(hSvc, cfg, cfgNeeded, &cfgNeeded)) {
                    snap.startMode = MapStartType(cfg->dwStartType);
                }
            }
            CloseServiceHandle(hSvc);
            return snap;
        }

        DWORD err = GetLastError();
        if (err == ERROR_SERVICE_DOES_NOT_EXIST) {
            snap.startMode = ServiceStartMode::NotFound;
            snap.runState = ServiceRunState::NotFound;
            snap.accessible = true;
            return snap;
        }
    }

    // Fallback: inspect service Start value from registry (helpful for protected services or non-admin)
    std::wstring regPath = std::wstring(kServicesRoot) + serviceName;
    DWORD startVal = 0;
    if (ReadRegDword(HKEY_LOCAL_MACHINE, regPath.c_str(), L"Start", startVal)) {
        snap.accessible = true;
        snap.startMode = MapStartType(startVal);
    }
    return snap;
}

bool StopAndDisableService(
    SC_HANDLE hScm,
    const wchar_t* serviceName,
    bool optional,
    OperationResult& res) {
    SC_HANDLE hSvc = OpenServiceW(
        hScm,
        serviceName,
        SERVICE_STOP | SERVICE_QUERY_STATUS | SERVICE_CHANGE_CONFIG);
    if (!hSvc) {
        DWORD err = GetLastError();
        if (err == ERROR_SERVICE_DOES_NOT_EXIST) {
            if (!optional) {
                res.AddLog(
                    std::wstring(serviceName) + L": 서비스를 찾을 수 없습니다.",
                    std::wstring(serviceName) + L": service not found.");
                return false;
            }
            return true;
        }

        // Protected services like WaaSMedicSvc often reject SCM writes; try registry fallback quietly
        if (optional) {
            std::wstring regPath = std::wstring(kServicesRoot) + serviceName;
            LONG rc = WriteRegDword(HKEY_LOCAL_MACHINE, regPath.c_str(), L"Start", SERVICE_DISABLED);
            if (rc == ERROR_SUCCESS) {
                res.AddLog(
                    std::wstring(serviceName) + L": 레지스트리 시작 유형을 '사용 안 함'으로 설정했습니다.",
                    std::wstring(serviceName) + L": set Start=Disabled via registry.");
                return true;
            }
            res.AddLog(
                std::wstring(serviceName) + L": OS 보호 서비스로 건너뜁니다 (" + FormatWin32Error(err) + L").",
                std::wstring(serviceName) + L": OS-protected service skipped (" + FormatWin32Error(err) + L").");
            return true;
        }

        res.AddLog(
            std::wstring(serviceName) + L": 열기 실패 (" + FormatWin32Error(err) + L").",
            std::wstring(serviceName) + L": failed to open (" + FormatWin32Error(err) + L").");
        return false;
    }

    // Disable start type first to prevent immediate auto-respawn while stopping
    BOOL cfgOk = ChangeServiceConfigW(
        hSvc,
        SERVICE_NO_CHANGE,
        SERVICE_DISABLED,
        SERVICE_NO_CHANGE,
        nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
    DWORD cfgErr = cfgOk ? 0 : GetLastError();

    SERVICE_STATUS_PROCESS ssp{};
    DWORD bytesNeeded = 0;
    bool stopped = false;
    if (QueryServiceStatusEx(
            hSvc,
            SC_STATUS_PROCESS_INFO,
            reinterpret_cast<LPBYTE>(&ssp),
            sizeof(ssp),
            &bytesNeeded)) {
        if (ssp.dwCurrentState == SERVICE_STOPPED) {
            stopped = true;
        } else {
            SERVICE_STATUS stopStatus{};
            if (ControlService(hSvc, SERVICE_CONTROL_STOP, &stopStatus) ||
                GetLastError() == ERROR_SERVICE_NOT_ACTIVE) {
                // Poll up to 8 seconds for clean stop
                const ULONGLONG deadline = GetTickCount64() + 8000ULL;
                while (GetTickCount64() < deadline) {
                    Sleep(150);
                    if (QueryServiceStatusEx(
                            hSvc,
                            SC_STATUS_PROCESS_INFO,
                            reinterpret_cast<LPBYTE>(&ssp),
                            sizeof(ssp),
                            &bytesNeeded) &&
                        ssp.dwCurrentState == SERVICE_STOPPED) {
                        stopped = true;
                        break;
                    }
                }
            }
        }
    }

    CloseServiceHandle(hSvc);

    if (cfgOk) {
        if (stopped) {
            res.AddLog(
                std::wstring(serviceName) + L": 중지 및 '사용 안 함' 설정 완료.",
                std::wstring(serviceName) + L": stopped and disabled.");
        } else {
            res.AddLog(
                std::wstring(serviceName) + L": '사용 안 함' 설정 완료 (중지 대기 시간 초과, 재부팅 후 완전 적용).",
                std::wstring(serviceName) + L": disabled (stop timed out; will stay off after reboot).");
        }
        return true;
    }

    if (optional) {
        res.AddLog(
            std::wstring(serviceName) + L": 선택 서비스 변경 건너뜀 (" + FormatWin32Error(cfgErr) + L").",
            std::wstring(serviceName) + L": optional service skipped (" + FormatWin32Error(cfgErr) + L").");
        return true;
    }

    res.AddLog(
        std::wstring(serviceName) + L": 설정 변경 실패 (" + FormatWin32Error(cfgErr) + L").",
        std::wstring(serviceName) + L": failed to disable (" + FormatWin32Error(cfgErr) + L").");
    return false;
}

bool EnableServiceMode(
    SC_HANDLE hScm,
    const wchar_t* serviceName,
    DWORD targetStartType,
    bool startNow,
    bool optional,
    OperationResult& res) {
    SC_HANDLE hSvc = OpenServiceW(
        hScm,
        serviceName,
        SERVICE_START | SERVICE_QUERY_STATUS | SERVICE_CHANGE_CONFIG);
    if (!hSvc) {
        DWORD err = GetLastError();
        if (err == ERROR_SERVICE_DOES_NOT_EXIST || optional) {
            if (optional && err != ERROR_SERVICE_DOES_NOT_EXIST) {
                std::wstring regPath = std::wstring(kServicesRoot) + serviceName;
                WriteRegDword(HKEY_LOCAL_MACHINE, regPath.c_str(), L"Start", targetStartType);
            }
            return true;
        }
        res.AddLog(
            std::wstring(serviceName) + L": 열기 실패 (" + FormatWin32Error(err) + L").",
            std::wstring(serviceName) + L": failed to open (" + FormatWin32Error(err) + L").");
        return false;
    }

    BOOL cfgOk = ChangeServiceConfigW(
        hSvc,
        SERVICE_NO_CHANGE,
        targetStartType,
        SERVICE_NO_CHANGE,
        nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
    DWORD cfgErr = cfgOk ? 0 : GetLastError();

    bool started = false;
    if (cfgOk && startNow) {
        if (StartServiceW(hSvc, 0, nullptr) || GetLastError() == ERROR_SERVICE_ALREADY_RUNNING) {
            started = true;
        }
    }

    CloseServiceHandle(hSvc);

    if (cfgOk) {
        const wchar_t* modeKo = (targetStartType == SERVICE_AUTO_START) ? L"자동" : L"수동";
        const wchar_t* modeEn = (targetStartType == SERVICE_AUTO_START) ? L"Auto" : L"Manual";
        if (startNow && started) {
            res.AddLog(
                std::wstring(serviceName) + L": '" + modeKo + L"'으로 복원 및 서비스 시작 완료.",
                std::wstring(serviceName) + L": restored to " + modeEn + L" and started.");
        } else {
            res.AddLog(
                std::wstring(serviceName) + L": '" + modeKo + L"'으로 복원 완료.",
                std::wstring(serviceName) + L": restored to " + modeEn + L".");
        }
        return true;
    }

    if (optional) {
        return true;
    }

    res.AddLog(
        std::wstring(serviceName) + L": 복원 실패 (" + FormatWin32Error(cfgErr) + L").",
        std::wstring(serviceName) + L": failed to restore (" + FormatWin32Error(cfgErr) + L").");
    return false;
}

void ToggleScheduledTasks(bool disable, OperationResult& res) {
    int changedCount = 0;
    int totalCount = static_cast<int>(sizeof(kScheduledTasks) / sizeof(kScheduledTasks[0]));

    for (const wchar_t* taskName : kScheduledTasks) {
        std::wstring args = L"/Change /TN \"";
        args += taskName;
        args += disable ? L"\" /Disable" : L"\" /Enable";

        DWORD exitCode = 1;
        if (RunSystemExecutableSilent(L"schtasks.exe", args, 4000, exitCode) && exitCode == 0) {
            ++changedCount;
        }
    }

    std::wostringstream ko, en;
    if (disable) {
        ko << L"예약 작업 비활성화: " << changedCount << L"/" << totalCount << L"개 적용됨.";
        en << L"Scheduled tasks disabled: " << changedCount << L"/" << totalCount << L" applied.";
    } else {
        ko << L"예약 작업 다시 활성화: " << changedCount << L"/" << totalCount << L"개 적용됨.";
        en << L"Scheduled tasks re-enabled: " << changedCount << L"/" << totalCount << L" applied.";
    }
    res.AddLog(ko.str(), en.str());
}

}  // namespace

WindowsUpdateStatus QueryWindowsUpdateStatus() {
    WindowsUpdateStatus st;

    SC_HANDLE hScm = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
    st.wuauserv = QueryServiceSnapshot(hScm, L"wuauserv");
    st.usoSvc = QueryServiceSnapshot(hScm, L"UsoSvc");
    st.waasMedicSvc = QueryServiceSnapshot(hScm, L"WaaSMedicSvc");
    if (hScm) {
        CloseServiceHandle(hScm);
    }

    DWORD val = 0;
    if (ReadRegDword(HKEY_LOCAL_MACHINE, kPolicyAuKey, L"NoAutoUpdate", val)) {
        st.policy.noAutoUpdate = (val == 1);
    }
    if (ReadRegDword(HKEY_LOCAL_MACHINE, kPolicyAuKey, L"NoAutoRebootWithLoggedOnUsers", val)) {
        st.policy.noAutoReboot = (val == 1);
    }
    if (ReadRegDword(HKEY_LOCAL_MACHINE, kPolicyWuKey, L"DisableWindowsUpdateAccess", val)) {
        st.policy.disableUpdateAccess = (val == 1);
    }
    if (ReadRegDword(HKEY_LOCAL_MACHINE, kPolicyWuKey, L"DoNotConnectToWindowsUpdateInternetLocations", val)) {
        st.policy.noInternetLocations = (val == 1);
    }

    st.overall = EvaluateUpdateStatus(st);
    return st;
}

OperationResult DisableWindowsUpdate() {
    OperationResult res;
    if (!IsRunningAsAdmin()) {
        res.success = false;
        res.summaryKo = L"관리자 권한이 필요합니다.";
        res.summaryEn = L"Administrator privileges are required.";
        res.AddLog(
            L"Windows 업데이트 끄기 실패: 관리자 권한으로 실행해 주세요.",
            L"Disable Windows Update failed: please run as Administrator.");
        return res;
    }

    bool policyOk = true;
    LONG rc1 = WriteRegDword(HKEY_LOCAL_MACHINE, kPolicyAuKey, L"NoAutoUpdate", 1);
    LONG rc2 = WriteRegDword(HKEY_LOCAL_MACHINE, kPolicyAuKey, L"AUOptions", 2);
    LONG rc3 = WriteRegDword(HKEY_LOCAL_MACHINE, kPolicyAuKey, L"NoAutoRebootWithLoggedOnUsers", 1);
    LONG rc4 = WriteRegDword(HKEY_LOCAL_MACHINE, kPolicyWuKey, L"DisableWindowsUpdateAccess", 1);
    LONG rc5 = WriteRegDword(HKEY_LOCAL_MACHINE, kPolicyWuKey, L"DoNotConnectToWindowsUpdateInternetLocations", 1);

    if (rc1 == ERROR_SUCCESS && rc2 == ERROR_SUCCESS && rc3 == ERROR_SUCCESS &&
        rc4 == ERROR_SUCCESS && rc5 == ERROR_SUCCESS) {
        res.AddLog(
            L"정책 레지스트리 적용 완료 (NoAutoUpdate=1, 자동 재부팅 방지).",
            L"Group Policy registry keys applied (NoAutoUpdate=1, NoAutoReboot=1).");
    } else {
        policyOk = false;
        DWORD firstErr = static_cast<DWORD>(
            rc1 != ERROR_SUCCESS ? rc1 : (rc2 != ERROR_SUCCESS ? rc2 : (rc3 != ERROR_SUCCESS ? rc3 : (rc4 != ERROR_SUCCESS ? rc4 : rc5))));
        res.AddLog(
            L"정책 레지스트리 일부 쓰기 실패 (" + FormatWin32Error(firstErr) + L").",
            L"Failed to write one or more policy keys (" + FormatWin32Error(firstErr) + L").");
    }

    bool serviceOk = false;
    SC_HANDLE hScm = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
    if (!hScm) {
        DWORD err = GetLastError();
        res.AddLog(
            L"서비스 관리자(SCM) 열기 실패 (" + FormatWin32Error(err) + L").",
            L"Failed to open Service Control Manager (" + FormatWin32Error(err) + L").");
    } else {
        bool wuOk = StopAndDisableService(hScm, L"wuauserv", false, res);
        StopAndDisableService(hScm, L"UsoSvc", true, res);
        StopAndDisableService(hScm, L"WaaSMedicSvc", true, res);
        CloseServiceHandle(hScm);
        serviceOk = wuOk;
    }

    ToggleScheduledTasks(true, res);

    res.success = policyOk && serviceOk;
    if (res.success) {
        res.summaryKo = L"Windows 업데이트를 비활성화했습니다.";
        res.summaryEn = L"Windows Update has been disabled.";
    } else if (policyOk || serviceOk) {
        res.summaryKo = L"Windows 업데이트가 일부 차단되었습니다. 로그를 확인하세요.";
        res.summaryEn = L"Windows Update was partially disabled. Check log details.";
    } else {
        res.summaryKo = L"Windows 업데이트 비활성화에 실패했습니다.";
        res.summaryEn = L"Failed to disable Windows Update.";
    }
    return res;
}

OperationResult EnableWindowsUpdate() {
    OperationResult res;
    if (!IsRunningAsAdmin()) {
        res.success = false;
        res.summaryKo = L"관리자 권한이 필요합니다.";
        res.summaryEn = L"Administrator privileges are required.";
        res.AddLog(
            L"Windows 업데이트 복원 실패: 관리자 권한으로 실행해 주세요.",
            L"Enable Windows Update failed: please run as Administrator.");
        return res;
    }

    LONG rc1 = DeleteRegValueIfPresent(HKEY_LOCAL_MACHINE, kPolicyAuKey, L"NoAutoUpdate");
    LONG rc2 = DeleteRegValueIfPresent(HKEY_LOCAL_MACHINE, kPolicyAuKey, L"AUOptions");
    LONG rc3 = DeleteRegValueIfPresent(HKEY_LOCAL_MACHINE, kPolicyAuKey, L"NoAutoRebootWithLoggedOnUsers");
    LONG rc4 = DeleteRegValueIfPresent(HKEY_LOCAL_MACHINE, kPolicyWuKey, L"DisableWindowsUpdateAccess");
    LONG rc5 = DeleteRegValueIfPresent(HKEY_LOCAL_MACHINE, kPolicyWuKey, L"DoNotConnectToWindowsUpdateInternetLocations");

    bool policyOk = (rc1 == ERROR_SUCCESS && rc2 == ERROR_SUCCESS && rc3 == ERROR_SUCCESS &&
                     rc4 == ERROR_SUCCESS && rc5 == ERROR_SUCCESS);
    if (policyOk) {
        res.AddLog(
            L"차단 정책 레지스트리 값을 기본값으로 복원했습니다.",
            L"Removed custom Windows Update block policies.");
    } else {
        res.AddLog(
            L"정책 레지스트리 일부 삭제에 실패했습니다.",
            L"Failed to remove one or more policy values.");
    }

    bool serviceOk = false;
    SC_HANDLE hScm = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
    if (!hScm) {
        DWORD err = GetLastError();
        res.AddLog(
            L"서비스 관리자(SCM) 열기 실패 (" + FormatWin32Error(err) + L").",
            L"Failed to open Service Control Manager (" + FormatWin32Error(err) + L").");
    } else {
        bool wuOk = EnableServiceMode(hScm, L"wuauserv", SERVICE_DEMAND_START, true, false, res);
        EnableServiceMode(hScm, L"UsoSvc", SERVICE_AUTO_START, false, true, res);
        EnableServiceMode(hScm, L"WaaSMedicSvc", SERVICE_DEMAND_START, false, true, res);
        CloseServiceHandle(hScm);
        serviceOk = wuOk;
    }

    ToggleScheduledTasks(false, res);

    res.success = policyOk && serviceOk;
    if (res.success) {
        res.summaryKo = L"Windows 업데이트를 기본 상태로 복원했습니다.";
        res.summaryEn = L"Windows Update has been restored to defaults.";
    } else {
        res.summaryKo = L"Windows 업데이트 복원 중 일부 오류가 발생했습니다.";
        res.summaryEn = L"Some errors occurred while restoring Windows Update.";
    }
    return res;
}

}  // namespace wqt
