#pragma once

#include <array>
#include <cstdint>
#include <unordered_map>
#include <vector>
#include "core/WorldTypes.h"

namespace core {

    struct Vec3d {
        double x = 0.0;
        double y = 0.0;
        double z = 0.0;
    };

    struct CelestialTransform {
        Vec3d ssb_pos{};
        double radius = 0.5;
        double spin_rad = 0.0;
        double tilt_rad = 0.0;
    };

    // 專責天體開普勒軌道、自轉傾角、史料天文錨點插值與 S2 球面座標轉換
    class CelestialOrbitsSystem {
    public:
        static constexpr double kPi = 3.14159265358979323846;
        static constexpr double kTwoPi = 2.0 * kPi;
        static constexpr double kDegToRad = kPi / 180.0;

        static Vec3d RotateBodyToInertial(const Vec3d& v, double spin_rad, double tilt_rad) noexcept;
        static Vec3d RotateInertialToBody(const Vec3d& v, double spin_rad, double tilt_rad) noexcept;

        static double SolveKeplerEquation(double mean_anomaly_rad, double ecc) noexcept;
        static std::array< double, 3> EvaluateKeplerOffset(const OrbitParams& orb, double sim_time_sec) noexcept;

        static uint64_t ComputeSpatialCellId(double x, double y, double z, int level) noexcept;
        static Vec3d ComputeCellSurfaceOrigin(uint64_t cell_id, double body_radius) noexcept;

        static std::array< double, 3> EvaluateAnchorCorrection(
            uint32_t body_id,
            double jd,
            const std::unordered_map< uint32_t, std::vector< EphemerisAnchor>>& anchor_map
        ) noexcept;
    };

} // namespace core