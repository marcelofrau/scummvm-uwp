#pragma once
// Pure frontend math and libretro environment helpers used by SdlMain.cpp.

#include <cstdint>
#include <map>
#include <string>

namespace scummvm_uwp
{
struct BlitRect
{
    int x = 0;
    int y = 0;
    int w = 0;
    int h = 0;
};

inline float ResolveGeometryAspect(unsigned baseW, unsigned baseH, float reportedAspect)
{
    if (reportedAspect > 0.f) return reportedAspect;
    if (baseW > 0 && baseH > 0) return static_cast<float>(baseW) / static_cast<float>(baseH);
    return 16.f / 9.f;
}

inline BlitRect ComputeBlitRect(int winW, int winH, unsigned srcW, unsigned srcH, float geomAspect)
{
    if (winW <= 0 || winH <= 0) return {};
    const float aspect = ResolveGeometryAspect(srcW, srcH, geomAspect);
    int dstW = winW;
    int dstH = static_cast<int>(static_cast<float>(winW) / aspect);
    if (dstH > winH)
    {
        dstH = winH;
        dstW = static_cast<int>(static_cast<float>(winH) * aspect);
    }
    const int dstX = (winW - dstW) / 2;
    const int dstY = (winH - dstH) / 2;
    return { dstX, dstY, dstW, dstH };
}

// Clamp to [-32767, 32767] per libretro spec so core int16 abs(-32768) cannot overflow.
inline int16_t ClampAnalogAxis(int16_t raw)
{
    return raw < -32767 ? static_cast<int16_t>(-32767) : raw;
}

inline bool TriggerPressed(int16_t raw)
{
    return raw > 8192;
}

// Resolves RETRO_ENVIRONMENT_GET_VARIABLE using SdlMain.cpp precedence rules.
inline const char* ResolveCoreOption(const std::map<std::string, std::string>& storedOptions, const char* key)
{
    if (!key) return nullptr;
    const std::string k(key);
    if (k == "scummvm_pointer_device")
        return "mouse";
    auto it = storedOptions.find(k);
    if (it != storedOptions.end())
        return it->second.c_str();
    if (k == "scummvm_video_hw_acceleration")
        return "enabled";
    if (k == "scummvm_gui_aspect_ratio")
        return "1";
    return nullptr;
}
} // namespace scummvm_uwp
