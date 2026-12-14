#pragma once
#include <cstdint>

namespace scarlett {
// All times are monotonic milliseconds. Only count consecutive observations
// during playback. A gap (pause, sleep, thread suspension) starts a new window.
struct ClockWatchdog {
    uint64_t lastMovement{}, lastProbe{}, position{};
    bool advanced{};

    bool frozen(uint64_t now, uint64_t current) {
        if (lastProbe && current != position) advanced = true;
        if (current != position || now - lastProbe > 250) lastMovement = now;
        lastProbe = now;
        position = current;
        return now - lastMovement >= 800;
    }
};

struct PlaybackWatchdog {
    uint64_t lastInput{}, lastWrite{};

    bool blocked(uint64_t now, bool fits) {
        if (now - lastInput > 250) lastWrite = now;
        lastInput = now;
        if (fits) lastWrite = now;
        return now - lastWrite >= 800;
    }
};

struct LoopbackWatchdog {
    uint64_t lastProbe{}, lastPacket{}, activeSince{};
    float previousPeak{};
    unsigned rises{};

    void received(uint64_t now) {
        lastPacket = activeSince = now;
        rises = 0;
    }

    // Loopback can be completely idle. Require independent evidence of
    // new audio on the cable. A held peak can decay for many seconds.
    bool missing(uint64_t now, float peak) {
        const bool rising = peak > previousPeak;
        if (now - lastProbe > 250 || peak < 0.001f) {
            activeSince = now;
            rises = 0;
        } else if (rising) ++rises;
        lastProbe = now;
        previousPeak = peak;
        return rising && rises >= 2 && now - activeSince >= 1000;
    }
};

// Require prior sound on both meters and sustained input. A meter which
// always reads zero must not create a reconnect loop on unsupported hardware.
struct OutputWatchdog {
    uint64_t lastProbe{}, lastGood{};
    bool armed{};

    bool lost(uint64_t now, float input, float output, bool packetSignal) {
        const bool active = packetSignal && input >= 0.001f;
        if (now - lastProbe > 350 || !active || output != 0) lastGood = now;
        lastProbe = now;
        if (active && output > 0) armed = true;
        if (!armed || now - lastGood < 2000) return false;
        armed = false;
        return true;
    }
};
}
