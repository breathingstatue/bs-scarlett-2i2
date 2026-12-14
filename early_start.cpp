// BS Early Start, audio-only edition. Runs under the signed-in user's token.
#include "early_start.h"
#include "common.h"
#include "bridge.h"
#include <taskschd.h>
#include <sddl.h>
#include <fstream>
#include <vector>

namespace scarlett {
namespace {
using Microsoft::WRL::ComPtr;
constexpr wchar_t author[] = L"Breathing Statue";
constexpr wchar_t description[] = L"BS Early Start for BS Scarlett 2i2 Windows audio at sign-in.";
constexpr wchar_t argument[] = L"--early-start";
constexpr wchar_t approved[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StartupApproved\\Run";

struct Text {
    BSTR value{};
    Text() = default;
    explicit Text(const wchar_t* text) : value(SysAllocString(text)) {
        if (!value) throw std::bad_alloc();
    }
    Text(const Text&) = delete;
    Text& operator=(const Text&) = delete;
    ~Text() { SysFreeString(value); }
    operator BSTR() const { return value; }
};

std::wstring currentSid() {
    HANDLE raw{};
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &raw)) throw GetLastError();
    Handle token(raw);
    DWORD size{};
    GetTokenInformation(token.value, TokenUser, nullptr, 0, &size);
    std::vector<BYTE> buffer(size);
    if (!GetTokenInformation(token.value, TokenUser, buffer.data(), size, &size)) throw GetLastError();
    LPWSTR text{};
    if (!ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER*>(buffer.data())->User.Sid, &text))
        throw GetLastError();
    std::unique_ptr<wchar_t, decltype(&LocalFree)> cleanup(text, LocalFree);
    return text;
}

void require(HRESULT hr) { if (FAILED(hr)) throw hr; }

void configure(const std::wstring& exe) {
    const auto sid = currentSid();
    Text user(sid.c_str()), name((L"BS Scarlett 2i2 Early Start - " + sid).c_str());
    VARIANT empty{}, account{};
    account.vt = VT_BSTR;
    account.bstrVal = user.value;
    ComPtr<ITaskService> scheduler;
    require(CoCreateInstance(CLSID_TaskScheduler, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&scheduler)));
    require(scheduler->Connect(empty, empty, empty, empty));
    ComPtr<ITaskFolder> folder;
    require(scheduler->GetFolder(Text(L"\\"), &folder));
    ComPtr<IRegisteredTask> previous;
    auto hr = folder->GetTask(name, &previous);
    VARIANT_BOOL enabled = VARIANT_TRUE;
    if (SUCCEEDED(hr)) {
        ComPtr<ITaskDefinition> old;
        ComPtr<IRegistrationInfo> info;
        // Windows normalises RegistrationInfo.URI to the task's path. Check
        // the actual audio action and publisher before updating or deleting.
        Text creator, detail, program, args;
        require(previous->get_Definition(&old));
        require(old->get_RegistrationInfo(&info));
        require(info->get_Author(&creator.value));
        require(info->get_Description(&detail.value));
        ComPtr<IActionCollection> list;
        ComPtr<IAction> only;
        ComPtr<IExecAction> action;
        LONG count{};
        require(old->get_Actions(&list));
        require(list->get_Count(&count));
        if (count != 1) throw HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS);
        require(list->get_Item(1, &only));
        require(only.As(&action));
        require(action->get_Path(&program.value));
        require(action->get_Arguments(&args.value));
        if (!creator.value || wcscmp(creator.value, author) ||
            !detail.value || wcscmp(detail.value, description) ||
            !program.value || _wcsicmp(std::filesystem::path(program.value).filename().c_str(), L"ScarlettWindows.exe") ||
            !args.value || wcscmp(args.value, argument)) throw HRESULT_FROM_WIN32(ERROR_ALREADY_EXISTS);
        if (exe.empty()) { require(folder->DeleteTask(name, 0)); return; }
        require(previous->get_Enabled(&enabled));
    } else {
        if (hr != HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND)) throw hr;
        if (exe.empty()) return;
    }
    ComPtr<ITaskDefinition> task;
    require(scheduler->NewTask(0, &task));
    ComPtr<IRegistrationInfo> info;
    require(task->get_RegistrationInfo(&info));
    require(info->put_Author(Text(author)));
    require(info->put_Description(Text(description)));
    ComPtr<IPrincipal> principal;
    require(task->get_Principal(&principal));
    require(principal->put_UserId(user));
    require(principal->put_LogonType(TASK_LOGON_INTERACTIVE_TOKEN));
    require(principal->put_RunLevel(TASK_RUNLEVEL_LUA));
    ComPtr<ITaskSettings> settings;
    require(task->get_Settings(&settings));
    require(settings->put_Enabled(enabled));
    require(settings->put_DisallowStartIfOnBatteries(VARIANT_FALSE));
    require(settings->put_StopIfGoingOnBatteries(VARIANT_FALSE));
    require(settings->put_ExecutionTimeLimit(Text(L"PT0S")));
    require(settings->put_MultipleInstances(TASK_INSTANCES_IGNORE_NEW));
    require(settings->put_Priority(5));
    ComPtr<ITriggerCollection> triggers;
    ComPtr<ITrigger> trigger;
    ComPtr<ILogonTrigger> logon;
    require(task->get_Triggers(&triggers));
    require(triggers->Create(TASK_TRIGGER_LOGON, &trigger));
    require(trigger.As(&logon));
    require(logon->put_UserId(user));
    ComPtr<IActionCollection> actions;
    ComPtr<IAction> action;
    ComPtr<IExecAction> exec;
    require(task->get_Actions(&actions));
    require(actions->Create(TASK_ACTION_EXEC, &action));
    require(action.As(&exec));
    require(exec->put_Path(Text(exe.c_str())));
    require(exec->put_WorkingDirectory(Text(std::filesystem::path(exe).parent_path().c_str())));
    require(exec->put_Arguments(Text(argument)));
    ComPtr<IRegisteredTask> saved;
    require(folder->RegisterTaskDefinition(name, task.Get(), previous ? TASK_UPDATE : TASK_CREATE,
                                          account, empty, TASK_LOGON_INTERACTIVE_TOKEN, empty, &saved));
}

bool allowed() {
    for (HKEY root : {HKEY_CURRENT_USER, HKEY_LOCAL_MACHINE}) {
        BYTE state[32]{};
        DWORD size = sizeof(state);
        auto rc = RegGetValueW(root, approved, runValue, RRF_RT_REG_BINARY, nullptr, state, &size);
        if (rc == ERROR_FILE_NOT_FOUND || rc == ERROR_PATH_NOT_FOUND) continue;
        if (rc != ERROR_SUCCESS || size < 4 || !approvedState(state[0])) return false;
    }
    return true;
}
}

bool configureEarlyStart(const std::wstring& exe) noexcept {
    try { configure(exe); return true; }
    catch (...) { return false; } // The ordinary Run entry works without Task Scheduler.
}

int earlyStart(const std::wstring& exe) {
    auto started = GetTickCount64();
    std::ofstream log;
    try {
        std::filesystem::create_directories(localFolder());
        log.open(localFolder() / L"early-start.txt");
    } catch (...) {}
    auto report = [&](const char* status) {
        SYSTEMTIME t{};
        GetLocalTime(&t);
        char time[40]{};
        sprintf_s(time, "%04u-%02u-%02u %02u:%02u:%02u.%03u", t.wYear,t.wMonth,t.wDay,
                  t.wHour,t.wMinute,t.wSecond,t.wMilliseconds);
        log << time << " +" << GetTickCount64()-started << " ms  " << status << std::endl;
    };
    report("Task started");
    wchar_t entry[32768]{};
    DWORD size = sizeof(entry);
    if (RegGetValueW(HKEY_CURRENT_USER,runKey,runValue,RRF_RT_REG_SZ,nullptr,entry,&size) != ERROR_SUCCESS) {
        report("No startup entry");
        return 0;
    }
    const bool running = bridgeRunning();
    auto mode = startupMode(entry, exe, allowed(), running);
    if (mode == Startup::skip) {
        report(running ? "Helper already running" : "Startup disabled or command changed");
        return 0;
    }
    const bool first = mode == Startup::first;
    auto command = L"\"" + exe + (first ? L"\" --first-run" : L"\" --run");
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(exe.c_str(), command.data(), nullptr, nullptr, FALSE,
                        NORMAL_PRIORITY_CLASS | CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        auto error = GetLastError();
        report("Could not launch helper");
        return error;
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    report(first ? "Started first-run setup" : "Started playback helper");
    // Measure readiness in the launcher without delaying the playback thread.
    while (GetTickCount64() - started < 45000) {
        if (bridgeConnected()) { report("Stereo route connected"); return 0; }
        Sleep(100);
    }
    report("No connection observed within 45 seconds");
    return 0;
}
}
