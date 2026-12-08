#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace wqt {

enum class Lang {
    Ko,
    En,
};

enum class ServiceStartMode {
    Unknown,
    Auto,
    Demand,
    Disabled,
    NotFound,
};

enum class ServiceRunState {
    Unknown,
    Stopped,
    Running,
    Pending,
    NotFound,
};

struct ServiceSnapshot {
    std::wstring name;
    ServiceStartMode startMode = ServiceStartMode::Unknown;
    ServiceRunState runState = ServiceRunState::Unknown;
    bool accessible = false;
};

struct UpdatePolicySnapshot {
    bool noAutoUpdate = false;
    bool disableUpdateAccess = false;
    bool blankUpdateSource = false;
    bool readable = false;
    unsigned applied = 0;
    unsigned total = 0;
};

struct UpdateTasksSnapshot {
    unsigned installed = 0;
    unsigned disabled = 0;
    bool readable = false;
};

enum class UpdateOverallState {
    Unknown,
    Disabled,
    Partial,
    Enabled,
};

struct WindowsUpdateStatus {
    ServiceSnapshot wuauserv{L"wuauserv"};
    ServiceSnapshot usoSvc{L"UsoSvc"};
    ServiceSnapshot waasMedicSvc{L"WaaSMedicSvc"};
    UpdatePolicySnapshot policy;
    UpdateTasksSnapshot tasks;
    bool blockRequested = false;
    UpdateOverallState overall = UpdateOverallState::Unknown;
};

struct ProcessSessionEntry {
    uint32_t pid = 0;
    uint32_t sessionId = 0;
};

struct RdpClipStatus {
    bool isRemoteSession = false;
    uint32_t currentSessionId = 0;
    std::vector<uint32_t> currentSessionPids;
    size_t otherSessionCount = 0;
};

struct OperationLogEntry {
    std::wstring textKo;
    std::wstring textEn;
};

struct OperationResult {
    bool success = false;
    std::wstring summaryKo;
    std::wstring summaryEn;
    std::vector<OperationLogEntry> logs;

    void AddLog(const std::wstring& ko, const std::wstring& en) {
        logs.push_back({ko, en});
    }
};

// Pure evaluation helpers (covered by native Linux unit tests)
UpdateOverallState EvaluateUpdateStatus(const WindowsUpdateStatus& status);

void PartitionRdpClipProcesses(
    const std::vector<ProcessSessionEntry>& entries,
    uint32_t currentSessionId,
    std::vector<uint32_t>& outCurrentPids,
    size_t& outOtherCount);

std::wstring FormatServiceState(const ServiceSnapshot& svc, Lang lang);
std::wstring FormatUpdateDetailLine(const WindowsUpdateStatus& status, Lang lang);
std::wstring FormatRdpDetailLine(const RdpClipStatus& status, Lang lang);
std::wstring FormatPidList(const std::vector<uint32_t>& pids);

}  // namespace wqt
