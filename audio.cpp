#include "audio.h"
#include "endpoints.h"
#include "usb_audio.h"
#include "sharing.h"
#include <audioclient.h>
#include <avrt.h>
#include <ks.h>
#include <ksmedia.h>
#include <algorithm>
#include <fstream>
#include <string>
#include <vector>

using Microsoft::WRL::ComPtr;
namespace {
using namespace scarlett;
struct Apartment {
    Apartment() { check(CoInitializeEx(nullptr, COINIT_MULTITHREADED), "Initialize audio thread COM"); }
    ~Apartment() { CoUninitialize(); }
};
struct Scheduling {
    DWORD task{};
    HANDLE handle = AvSetMmThreadCharacteristicsW(L"Pro Audio", &task);
    ~Scheduling() { if (handle) AvRevertMmThreadCharacteristics(handle); }
};

REFERENCE_TIME duration(UINT frames) { return (10000000LL * frames + sampleRate / 2) / sampleRate; }
struct Endpoint {
    ComPtr<IAudioClient> client;
    std::wstring parent;
    bool wide{};
    UINT capacity{};
    UINT periodFrames{};
    void open(IMMDeviceEnumerator* devices, EDataFlow flow, UINT frames, bool shared, bool reserve) {
        auto device = findEndpoint(devices, flow, &parent);
        // Capture capacity is storage, not a wait for more input. Keep the
        // device period and initial capture fill independent of this limit.
        const auto storage = reserve ? duration(2 * reserveFrames) : REFERENCE_TIME{};
        WAVEFORMATEXTENSIBLE format{};
        format.Format = {WAVE_FORMAT_EXTENSIBLE, 2, sampleRate, sampleRate * sizeof(Frame), sizeof(Frame), 24, 22};
        format.Samples.wValidBitsPerSample = 24;
        format.dwChannelMask = SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT;
        format.SubFormat = KSDATAFORMAT_SUBTYPE_PCM;
        auto activate = [&]() {
            client.Reset();
            check(device->Activate(__uuidof(IAudioClient), CLSCTX_INPROC_SERVER, nullptr, &client), "Activate Scarlett endpoint");
        };
        activate();
        if (shared) {
            // Keep the host format fixed while Windows mixes at its endpoint format.
            WAVEFORMATEX* closest{};
            HRESULT support = client->IsFormatSupported(AUDCLNT_SHAREMODE_SHARED, &format.Format, &closest);
            CoTaskMemFree(closest);
            DWORD flags = support == S_OK ? 0 : AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
            REFERENCE_TIME enginePeriod{};
            check(client->GetDevicePeriod(&enginePeriod, nullptr), "Read shared engine period");
            periodFrames = static_cast<UINT>((enginePeriod * sampleRate + 9999999) / 10000000);
            check(client->Initialize(AUDCLNT_SHAREMODE_SHARED, flags, std::max(storage, 4 * std::max(enginePeriod, duration(frames))), 0, &format.Format, nullptr),
                  "Open shared Scarlett output");
            check(client->GetBufferSize(&capacity), "Read shared endpoint capacity");
            return;
        }
        auto supported = [&] {
            const auto hr = client->IsFormatSupported(AUDCLNT_SHAREMODE_EXCLUSIVE, &format.Format, nullptr);
            if (hr != AUDCLNT_E_UNSUPPORTED_FORMAT && hr != E_INVALIDARG)
                check(hr, "Query exclusive sample format");
            return hr == S_OK;
        };
        if (!supported()) {
            format.Format.wFormatTag = WAVE_FORMAT_PCM;
            format.Format.cbSize = 0;
            if (!supported()) {
                format.Format = {WAVE_FORMAT_EXTENSIBLE, 2, sampleRate, sampleRate * 8, 8, 32, 22};
                if (!supported()) throw Failure{"No supported 24-bit format at 44100 Hz", AUDCLNT_E_UNSUPPORTED_FORMAT};
                wide = true;
            }
        }
        const char* openError = flow == eRender ? "Open Scarlett output exclusively at 44100 Hz" : "Open Scarlett input exclusively at 44100 Hz";
        REFERENCE_TIME minimum{};
        check(client->GetDevicePeriod(nullptr, &minimum), "Read endpoint period");
        auto period = std::max(minimum, duration(frames));
        auto initialize = [&](REFERENCE_TIME length) {
            return client->Initialize(AUDCLNT_SHAREMODE_EXCLUSIVE, 0, length, period, &format.Format, nullptr);
        };
        HRESULT hr = initialize(std::max({storage, duration(4 * frames), 4 * period}));
        if (hr == AUDCLNT_E_BUFFER_SIZE_NOT_ALIGNED) {
            UINT aligned{};
            check(client->GetBufferSize(&aligned), "Read aligned capacity");
            activate();
            hr = initialize(duration(aligned));
        }
        check(hr, openError);
        check(client->GetBufferSize(&capacity), "Read endpoint capacity");
    }
};

struct Stats {
    uint64_t callbacks{}, emptyQueue{}, slowCallbacks{}, captureGaps{}, missingInput{}, droppedInput{};
    uint64_t positionJumps{}, invalidPositions{}, capturedFrames{}, maxQueuedInput{}, maxDrainIntervalUs{};
    UINT renderTarget{};
    uint64_t worstCallbackUs{};
    bool mmcss{};
    UINT renderCapacity{}, captureCapacity{};
    bool wideOut{}, wideIn{};
    char error[124]{};
    void save(long frames, bool shareOutput) const noexcept {
        try {
            auto folder = localFolder();
            std::filesystem::create_directories(folder);
            auto file = folder / (L"session-" + std::to_wstring(GetCurrentProcessId()) + L".txt");
            std::ofstream out(file);
            out << "Buffer frames = " << frames << "\nSample rate = " << sampleRate
                << "\nOutput mode = " << (shareOutput ? "shared" : "exclusive")
                << "\nRender / capture client bits = " << (renderCapacity ? (wideOut ? 32 : 24) : 0)
                << " / " << (captureCapacity ? (wideIn ? 32 : 24) : 0)
                << "\nRender capacity (frames) = " << renderCapacity << "\nCapture capacity (frames) = " << captureCapacity
                << "\nRender target (frames) = " << renderTarget
                << "\nPro Audio MMCSS = " << mmcss << "\nHost callbacks = " << callbacks
                << "\nRender queue observed empty (after startup) = " << emptyQueue
                << "\nHost callbacks longer than one block = " << slowCallbacks
                << "\nLongest host callback (us) = " << worstCallbackUs
                << "\nCapture discontinuity flags after first packet = " << captureGaps
                << "\nInput frames padded since capture priming = " << missingInput
                << "\nInput frames dropped = " << droppedInput
                << "\nCapture frames received = " << capturedFrames
                << "\nCapture position jumps = " << positionJumps
                << "\nInvalid capture timestamps = " << invalidPositions
                << "\nPeak queued input (frames) = " << maxQueuedInput
                << "\nLongest interval between capture reads (us) = " << maxDrainIntervalUs
                << "\nCapture checks = " << (!captureCapacity ? "NO INPUT" :
                    (error[0] || !callbacks || !capturedFrames || captureGaps || missingInput ||
                     droppedInput || positionJumps ? "FAIL" : invalidPositions ? "INCOMPLETE" : "PASS"))
                << "\nStream error = " << (error[0] ? error : "none") << '\n';
        } catch (...) {}
    }
};
// Only the audio worker accesses this FIFO. It bridges USB packet and host block boundaries.
struct CaptureQueue {
    std::vector<Frame> data;
    size_t read{}, count{};
    bool first = true;
    uint64_t expectedPosition{}, lastDrain{};
    bool positionKnown{};
    const uint64_t hz = frequency();
    explicit CaptureQueue(size_t capacity) : data(capacity) {}
    void drain(IAudioCaptureClient* capture, Stats& stats) {
        const auto now = ticks();
        if (lastDrain) stats.maxDrainIntervalUs = std::max(stats.maxDrainIntervalUs, nanoseconds(now - lastDrain, hz) / 1000);
        lastDrain = now;
        for (;;) {
            BYTE* bytes{};
            UINT n{};
            DWORD flags{};
            UINT64 position{};
            HRESULT hr = capture->GetBuffer(&bytes, &n, &flags, &position, nullptr);
            if (hr == AUDCLNT_S_BUFFER_EMPTY) return;
            check(hr, "Read capture packet");
            if (!first && (flags & AUDCLNT_BUFFERFLAGS_DATA_DISCONTINUITY)) ++stats.captureGaps;
            if (flags & AUDCLNT_BUFFERFLAGS_TIMESTAMP_ERROR) {
                ++stats.invalidPositions;
                positionKnown = false;
            } else {
                if (positionKnown && position != expectedPosition) ++stats.positionJumps;
                expectedPosition = position + n;
                positionKnown = true;
            }
            stats.capturedFrames += n;
            first = false;
            const UINT stride = stats.wideIn ? 8 : sizeof(Frame);
            for (UINT i = 0; i < n; ++i) {
                if (count == data.size()) {
                    read = (read + 1) % data.size();
                    --count;
                    ++stats.droppedInput;
                }
                data[(read + count++) % data.size()] = (flags & AUDCLNT_BUFFERFLAGS_SILENT)
                    ? Frame{} : readStereo(bytes + stride * i, stats.wideIn);
            }
            check(capture->ReleaseBuffer(n), "Release capture packet");
            stats.maxQueuedInput = std::max<uint64_t>(stats.maxQueuedInput, count);
            if (!n) return;
        }
    }
    void deliver(Audio& audio, unsigned half, Stats& stats) {
        for (long i = 0; i < audio.frames; ++i) {
            Frame frame{};
            if (count) {
                frame = data[read];
                read = (read + 1) % data.size();
                --count;
            } else ++stats.missingInput;
            for (int ch = 0; ch < 2; ++ch)
                if (audio.input[ch].active) memcpy(&audio.input[ch].half[half][3*i], frame.channel[ch], 3);
        }
    }
};
void publishTime(Audio& audio, uint64_t pos, uint64_t ns) {
    ++audio.sequence;
    audio.position = pos;
    audio.stamp = ns;
    ++audio.sequence;
}
void notifyHost(Audio& audio, unsigned half, uint64_t pos, uint64_t ns) {
    publishTime(audio, pos, ns);
    if (audio.timeInfo) {
        ASIOTime time{};
        time.timeInfo.flags = kSystemTimeValid | kSamplePositionValid | kSampleRateValid;
        time.timeInfo.sampleRate = sampleRate;
        split64(time.timeInfo.samplePosition, pos);
        split64(time.timeInfo.systemTime, ns);
        audio.callbacks.bufferSwitchTimeInfo(&time, half, ASIOTrue);
    } else audio.callbacks.bufferSwitch(half, ASIOTrue);
}
}

bool Audio::start() {
    if (worker.joinable() || !stopEvent.value || !readyEvent.value) return false;
    ResetEvent(stopEvent.value);
    ResetEvent(readyEvent.value);
    startup = E_FAIL;
    startError[0] = 0;
    try { worker = std::thread(&Audio::run, this); } catch (...) { return false; }
    WaitForSingleObject(readyEvent.value, INFINITE);
    if (FAILED(startup)) { worker.join(); return false; }
    return true;
}
void Audio::stop() {
    if (!worker.joinable()) return;
    SetEvent(stopEvent.value);
    worker.join();
}

void Audio::run() noexcept {
    Stats stats;
    bool announced = false;
    try {
        Apartment com;
        ComPtr<IMMDeviceEnumerator> devices;
        check(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&devices)), "Open device enumerator");
        Handle request(shareOutput ? nullptr : CreateEventW(nullptr, TRUE, TRUE, exclusiveRequest));
        PlaybackLock playback;
        if (!shareOutput && (!request.value || !playback.acquire(2500)))
            throw Failure{"Wait for Windows playback to release the Scarlett", AUDCLNT_E_DEVICE_IN_USE};
        Endpoint out, in;
        out.open(devices.Get(), eRender, frames, shareOutput, recordingReserve);
        bool recording = input[0].active || input[1].active;
        ComPtr<IAudioRenderClient> render;
        ComPtr<IAudioCaptureClient> capture;
        check(out.client->GetService(IID_PPV_ARGS(&render)), "Get render service");
        if (recording) {
            in.open(devices.Get(), eCapture, frames, false, recordingReserve);
            if (_wcsicmp(out.parent.c_str(), in.parent.c_str()))
                throw Failure{"Scarlett inputs and outputs belong to different devices", E_UNEXPECTED};
            check(in.client->GetService(IID_PPV_ARGS(&capture)), "Get capture service");
        }
        stats.renderCapacity = out.capacity;
        stats.wideOut = out.wide;
        stats.wideIn = in.wide;
        stats.captureCapacity = in.capacity;
        const UINT block = static_cast<UINT>(frames);
        if (recordingReserve && (out.capacity < reserveFrames || (recording && in.capacity < reserveFrames)))
            throw Failure{"Scarlett cannot provide the requested recording buffer", AUDCLNT_E_BUFFER_SIZE_ERROR};
        const UINT target = recordingReserve ? reserveFrames : std::min(out.capacity, 3 * std::max(block, out.periodFrames));
        stats.renderTarget = target;
        if (target < 2 * block) throw Failure{"Output endpoint cannot queue two ASIO blocks", AUDCLNT_E_BUFFER_SIZE_ERROR};
        outputLatency = target;
        const UINT primeInput = shareOutput ? 2 * std::max(block, out.periodFrames) : block;
        inputLatency = recording ? primeInput + block : 0;
        CaptureQueue fifo(in.capacity + 4 * block + (shareOutput ? primeInput + out.capacity : 0));
        for (auto& ch : output) ch.half = {};
        BYTE* initial{};
        check(render->GetBuffer(target, &initial), "Prime render queue");
        check(render->ReleaseBuffer(target, AUDCLNT_BUFFERFLAGS_SILENT), "Submit startup silence");
        Handle timer(CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS));
        if (!timer.value) throw Failure{"Create high resolution audio timer", HRESULT_FROM_WIN32(GetLastError())};
        LONG pollMs = std::clamp<LONG>(frames * 1000 / (4 * sampleRate), 1, 4);
        LARGE_INTEGER due{};
        due.QuadPart = -10000LL * pollMs;
        if (!SetWaitableTimer(timer.value, &due, pollMs, nullptr, nullptr, FALSE))
            throw Failure{"Start audio timer", HRESULT_FROM_WIN32(GetLastError())};
        Scheduling scheduling;
        stats.mmcss = scheduling.handle != nullptr;
        if (recording) {
            check(in.client->Start(), "Start capture");
            auto deadline = GetTickCount64() + 1500;
            while (fifo.count < primeInput) {
                if (GetTickCount64() >= deadline) throw Failure{"Timed out priming capture", E_FAIL};
                WaitForSingleObject(timer.value, 25);
                fifo.drain(capture.Get(), stats);
            }
        }
        check(out.client->Start(), "Start render");
        uint64_t hz = frequency(), lastBlock = ticks(), pos = 0;
        publishTime(*this, 0, nanoseconds(lastBlock, hz));
        startup = S_OK;
        announced = true;
        SetEvent(readyEvent.value);
        HANDLE events[]{stopEvent.value, timer.value};
        unsigned half = 0;
        bool filledOnce = false;
        for (;;) {
            auto wait = WaitForMultipleObjects(2, events, FALSE, 1000);
            if (wait == WAIT_OBJECT_0) break;
            if (wait != WAIT_OBJECT_0 + 1) throw Failure{"Audio service timer stalled", E_FAIL};
            if (recording) fifo.drain(capture.Get(), stats);
            UINT padding{};
            check(out.client->GetCurrentPadding(&padding), "Read render queue depth");
            if (!padding && filledOnce) ++stats.emptyQueue;
            if (ticks() - lastBlock > 2 * hz) throw Failure{"Scarlett playback clock stalled", E_FAIL};
            while (padding <= target - block) {
                if (WaitForSingleObject(stopEvent.value, 0) == WAIT_OBJECT_0) break;
                // Submit the previous half before entering Live, leaving queued audio while it processes.
                BYTE* bytes{};
                check(render->GetBuffer(block, &bytes), "Acquire render buffer");
                const UINT stride = out.wide ? 8 : sizeof(Frame);
                for (UINT i = 0; i < block; ++i) {
                    Frame frame{};
                    for (int ch = 0; ch < 2; ++ch)
                        if (output[ch].active) memcpy(frame.channel[ch], &output[ch].half[half ^ 1][3*i], 3);
                    writeStereo(bytes + stride * i, frame, out.wide);
                }
                check(render->ReleaseBuffer(block, 0), "Submit render buffer");
                padding += block;
                filledOnce = true;
                if (recording) fifo.deliver(*this, half, stats);
                for (auto& ch : output) if (ch.active) memset(ch.half[half].data(), 0, 3 * block);
                lastBlock = ticks();
                notifyHost(*this, half, pos, nanoseconds(lastBlock, hz));
                uint64_t elapsed = ticks() - lastBlock;
                stats.worstCallbackUs = std::max(stats.worstCallbackUs, elapsed * 1000000 / hz);
                if (elapsed * sampleRate > block * hz) ++stats.slowCallbacks;
                ++stats.callbacks;
                pos += block;
                half ^= 1;
                // During catch-up more than one callback can run per wake.
                // Collect new input before another potentially long callback.
                if (recording && padding <= target - block) fifo.drain(capture.Get(), stats);
            }
        }
        out.client->Stop();
        if (recording) in.client->Stop();
    } catch (Failure e) {
        sprintf_s(stats.error, "%s (0x%08lX)", e.operation, static_cast<unsigned long>(e.code));
        if (!announced) startup = e.code;
    } catch (...) {
        strcpy_s(stats.error, "Unexpected audio thread failure");
    }
    if (!announced) strcpy_s(startError, stats.error);
    stats.save(frames, shareOutput);
    if (!announced) SetEvent(readyEvent.value);
    else if (stats.error[0] && callbacks.asioMessage) callbacks.asioMessage(kAsioResetRequest, 0, nullptr, nullptr);
}
