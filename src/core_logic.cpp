#include "core_logic.h"

#include <algorithm>
#include <sstream>

namespace wqt {

UpdateOverallState EvaluateUpdateStatus(const WindowsUpdateStatus& status) {
    const auto& wu = status.wuauserv;
    const bool wuPresent = wu.accessible &&
                           wu.startMode != ServiceStartMode::Unknown &&
                           wu.startMode != ServiceStartMode::NotFound;
    const bool wuDisabled = wu.startMode == ServiceStartMode::Disabled;
    const bool wuStopped = wu.runState == ServiceRunState::Stopped;
    const bool policyBlocks = status.policy.noAutoUpdate;

    if (!wuPresent && !policyBlocks) {
        return UpdateOverallState::Unknown;
    }

    // Fully disabled: wuauserv disabled + stopped + NoAutoUpdate policy enabled
    if (wuDisabled && wuStopped && policyBlocks) {
        return UpdateOverallState::Disabled;
    }

    // Partially blocked: either wuauserv is disabled or policy blocks auto updates
    if (wuDisabled || policyBlocks) {
        return UpdateOverallState::Partial;
    }

    return UpdateOverallState::Enabled;
}

void PartitionRdpClipProcesses(
    const std::vector<ProcessSessionEntry>& entries,
    uint32_t currentSessionId,
    std::vector<uint32_t>& outCurrentPids,
    size_t& outOtherCount) {
    outCurrentPids.clear();
    outOtherCount = 0;

    for (const auto& entry : entries) {
        if (entry.sessionId == currentSessionId) {
            outCurrentPids.push_back(entry.pid);
        } else {
            ++outOtherCount;
        }
    }

    std::sort(outCurrentPids.begin(), outCurrentPids.end());
}

std::wstring FormatServiceState(const ServiceSnapshot& svc, Lang lang) {
    if (svc.startMode == ServiceStartMode::NotFound || svc.runState == ServiceRunState::NotFound) {
        return lang == Lang::Ko ? L"미설치" : L"Not installed";
    }
    if (!svc.accessible) {
        return lang == Lang::Ko ? L"조회 불가" : L"Unavailable";
    }

    std::wstring runStr;
    switch (svc.runState) {
        case ServiceRunState::Running:
            runStr = (lang == Lang::Ko) ? L"실행 중" : L"Running";
            break;
        case ServiceRunState::Stopped:
            runStr = (lang == Lang::Ko) ? L"중지됨" : L"Stopped";
            break;
        case ServiceRunState::Pending:
            runStr = (lang == Lang::Ko) ? L"전환 중" : L"Pending";
            break;
        default:
            runStr = (lang == Lang::Ko) ? L"알 수 없음" : L"Unknown";
            break;
    }

    std::wstring startStr;
    switch (svc.startMode) {
        case ServiceStartMode::Auto:
            startStr = (lang == Lang::Ko) ? L"자동" : L"Auto";
            break;
        case ServiceStartMode::Demand:
            startStr = (lang == Lang::Ko) ? L"수동" : L"Manual";
            break;
        case ServiceStartMode::Disabled:
            startStr = (lang == Lang::Ko) ? L"사용 안 함" : L"Disabled";
            break;
        default:
            startStr = (lang == Lang::Ko) ? L"?" : L"?";
            break;
    }

    return runStr + L" (" + startStr + L")";
}

std::wstring FormatUpdateDetailLine(const WindowsUpdateStatus& status, Lang lang) {
    std::wostringstream oss;
    oss << L"wuauserv: " << FormatServiceState(status.wuauserv, lang);
    if (status.usoSvc.startMode != ServiceStartMode::NotFound) {
        oss << L"  ·  UsoSvc: " << FormatServiceState(status.usoSvc, lang);
    }
    if (lang == Lang::Ko) {
        oss << L"  ·  자동업데이트 정책: " << (status.policy.noAutoUpdate ? L"차단" : L"기본");
    } else {
        oss << L"  ·  Policy: " << (status.policy.noAutoUpdate ? L"Blocked" : L"Default");
    }
    return oss.str();
}

std::wstring FormatPidList(const std::vector<uint32_t>& pids) {
    std::wostringstream oss;
    for (size_t i = 0; i < pids.size(); ++i) {
        if (i > 0) {
            oss << L", ";
        }
        oss << pids[i];
    }
    return oss.str();
}

std::wstring FormatRdpDetailLine(const RdpClipStatus& status, Lang lang) {
    std::wostringstream oss;
    if (lang == Lang::Ko) {
        oss << L"현재 세션 #" << status.currentSessionId
            << (status.isRemoteSession ? L" (RDP 원격 세션)" : L" (로컬 콘솔 세션)");
        if (!status.currentSessionPids.empty()) {
            oss << L"  ·  PID: " << FormatPidList(status.currentSessionPids);
        }
        if (status.otherSessionCount > 0) {
            oss << L"  ·  타 세션: " << status.otherSessionCount << L"개 (보존)";
        }
    } else {
        oss << L"Session #" << status.currentSessionId
            << (status.isRemoteSession ? L" (RDP Remote)" : L" (Local Console)");
        if (!status.currentSessionPids.empty()) {
            oss << L"  ·  PID: " << FormatPidList(status.currentSessionPids);
        }
        if (status.otherSessionCount > 0) {
            oss << L"  ·  Other sessions: " << status.otherSessionCount << L" (untouched)";
        }
    }
    return oss.str();
}

}  // namespace wqt
