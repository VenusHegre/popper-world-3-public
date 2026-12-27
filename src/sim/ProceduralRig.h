#pragma once

#include <array>
#include <cstdint>
#include <memory>

namespace sim {

    // 鐵律 2：嚴禁在標頭檔引入 ozz-animation 頭檔，全面採用 Pimpl 隔離
    struct ProceduralIkTarget {
        std::array<float, 3> root_pos{ 0.0f, 1.0f, 0.0f };
        std::array<float, 3> target_pos{ 0.0f, 0.0f, 0.5f };
        std::array<float, 3> pole_dir{ 0.0f, 0.0f, 1.0f };
        float upper_len = 0.45f;
        float lower_len = 0.45f;
    };

    struct ProceduralIkPose {
        std::array<float, 4> root_quat{ 0.0f, 0.0f, 0.0f, 1.0f };
        std::array<float, 4> mid_quat{ 0.0f, 0.0f, 0.0f, 1.0f };
        bool reached = false;
    };

    class ProceduralRig {
    public:
        ProceduralRig();
        ~ProceduralRig();

        ProceduralRig(const ProceduralRig&) = delete;
        ProceduralRig& operator=(const ProceduralRig&) = delete;

        // 雙骨程式化 IK 求解（用於足部地形貼合與格鬥出手微調）
        ProceduralIkPose SolveTwoBoneIk(const ProceduralIkTarget& target) const noexcept;

    private:
        struct Impl;
        std::unique_ptr<Impl> impl_;
    };

} // namespace sim