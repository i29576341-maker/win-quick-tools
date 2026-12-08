#include "update_policy.h"

#include <cstring>

namespace wqt {
namespace {

constexpr wchar_t kWu[] = L"SOFTWARE\\Policies\\Microsoft\\Windows\\WindowsUpdate";
constexpr wchar_t kAu[] = L"SOFTWARE\\Policies\\Microsoft\\Windows\\WindowsUpdate\\AU";
constexpr wchar_t kPolicyBackup[] = L"SOFTWARE\\WinQuickTools\\UpdateRestore\\Policies";

enum class Target { One, Two, Space };
struct Policy {
    const wchar_t* key;
    const wchar_t* name;
    Target target;
    bool legacy = false;
};
constexpr Policy kPolicies[] = {
    {kAu, L"NoAutoUpdate", Target::One, true},
    {kAu, L"AUOptions", Target::Two, true},
    {kAu, L"NoAutoRebootWithLoggedOnUsers", Target::One, true},
    {kWu, L"DisableWindowsUpdateAccess", Target::One, true},
    {kWu, L"DoNotConnectToWindowsUpdateInternetLocations", Target::One, true},
    {kWu, L"SetDisableUXWUAccess", Target::One},
    {kWu, L"WUServer", Target::Space},
    {kWu, L"WUStatusServer", Target::Space},
    {kWu, L"UpdateServiceUrlAlternate", Target::Space},
    {kAu, L"UseWUServer", Target::One},
    {kWu, L"SetPolicyDrivenUpdateSourceForFeatureUpdates", Target::One},
    {kWu, L"SetPolicyDrivenUpdateSourceForQualityUpdates", Target::One},
    {kWu, L"SetPolicyDrivenUpdateSourceForDriverUpdates", Target::One},
    {kWu, L"SetPolicyDrivenUpdateSourceForOtherUpdates", Target::One},
    {kAu, L"UseUpdateClassPolicySource", Target::One},
    {kWu, L"DisableDualScan", Target::One},  // Older Windows 10 and Server versions.
};

struct Value {
    DWORD type = REG_NONE;
    std::vector<BYTE> bytes;
};

Value MakeValue(DWORD type, const void* data, size_t size) {
    const BYTE* first = static_cast<const BYTE*>(data);
    return {type, {first, first + size}};
}

Value Expected(const Policy& p) {
    if (p.target == Target::Space) {
        constexpr wchar_t space[] = L" ";
        return MakeValue(REG_SZ, space, sizeof(space));
    }
    const DWORD value = p.target == Target::Two ? 2 : 1;
    return MakeValue(REG_DWORD, &value, sizeof(value));
}

LONG ReadValue(HKEY root, const wchar_t* key, const wchar_t* name, Value& value) {
    HKEY handle;
    LONG rc = RegOpenKeyExW(root, key, 0, KEY_QUERY_VALUE | KEY_WOW64_64KEY, &handle);
    if (rc != ERROR_SUCCESS) return rc == ERROR_PATH_NOT_FOUND ? ERROR_FILE_NOT_FOUND : rc;
    DWORD size = 0;
    rc = RegQueryValueExW(handle, name, nullptr, &value.type, nullptr, &size);
    if (rc == ERROR_SUCCESS) {
        value.bytes.resize(size ? size : 1);
        DWORD capacity = static_cast<DWORD>(value.bytes.size());
        rc = RegQueryValueExW(handle, name, nullptr, &value.type, value.bytes.data(), &capacity);
        if (rc == ERROR_SUCCESS) value.bytes.resize(capacity);
    }
    RegCloseKey(handle);
    return rc;
}

LONG WriteValue(HKEY root, const wchar_t* key, const wchar_t* name, const Value& value) {
    HKEY handle;
    LONG rc = RegCreateKeyExW(root, key, 0, nullptr, 0, KEY_SET_VALUE | KEY_WOW64_64KEY,
                              nullptr, &handle, nullptr);
    if (rc != ERROR_SUCCESS) return rc;
    rc = RegSetValueExW(handle, name, 0, value.type, value.bytes.data(),
                        static_cast<DWORD>(value.bytes.size()));
    RegCloseKey(handle);
    return rc;
}

bool Matches(const Value& value, const Value& expected) {
    return value.type == expected.type && value.bytes == expected.bytes;
}

LONG ChangePolicy(HKEY root, const Policy& p, bool block, bool legacy) {
    Value current, backup;
    const LONG read = ReadValue(root, p.key, p.name, current);
    if (read != ERROR_SUCCESS && read != ERROR_FILE_NOT_FOUND) return read;
    const LONG saved = ReadValue(root, kPolicyBackup, p.name, backup);
    if (saved != ERROR_SUCCESS && saved != ERROR_FILE_NOT_FOUND) return saved;
    const Value expected = Expected(p);
    const bool matches = read == ERROR_SUCCESS && Matches(current, expected);
    if (saved == ERROR_SUCCESS && (backup.type != REG_BINARY ||
        (!backup.bytes.empty() && backup.bytes.size() < sizeof(DWORD)))) return ERROR_INVALID_DATA;
    if (block) {
        if (saved == ERROR_FILE_NOT_FOUND) {
            // A zero-length backup represents absence. Otherwise preserve type and exact bytes.
            backup.type = REG_BINARY;
            if (read == ERROR_SUCCESS && !(legacy && p.legacy && matches)) {
                backup = MakeValue(REG_BINARY, &current.type, sizeof(current.type));
                backup.bytes.insert(backup.bytes.end(), current.bytes.begin(), current.bytes.end());
            }
            LONG rc = WriteValue(root, kPolicyBackup, p.name, backup);
            if (rc != ERROR_SUCCESS) return rc;
        }
        return matches ? ERROR_SUCCESS : WriteValue(root, p.key, p.name, expected);
    }
    if (saved == ERROR_FILE_NOT_FOUND) {
        return legacy && p.legacy && matches ? ForgetSetting(root, p.key, p.name) : ERROR_SUCCESS;
    }
    LONG rc = ERROR_SUCCESS;
    // A value independently replaced while blocked belongs to its new owner.
    if (matches) {
        if (backup.bytes.empty()) {
            rc = ForgetSetting(root, p.key, p.name);
        } else {
            Value original;
            std::memcpy(&original.type, backup.bytes.data(), sizeof(DWORD));
            original.bytes.assign(backup.bytes.begin() + sizeof(DWORD), backup.bytes.end());
            rc = WriteValue(root, p.key, p.name, original);
        }
    }
    return rc == ERROR_SUCCESS ? ForgetSetting(root, kPolicyBackup, p.name) : rc;
}

}  // namespace

LONG ReadSetting(HKEY root, const wchar_t* key, const wchar_t* name, DWORD& value) {
    Value stored;
    LONG rc = ReadValue(root, key, name, stored);
    if (rc != ERROR_SUCCESS) return rc;
    if (stored.type != REG_DWORD || stored.bytes.size() != sizeof(value)) return ERROR_INVALID_DATA;
    std::memcpy(&value, stored.bytes.data(), sizeof(value));
    return ERROR_SUCCESS;
}

LONG WriteSetting(HKEY root, const wchar_t* key, const wchar_t* name, DWORD value) {
    return WriteValue(root, key, name, MakeValue(REG_DWORD, &value, sizeof(value)));
}

LONG ForgetSetting(HKEY root, const wchar_t* key, const wchar_t* name) {
    HKEY handle;
    LONG rc = RegOpenKeyExW(root, key, 0, KEY_SET_VALUE | KEY_WOW64_64KEY, &handle);
    if (rc == ERROR_SUCCESS) {
        rc = RegDeleteValueW(handle, name);
        RegCloseKey(handle);
    }
    return rc == ERROR_FILE_NOT_FOUND || rc == ERROR_PATH_NOT_FOUND ? ERROR_SUCCESS : rc;
}

UpdatePolicySnapshot QueryUpdatePolicies(HKEY root) {
    UpdatePolicySnapshot result;
    result.readable = true;
    for (const Policy& p : kPolicies) {
        Value value;
        LONG rc = ReadValue(root, p.key, p.name, value);
        if (rc != ERROR_SUCCESS && rc != ERROR_FILE_NOT_FOUND) result.readable = false;
        ++result.total;
        if (rc != ERROR_SUCCESS || !Matches(value, Expected(p))) continue;
        ++result.applied;
        if (wcscmp(p.name, L"NoAutoUpdate") == 0) result.noAutoUpdate = true;
        if (wcscmp(p.name, L"SetDisableUXWUAccess") == 0 ||
            wcscmp(p.name, L"DisableWindowsUpdateAccess") == 0) result.disableUpdateAccess = true;
        if (wcscmp(p.name, L"WUServer") == 0) result.blankUpdateSource = true;
    }
    return result;
}

bool MatchesLegacyBlock(HKEY root) {
    unsigned matched = 0, total = 0;
    bool accessBlock = false;
    for (const Policy& p : kPolicies) {
        if (!p.legacy) continue;
        ++total;
        Value value;
        if (ReadValue(root, p.key, p.name, value) == ERROR_SUCCESS && Matches(value, Expected(p))) {
            ++matched;
            if (wcscmp(p.name, L"DisableWindowsUpdateAccess") == 0) accessBlock = true;
        }
    }
    if (matched == total) return true;
    DWORD start = 0;
    return accessBlock && matched >= 2 &&
           ReadSetting(root, L"SYSTEM\\CurrentControlSet\\Services\\wuauserv", L"Start", start) == ERROR_SUCCESS &&
           start == SERVICE_DISABLED;
}

bool ChangeUpdatePolicies(HKEY root, bool block, bool legacy, OperationResult& res) {
    bool ok = true;
    for (const Policy& p : kPolicies) {
        LONG rc = ChangePolicy(root, p, block, legacy);
        if (rc == ERROR_SUCCESS) continue;
        ok = false;
        std::wstring reason = std::wstring(p.name) + L" (" + std::to_wstring(rc) + L")";
        res.AddLog(L"업데이트 정책 변경 실패 · " + reason, L"Update policy change failed · " + reason);
    }
    if (ok) res.AddLog(block ? L"자동·수동 검색 및 업데이트 원본 정책을 적용했습니다." : L"업데이트 정책을 복원했습니다.",
                       block ? L"Applied automatic, manual and scan source policies." : L"Restored update policies.");
    return ok;
}

}  // namespace wqt
