#pragma once
#include "common.h"
#include "playback.h"
#include <fstream>

namespace scarlett {
struct CpuSample {
    uint64_t idle{}, total{};

    static uint64_t value(FILETIME time) {
        return (uint64_t(time.dwHighDateTime) << 32) | time.dwLowDateTime;
    }

    static CpuSample read() {
        FILETIME idle{}, kernel{}, user{};
        if (!GetSystemTimes(&idle, &kernel, &user)) return {};
        // Windows includes idle time in kernel time.
        return {value(idle), value(kernel) + value(user)};
    }

    double busySince(CpuSample before) const {
        if (!before.total || total <= before.total || idle < before.idle) return -1;
        const auto elapsed = total - before.total;
        const auto resting = idle - before.idle;
        if (resting > elapsed) return -1;
        return 100.0 * static_cast<double>(elapsed - resting) / static_cast<double>(elapsed);
    }
};

// Wall times include periods when the worker was descheduled. These are
// interval maxima, not necessarily from the same iteration.
struct LoopTimings {
    uint64_t wait{}, read{}, submit{};
    UINT timeouts{}, batch{};
    static void elapsed(uint64_t& peak, uint64_t start) {
        peak = std::max(peak, ticks() - start);
    }
};

// A minute of numeric measurements at most. No samples or file I/O in push().
struct PlaybackHistory {
    struct Reading {
        ULONGLONG time{}, lastPacket{}, stream{}, device{}, probe{};
        ULONGLONG emptyQueues{}, droppedFrames{}, discontinuities{};
        UINT queued{};
        HRESULT status{};
        float input{}, output{};
        double cpu{}, gapMs{};
        LoopTimings loop{};
        bool open{}, packetSignal{};
    };
    std::array<Reading, 300> readings{};
    size_t count{};
    ULONGLONG last{};
    CpuSample previousCpu{};

    void push(ULONGLONG now, ULONGLONG lastPacket, Playback* playback, float input, float output,
              LoopTimings loop = {}) {
        auto& sample = readings[count++ % readings.size()];
        sample = {};
        last = sample.time = now;
        sample.lastPacket = lastPacket;
        sample.input = input;
        sample.output = output;
        sample.loop = loop;
        const auto cpu = CpuSample::read();
        sample.cpu = count > 1 ? cpu.busySince(previousCpu) : -1;
        previousCpu = cpu;
        if (!playback) return;
        sample.gapMs = playback->gaps.takeMilliseconds();
        sample.open = true;
        sample.stream = playback->streamProgress.position;
        sample.device = playback->deviceProgress.position;
        sample.probe = playback->deviceProgress.lastProbe;
        sample.status = playback->deviceStatus;
        sample.queued = playback->lastQueued;
        sample.packetSignal = playback->packetSignal;
        sample.emptyQueues = playback->emptyQueues;
        sample.droppedFrames = playback->droppedFrames;
        sample.discontinuities = playback->discontinuities;
    }

    void save(const wchar_t* name, const char* reason) const noexcept {
        if (!count) return;
        try {
            SYSTEMTIME t{};
            GetLocalTime(&t);
            char stamp[32]{};
            sprintf_s(stamp, "%04u-%02u-%02u %02u:%02u:%02u", t.wYear, t.wMonth, t.wDay,
                      t.wHour, t.wMinute, t.wSecond);
            auto folder = localFolder();
            std::filesystem::create_directories(folder);
            std::ofstream out(folder / name);
            out << stamp << " local time | " << reason << "\n"
                << "ms_before_last,virtual_peak,scarlett_peak,packet_age_ms,open,queue_frames,"
                   "stream_position,device_frames,device_probe_age_ms,device_hresult,"
                   "packet_signal,empty_queues,dropped_frames,input_discontinuities,"
                   "cpu_percent,max_packet_gap_ms,max_wait_ms,max_read_ms,max_submit_ms,wait_timeouts,max_batch_packets\n";
            const double msPerTick = 1000.0 / static_cast<double>(frequency());
            for (size_t i = count - std::min(count, readings.size()); i < count; ++i) {
                const auto& s = readings[i % readings.size()];
                out << last - s.time << ',' << s.input << ',' << s.output << ',';
                if (s.lastPacket) out << s.time - s.lastPacket;
                out << ',' << s.open;
                if (s.open) {
                    out << ',' << s.queued << ',' << s.stream << ',' << s.device << ',';
                    if (s.probe) out << s.time - s.probe;
                    out << ",0x" << std::hex << static_cast<unsigned long>(s.status) << std::dec;
                    out << ',' << s.packetSignal << ',' << s.emptyQueues << ',' << s.droppedFrames
                        << ',' << s.discontinuities;
                } else out << ",,,,,,,,,";
                out << ',' << s.cpu << ',';
                if (s.open) out << s.gapMs;
                out << ',' << s.loop.wait * msPerTick << ',' << s.loop.read * msPerTick
                    << ',' << s.loop.submit * msPerTick << ',' << s.loop.timeouts << ',' << s.loop.batch;
                out << '\n';
            }
        } catch (...) {} // Logging cannot prevent recovery.
    }
};
}
