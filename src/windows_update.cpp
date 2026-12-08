#include "windows_update.h"

#include <windows.h>

#include <memory>
#include <vector>

#include "system_info.h"
#include "update_policy.h"
#include "update_tasks.h"

namespace wqt {
namespace {

constexpr wchar_t kServicesRoot[] = L"SYSTEM\\CurrentControlSet\\Services\\";
constexpr wchar_t kServiceBackup[] = L"SOFTWARE\\WinQuickTools\\UpdateRestore\\Services";

struct Service {
    const wchar_t* name;
    DWORD legacyStart;
    bool required;
};
constexpr Service kServices[] = {
    {L"UsoSvc", SERVICE_AUTO_START, false},
    {L"WaaSMedicSvc", SERVICE_DEMAND_START, false},
    {L"wuauserv", SERVICE_DEMAND_START, true},
};

using ScHandle = std::unique_ptr<std::remove_pointer_t<SC_HANDLE>, decltype(&CloseServiceHandle)>;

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
    if (ReadSetting(HKEY_LOCAL_MACHINE, regPath.c_str(), L"Start", startVal) == ERROR_SUCCESS) {
        snap.accessible = true;
        snap.startMode = MapStartType(startVal);
    }
    return snap;
}

DWORD ReadServiceState(SC_HANDLE service, DWORD& state) {
    SERVICE_STATUS_PROCESS info{};
    DWORD bytes = 0;
    if (!QueryServiceStatusEx(service, SC_STATUS_PROCESS_INFO, reinterpret_cast<BYTE*>(&info),
                              sizeof(info), &bytes)) return GetLastError();
    state = info.dwCurrentState;
    return ERROR_SUCCESS;
}

DWORD SetRunning(SC_HANDLE scm, const Service& spec, SC_HANDLE query, bool run) {
    DWORD state = 0;
    const DWORD target = run ? SERVICE_RUNNING : SERVICE_STOPPED;
    bool requested = false;
    const ULONGLONG deadline = GetTickCount64() + 12000;
    do {
        DWORD rc = ReadServiceState(query, state);
        if (rc != ERROR_SUCCESS || state == target) return rc;
        if (!requested && state != SERVICE_START_PENDING && state != SERVICE_STOP_PENDING) {
            ScHandle control(OpenServiceW(scm, spec.name, run ? SERVICE_START : SERVICE_STOP), CloseServiceHandle);
            if (!control) return GetLastError();
            SERVICE_STATUS status{};
            BOOL ok = run ? StartServiceW(control.get(), 0, nullptr)
                          : ControlService(control.get(), SERVICE_CONTROL_STOP, &status);
            if (!ok) {
                rc = GetLastError();
                if (rc != (run ? ERROR_SERVICE_ALREADY_RUNNING : ERROR_SERVICE_NOT_ACTIVE)) return rc;
            }
            requested = true;
        }
        Sleep(150);
    } while (GetTickCount64() < deadline);
    return ERROR_TIMEOUT;
}

DWORD ReadStartType(SC_HANDLE h, DWORD& mode) {
    DWORD size = 0;
    QueryServiceConfigW(h, nullptr, 0, &size);
    if (!size) return GetLastError();
    std::vector<BYTE> buf(size);
    auto* cfg = reinterpret_cast<QUERY_SERVICE_CONFIGW*>(buf.data());
    if (!QueryServiceConfigW(h, cfg, size, &size)) return GetLastError();
    mode = cfg->dwStartType;
    return ERROR_SUCCESS;
}

DWORD ChangeService(SC_HANDLE scm, const Service& spec, bool block, bool legacy) {
    // Store the startup type plus whether automatic start was delayed and the service was active.
    constexpr DWORD delayed = 0x100, running = 0x200;
    DWORD original = 0;
    LONG saved = ReadSetting(HKEY_LOCAL_MACHINE, kServiceBackup, spec.name, original);
    if (saved != ERROR_SUCCESS && saved != ERROR_FILE_NOT_FOUND) return saved;
    if (!block && !legacy && saved == ERROR_FILE_NOT_FOUND) return ERROR_SUCCESS;

    ScHandle query(OpenServiceW(scm, spec.name, SERVICE_QUERY_CONFIG | SERVICE_QUERY_STATUS), CloseServiceHandle);
    if (!query) {
        DWORD rc = GetLastError();
        return !spec.required && rc == ERROR_SERVICE_DOES_NOT_EXIST ? ERROR_SUCCESS : rc;
    }
    DWORD mode = 0, state = 0;
    DWORD rc = ReadStartType(query.get(), mode);
    if (rc != ERROR_SUCCESS) return rc;
    rc = ReadServiceState(query.get(), state);
    if (rc != ERROR_SUCCESS) return rc;

    if (saved == ERROR_FILE_NOT_FOUND) {
        if (!block && mode != SERVICE_DISABLED) return ERROR_SUCCESS;
        original = legacy && mode == SERVICE_DISABLED ? spec.legacyStart : mode;
        if (state != SERVICE_STOPPED && state != SERVICE_STOP_PENDING) original |= running;
        if (mode == SERVICE_AUTO_START) {
            SERVICE_DELAYED_AUTO_START_INFO info{};
            DWORD needed = 0;
            if (!QueryServiceConfig2W(query.get(), SERVICE_CONFIG_DELAYED_AUTO_START_INFO,
                                      reinterpret_cast<BYTE*>(&info), sizeof(info), &needed)) return GetLastError();
            if (info.fDelayedAutostart) original |= delayed;
        }
        rc = WriteSetting(HKEY_LOCAL_MACHINE, kServiceBackup, spec.name, original);
        if (rc != ERROR_SUCCESS) return rc;
    }
    const DWORD target = block ? SERVICE_DISABLED : original & 0xff;
    if (mode != target) {
        ScHandle change(OpenServiceW(scm, spec.name, SERVICE_CHANGE_CONFIG), CloseServiceHandle);
        if (!change) return GetLastError();
        if (!ChangeServiceConfigW(change.get(), SERVICE_NO_CHANGE, target, SERVICE_NO_CHANGE,
                                  nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr)) return GetLastError();
    }
    if (!block && target == SERVICE_AUTO_START) {
        SERVICE_DELAYED_AUTO_START_INFO info{};
        DWORD needed = 0;
        if (!QueryServiceConfig2W(query.get(), SERVICE_CONFIG_DELAYED_AUTO_START_INFO,
                                  reinterpret_cast<BYTE*>(&info), sizeof(info), &needed)) return GetLastError();
        const BOOL wanted = (original & delayed) != 0;
        if (info.fDelayedAutostart != wanted) {
            ScHandle change(OpenServiceW(scm, spec.name, SERVICE_CHANGE_CONFIG), CloseServiceHandle);
            if (!change) return GetLastError();
            info.fDelayedAutostart = wanted;
            if (!ChangeServiceConfig2W(change.get(), SERVICE_CONFIG_DELAYED_AUTO_START_INFO, &info)) return GetLastError();
        }
    }
    rc = ReadStartType(query.get(), mode);
    if (rc != ERROR_SUCCESS || mode != target) return rc == ERROR_SUCCESS ? ERROR_INVALID_DATA : rc;
    if (block) return SetRunning(scm, spec, query.get(), false);
    if (target != SERVICE_DISABLED && (spec.required || (original & running)))
        return SetRunning(scm, spec, query.get(), true);
    return ERROR_SUCCESS;
}

class UpdateLock {
public:
    bool Acquire() {
        handle_ = CreateMutexW(nullptr, FALSE, L"Global\\WinQuickTools_UpdateChanges");
        if (handle_) {
            DWORD wait = WaitForSingleObject(handle_, 0);
            owned_ = wait == WAIT_OBJECT_0 || wait == WAIT_ABANDONED;
        }
        return owned_;
    }
    ~UpdateLock() {
        if (owned_) ReleaseMutex(handle_);
        if (handle_) CloseHandle(handle_);
    }
private:
    HANDLE handle_ = nullptr;
    bool owned_ = false;
};

void LogError(OperationResult& res, const std::wstring& name, DWORD rc) {
    const std::wstring detail = name + L" (" + FormatWin32Error(rc) + L")";
    res.AddLog(L"확인·변경 실패 · " + detail, L"Check/change failed · " + detail);
}

OperationResult ChangeUpdate(bool block, WindowsUpdateStatus& after) {
    OperationResult res;
    UpdateLock lock;
    if (!IsRunningAsAdmin() || !lock.Acquire()) {
        res.summaryKo = L"관리자 권한과 다른 세션의 업데이트 작업을 확인하세요.";
        res.summaryEn = L"Check administrator access and other sessions for an update operation.";
        res.AddLog(res.summaryKo, res.summaryEn);
        after = QueryWindowsUpdateStatus();
        return res;
    }

    DWORD legacy = 0;
    LONG rc = ReadSetting(HKEY_LOCAL_MACHINE, kRestoreKey, L"LegacyV1", legacy);
    if (rc == ERROR_FILE_NOT_FOUND) {
        legacy = MatchesLegacyBlock(HKEY_LOCAL_MACHINE);
        if (!block && !legacy) {
            after = QueryWindowsUpdateStatus();
            res.success = after.overall == UpdateOverallState::Enabled;
            res.summaryKo = L"복원할 WinQuickTools 차단 기록이 없습니다.";
            res.summaryEn = L"No WinQuickTools block settings to restore.";
            return res;
        }
        rc = WriteSetting(HKEY_LOCAL_MACHINE, kRestoreKey, L"LegacyV1", legacy);
    }
    if (rc != ERROR_SUCCESS) {
        LogError(res, kRestoreKey, rc);
        res.summaryKo = L"원래 설정의 복원 기록을 열 수 없습니다.";
        res.summaryEn = L"Could not open the saved update settings.";
        after = QueryWindowsUpdateStatus();
        return res;
    }
    bool ok = ChangeUpdatePolicies(HKEY_LOCAL_MACHINE, block, legacy != 0, res);
    ScHandle scm(OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT), CloseServiceHandle);
    if (!scm) {
        LogError(res, L"SCM", GetLastError());
        ok = false;
    } else {
        for (const auto& spec : kServices) {
            DWORD error = ChangeService(scm.get(), spec, block, legacy != 0);
            if (error != ERROR_SUCCESS) { LogError(res, spec.name, error); ok = false; }
        }
    }
    auto tasks = VisitUpdateTasks(block ? TaskAction::Block : TaskAction::Restore, legacy != 0, &res);
    ok = tasks.readable && ok;
    if (!block && ok) {
        rc = RegDeleteTreeW(HKEY_LOCAL_MACHINE, kRestoreKey);
        if (rc != ERROR_SUCCESS) { LogError(res, kRestoreKey, rc); ok = false; }
    }
    after = QueryWindowsUpdateStatus();
    res.AddLog(FormatUpdateDetailLine(after, Lang::Ko), FormatUpdateDetailLine(after, Lang::En));
    res.success = ok && (!block || after.overall == UpdateOverallState::Disabled);
    if (block) {
        res.summaryKo = res.success ? L"Windows 업데이트 차단을 확인했습니다." : L"전체 차단을 확인하지 못했습니다. 작업 로그를 확인하세요.";
        res.summaryEn = res.success ? L"Verified Windows Update is blocked." : L"Could not verify a full block. Check the activity log.";
    } else {
        res.summaryKo = res.success ? L"Windows 업데이트 설정을 복원했습니다." : L"복원이 완료되지 않았습니다. 작업 로그를 확인하세요.";
        res.summaryEn = res.success ? L"Restored Windows Update settings." : L"Restore incomplete. Check the activity log.";
    }
    return res;
}

}  // namespace

WindowsUpdateStatus QueryWindowsUpdateStatus() {
    WindowsUpdateStatus st;
    ScHandle scm(OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT), CloseServiceHandle);
    st.wuauserv = QueryServiceSnapshot(scm.get(), L"wuauserv");
    st.usoSvc = QueryServiceSnapshot(scm.get(), L"UsoSvc");
    st.waasMedicSvc = QueryServiceSnapshot(scm.get(), L"WaaSMedicSvc");
    DWORD legacy = 0;
    st.blockRequested = ReadSetting(HKEY_LOCAL_MACHINE, kRestoreKey, L"LegacyV1", legacy) == ERROR_SUCCESS;
    st.policy = QueryUpdatePolicies(HKEY_LOCAL_MACHINE);
    st.tasks = VisitUpdateTasks(TaskAction::Inspect, false, nullptr);
    st.overall = EvaluateUpdateStatus(st);
    return st;
}

OperationResult DisableWindowsUpdate(WindowsUpdateStatus& after) { return ChangeUpdate(true, after); }
OperationResult EnableWindowsUpdate(WindowsUpdateStatus& after) { return ChangeUpdate(false, after); }

}  // namespace wqt
