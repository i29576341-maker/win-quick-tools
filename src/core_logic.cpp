#include "core_logic.h"

#include <algorithm>
#include <sstream>

namespace wqt {

UpdateOverallState EvaluateUpdateStatus(const WindowsUpdateStatus& status) {
    auto stoppedAndDisabled = [](const ServiceSnapshot& svc) {
        return svc.accessible && svc.startMode == ServiceStartMode::Disabled &&
               svc.runState == ServiceRunState::Stopped;
    };
    auto optionalBlocked = [&](const ServiceSnapshot& svc) {
        return stoppedAndDisabled(svc) || (svc.accessible && svc.startMode == ServiceStartMode::NotFound);
    };
    const auto& wu = status.wuauserv;
    const auto& policy = status.policy;
    if (stoppedAndDisabled(wu) && optionalBlocked(status.usoSvc) && optionalBlocked(status.waasMedicSvc) &&
        policy.readable && policy.total > 0 && policy.applied == policy.total &&
        status.tasks.readable && status.tasks.disabled == status.tasks.installed) {
        return UpdateOverallState::Disabled;
    }
    if (status.blockRequested || policy.noAutoUpdate || policy.disableUpdateAccess ||
        policy.blankUpdateSource || wu.startMode == ServiceStartMode::Disabled) {
        return UpdateOverallState::Partial;
    }
    if (!wu.accessible || wu.startMode == ServiceStartMode::Unknown ||
        wu.startMode == ServiceStartMode::NotFound || !policy.readable) {
        return UpdateOverallState::Unknown;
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
    oss << (lang == Lang::Ko ? L"  ·  차단 정책 " : L"  ·  Policies ")
        << status.policy.applied << L"/" << status.policy.total;
    oss << (lang == Lang::Ko ? L"  ·  꺼진 작업 " : L"  ·  Tasks off ");
    if (status.tasks.readable) oss << status.tasks.disabled << L"/" << status.tasks.installed;
    else oss << L"?";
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
