#include "core/CelestialOrbitsSystem.h"
#include "geo/GeoProjection.h"
#include <algorithm>
#include <cmath>

namespace core {

    Vec3d CelestialOrbitsSystem::RotateBodyToInertial(const Vec3d& v, double spin_rad, double tilt_rad) noexcept {
        const double cs = std::cos(spin_rad), ss = std::sin(spin_rad);
        const double ct = std::cos(tilt_rad), st = std::sin(tilt_rad);
        const double x1 = v.x * cs + v.z * ss;
        const double y1 = v.y;
        const double z1 = -v.x * ss + v.z * cs;
        return { x1 * ct - y1 * st, x1 * st + y1 * ct, z1 };
    }

    Vec3d CelestialOrbitsSystem::RotateInertialToBody(const Vec3d& v, double spin_rad, double tilt_rad) noexcept {
        const double cs = std::cos(spin_rad), ss = std::sin(spin_rad);
        const double ct = std::cos(tilt_rad), st = std::sin(tilt_rad);
        const double x1 = v.x * ct + v.y * st;
        const double y1 = -v.x * st + v.y * ct;
        const double z1 = v.z;
        return { x1 * cs - z1 * ss, y1, x1 * ss + z1 * cs };
    }

    double CelestialOrbitsSystem::SolveKeplerEquation(double mean_anomaly_rad, double ecc) noexcept {
        const double e = std::clamp(ecc, 0.0, 0.95);
        double M = std::fmod(mean_anomaly_rad, kTwoPi);
        if (M < 0.0) M += kTwoPi;

        double E = (e < 0.8) ? M : kPi;
        for (int iter = 0; iter < 8; ++iter) {
            const double f = E - e * std::sin(E) - M;
            const double f_prime = 1.0 - e * std::cos(E);
            if (std::abs(f_prime) < 1e-12) break;
            const double delta = f / f_prime;
            E -= delta;
            if (std::abs(delta) < 1e-10) break;
        }
        return E;
    }

    std::array< double, 3> CelestialOrbitsSystem::EvaluateKeplerOffset(const OrbitParams& orb, double sim_time_sec) noexcept {
        if (!(orb.semi_major_axis > 1e-6) || !(orb.orbital_period_sec > 1e-6)) {
            return { 0.0, 0.0, 0.0 };
        }
        const double n = kTwoPi / orb.orbital_period_sec;
        const double M = orb.mean_anomaly_epoch_deg * kDegToRad + n * sim_time_sec;
        const double e = std::clamp(orb.eccentricity, 0.0, 0.95);
        const double E = SolveKeplerEquation(M, e);

        const double cos_E = std::cos(E);
        const double sin_E = std::sin(E);
        const double sqrt_factor = std::sqrt(std::max(0.0, 1.0 - e * e));

        const double x_orb = orb.semi_major_axis * (cos_E - e);
        const double z_orb = orb.semi_major_axis * sqrt_factor * sin_E;

        const double O = orb.raan_deg * kDegToRad;
        const double inc = orb.inclination_deg * kDegToRad;
        const double w = orb.arg_periapsis_deg * kDegToRad;

        const double cO = std::cos(O), sO = std::sin(O);
        const double ci = std::cos(inc), si = std::sin(inc);
        const double cw = std::cos(w), sw = std::sin(w);

        const double x1 = x_orb * cw - z_orb * sw;
        const double z1 = x_orb * sw + z_orb * cw;
        const double y2 = -z1 * si;
        const double z2 = z1 * ci;

        return { x1 * cO - z2 * sO, y2, x1 * sO + z2 * cO };
    }
    uint64_t CelestialOrbitsSystem::ComputeSpatialCellId(double x, double y, double z, int level) noexcept {
        const double len = std::sqrt(x * x + y * y + z * z);
        if (!(len > 1e-9)) {
            return geo::GeoProjection::EncodeCellId(geo::CubeFace::PosX, 0.0, 0.0, level);
        }
        const geo::Vec3d dir{ x / len, y / len, z / len };
        const geo::CubeCoord cc = geo::GeoProjection::UnitSphereToCubeUV(dir);
        return geo::GeoProjection::EncodeCellId(cc.face, cc.u, cc.v, level);
    }

    Vec3d CelestialOrbitsSystem::ComputeCellSurfaceOrigin(uint64_t cell_id, double body_radius) noexcept {
        const geo::CubeCoord cc = geo::GeoProjection::DecodeCellId(cell_id);
        const geo::Vec3d unit_dir = geo::GeoProjection::CubeUVToUnitSphere(cc.face, cc.u, cc.v);
        return { unit_dir.x * body_radius, unit_dir.y * body_radius, unit_dir.z * body_radius };
    }

    std::array< double, 3> CelestialOrbitsSystem::EvaluateAnchorCorrection(
        uint32_t body_id,
        double jd,
        const std::unordered_map< uint32_t, std::vector< EphemerisAnchor>>& anchor_map
    ) noexcept {
        auto it = anchor_map.find(body_id);
        if (it == anchor_map.end() || it-> second.empty()) return { 0.0, 0.0, 0.0 };
        const auto& list = it-> second;
        if (jd <= list.front().julian_day) return list.front().offset_ssb;
        if (jd >= list.back().julian_day) return list.back().offset_ssb;
        for (size_t i = 1; i < list.size(); ++i) {
            const auto& prev = list[i - 1];
            const auto& next = list[i];
            if (jd >= prev.julian_day && jd <= next.julian_day) {
                const double span = next.julian_day - prev.julian_day;
                if (!(span > 1e-9)) return prev.offset_ssb;
                const double t = std::clamp((jd - prev.julian_day) / span, 0.0, 1.0);
                const double s = t * t * (3.0 - 2.0 * t);
                return {
                    prev.offset_ssb[0] + (next.offset_ssb[0] - prev.offset_ssb[0]) * s,
                    prev.offset_ssb[1] + (next.offset_ssb[1] - prev.offset_ssb[1]) * s,
                    prev.offset_ssb[2] + (next.offset_ssb[2] - prev.offset_ssb[2]) * s
                };
            }
        }
        return { 0.0, 0.0, 0.0 };
    }

} // namespace core