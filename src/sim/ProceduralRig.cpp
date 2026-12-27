#include "sim/ProceduralRig.h"

#include <ozz/animation/runtime/ik_two_bone_job.h>
#include <ozz/base/maths/simd_math.h>
#include <ozz/base/maths/simd_quaternion.h>

namespace sim {

    struct ProceduralRig::Impl {
        int version = 1;
    };

    ProceduralRig::ProceduralRig() : impl_(std::make_unique<Impl>()) {}
    ProceduralRig::~ProceduralRig() = default;

    ProceduralIkPose ProceduralRig::SolveTwoBoneIk(const ProceduralIkTarget& target) const noexcept {
        ozz::animation::IKTwoBoneJob job;
        job.target = ozz::math::simd_float4::Load(target.target_pos.at(0), target.target_pos.at(1), target.target_pos.at(2), 1.0f);
        job.pole_vector = ozz::math::simd_float4::Load(target.pole_dir.at(0), target.pole_dir.at(1), target.pole_dir.at(2), 0.0f);
        job.mid_axis = ozz::math::simd_float4::x_axis();
        job.weight = 1.0f;
        job.soften = 0.97f;
        job.twist_angle = 0.0f;

        const ozz::math::Float4x4 root_mat = ozz::math::Float4x4::Translation(
            ozz::math::simd_float4::Load(target.root_pos.at(0), target.root_pos.at(1), target.root_pos.at(2), 1.0f)
        );
        const ozz::math::Float4x4 mid_mat = ozz::math::Float4x4::Translation(
            ozz::math::simd_float4::Load(target.root_pos.at(0), target.root_pos.at(1) - target.upper_len, target.root_pos.at(2), 1.0f)
        );
        const ozz::math::Float4x4 end_mat = ozz::math::Float4x4::Translation(
            ozz::math::simd_float4::Load(target.root_pos.at(0), target.root_pos.at(1) - target.upper_len - target.lower_len, target.root_pos.at(2), 1.0f)
        );

        job.start_joint = &root_mat;
        job.mid_joint = &mid_mat;
        job.end_joint = &end_mat;

        ozz::math::SimdQuaternion start_corr;
        ozz::math::SimdQuaternion mid_corr;
        bool reached = false;
        job.start_joint_correction = &start_corr;
        job.mid_joint_correction = &mid_corr;
        job.reached = &reached;

        ProceduralIkPose pose{};
        if (job.Run()) {
            ozz::math::StorePtrU(start_corr.xyzw, pose.root_quat.data());
            ozz::math::StorePtrU(mid_corr.xyzw, pose.mid_quat.data());
            pose.reached = reached;
        }
        return pose;
    }

} // namespace sim