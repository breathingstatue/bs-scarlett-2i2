#include "audio.h"
#include "restart.h"
#include <new>

namespace {
std::atomic<long> objects{}, locks{};
class Driver final : public IASIO {
    std::atomic<ULONG> refs{1};
    Audio audio;
    StreamSettings requested;
    HWND parent{};
    bool initialized{}, prepared{};
    char error[124] = "No error";
public:
    Driver() { ++objects; }
    ~Driver() { audio.stop(); --objects; }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** result) override {
        if (!result) return E_POINTER;
        *result = nullptr;
        if (id != IID_IUnknown && id != driverId) return E_NOINTERFACE;
        *result = static_cast<IASIO*>(this);
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
    ULONG STDMETHODCALLTYPE Release() override {
        auto n = --refs;
        if (!n) delete this;
        return n;
    }
    ASIOBool init(void* window) override {
        if (scarlett::restartPending()) {
            strcpy_s(error, "Restart Windows to finish installing BS Scarlett 2i2.");
            return ASIOFalse;
        }
        if (initialized) return ASIOTrue;
        try { requested = readSettings(); }
        catch (...) { strcpy_s(error, "Cannot read audio settings"); return ASIOFalse; }
        parent = static_cast<HWND>(window);
        initialized = true;
        return ASIOTrue;
    }
    void getDriverName(char* name) override { if (name) strcpy_s(name, 32, driverName); }
    long getDriverVersion() override { return 5; }
    void getErrorMessage(char* msg) override { if (msg) strcpy_s(msg, 124, error); }
    ASIOError start() override {
        if (!prepared || audio.worker.joinable()) return ASE_InvalidMode;
        // Keep the prepared block size and latency until the host reopens.
        try { audio.shareOutput = readSettings().shareOutput; }
        catch (...) { strcpy_s(error, "Cannot read Windows playback setting"); return ASE_HWMalfunction; }
        if (audio.start()) return ASE_OK;
        strcpy_s(error, audio.startError[0] ? audio.startError : "Could not start audio worker");
        return ASE_HWMalfunction;
    }
    ASIOError stop() override {
        if (audio.worker.get_id() == std::this_thread::get_id()) return ASE_InvalidMode;
        audio.stop();
        return ASE_OK;
    }
    ASIOError getChannels(long* in, long* out) override {
        if (!in || !out) return ASE_InvalidParameter;
        *in = *out = 2;
        return ASE_OK;
    }
    ASIOError getLatencies(long* in, long* out) override {
        if (!in || !out) return ASE_InvalidParameter;
        *in = prepared ? audio.inputLatency.load() : 2 * requested.frames;
        *out = prepared ? audio.outputLatency.load() : outputEstimate(requested);
        return ASE_OK;
    }
    ASIOError getBufferSize(long* min, long* max, long* preferred, long* granularity) override {
        if (!min || !max || !preferred || !granularity) return ASE_InvalidParameter;
        *min = *max = *preferred = requested.frames;
        *granularity = 0;
        return ASE_OK;
    }
    ASIOError canSampleRate(ASIOSampleRate rate) override { return rate == sampleRate ? ASE_OK : ASE_NoClock; }
    ASIOError setSampleRate(ASIOSampleRate rate) override { return canSampleRate(rate); }
    ASIOError getSampleRate(ASIOSampleRate* rate) override {
        if (!rate) return ASE_InvalidParameter;
        *rate = sampleRate;
        return ASE_OK;
    }
    ASIOError getClockSources(ASIOClockSource* clock, long* count) override {
        if (!clock || !count || *count < 1) return ASE_InvalidParameter;
        *clock = {0, -1, -1, ASIOTrue, "Scarlett internal"};
        *count = 1;
        return ASE_OK;
    }
    ASIOError setClockSource(long source) override { return source == 0 ? ASE_OK : ASE_InvalidParameter; }
    ASIOError getSamplePosition(ASIOSamples* pos, ASIOTimeStamp* ns) override {
        if (!pos || !ns) return ASE_InvalidParameter;
        for (;;) {
            auto seq = audio.sequence.load();
            if (seq & 1) continue;
            split64(*pos, audio.position.load());
            split64(*ns, audio.stamp.load());
            if (seq == audio.sequence.load()) return ASE_OK;
        }
    }
    ASIOError getChannelInfo(ASIOChannelInfo* info) override {
        if (!info || info->channel < 0 || info->channel > 1) return ASE_InvalidParameter;
        info->type = ASIOSTInt24LSB;
        info->channelGroup = 0;
        info->isActive = (info->isInput ? audio.input : audio.output)[info->channel].active;
        sprintf_s(info->name, "%s %ld", info->isInput ? "Analogue In" : "Monitor Out", info->channel + 1);
        return ASE_OK;
    }
    ASIOError createBuffers(ASIOBufferInfo* infos, long count, long size, ASIOCallbacks* cb) override {
        if (!initialized || prepared) return ASE_InvalidMode;
        if (!infos || !cb || !cb->bufferSwitch || size != requested.frames || count < 1 || count > 4)
            return ASE_InvalidParameter;
        bool seen[2][2]{};
        for (long i = 0; i < count; ++i) {
            auto& info = infos[i];
            if (info.channelNum < 0 || info.channelNum > 1) return ASE_InvalidParameter;
            auto& duplicate = seen[info.isInput != 0][info.channelNum];
            if (duplicate) return ASE_InvalidParameter;
            duplicate = true;
        }
        audio.frames = size;
        audio.shareOutput = requested.shareOutput;
        audio.recordingReserve = requested.recordingReserve;
        audio.inputLatency = 2 * size;
        audio.outputLatency = outputEstimate(requested);
        audio.callbacks = *cb;
        audio.timeInfo = cb->bufferSwitchTimeInfo && cb->asioMessage && cb->asioMessage(kAsioSupportsTimeInfo, 0, nullptr, nullptr) == 1;
        for (long i = 0; i < count; ++i) {
            auto& info = infos[i];
            auto& channel = (info.isInput ? audio.input : audio.output)[info.channelNum];
            channel.active = true;
            channel.half = {};
            for (int half = 0; half < 2; ++half) info.buffers[half] = channel.half[half].data();
        }
        prepared = true;
        return ASE_OK;
    }
    ASIOError disposeBuffers() override {
        if (stop() != ASE_OK) return ASE_InvalidMode;
        for (auto& ch : audio.input) ch.active = false;
        for (auto& ch : audio.output) ch.active = false;
        audio.callbacks = {};
        prepared = false;
        return ASE_OK;
    }
    ASIOError controlPanel() override {
        // Keep this instance alive if the host reopens the driver during the reset callback.
        AddRef();
        struct PanelRef { Driver* driver; ~PanelRef() { driver->Release(); } } keepAlive{this};
        try {
            auto selection = readSettings();
            auto previous = selection;
            if (!editSettings(parent, selection)) return ASE_OK;
            if (settingText(selection) != settingText(previous))
                saveSettings(selection);
            if (settingText(selection) == settingText(requested) &&
                (!prepared || (selection.frames == audio.frames && selection.shareOutput == audio.shareOutput &&
                               selection.recordingReserve == audio.recordingReserve))) return ASE_OK;
            requested = selection;
        } catch (const std::exception& e) {
            strncpy_s(error, e.what(), _TRUNCATE);
            MessageBoxA(parent, error, driverName, MB_OK | MB_ICONERROR);
            return ASE_HWMalfunction;
        }
        if (prepared) {
            auto message = audio.callbacks.asioMessage;
            if (!message || message(kAsioResetRequest, 0, nullptr, nullptr) != 1)
                MessageBoxW(parent, L"Settings saved. To apply them, select No Device in Live's Audio preferences, then select BS Scarlett 2i2 again.",
                            L"BS Scarlett 2i2", MB_OK | MB_ICONINFORMATION);
        }
        return ASE_OK;
    }
    ASIOError future(long selector, void*) override { return selector == kAsioCanTimeInfo ? ASE_SUCCESS : ASE_NotPresent; }
    ASIOError outputReady() override { return ASE_NotPresent; }
};

class Factory final : public IClassFactory {
    std::atomic<ULONG> refs{1};
public:
    Factory() { ++objects; }
    ~Factory() { --objects; }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** result) override {
        if (!result) return E_POINTER;
        *result = nullptr;
        if (id != IID_IUnknown && id != IID_IClassFactory) return E_NOINTERFACE;
        *result = static_cast<IClassFactory*>(this);
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs; }
    ULONG STDMETHODCALLTYPE Release() override {
        auto n = --refs;
        if (!n) delete this;
        return n;
    }
    HRESULT STDMETHODCALLTYPE CreateInstance(IUnknown* outer, REFIID id, void** result) override {
        if (!result) return E_POINTER;
        *result = nullptr;
        if (outer) return CLASS_E_NOAGGREGATION;
        auto driver = new(std::nothrow) Driver;
        if (!driver) return E_OUTOFMEMORY;
        HRESULT hr = driver->QueryInterface(id, result);
        driver->Release();
        return hr;
    }
    HRESULT STDMETHODCALLTYPE LockServer(BOOL lock) override { if (lock) ++locks; else --locks; return S_OK; }
};
}
STDAPI DllGetClassObject(REFCLSID cls, REFIID id, void** result) {
    if (!result) return E_POINTER;
    *result = nullptr;
    if (cls != driverId) return CLASS_E_CLASSNOTAVAILABLE;
    auto factory = new(std::nothrow) Factory;
    if (!factory) return E_OUTOFMEMORY;
    auto hr = factory->QueryInterface(id, result);
    factory->Release();
    return hr;
}
STDAPI DllCanUnloadNow() { return objects || locks ? S_FALSE : S_OK; }
