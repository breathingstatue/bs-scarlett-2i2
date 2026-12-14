#pragma once
#include "common.h"
#include <thread>

struct Audio {
    // Two directions, two channels, two buffer halves. PCM is packed little-endian 24-bit.
    struct Channel {
        bool active{};
        std::array<std::array<BYTE, 1024 * 3>, 2> half{};
    };
    std::array<Channel, 2> input{}, output{};
    long frames = 512;
    bool shareOutput{};
    bool recordingReserve{};
    ASIOCallbacks callbacks{};
    bool timeInfo{};
    std::atomic<uint64_t> position{}, stamp{}, sequence{};
    std::atomic<long> inputLatency{}, outputLatency{};
    Handle stopEvent{CreateEventW(nullptr, TRUE, FALSE, nullptr)};
    Handle readyEvent{CreateEventW(nullptr, TRUE, FALSE, nullptr)};
    std::thread worker;
    HRESULT startup = E_FAIL;
    char startError[124]{};
    bool start();
    void stop();
    ~Audio() { stop(); }
private:
    void run() noexcept;
};
