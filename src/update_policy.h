#pragma once

#include <windows.h>
#include "core_logic.h"

namespace wqt {

// Values under this app-owned key survive interrupted operations and repeated clicks.
inline constexpr wchar_t kRestoreKey[] = L"SOFTWARE\\WinQuickTools\\UpdateRestore";
LONG ReadSetting(HKEY root, const wchar_t* key, const wchar_t* name, DWORD& value);
LONG WriteSetting(HKEY root, const wchar_t* key, const wchar_t* name, DWORD value);
LONG ForgetSetting(HKEY root, const wchar_t* key, const wchar_t* name);

UpdatePolicySnapshot QueryUpdatePolicies(HKEY root);
bool MatchesLegacyBlock(HKEY root);
bool ChangeUpdatePolicies(HKEY root, bool block, bool legacy, OperationResult& res);

}  // namespace wqt
