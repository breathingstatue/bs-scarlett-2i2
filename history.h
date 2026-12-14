#pragma once
#include "common.h"
#include "playback.h"
#include <fstream>

namespace scarlett {
// A minute of numeric measurements at most. No samples or file I/O in push().
struct PlaybackHistory {
    struct Reading {
        ULONGLONG time{}, lastPacket{}, stream{}, device{}, probe{};
        ULONGLONG emptyQueues{}, droppedFrames{}, discontinuities{};
        UINT queued{};
        HRESULT status{};
        float input{}, output{};
        bool open{}, packetSignal{};
    };
    std::array<Reading, 300> readings{};
    size_t count{};
    ULONGLONG last{};

    void push(ULONGLONG now, ULONGLONG lastPacket, const Playback* playback, float input, float output) {
        auto& sample = readings[count++ % readings.size()];
        sample = {};
        last = sample.time = now;
        sample.lastPacket = lastPacket;
        sample.input = input;
        sample.output = output;
        if (!playback) return;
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
                   "packet_signal,empty_queues,dropped_frames,input_discontinuities\n";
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
                out << '\n';
            }
        } catch (...) {} // Logging cannot prevent recovery.
    }
};
}
