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
    // 1. Fully disabled
    {
        WindowsUpdateStatus st;
        st.wuauserv.accessible = true;
        st.wuauserv.startMode = ServiceStartMode::Disabled;
        st.wuauserv.runState = ServiceRunState::Stopped;
        st.policy.noAutoUpdate = true;
        Expect(EvaluateUpdateStatus(st) == UpdateOverallState::Disabled,
               "Disabled wuauserv + stopped + policy should be Disabled");
    }

    // 2. Policy blocked only (wuauserv still Manual)
    {
        WindowsUpdateStatus st;
        st.wuauserv.accessible = true;
        st.wuauserv.startMode = ServiceStartMode::Demand;
        st.wuauserv.runState = ServiceRunState::Stopped;
        st.policy.noAutoUpdate = true;
        Expect(EvaluateUpdateStatus(st) == UpdateOverallState::Partial,
               "Policy only without disabled service should be Partial");
    }

    // 3. Service disabled only (policy not set)
    {
        WindowsUpdateStatus st;
        st.wuauserv.accessible = true;
        st.wuauserv.startMode = ServiceStartMode::Disabled;
        st.wuauserv.runState = ServiceRunState::Stopped;
        st.policy.noAutoUpdate = false;
        Expect(EvaluateUpdateStatus(st) == UpdateOverallState::Partial,
               "Disabled service without policy should be Partial");
    }

    // 4. Service disabled + policy set, but service still running
    {
        WindowsUpdateStatus st;
        st.wuauserv.accessible = true;
        st.wuauserv.startMode = ServiceStartMode::Disabled;
        st.wuauserv.runState = ServiceRunState::Running;
        st.policy.noAutoUpdate = true;
        Expect(EvaluateUpdateStatus(st) == UpdateOverallState::Partial,
               "Disabled service still running should be Partial");
    }

    // 5. Default enabled state
    {
        WindowsUpdateStatus st;
        st.wuauserv.accessible = true;
        st.wuauserv.startMode = ServiceStartMode::Demand;
        st.wuauserv.runState = ServiceRunState::Running;
        st.policy.noAutoUpdate = false;
        Expect(EvaluateUpdateStatus(st) == UpdateOverallState::Enabled,
               "Default wuauserv + no policy should be Enabled");
    }

    // 6. Unknown when inaccessible and no policy
    {
        WindowsUpdateStatus st;
        st.wuauserv.accessible = false;
        st.policy.noAutoUpdate = false;
        Expect(EvaluateUpdateStatus(st) == UpdateOverallState::Unknown,
               "Inaccessible service + no policy should be Unknown");
    }

    // 7. Unknown when wuauserv service is not installed and no policy
    {
        WindowsUpdateStatus st;
        st.wuauserv.accessible = true;
        st.wuauserv.startMode = ServiceStartMode::NotFound;
        st.wuauserv.runState = ServiceRunState::NotFound;
        st.policy.noAutoUpdate = false;
        Expect(EvaluateUpdateStatus(st) == UpdateOverallState::Unknown,
               "NotFound service + no policy should be Unknown");
    }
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
