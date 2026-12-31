#include "../FrontendLogic.h"

#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>

#ifdef NDEBUG
#error This test requires assertions to be enabled.
#endif

int main()
{
    using namespace scummvm_uwp;

    // Aspect resolution
    assert(std::fabs(ResolveGeometryAspect(640, 480, 4.f / 3.f) - (4.f / 3.f)) < 1e-5f);
    assert(std::fabs(ResolveGeometryAspect(640, 400, 0.f) - 1.6f) < 1e-5f);
    assert(std::fabs(ResolveGeometryAspect(0, 0, 0.f) - (16.f / 9.f)) < 1e-5f);

    // Blit rect: 4:3 inside 1920x1080 -> pillarboxed 1440x1080 at x=240, y=0
    {
        auto r = ComputeBlitRect(1920, 1080, 640, 480, 4.f / 3.f);
        assert(r.w == 1440 && r.h == 1080 && r.x == 240 && r.y == 0);
    }
    // Blit rect: 16:9 inside 1920x1080 -> full screen
    {
        auto r = ComputeBlitRect(1920, 1080, 1280, 720, 16.f / 9.f);
        assert(r.w == 1920 && r.h == 1080 && r.x == 0 && r.y == 0);
    }
    // Blit rect: 16:9 inside 1000x1000 -> letterboxed 1000x562 at x=0, y=219
    {
        auto r = ComputeBlitRect(1000, 1000, 1280, 720, 16.f / 9.f);
        assert(r.w == 1000 && r.h == 562 && r.x == 0 && r.y == 219);
    }
    // Invalid window dimensions
    {
        auto r = ComputeBlitRect(0, 1080, 640, 480, 0.f);
        assert(r.w == 0 && r.h == 0);
    }

    // Analog clamp (-32768 must clamp to -32767 to prevent core int16 abs overflow)
    assert(ClampAnalogAxis(-32768) == -32767);
    assert(ClampAnalogAxis(-32767) == -32767);
    assert(ClampAnalogAxis(0) == 0);
    assert(ClampAnalogAxis(32767) == 32767);

    // Trigger threshold (> 8192)
    assert(!TriggerPressed(0));
    assert(!TriggerPressed(8192));
    assert(TriggerPressed(8193));
    assert(TriggerPressed(32767));

    // Core option resolution precedence
    std::map<std::string, std::string> opts;
    opts["scummvm_pointer_device"] = "cursor";
    opts["scummvm_video_hw_acceleration"] = "disabled";
    opts["scummvm_custom"] = "hello";

    // Pointer device is always forced to "mouse" even if stored as "cursor"
    assert(std::strcmp(ResolveCoreOption(opts, "scummvm_pointer_device"), "mouse") == 0);
    // Stored option wins over hardcoded fallback for hw_acceleration
    assert(std::strcmp(ResolveCoreOption(opts, "scummvm_video_hw_acceleration"), "disabled") == 0);
    assert(std::strcmp(ResolveCoreOption(opts, "scummvm_custom"), "hello") == 0);
    // Hardcoded fallbacks when absent
    opts.clear();
    assert(std::strcmp(ResolveCoreOption(opts, "scummvm_video_hw_acceleration"), "enabled") == 0);
    assert(std::strcmp(ResolveCoreOption(opts, "scummvm_gui_aspect_ratio"), "1") == 0);
    assert(ResolveCoreOption(opts, "unknown_key") == nullptr);
    assert(ResolveCoreOption(opts, nullptr) == nullptr);

    std::puts("PASS: scummvm frontend_logic");
    return 0;
}
