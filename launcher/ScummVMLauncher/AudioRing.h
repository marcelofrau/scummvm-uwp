#pragma once
// Pure stereo S16 audio ring buffer used by Xa2Voice in SdlMain.cpp.

#include <cstddef>
#include <cstdint>
#include <vector>

namespace scummvm_uwp
{
struct AudioRingBuffer
{
    std::vector<int16_t> ring;
    size_t writePos = 0;
    size_t count = 0;
    size_t capacity = 0; // in samples (2 per stereo frame)

    void Init(size_t frameCapacity)
    {
        capacity = frameCapacity * 2;
        ring.assign(capacity, 0);
        writePos = 0;
        count = 0;
    }

    void Clear()
    {
        writePos = 0;
        count = 0;
    }

    // Returns true if pushed, false if dropped due to insufficient free space.
    bool Push(const int16_t* data, size_t frames)
    {
        if (!data || frames == 0 || capacity == 0) return false;
        const size_t samples = frames * 2;
        if (count + samples > capacity) return false;
        for (size_t i = 0; i < samples; ++i)
            ring[(writePos + i) % capacity] = data[i];
        writePos = (writePos + samples) % capacity;
        count += samples;
        return true;
    }

    // Pulls up to maxFrames stereo frames into dst; returns frames pulled.
    size_t Pull(int16_t* dst, size_t maxFrames)
    {
        if (!dst || maxFrames == 0 || capacity == 0) return 0;
        const size_t availFrames = count / 2;
        const size_t frames = (availFrames < maxFrames) ? availFrames : maxFrames;
        const size_t samples = frames * 2;
        const size_t tail = (writePos + capacity - count) % capacity;
        for (size_t i = 0; i < samples; ++i)
            dst[i] = ring[(tail + i) % capacity];
        count -= samples;
        return frames;
    }

    size_t AvailableFrames() const { return count / 2; }
    size_t CapacityFrames() const { return capacity / 2; }
};
} // namespace scummvm_uwp
