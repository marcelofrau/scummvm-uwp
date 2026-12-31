#include "../AudioRing.h"

#include <cassert>
#include <cstdio>
#include <vector>

#ifdef NDEBUG
#error This test requires assertions to be enabled.
#endif

int main()
{
    using namespace scummvm_uwp;

    AudioRingBuffer rb;
    assert(rb.AvailableFrames() == 0);
    assert(rb.CapacityFrames() == 0);
    int16_t dummy[8] = { 1, 2, 3, 4, 5, 6, 7, 8 };
    assert(!rb.Push(dummy, 4));
    assert(rb.Pull(dummy, 4) == 0);

    // Normal push and pull
    rb.Init(8);
    assert(rb.CapacityFrames() == 8);
    assert(rb.AvailableFrames() == 0);
    assert(!rb.Push(nullptr, 2));
    assert(!rb.Push(dummy, 0));

    int16_t in1[8] = { 10, -10, 20, -20, 30, -30, 40, -40 };
    assert(rb.Push(in1, 4));
    assert(rb.AvailableFrames() == 4);

    int16_t out[16] = {};
    assert(rb.Pull(out, 2) == 2);
    assert(out[0] == 10 && out[1] == -10 && out[2] == 20 && out[3] == -20);
    assert(rb.AvailableFrames() == 2);

    // Wraparound across capacity boundary: push 6 frames (2 + 6 = 8 = full)
    int16_t in2[12] = { 50, -50, 60, -60, 70, -70, 80, -80, 90, -90, 100, -100 };
    assert(rb.Push(in2, 6));
    assert(rb.AvailableFrames() == 8);

    // Overflow drops cleanly without corrupting existing frames
    assert(!rb.Push(in1, 1));
    assert(rb.AvailableFrames() == 8);

    // Drain all 8 frames and verify exact FIFO order across wrap
    assert(rb.Pull(out, 16) == 8);
    assert(rb.AvailableFrames() == 0);
    const int16_t expected[16] = {
        30, -30, 40, -40, 50, -50, 60, -60,
        70, -70, 80, -80, 90, -90, 100, -100
    };
    for (int i = 0; i < 16; ++i)
        assert(out[i] == expected[i]);

    // Empty pull & Clear
    assert(rb.Pull(out, 4) == 0);
    assert(rb.Push(in1, 4));
    rb.Clear();
    assert(rb.AvailableFrames() == 0);
    assert(rb.Pull(out, 4) == 0);

    std::puts("PASS: scummvm audio_ring");
    return 0;
}
