#include "update_tasks.h"

#include <windows.h>
#include <oleauto.h>
#include <wrl/client.h>

#include "update_policy.h"

namespace wqt {
namespace {

constexpr wchar_t kBackup[] = L"SOFTWARE\\WinQuickTools\\UpdateRestore\\Tasks";
constexpr const wchar_t* kFolders[] = {
    L"\\Microsoft\\Windows\\WindowsUpdate", L"\\Microsoft\\Windows\\UpdateOrchestrator",
    L"\\Microsoft\\Windows\\WaaSMedic"
};
bool IsLegacyTask(const wchar_t* path) {
    constexpr const wchar_t* names[] = {
        L"\\Microsoft\\Windows\\WindowsUpdate\\Scheduled Start",
        L"\\Microsoft\\Windows\\UpdateOrchestrator\\Schedule Scan",
        L"\\Microsoft\\Windows\\UpdateOrchestrator\\Schedule Scan Static Task",
        L"\\Microsoft\\Windows\\UpdateOrchestrator\\Reboot",
        L"\\Microsoft\\Windows\\UpdateOrchestrator\\USO_UxBroker"
    };
    for (auto name : names) if (_wcsicmp(name, path) == 0) return true;
    return false;
}

// Use Task Scheduler's automation API, including with MinGW SDKs without task interface headers.
struct Variant : VARIANT {
    Variant() { VariantInit(this); }
    ~Variant() { VariantClear(this); }
    Variant(const Variant&) = delete;
    Variant& operator=(const Variant&) = delete;
};

HRESULT Invoke(IDispatch* obj, const wchar_t* name, WORD flags, Variant* result = nullptr,
               Variant* arg = nullptr) {
    DISPID id;
    LPOLESTR member = const_cast<LPOLESTR>(name);
    HRESULT hr = obj->GetIDsOfNames(IID_NULL, &member, 1, LOCALE_INVARIANT, &id);
    if (FAILED(hr)) return hr;
    DISPID put = DISPID_PROPERTYPUT;
    DISPPARAMS params{};
    if (arg) { params.rgvarg = arg; params.cArgs = 1; }
    if (flags == DISPATCH_PROPERTYPUT) { params.rgdispidNamedArgs = &put; params.cNamedArgs = 1; }
    EXCEPINFO ex{};
    hr = obj->Invoke(id, IID_NULL, LOCALE_INVARIANT, flags, &params, result, &ex, nullptr);
    if (hr == DISP_E_EXCEPTION) {
        if (ex.pfnDeferredFillIn) ex.pfnDeferredFillIn(&ex);
        if (FAILED(ex.scode)) hr = ex.scode;
    }
    SysFreeString(ex.bstrSource);
    SysFreeString(ex.bstrDescription);
    SysFreeString(ex.bstrHelpFile);
    return hr;
}

HRESULT ObjectMember(IDispatch* obj, const wchar_t* name, WORD flags, Variant& arg, Variant& result) {
    HRESULT hr = Invoke(obj, name, flags, &result, &arg);
    if (SUCCEEDED(hr) && (result.vt != VT_DISPATCH || !result.pdispVal)) return E_UNEXPECTED;
    return hr;
}

HRESULT TaskEnabled(IDispatch* task, bool& enabled) {
    Variant val;
    HRESULT hr = Invoke(task, L"Enabled", DISPATCH_PROPERTYGET, &val);
    if (FAILED(hr)) return hr;
    if (val.vt != VT_BOOL) return DISP_E_TYPEMISMATCH;
    enabled = val.boolVal != VARIANT_FALSE;
    return S_OK;
}

HRESULT VisitTask(IDispatch* task, const wchar_t* path, TaskAction action, bool legacy, bool& enabled) {
    HRESULT hr = TaskEnabled(task, enabled);
    if (FAILED(hr) || action == TaskAction::Inspect) return hr;
    DWORD original = 0;
    LONG rc = ReadSetting(HKEY_LOCAL_MACHINE, kBackup, path, original);
    if (rc != ERROR_SUCCESS && rc != ERROR_FILE_NOT_FOUND) return HRESULT_FROM_WIN32(rc);
    bool target = false;
    if (action == TaskAction::Block) {
        if (rc == ERROR_FILE_NOT_FOUND) {
            original = enabled || (legacy && IsLegacyTask(path));
            rc = WriteSetting(HKEY_LOCAL_MACHINE, kBackup, path, original);
            if (rc != ERROR_SUCCESS) return HRESULT_FROM_WIN32(rc);
        }
    } else {
        target = rc == ERROR_SUCCESS ? original != 0 : legacy && IsLegacyTask(path);
        if (rc == ERROR_FILE_NOT_FOUND && !target) return S_OK;
    }
    if (enabled == target) return S_OK;
    Variant value;
    value.vt = VT_BOOL;
    value.boolVal = target ? VARIANT_TRUE : VARIANT_FALSE;
    hr = Invoke(task, L"Enabled", DISPATCH_PROPERTYPUT, nullptr, &value);
    if (FAILED(hr)) return hr;
    hr = TaskEnabled(task, enabled);
    return SUCCEEDED(hr) && enabled != target ? E_FAIL : hr;
}

void Report(const std::wstring& name, HRESULT hr, UpdateTasksSnapshot& state, OperationResult* log) {
    state.readable = false;
    if (log) {
        const std::wstring detail = name + L" (" + std::to_wstring(static_cast<DWORD>(hr)) + L")";
        log->AddLog(L"예약 작업 확인·변경 실패 · " + detail, L"Task check/change failed · " + detail);
    }
}

HRESULT VisitFolder(IDispatch* scheduler, const wchar_t* path, TaskAction action, bool legacy,
                    UpdateTasksSnapshot& state, OperationResult* log) {
    Variant name, folder, collection, count, hidden;
    name.vt = VT_BSTR;
    name.bstrVal = SysAllocString(path);
    if (!name.bstrVal) return E_OUTOFMEMORY;
    HRESULT hr = ObjectMember(scheduler, L"GetFolder", DISPATCH_METHOD, name, folder);
    if (hr == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND) || hr == HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND))
        return S_OK;
    if (FAILED(hr)) return hr;
    hidden.vt = VT_I4;
    hidden.lVal = 1;  // TASK_ENUM_HIDDEN
    hr = ObjectMember(folder.pdispVal, L"GetTasks", DISPATCH_METHOD, hidden, collection);
    if (FAILED(hr)) return hr;
    hr = Invoke(collection.pdispVal, L"Count", DISPATCH_PROPERTYGET, &count);
    if (FAILED(hr)) return hr;
    if (count.vt != VT_I4 || count.lVal < 0) return DISP_E_TYPEMISMATCH;
    state.installed += static_cast<unsigned>(count.lVal);
    for (LONG i = 1; i <= count.lVal; ++i) {
        Variant index, task, taskPath;
        index.vt = VT_I4;
        index.lVal = i;
        hr = ObjectMember(collection.pdispVal, L"Item", DISPATCH_PROPERTYGET, index, task);
        if (SUCCEEDED(hr)) hr = Invoke(task.pdispVal, L"Path", DISPATCH_PROPERTYGET, &taskPath);
        if (SUCCEEDED(hr) && (taskPath.vt != VT_BSTR || !taskPath.bstrVal)) hr = DISP_E_TYPEMISMATCH;
        if (FAILED(hr)) { Report(path, hr, state, log); continue; }
        bool enabled = true;
        hr = VisitTask(task.pdispVal, taskPath.bstrVal, action, legacy, enabled);
        if (FAILED(hr)) Report(taskPath.bstrVal, hr, state, log);
        else if (!enabled) ++state.disabled;
    }
    return S_OK;
}

}  // namespace

UpdateTasksSnapshot VisitUpdateTasks(TaskAction action, bool legacy, OperationResult* log) {
    UpdateTasksSnapshot state;
    HRESULT init = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if (FAILED(init) && init != RPC_E_CHANGED_MODE) { Report(L"COM", init, state, log); return state; }
    Microsoft::WRL::ComPtr<IDispatch> scheduler;
    CLSID cls;
    HRESULT hr = CLSIDFromProgID(L"Schedule.Service", &cls);
    if (SUCCEEDED(hr)) hr = CoCreateInstance(cls, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(scheduler.GetAddressOf()));
    if (SUCCEEDED(hr)) hr = Invoke(scheduler.Get(), L"Connect", DISPATCH_METHOD);
    if (FAILED(hr)) Report(L"Task Scheduler", hr, state, log);
    else {
        state.readable = true;
        for (auto path : kFolders) {
            hr = VisitFolder(scheduler.Get(), path, action, legacy, state, log);
            if (FAILED(hr)) Report(path, hr, state, log);
        }
    }
    scheduler.Reset();
    if (SUCCEEDED(init)) CoUninitialize();
    return state;
}

}  // namespace wqt
