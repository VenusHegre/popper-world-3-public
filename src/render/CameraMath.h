#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace render {

    struct DoubleVec3 {
        double x = 0.0;
        double y = 0.0;
        double z = 0.0;
    };

    // 傳遞給 GPU 著色器的統一緩衝區結構 (16-byte 對齊，共 112 Bytes)
    struct alignas(16) WorldFrameUniforms {
        std::array<float, 16> view_proj{};          // 64B: 相機相對視圖投影矩陣 (Column-Major)
        std::array<float, 4> camera_params{};       // 16B: x = log_z_fcoef, y = near, z = far, w = time_sec
        std::array<float, 4> sun_dir_and_layer{};   // 16B: xyz = 太陽光方向, w = 地貌圖層模式
        std::array<float, 4> model_offset{};        // 16B: xyz = 網格相對於相機的雙精度減法偏移量, w = 保留
        std::array<float, 4> deform_params{};       // 16B: x = amplitude, y = freq_or_period, z = mode (0=無,1=波浪,2=呼吸,3=擠壓), w = phase
    };

    class CameraMath {
    public:
        static constexpr float kPi = 3.14159265358979323846f;
        static constexpr float kDegToRad = kPi / 180.0f;

        // 1. 航太雙精度減法：在 double 空間計算相對位移後，安全降階為 float
        static std::array<float, 3> ToCameraRelativeFloat(
            const DoubleVec3& world_pos_ssb,
            const DoubleVec3& camera_pos_ssb
        ) noexcept {
            return {
                static_cast<float>(world_pos_ssb.x - camera_pos_ssb.x),
                static_cast<float>(world_pos_ssb.y - camera_pos_ssb.y),
                static_cast<float>(world_pos_ssb.z - camera_pos_ssb.z)
            };
        }

        // 2. 建立以相機為原點 (0,0,0) 的視圖矩陣（左手 Y-Up，Column-Major 16 floats）
        static std::array<float, 16> BuildCameraRelativeViewMatrix(float yaw_deg, float pitch_deg) noexcept {
            const float rad_yaw = yaw_deg * kDegToRad;
            const float rad_pitch = pitch_deg * kDegToRad;
            const float cy = std::cos(rad_yaw), sy = std::sin(rad_yaw);
            const float cp = std::cos(rad_pitch), sp = std::sin(rad_pitch);
            return {
                cy,  sp * sy, -cp * sy, 0.0f,
                0.0f, cp,      sp,      0.0f,
                sy, -sp * cy,  cp * cy, 0.0f,
                0.0f, 0.0f,    0.0f,    1.0f
            };
        }

        // 3. 建立 Vulkan 左手 Y-Up 透視投影矩陣（Column-Major 16 floats）
        static std::array<float, 16> BuildVulkanPerspectiveMatrix(
            float fov_deg, float aspect, float near_clip, float far_clip
        ) noexcept {
            const float safe_fov = std::clamp(fov_deg, 10.0f, 150.0f);
            const float safe_aspect = (aspect > 0.001f) ? aspect : 1.0f;
            const float safe_near = std::max(0.001f, near_clip);
            const float safe_far = std::max(safe_near + 1.0f, far_clip);
            const float f = 1.0f / std::tan(safe_fov * 0.5f * kDegToRad);
            const float inv_range = 1.0f / (safe_far - safe_near);
            return {
                f / safe_aspect, 0.0f, 0.0f, 0.0f,
                0.0f, -f, 0.0f, 0.0f,
                0.0f, 0.0f, safe_far * inv_range, 1.0f,
                0.0f, 0.0f, -safe_near * safe_far * inv_range, 0.0f
            };
        }

        // 4. Column-Major 4x4 矩陣乘法 (A * B)
        static std::array<float, 16> MultiplyMat4(
            const std::array<float, 16>& a, const std::array<float, 16>& b
        ) noexcept {
            std::array<float, 16> out{};
            for (int col = 0; col < 4; ++col) {
                for (int row = 0; row < 4; ++row) {
                    out[col * 4 + row] =
                        a[0 * 4 + row] * b[col * 4 + 0] +
                        a[1 * 4 + row] * b[col * 4 + 1] +
                        a[2 * 4 + row] * b[col * 4 + 2] +
                        a[3 * 4 + row] * b[col * 4 + 3];
                }
            }
            return out;
        }

        // 5. 計算 Vulkan [0, 1] 深度空間專用的對數深度係數 (Logarithmic Z)
        static float ComputeLogZCoef(float far_clip) noexcept {
            const float safe_far = std::max(2.0f, far_clip);
            return 1.0f / std::log2(safe_far + 1.0f);
        }
    };

} // namespace render
