#include "core_logic.h"

#include <cstdlib>
#include <iostream>

using namespace wqt;

namespace {

int g_failures = 0;

void Expect(bool cond, const char* msg) {
    if (!cond) {
        std::cerr << "[FAIL] " << msg << "\n";
        ++g_failures;
    }
}

void TestEvaluateUpdateStatus() {
    WindowsUpdateStatus active;
    active.wuauserv = {L"wuauserv", ServiceStartMode::Demand, ServiceRunState::Running, true};
    active.policy.readable = true;
    active.policy.total = 16;
    active.tasks = {6, 2, true};  // Some tasks ship disabled.
    Expect(EvaluateUpdateStatus(active) == UpdateOverallState::Enabled, "Normal system is Enabled");
    active.policy.readable = false;
    Expect(EvaluateUpdateStatus(active) == UpdateOverallState::Unknown, "Unreadable policies are Unknown");
    Expect(EvaluateUpdateStatus({}) == UpdateOverallState::Unknown, "Unavailable system is Unknown");

    WindowsUpdateStatus blocked;
    blocked.wuauserv = {L"wuauserv", ServiceStartMode::Disabled, ServiceRunState::Stopped, true};
    blocked.usoSvc = {L"UsoSvc", ServiceStartMode::Auto, ServiceRunState::Running, true};
    blocked.waasMedicSvc = {L"WaaSMedicSvc", ServiceStartMode::NotFound, ServiceRunState::NotFound, true};
    blocked.policy.noAutoUpdate = true;
    Expect(EvaluateUpdateStatus(blocked) == UpdateOverallState::Partial,
           "Old block with active orchestrator and manual scan available must be Partial");

    blocked.policy.readable = true;
    blocked.policy.applied = blocked.policy.total = 16;
    blocked.tasks = {7, 7, true};
    Expect(EvaluateUpdateStatus(blocked) == UpdateOverallState::Partial, "Running orchestrator prevents full block");
    blocked.usoSvc = {L"UsoSvc", ServiceStartMode::Disabled, ServiceRunState::Stopped, true};
    Expect(EvaluateUpdateStatus(blocked) == UpdateOverallState::Disabled, "Absent optional service is supported");
    auto incomplete = blocked;
    incomplete.policy.applied--;
    Expect(EvaluateUpdateStatus(incomplete) == UpdateOverallState::Partial, "A single missing policy is Partial");
    incomplete = blocked;
    incomplete.tasks.disabled--;
    Expect(EvaluateUpdateStatus(incomplete) == UpdateOverallState::Partial, "Re-enabled task invalidates full block");
    incomplete = blocked;
    incomplete.tasks.readable = false;
    Expect(EvaluateUpdateStatus(incomplete) == UpdateOverallState::Partial, "Unverified tasks prevent full block");
    incomplete = blocked;
    incomplete.waasMedicSvc = {};
    Expect(EvaluateUpdateStatus(incomplete) == UpdateOverallState::Partial, "Inaccessible Medic is not absent");
    incomplete = blocked;
    incomplete.wuauserv.runState = ServiceRunState::Pending;
    Expect(EvaluateUpdateStatus(incomplete) == UpdateOverallState::Partial, "Pending stop is not a full block");
    incomplete = blocked;
    incomplete.wuauserv = {L"wuauserv", ServiceStartMode::NotFound, ServiceRunState::NotFound, true};
    Expect(EvaluateUpdateStatus(incomplete) == UpdateOverallState::Partial, "Required service must be present");
    active.policy = {};
    active.policy.disableUpdateAccess = true;
    Expect(EvaluateUpdateStatus(active) == UpdateOverallState::Partial, "A manual scan block alone is Partial");

}

void TestPartitionRdpClipProcesses() {
    std::vector<ProcessSessionEntry> entries = {
        {4100, 2},
        {1200, 1},
        {3050, 2},
        {8800, 3},
    };
    std::vector<uint32_t> current;
    size_t others = 0;

    PartitionRdpClipProcesses(entries, 2, current, others);
    Expect(current.size() == 2, "Should find 2 rdpclip instances in session 2");
    Expect(current[0] == 3050 && current[1] == 4100, "PIDs should be sorted ascending");
    Expect(others == 2, "Should count 2 instances in other sessions without touching them");

    PartitionRdpClipProcesses(entries, 9, current, others);
    Expect(current.empty(), "Non-matching session should return empty current PIDs");
    Expect(others == 4, "All 4 instances belong to other sessions");
}

void TestFormatting() {
    WindowsUpdateStatus wu;
    wu.wuauserv = {L"wuauserv", ServiceStartMode::Disabled, ServiceRunState::Stopped, true};
    wu.usoSvc = {L"UsoSvc", ServiceStartMode::Disabled, ServiceRunState::Stopped, true};
    wu.policy.noAutoUpdate = true;

    std::wstring ko = FormatUpdateDetailLine(wu, Lang::Ko);
    std::wstring en = FormatUpdateDetailLine(wu, Lang::En);
    Expect(ko.find(L"wuauserv:") != std::wstring::npos, "KO detail includes wuauserv");
    Expect(ko.find(L"차단") != std::wstring::npos, "KO detail includes blocked policy");
    Expect(en.find(L"Disabled") != std::wstring::npos, "EN detail includes Disabled");

    RdpClipStatus rdp;
    rdp.isRemoteSession = true;
    rdp.currentSessionId = 2;
    rdp.currentSessionPids = {2048};
    rdp.otherSessionCount = 1;

    std::wstring rdpKo = FormatRdpDetailLine(rdp, Lang::Ko);
    std::wstring rdpEn = FormatRdpDetailLine(rdp, Lang::En);
    Expect(rdpKo.find(L"RDP") != std::wstring::npos && rdpKo.find(L"2048") != std::wstring::npos,
           "KO RDP detail includes RDP label and PID");
    Expect(rdpEn.find(L"untouched") != std::wstring::npos,
           "EN RDP detail reports other sessions untouched");
}

}  // namespace

int main() {
    TestEvaluateUpdateStatus();
    TestPartitionRdpClipProcesses();
    TestFormatting();

    if (g_failures > 0) {
        std::cerr << g_failures << " test(s) failed.\n";
        return EXIT_FAILURE;
    }
    std::cout << "All core_logic tests passed!\n";
    return EXIT_SUCCESS;
}
