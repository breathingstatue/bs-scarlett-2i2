#include "sharing.h"
#include "bridge.h"
#include "early_start.h"
#include "restart.h"
#include "resource.h"
#include <functiondiscoverykeys_devpkey.h>
#include <shellapi.h>
#include <mmreg.h>
#include <endpointvolume.h>
#include <audiopolicy.h>
#include <iostream>

namespace {
using namespace scarlett;
using Microsoft::WRL::ComPtr;

// Windows 11 policy interface for stereo labelling and 16-channel visibility.
struct __declspec(uuid("f8679f50-850a-41cf-9c72-430f290290c8")) Policy : IUnknown {
    virtual HRESULT STDMETHODCALLTYPE GetMixFormat(LPCWSTR, WAVEFORMATEX**) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetDeviceFormat(LPCWSTR, BOOL, WAVEFORMATEX**) = 0;
    virtual HRESULT STDMETHODCALLTYPE ResetDeviceFormat(LPCWSTR) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetDeviceFormat(LPCWSTR, WAVEFORMATEX*, WAVEFORMATEX*) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetProcessingPeriod(LPCWSTR, BOOL, INT64*, INT64*) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetProcessingPeriod(LPCWSTR, INT64*) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetShareMode(LPCWSTR, void*) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetShareMode(LPCWSTR, void*) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetPropertyValue(LPCWSTR, BOOL, REFPROPERTYKEY, PROPVARIANT*) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetPropertyValue(LPCWSTR, BOOL, REFPROPERTYKEY, const PROPVARIANT*) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetDefaultEndpoint(LPCWSTR, ERole) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetEndpointVisibility(LPCWSTR, BOOL) = 0;
};
struct __declspec(uuid("870af99c-171d-4f9e-af0d-e63df40c2bc9")) PolicyClient;

std::wstring deviceId(IMMDevice* device) {
    LPWSTR raw{};
    check(device->GetId(&raw), "Read virtual device ID");
    std::unique_ptr<wchar_t, decltype(&CoTaskMemFree)> id(raw, CoTaskMemFree);
    return id.get();
}

void renameCable(IMMDevice* device, const wchar_t* name) {
    ComPtr<Policy> policy;
    const char* help = "Rename the CABLE Input playback device to BS Scarlett 2i2 in Windows Sound, then try again.";
    check(CoCreateInstance(__uuidof(PolicyClient), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&policy)), help);
    PROPVARIANT value{};
    value.vt = VT_LPWSTR;
    value.pwszVal = const_cast<LPWSTR>(name);
    check(policy->SetPropertyValue(deviceId(device).c_str(), FALSE, PKEY_Device_DeviceDesc, &value), help);
    for (int i = 0; i < 20; ++i) {
        if (endpointLabel(device) == name) return;
        Sleep(50);
    }
    throw Failure{help, E_FAIL};
}

void setWideVisible(IMMDeviceEnumerator* devices, bool visible) {
    auto wide = wideCable(devices);
    if (!wide) return; // Older packages may have no additional playback pin.
    const auto id = deviceId(wide.Get());
    const auto file = localFolder() / L"settings.ini";
    wchar_t saved[512]{};
    GetPrivateProfileStringW(L"Windows", L"Hidden16", L"", saved, ARRAYSIZE(saved), file.c_str());
    if (visible && id != saved) return; // Preserve a previously disabled output.
    DWORD state{};
    check(wide->GetState(&state), "Read VB-CABLE 16-channel state");
    const DWORD desired = visible ? DEVICE_STATE_ACTIVE : DEVICE_STATE_DISABLED;
    if (!(state & desired)) {
        ComPtr<Policy> policy;
        const char* help = visible ? "Restore CABLE In 16ch manually in Windows Sound." :
            "Disable CABLE In 16ch in Windows Sound, leave CABLE Input enabled, then retry.";
        check(CoCreateInstance(__uuidof(PolicyClient), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&policy)), help);
        std::filesystem::create_directories(localFolder());
        check(policy->SetEndpointVisibility(id.c_str(), visible), help);
        for (int i = 0; i < 40; ++i) {
            Sleep(50);
            if (SUCCEEDED(wide->GetState(&state)) && (state & desired)) break;
        }
        if (!(state & desired)) throw Failure{help, E_FAIL};
        if (!visible && !WritePrivateProfileStringW(L"Windows", L"Hidden16", id.c_str(), file.c_str())) {
            policy->SetEndpointVisibility(id.c_str(), TRUE);
            throw std::runtime_error("Cannot save the original 16-channel setting.");
        }
    }
    if (visible) WritePrivateProfileStringW(L"Windows", L"Hidden16", nullptr, file.c_str());
}

void disable(IMMDeviceEnumerator* devices) {
    configureEarlyStart(L"");
    stopBridge();
    auto result = RegDeleteKeyValueW(HKEY_CURRENT_USER, runKey, runValue);
    if (result != ERROR_FILE_NOT_FOUND) check(HRESULT_FROM_WIN32(result), "Remove Windows playback startup entry");
    auto file = localFolder() / L"settings.ini";
    setWideVisible(devices, true);
    wchar_t renamed[512]{};
    if (GetPrivateProfileStringW(L"Windows", L"Renamed", L"", renamed, ARRAYSIZE(renamed), file.c_str())) {
        auto cable = findVirtualOutput(devices);
        if (deviceId(cable.Get()) == renamed) renameCable(cable.Get(), L"CABLE Input");
        WritePrivateProfileStringW(L"Windows", L"Renamed", nullptr, file.c_str());
    }
}

bool enabled() {
    DWORD length{};
    return RegGetValueW(HKEY_CURRENT_USER, runKey, runValue, RRF_RT_REG_SZ, nullptr, nullptr, &length) == ERROR_SUCCESS;
}

std::wstring helperPath(HWND window) {
    wchar_t exe[32768]{};
    if (window) {
        if (!GetModuleFileNameW(nullptr, exe, ARRAYSIZE(exe))) throw std::runtime_error("Cannot locate playback helper");
    } else {
        // CLI configuration always targets the installed copy, even from a build directory.
        DWORD bytes = sizeof(exe);
        check(HRESULT_FROM_WIN32(RegGetValueW(HKEY_LOCAL_MACHINE,
            L"SOFTWARE\\Classes\\CLSID\\{106C2CFB-821B-4398-ABC0-3E8971ABCA61}\\InprocServer32",
            nullptr, RRF_RT_REG_SZ, nullptr, exe, &bytes)), "Locate installed ASIO driver");
        auto installed = std::filesystem::path(exe).parent_path() / L"ScarlettWindows.exe";
        if (!std::filesystem::is_regular_file(installed)) throw std::runtime_error("Install BS Scarlett 2i2 first.");
        wcscpy_s(exe, installed.c_str());
    }
    return exe;
}

std::wstring startupCommand(const std::wstring& exe, const wchar_t* option) {
    std::wstring command = L"\"" + exe + L"\" " + option;
    check(HRESULT_FROM_WIN32(RegSetKeyValueW(HKEY_CURRENT_USER, runKey, runValue, REG_SZ, command.c_str(),
          static_cast<DWORD>((command.size()+1) * sizeof(wchar_t)))), "Save Windows playback startup entry");
    return command;
}

void enable(HWND window, IMMDeviceEnumerator* devices, bool firstRun = false) {
    const auto exe = helperPath(window);
    auto cable = findVirtualOutput(devices, true);
    if (window) {
        std::wstring prompt = L"Use " + endpointName(cable.Get()) + L" for BS Scarlett 2i2?\n\n"
            L"This dedicates the stereo VB-CABLE output to the Scarlett, disables CABLE In 16ch "
            L"and enables BS Early Start for audio at sign-in. Select your preferred output in Windows Sound.";
        if (MessageBoxW(window, prompt.c_str(), virtualName, MB_OKCANCEL | MB_ICONQUESTION) != IDOK) return;
    }
    // The USB interface may still be disconnected at sign-in.
    setWideVisible(devices, false);
    if (endpointLabel(cable.Get()) != virtualName) {
        std::filesystem::create_directories(localFolder());
        auto file = localFolder() / L"settings.ini";
        if (!WritePrivateProfileStringW(L"Windows", L"Renamed", deviceId(cable.Get()).c_str(), file.c_str()))
            throw std::runtime_error("Cannot save the original virtual device ID.");
        renameCable(cable.Get(), virtualName);
    }
    auto command = startupCommand(exe, L"--run");
    if (!firstRun) configureEarlyStart(exe);
    STARTUPINFOW startup{sizeof(startup)};
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(exe.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup, &process))
        throw std::runtime_error("Unable to start Windows playback helper.");
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
}

void refresh(HWND window) {
    const bool active = enabled();
    SetDlgItemTextW(window, IDC_TOGGLE, active ? L"Disable output" : L"Enable output");
    EnableWindow(GetDlgItem(window, IDC_RECONNECT), active && !exclusiveRequested());
    EnableWindow(GetDlgItem(window, IDC_SNAPSHOT), bridgeConnected());
    const wchar_t* status = L"To add a separate output, install VB-CABLE and restart Windows. Enable output assigns its stereo CABLE Input to BS Scarlett 2i2. Focusrite stays available separately.";
    if (active) {
        if (!bridgeRunning()) status = L"The playback helper is stopped. Choose Reconnect to restart it.";
        else if (exclusiveRequested()) status = L"Paused while ASIO has exclusive access. Windows playback will resume when ASIO releases the Scarlett.";
        else if (bridgeConnected()) status = L"Ready. If playback goes silent, choose Reconnect to reopen Windows audio on the Scarlett. Your default output stays unchanged.";
        else status = L"Waiting for the stereo VB-CABLE and Focusrite outputs. Check that the Scarlett is connected and both devices are enabled.";
    }
    SetDlgItemTextW(window, IDC_STATUS, status);
}

INT_PTR CALLBACK outputDialog(HWND window, UINT msg, WPARAM command, LPARAM data) {
    if (msg == WM_INITDIALOG) {
        setScarlettIcons(window, GetModuleHandleW(nullptr));
        SetWindowLongPtrW(window, DWLP_USER, data);
        CheckDlgButton(window, IDC_KEEP_ACTIVE, keepOutputActive() ? BST_CHECKED : BST_UNCHECKED);
        refresh(window);
        SetTimer(window, 1, 1000, nullptr);
        return TRUE;
    }
    if (msg == WM_TIMER) { refresh(window); return TRUE; }
    if (msg != WM_COMMAND) return FALSE;
    if (LOWORD(command) == IDCANCEL) EndDialog(window, 0);
    else if (LOWORD(command) == IDC_SOUND)
        ShellExecuteW(window, L"open", L"ms-settings:sound", nullptr, nullptr, SW_SHOWNORMAL);
    else if (LOWORD(command) == IDC_TOGGLE || LOWORD(command) == IDC_RECONNECT ||
             LOWORD(command) == IDC_KEEP_ACTIVE || LOWORD(command) == IDC_SNAPSHOT) {
        auto devices = reinterpret_cast<IMMDeviceEnumerator*>(GetWindowLongPtrW(window, DWLP_USER));
        try {
            if (LOWORD(command) == IDC_SNAPSHOT) {
                snapshotBridge();
                auto path = localFolder() / L"bridge-snapshot.txt";
                MessageBoxW(window, (L"Requested a playback report at\n" + path.wstring()).c_str(),
                            virtualName, MB_OK | MB_ICONINFORMATION);
            } else if (LOWORD(command) == IDC_KEEP_ACTIVE) {
                setKeepOutputActive(IsDlgButtonChecked(window, IDC_KEEP_ACTIVE) == BST_CHECKED);
            } else if (LOWORD(command) == IDC_RECONNECT) {
                if (bridgeRunning()) reconnectBridge();
                else if (enabled()) enable(nullptr, devices);
            } else if (enabled()) disable(devices);
            else enable(window, devices);
        } catch (Failure e) {
            MessageBoxA(window, e.operation, driverName, MB_OK | MB_ICONERROR);
        } catch (const std::exception& e) {
            MessageBoxA(window, e.what(), driverName, MB_OK | MB_ICONERROR);
        }
        CheckDlgButton(window, IDC_KEEP_ACTIVE, keepOutputActive() ? BST_CHECKED : BST_UNCHECKED);
        refresh(window);
    } else return FALSE;
    return TRUE;
}

void levels(IMMDeviceEnumerator* devices) {
    auto source = findVirtualOutput(devices);
    auto output = findEndpoint(devices, eRender);
    ComPtr<IMMDevice> current;
    if (SUCCEEDED(devices->GetDefaultAudioEndpoint(eRender, eMultimedia, &current)))
        std::wcout << L"Default: " << endpointName(current.Get()) << L"\n";
    ComPtr<IAudioMeterInformation> inputMeter, outputMeter;
    check(source->Activate(__uuidof(IAudioMeterInformation), CLSCTX_INPROC_SERVER, nullptr, &inputMeter), "Input meter");
    check(output->Activate(__uuidof(IAudioMeterInformation), CLSCTX_INPROC_SERVER, nullptr, &outputMeter), "Output meter");
    for (auto device : {source.Get(), output.Get()}) {
        ComPtr<IAudioEndpointVolume> volume;
        check(device->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_INPROC_SERVER, nullptr, &volume), "Volume");
        BOOL muted{};
        float level{};
        check(volume->GetMute(&muted), "Mute");
        check(volume->GetMasterVolumeLevelScalar(&level), "Level");
        std::wcout << endpointName(device) << L" volume " << level << L" muted " << muted << L"\n";
        ComPtr<IAudioSessionManager2> manager;
        check(device->Activate(__uuidof(IAudioSessionManager2), CLSCTX_INPROC_SERVER, nullptr, &manager), "Sessions");
        ComPtr<IAudioSessionEnumerator> sessions;
        check(manager->GetSessionEnumerator(&sessions), "Enumerate sessions");
        int count{};
        check(sessions->GetCount(&count), "Count sessions");
        for (int i = 0; i < count; ++i) {
            ComPtr<IAudioSessionControl> control;
            ComPtr<IAudioSessionControl2> details;
            ComPtr<ISimpleAudioVolume> mix;
            DWORD pid{};
            AudioSessionState state{};
            if (SUCCEEDED(sessions->GetSession(i, &control)) && SUCCEEDED(control.As(&details)) &&
                SUCCEEDED(details->GetProcessId(&pid)) && SUCCEEDED(control->GetState(&state)) &&
                SUCCEEDED(control.As(&mix)) && SUCCEEDED(mix->GetMute(&muted)) && SUCCEEDED(mix->GetMasterVolume(&level)))
                std::wcout << L"  PID " << pid << L" active " << (state == AudioSessionStateActive)
                           << L" volume " << level << L" muted " << muted << L"\n";
        }
    }
    std::wcout << L"Virtual peak -> Scarlett peak\n";
    for (int i = 0; i < 20; ++i) {
        float from{}, to{};
        check(inputMeter->GetPeakValue(&from), "Read virtual meter");
        check(outputMeter->GetPeakValue(&to), "Read Scarlett meter");
        std::wcout << from << L" -> " << to << L"\n";
        Sleep(100);
    }
}

int dispatch(std::wstring option) {
    if (option == L"--mark-restart") return requireRestart();
    if (option == L"--stage-windows") {
        auto exe = helperPath(nullptr);
        startupCommand(exe, L"--first-run");
        return configureEarlyStart(exe) ? 0 : ERROR_NOT_SUPPORTED;
    }
    if (option != L"--uninstall" && option != L"--stop" && option != L"--status" && restartPending()) {
        if (option.empty()) MessageBoxW(nullptr, L"Restart Windows to finish installation.", virtualName, MB_OK);
        return ERROR_SUCCESS_REBOOT_REQUIRED;
    }
    if (option == L"--early-start") {
        wchar_t self[32768]{};
        auto n = GetModuleFileNameW(nullptr, self, ARRAYSIZE(self));
        if (!n || n >= ARRAYSIZE(self)) return ERROR_BAD_PATHNAME;
        return earlyStart(self);
    }
    if (option == L"--run") return runBridge();
    if (option == L"--resume") return enabled() ? runBridge() : 0;
    if (option == L"--reconnect") { reconnectBridge(); return 0; }
    if (option == L"--snapshot") { snapshotBridge(); return 0; }
    if (option == L"--stop") { stopBridge(); return 0; }
    ComPtr<IMMDeviceEnumerator> devices;
    auto openDevices = [&] {
        check(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_INPROC_SERVER,
                               IID_PPV_ARGS(&devices)), "Open device enumerator");
    };
    if (option == L"--first-run") {
        // The task and the normal Windows startup entry can arrive together.
        Handle configuring(CreateEventW(nullptr, TRUE, FALSE, L"Local\\BSScarlett2i2.FirstRun"));
        if (!configuring.value) return 1;
        if (GetLastError() == ERROR_ALREADY_EXISTS || bridgeRunning() || !enabled()) return 0;
        int stereoReady = 0;
        for (int attempt = 0; attempt < 30; ++attempt) {
            try {
                // Task Scheduler may start us before the Windows audio service is ready.
                openDevices();
                findVirtualOutput(devices.Get(), true);
                // The two pins can appear at different times after installation.
                if (!wideCable(devices.Get()) && ++stereoReady < 6) {
                    Sleep(1000);
                    continue;
                }
                break;
            } catch (Failure e) {
                if (attempt == 29 || e.code == E_UNEXPECTED) throw;
                Sleep(1000);
            }
        }
        if (enabled() && !bridgeRunning()) enable(nullptr, devices.Get(), true);
        return 0;
    }
    openDevices();
    if (option == L"--levels") { levels(devices.Get()); return 0; }
    if (option == L"--uninstall") { disable(devices.Get()); return 0; }
    if (option == L"--enable-installed") {
        if (!enabled() || !bridgeRunning()) enable(nullptr, devices.Get());
        return 0;
    }
    if (option == L"--status") {
        auto wide = wideCable(devices.Get());
        DWORD state{};
        if (wide) check(wide->GetState(&state), "Read CABLE In 16ch state");
        std::wcout << L"Restart pending: " << restartPending() << L"  VB-CABLE 16ch: "
                   << (!wide ? L"absent" : (state & DEVICE_STATE_DISABLED) ? L"disabled" : L"active") << L"\n";
        std::wcout << L"Startup: " << enabled() << L"  Running: " << bridgeRunning()
                   << L"  Connected: " << bridgeConnected() << L"  Exclusive: " << exclusiveRequested()
                   << L"  Keep active: " << keepOutputActive() << L"\n";
        auto source = findVirtualOutput(devices.Get(), true);
        auto target = findEndpoint(devices.Get(), eRender);
        std::wcout << endpointName(source.Get()) << L" -> " << endpointName(target.Get()) << L"\n";
        return 0;
    }
    if (!option.empty()) return 1;
    auto result = DialogBoxParamW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDD_OUTPUT), nullptr,
                                  outputDialog, reinterpret_cast<LPARAM>(devices.Get()));
    return result == -1 ? 1 : 0;
}
}

int wmain(int argc, wchar_t** argv) {
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return 1;
    std::wstring option = argc == 2 ? argv[1] : L"";
    int result = 1;
    try { result = dispatch(option); }
    catch (scarlett::Failure e) {
        if (option.empty() || option == L"--first-run") MessageBoxA(nullptr, e.operation, driverName, MB_OK | MB_ICONERROR);
        else std::cerr << e.operation << " (0x" << std::hex << e.code << ")\n";
    } catch (const std::exception& e) {
        if (option.empty() || option == L"--first-run") MessageBoxA(nullptr, e.what(), driverName, MB_OK | MB_ICONERROR);
        else std::cerr << e.what() << '\n';
    }
    CoUninitialize();
    return result;
}
