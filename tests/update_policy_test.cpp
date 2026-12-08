#include "update_policy.h"

#include <cstring>
#include <iostream>

using namespace wqt;

namespace {
int failures = 0;
void Check(bool ok, const char* message) {
    if (!ok) { ++failures; std::cerr << "[FAIL] " << message << '\n'; }
}
constexpr wchar_t kWu[] = L"SOFTWARE\\Policies\\Microsoft\\Windows\\WindowsUpdate";
constexpr wchar_t kAu[] = L"SOFTWARE\\Policies\\Microsoft\\Windows\\WindowsUpdate\\AU";

void TestPolicies(HKEY root) {
    HKEY wu = nullptr;
    if (RegCreateKeyExW(root, kWu, 0, nullptr, 0, KEY_ALL_ACCESS, nullptr, &wu, nullptr) != ERROR_SUCCESS) {
        Check(false, "Create private WindowsUpdate key");
        return;
    }
    constexpr wchar_t wsus[] = L"http://internal.example.test:8530";
    Check(RegSetValueExW(wu, L"WUServer", 0, REG_SZ, reinterpret_cast<const BYTE*>(wsus), sizeof(wsus)) == 0,
          "Seed existing enterprise WSUS");
    Check(WriteSetting(root, kAu, L"AUOptions", 4) == 0, "Seed existing auto-update policy");
    Check(WriteSetting(root, kWu, L"Unrelated", 42) == 0, "Seed unrelated policy");

    OperationResult log;
    Check(ChangeUpdatePolicies(root, true, false, log), "Apply block");
    wchar_t url[128]{};
    DWORD size = sizeof(url);
    Check(RegGetValueW(wu, nullptr, L"WUServer", RRF_RT_REG_SZ, nullptr, url, &size) == 0 &&
          wcscmp(url, L" ") == 0, "Use the single-space offline source");
    DWORD value = 0;
    Check(ReadSetting(root, kWu, L"SetDisableUXWUAccess", value) == 0 && value == 1, "Block manual scans");
    auto policy = QueryUpdatePolicies(root);
    Check(policy.readable && policy.total == 16 && policy.applied == policy.total, "Read back every policy");

    Check(ForgetSetting(root, kWu, L"SetPolicyDrivenUpdateSourceForDriverUpdates") == 0, "Simulate drift");
    Check(QueryUpdatePolicies(root).applied + 1 == policy.total, "Detect a lost scan source");
    Check(ChangeUpdatePolicies(root, true, false, log), "Reapply block");
    Check(WriteSetting(root, kWu, L"SetPolicyDrivenUpdateSourceForOtherUpdates", 0) == 0,
          "Simulate independently edited policy");
    Check(ChangeUpdatePolicies(root, false, false, log), "Restore block");
    size = sizeof(url);
    Check(RegGetValueW(wu, nullptr, L"WUServer", RRF_RT_REG_SZ, nullptr, url, &size) == 0 &&
          size == sizeof(wsus) && std::memcmp(wsus, url, size) == 0, "Restore original WSUS type and bytes");
    Check(ReadSetting(root, kAu, L"AUOptions", value) == 0 && value == 4, "Restore original auto-update policy");
    Check(ReadSetting(root, kWu, L"SetDisableUXWUAccess", value) == ERROR_FILE_NOT_FOUND, "Restore absent policy");
    Check(ReadSetting(root, kWu, L"SetPolicyDrivenUpdateSourceForOtherUpdates", value) == 0 && value == 0,
          "Keep independently edited policy");
    Check(ReadSetting(root, kWu, L"Unrelated", value) == 0 && value == 42, "Keep unrelated policy");
    Check(ChangeUpdatePolicies(root, false, false, log), "Repeat restore");

    Check(WriteSetting(root, kAu, L"NoAutoUpdate", 1) == 0 && WriteSetting(root, kAu, L"AUOptions", 2) == 0 &&
          WriteSetting(root, kAu, L"NoAutoRebootWithLoggedOnUsers", 1) == 0 &&
          WriteSetting(root, kWu, L"DisableWindowsUpdateAccess", 1) == 0 &&
          WriteSetting(root, kWu, L"DoNotConnectToWindowsUpdateInternetLocations", 1) == 0, "Seed v1 block");
    Check(MatchesLegacyBlock(root), "Recognize v1 block");
    Check(ChangeUpdatePolicies(root, true, true, log) && ChangeUpdatePolicies(root, false, true, log),
          "Upgrade and restore v1 block");
    Check(ReadSetting(root, kAu, L"NoAutoUpdate", value) == ERROR_FILE_NOT_FOUND, "Release v1 block after upgrade");
    size = sizeof(url);
    Check(RegGetValueW(wu, nullptr, L"WUServer", RRF_RT_REG_SZ, nullptr, url, &size) == 0 &&
          wcscmp(url, wsus) == 0, "Keep enterprise WSUS through v1 upgrade");
    Check(WriteSetting(root, kAu, L"NoAutoUpdate", 1) == 0 &&
          WriteSetting(root, kWu, L"DisableWindowsUpdateAccess", 1) == 0, "Seed partial v1 policy block");
    Check(!MatchesLegacyBlock(root), "Ordinary policies alone are not evidence of a partial v1 installation");
    Check(WriteSetting(root, L"SYSTEM\\CurrentControlSet\\Services\\wuauserv", L"Start", SERVICE_DISABLED) == 0 &&
          MatchesLegacyBlock(root), "Recognize a disabled service plus a partial v1 policy block");
    Check(ChangeUpdatePolicies(root, false, true, log), "Directly restore a partial v1 installation");
    Check(ReadSetting(root, kAu, L"NoAutoUpdate", value) == ERROR_FILE_NOT_FOUND,
          "Direct restore releases remaining v1 policies");
    RegCloseKey(wu);
}
}  // namespace

int main() {
    // Exercise the real registry APIs in a disposable HKCU subkey, including on CI.
    const auto path = L"Software\\WinQuickToolsPolicyTest-" + std::to_wstring(GetCurrentProcessId()) +
                      L"-" + std::to_wstring(GetTickCount64());
    HKEY root;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, path.c_str(), 0, nullptr, 0, KEY_ALL_ACCESS,
                        nullptr, &root, nullptr) != ERROR_SUCCESS) return 1;
    TestPolicies(root);
    RegCloseKey(root);
    if (RegDeleteTreeW(HKEY_CURRENT_USER, path.c_str()) != ERROR_SUCCESS) return 1;
    if (!failures) std::cout << "All update policy registry tests passed.\n";
    return failures ? 1 : 0;
}
