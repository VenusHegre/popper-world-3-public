#pragma once
#include "render/Renderer3D.h"
#include <algorithm>
#include <cmath>

namespace render {
    inline std::array<float, 2> PackPbrMeta(const VisualPresetDef& vp) noexcept {
        const int si = std::clamp(static_cast<int>(std::lround(vp.metallic * 0.5f * 255.0f)), 0, 255);
        const int ss = std::clamp(static_cast<int>(std::lround((1.0f - vp.roughness) * 255.0f)), 0, 255);
        const float packed_x = static_cast<float>(si * 256 + ss);
        const int pat = std::clamp(vp.pattern_type, 0, 3);
        const int rim_b = std::clamp(static_cast<int>(std::lround(vp.rim_intensity * 0.5f * 255.0f)), 0, 255);
        const float emi = std::clamp(vp.emissive, 0.0f, 5.0f);
        const float packed_y = -static_cast<float>(pat * 100 + rim_b * 10) - emi;
        return { packed_x, packed_y };
    }

    void AppendProceduralPresetMesh(std::vector<Vertex3D>& out, const VisualPresetDef& vp, const std::array<float, 3>& c, const std::array<float, 3>& scale, float yaw_deg, const std::array<float, 4>& col, float pitch_deg = 0.0f);
} // namespace render