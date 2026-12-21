#include "task.h"
#include <taskschd.h>
#include <wrl/client.h>

using Microsoft::WRL::ComPtr;

static const wchar_t kTaskName[] = L"BindLinkExplorer Restore";
static const wchar_t kSystemSid[] = L"S-1-5-18";
// Only SYSTEM and Administrators may see, change or run our tasks.
static const wchar_t kTaskSddl[] = L"D:P(A;;FA;;;SY)(A;;FA;;;BA)";

struct Bstr {
    BSTR b;
    explicit Bstr(const wchar_t* s) : b(SysAllocString(s)) {}
    ~Bstr() { SysFreeString(b); }
    operator BSTR() const { return b; }
};

struct BstrVariant {
    VARIANT v{};
    explicit BstrVariant(const wchar_t* s) { v.vt = VT_BSTR; v.bstrVal = SysAllocString(s); }
    ~BstrVariant() { VariantClear(&v); }
};

#define TRY(x) do { hr = (x); if (FAILED(hr)) return hr; } while (0)

static HRESULT RootFolder(ComPtr<ITaskService>& svc, ComPtr<ITaskFolder>& folder) {
    HRESULT hr;
    TRY(CoCreateInstance(CLSID_TaskScheduler, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&svc)));
    TRY(svc->Connect(VARIANT{}, VARIANT{}, VARIANT{}, VARIANT{}));
    return svc->GetFolder(Bstr(L"\\"), &folder);
}

// A task definition that runs `"<exe>" <args>` as SYSTEM, without triggers.
static HRESULT SystemTask(ITaskService* svc, const std::wstring& exe, const std::wstring& args, ComPtr<ITaskDefinition>& def) {
    HRESULT hr;
    TRY(svc->NewTask(0, &def));

    ComPtr<IPrincipal> principal;
    TRY(def->get_Principal(&principal));
    TRY(principal->put_UserId(Bstr(kSystemSid)));
    TRY(principal->put_LogonType(TASK_LOGON_SERVICE_ACCOUNT));
    TRY(principal->put_RunLevel(TASK_RUNLEVEL_HIGHEST));

    ComPtr<ITaskSettings> settings;
    TRY(def->get_Settings(&settings));
    TRY(settings->put_DisallowStartIfOnBatteries(VARIANT_FALSE));
    TRY(settings->put_StopIfGoingOnBatteries(VARIANT_FALSE));
    TRY(settings->put_ExecutionTimeLimit(Bstr(L"PT5M")));

    ComPtr<IActionCollection> actions;
    ComPtr<IAction> action;
    ComPtr<IExecAction> exec;
    TRY(def->get_Actions(&actions));
    TRY(actions->Create(TASK_ACTION_EXEC, &action));
    TRY(action.As(&exec));
    TRY(exec->put_Path(Bstr((L"\"" + exe + L"\"").c_str())));
    return exec->put_Arguments(Bstr(args.c_str()));
}

static HRESULT Register(ITaskFolder* folder, const std::wstring& name, ITaskDefinition* def, ComPtr<IRegisteredTask>& task) {
    BstrVariant user(kSystemSid), sddl(kTaskSddl);
    return folder->RegisterTaskDefinition(Bstr(name.c_str()), def, TASK_CREATE_OR_UPDATE, user.v, VARIANT{},
                                          TASK_LOGON_SERVICE_ACCOUNT, sddl.v, &task);
}

HRESULT RegisterRestoreTask(const std::wstring& exePath) {
    HRESULT hr;
    ComPtr<ITaskService> svc;
    ComPtr<ITaskFolder> folder;
    ComPtr<ITaskDefinition> def;
    TRY(RootFolder(svc, folder));
    TRY(SystemTask(svc.Get(), exePath, L"restore", def));

    ComPtr<IRegistrationInfo> reg;
    TRY(def->get_RegistrationInfo(&reg));
    TRY(reg->put_Description(Bstr(L"Re-creates BindLinks after boot (bind links do not survive a shutdown).")));
    ComPtr<ITriggerCollection> triggers;
    ComPtr<ITrigger> trigger;
    TRY(def->get_Triggers(&triggers));
    TRY(triggers->Create(TASK_TRIGGER_BOOT, &trigger));

    ComPtr<IRegisteredTask> task;
    return Register(folder.Get(), kTaskName, def.Get(), task);
}

HRESULT DeleteRestoreTask() {
    HRESULT hr;
    ComPtr<ITaskService> svc;
    ComPtr<ITaskFolder> folder;
    TRY(RootFolder(svc, folder));
    hr = folder->DeleteTask(Bstr(kTaskName), 0);
    return hr == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND) ? S_OK : hr;
}

static HRESULT RunTask(const std::wstring& exePath, const std::wstring& args, LONG& exitCode) {
    HRESULT hr;
    ComPtr<ITaskService> svc;
    ComPtr<ITaskFolder> folder;
    ComPtr<ITaskDefinition> def;
    ComPtr<IRegisteredTask> task;
    TRY(RootFolder(svc, folder));
    TRY(SystemTask(svc.Get(), exePath, args, def));
    std::wstring name = L"BindLinkExplorer Op " + std::to_wstring(GetCurrentProcessId());
    TRY(Register(folder.Get(), name, def.Get(), task));

    ComPtr<IRunningTask> running;
    hr = task->Run(VARIANT{}, &running);
    exitCode = SCHED_S_TASK_HAS_NOT_RUN;
    for (int i = 0; SUCCEEDED(hr) && i < 1200; ++i) {  // up to 60 s
        Sleep(50);
        TASK_STATE state;
        if (FAILED(hr = task->get_State(&state)) || FAILED(hr = task->get_LastTaskResult(&exitCode))) break;
        if (state != TASK_STATE_RUNNING && state != TASK_STATE_QUEUED && exitCode != SCHED_S_TASK_HAS_NOT_RUN &&
            exitCode != SCHED_S_TASK_RUNNING)
            break;
    }
    if (SUCCEEDED(hr) && (exitCode == SCHED_S_TASK_HAS_NOT_RUN || exitCode == SCHED_S_TASK_RUNNING))
        hr = HRESULT_FROM_WIN32(ERROR_TIMEOUT);
    folder->DeleteTask(Bstr(name.c_str()), 0);
    return hr;
}

DWORD RunAsSystem(const std::wstring& exePath, const std::wstring& args) {
    LONG exitCode = 0;
    HRESULT hr = RunTask(exePath, args, exitCode);
    return FAILED(hr) ? (DWORD)hr : (DWORD)exitCode;
}
