#include "geo/GeoProjection.h"
#include <algorithm>
#include <cmath>
#include <utility>

namespace geo {
    namespace {
        constexpr double kPi = 3.14159265358979323846;
        constexpr double kQuarterPi = kPi * 0.25;
        constexpr double kRadToDeg = 180.0 / kPi;
        constexpr double kDegToRad = kPi / 180.0;
        constexpr int kS2MaxBits = 30;
        constexpr uint32_t kS2MaxCoord = (1U << kS2MaxBits) - 1U;

        inline double ClampDouble(double v, double lo, double hi) noexcept { return (v < lo) ? lo : ((v > hi) ? hi : v); }
        inline float ClampFloat(float v, float lo, float hi) noexcept { return (v < lo) ? lo : ((v > hi) ? hi : v); }
        inline double Lerp(double a, double b, double t) noexcept { return a + (b - a) * t; }
        inline double SmoothStep(double t) noexcept { return t * t * (3.0 - 2.0 * t); }

        inline std::array<float, 4> LerpColor(const std::array<float, 4>& a, const std::array<float, 4>& b, float t) noexcept {
            const float k = ClampFloat(t, 0.0f, 1.0f);
            return { a[0] + (b[0] - a[0]) * k, a[1] + (b[1] - a[1]) * k, a[2] + (b[2] - a[2]) * k, a[3] + (b[3] - a[3]) * k };
        }

        inline double Hash3D(int ix, int iy, int iz, uint32_t seed) noexcept {
            uint32_t h = static_cast<uint32_t>(ix) * 374761393U + static_cast<uint32_t>(iy) * 668265263U + static_cast<uint32_t>(iz) * 2147483647U + seed * 1597334677U;
            h = (h ^ (h >> 13)) * 1274126177U; h ^= (h >> 16);
            return static_cast<double>(h & 0x00FFFFFFU) / static_cast<double>(0x01000000U);
        }

        double ValueNoise3D(double x, double y, double z, uint32_t seed) noexcept {
            const int ix = static_cast<int>(std::floor(x)), iy = static_cast<int>(std::floor(y)), iz = static_cast<int>(std::floor(z));
            const double fx = SmoothStep(x - ix), fy = SmoothStep(y - iy), fz = SmoothStep(z - iz);
            const double y0 = Lerp(Lerp(Hash3D(ix, iy, iz, seed), Hash3D(ix + 1, iy, iz, seed), fx), Lerp(Hash3D(ix, iy + 1, iz, seed), Hash3D(ix + 1, iy + 1, iz, seed), fx), fy);
            const double y1 = Lerp(Lerp(Hash3D(ix, iy, iz + 1, seed), Hash3D(ix + 1, iy, iz + 1, seed), fx), Lerp(Hash3D(ix, iy + 1, iz + 1, seed), Hash3D(ix + 1, iy + 1, iz + 1, seed), fx), fy);
            return Lerp(y0, y1, fz) * 2.0 - 1.0;
        }

        double FractalFbm3D(double x, double y, double z, uint32_t seed, int octaves) noexcept {
            double total = 0.0, amp = 0.5, freq = 1.0, norm = 0.0;
            for (int i = 0; i < octaves; ++i) {
                total += ValueNoise3D(x * freq, y * freq, z * freq, seed + static_cast<uint32_t>(i * 101)) * amp;
                norm += amp; amp *= 0.5; freq *= 2.07;
            }
            return (norm > 0.0) ? (total / norm) : 0.0;
        }

        uint64_t IJToHilbert(uint32_t ix, uint32_t iy) noexcept {
            uint64_t d = 0; uint32_t x = ix, y = iy;
            for (int s = kS2MaxBits - 1; s >= 0; --s) {
                const uint32_t rx = (x >> s) & 1U, ry = (y >> s) & 1U;
                d = (d << 2) | ((static_cast<uint64_t>(rx) * 3ULL) ^ static_cast<uint64_t>(ry));
                if (ry == 0U) {
                    if (rx == 1U) { x = kS2MaxCoord - x; y = kS2MaxCoord - y; }
                    const uint32_t t = x; x = y; y = t;
                }
            }
            return d;
        }

        void HilbertToIJ(uint64_t d, uint32_t& out_x, uint32_t& out_y) noexcept {
            uint32_t x = 0, y = 0;
            for (int s = 0; s < kS2MaxBits; ++s) {
                const uint32_t quad = static_cast<uint32_t>((d >> (2 * s)) & 3ULL);
                const uint32_t rx = (quad >> 1) & 1U, ry = (quad ^ rx) & 1U;
                if (ry == 0U) {
                    if (rx == 1U) { const uint32_t m = (1U << s) - 1U; x = m - x; y = m - y; }
                    const uint32_t t = x; x = y; y = t;
                }
                x |= (rx << s); y |= (ry << s);
            }
            out_x = x; out_y = y;
        }

        uint64_t EncodeFaceIJ(CubeFace face, uint32_t ix, uint32_t iy, int level) noexcept {
            const int lvl = std::clamp(level, 1, GeoProjection::kMaxS2Level);
            const uint64_t hilbert = IJToHilbert(ix, iy);
            const uint64_t face_bits = (static_cast<uint64_t>(face) & 0x7ULL) << 61;
            const int shift = 60 - lvl * 2;
            return face_bits | ((hilbert & ~((1ULL << (shift + 1)) - 1ULL)) | (1ULL << shift));
        }

        void DecodeFaceIJ(uint64_t cell_id, CubeFace& out_face, uint32_t& out_ix, uint32_t& out_iy, int& out_level) noexcept {
            const uint8_t f = static_cast<uint8_t>((cell_id >> 61) & 0x7ULL);
            out_face = (f <= 5) ? static_cast<CubeFace>(f) : CubeFace::PosX;
            out_level = GeoProjection::GetCellLevel(cell_id);
            const int shift = 60 - out_level * 2;
            HilbertToIJ((cell_id & 0x1FFFFFFFFFFFFFFFULL) & ~(1ULL << shift), out_ix, out_iy);
        }
    } // namespace
    Vec3d GeoProjection::CubeUVToUnitSphere(CubeFace face, double u, double v) noexcept {
        const double cu = std::tan(kQuarterPi * ClampDouble(u, -1.0, 1.0));
        const double cv = std::tan(kQuarterPi * ClampDouble(v, -1.0, 1.0));
        Vec3d raw{};
        switch (face) {
        case CubeFace::PosX: raw = { 1.0, cv, -cu }; break;
        case CubeFace::NegX: raw = { -1.0, cv, cu }; break;
        case CubeFace::PosY: raw = { cu, 1.0, -cv }; break;
        case CubeFace::NegY: raw = { cu, -1.0, cv }; break;
        case CubeFace::PosZ: raw = { cu, cv, 1.0 }; break;
        case CubeFace::NegZ: raw = { -cu, cv, -1.0 }; break;
        }
        const double len = std::sqrt(raw.x * raw.x + raw.y * raw.y + raw.z * raw.z);
        return (len <= 1e-12) ? Vec3d{ 1.0, 0.0, 0.0 } : Vec3d{ raw.x / len, raw.y / len, raw.z / len };
    }

    CubeCoord GeoProjection::UnitSphereToCubeUV(const Vec3d& dir) noexcept {
        const double ax = std::abs(dir.x), ay = std::abs(dir.y), az = std::abs(dir.z);
        CubeFace face = CubeFace::PosX; double s = 0.0, t = 0.0, ma = 1.0;
        if (ax >= ay && ax >= az) {
            ma = (ax > 1e-12) ? ax : 1.0;
            if (dir.x >= 0.0) { face = CubeFace::PosX; s = -dir.z / ma; t = dir.y / ma; }
            else { face = CubeFace::NegX; s = dir.z / ma; t = dir.y / ma; }
        } else if (ay >= ax && ay >= az) {
            ma = (ay > 1e-12) ? ay : 1.0;
            if (dir.y >= 0.0) { face = CubeFace::PosY; s = dir.x / ma; t = -dir.z / ma; }
            else { face = CubeFace::NegY; s = dir.x / ma; t = dir.z / ma; }
        } else {
            ma = (az > 1e-12) ? az : 1.0;
            if (dir.z >= 0.0) { face = CubeFace::PosZ; s = dir.x / ma; t = dir.y / ma; }
            else { face = CubeFace::NegZ; s = -dir.x / ma; t = dir.y / ma; }
        }
        return { face, ClampDouble(std::atan(s) / kQuarterPi, -1.0, 1.0), ClampDouble(std::atan(t) / kQuarterPi, -1.0, 1.0) };
    }

    LatLon GeoProjection::UnitSphereToLatLon(const Vec3d& dir) noexcept {
        return { std::asin(ClampDouble(dir.y, -1.0, 1.0)) * kRadToDeg, std::atan2(dir.z, dir.x) * kRadToDeg };
    }

    Vec3d GeoProjection::LatLonToUnitSphere(double lat_deg, double lon_deg) noexcept {
        const double lat = ClampDouble(lat_deg, -90.0, 90.0) * kDegToRad, lon = lon_deg * kDegToRad, cl = std::cos(lat);
        return { cl * std::cos(lon), std::sin(lat), cl * std::sin(lon) };
    }

    uint64_t GeoProjection::EncodeCellId(CubeFace face, double u, double v, int level) noexcept {
        const uint32_t ix = static_cast<uint32_t>(ClampDouble((u + 1.0) * 0.5, 0.0, 0.999999999) * kS2MaxCoord);
        const uint32_t iy = static_cast<uint32_t>(ClampDouble((v + 1.0) * 0.5, 0.0, 0.999999999) * kS2MaxCoord);
        return EncodeFaceIJ(face, ix, iy, level);
    }

    int GeoProjection::GetCellLevel(uint64_t cell_id) noexcept {
        const uint64_t pos = cell_id & 0x1FFFFFFFFFFFFFFFULL;
        if (pos == 0ULL) return 1;
        int lsb = 0; while (((pos >> lsb) & 1ULL) == 0ULL && lsb < 60) ++lsb;
        return std::clamp((60 - lsb) / 2, 1, kMaxS2Level);
    }

    CubeCoord GeoProjection::DecodeCellId(uint64_t cell_id) noexcept {
        CubeFace face = CubeFace::PosX; uint32_t ix = 0, iy = 0; int lvl = 12;
        DecodeFaceIJ(cell_id, face, ix, iy, lvl);
        const double half = static_cast<double>(1U << (kS2MaxBits - lvl)) * 0.5;
        const double max_d = static_cast<double>(1U << kS2MaxBits);
        return { face, ClampDouble(((ix + half) / max_d) * 2.0 - 1.0, -1.0, 1.0), ClampDouble(((iy + half) / max_d) * 2.0 - 1.0, -1.0, 1.0) };
    }

    uint64_t GeoProjection::GetParentCellId(uint64_t cell_id, int target_level) noexcept {
        CubeFace face = CubeFace::PosX; uint32_t ix = 0, iy = 0; int cur = 12;
        DecodeFaceIJ(cell_id, face, ix, iy, cur);
        return EncodeFaceIJ(face, ix, iy, std::clamp(target_level, 1, cur));
    }

    std::array<uint64_t, 4> GeoProjection::GetEdgeNeighbors(uint64_t cell_id) noexcept {
        const int lvl = GetCellLevel(cell_id);
        const double du = (static_cast<double>(1U << (kS2MaxBits - lvl)) / static_cast<double>(1U << kS2MaxBits)) * 2.0;
        const CubeCoord c = DecodeCellId(cell_id);
        const double du_arr[4] = { -du, du, 0.0, 0.0 };
        const double dv_arr[4] = { 0.0, 0.0, -du, du };
        std::array<uint64_t, 4> nb{};
        for (int i = 0; i < 4; ++i) {
            const double nu = c.u + du_arr[i], nv = c.v + dv_arr[i];
            if (nu >= -1.0 && nu <= 1.0 && nv >= -1.0 && nv <= 1.0) nb[i] = EncodeCellId(c.face, nu, nv, lvl);
            else { const CubeCoord cr = UnitSphereToCubeUV(CubeUVToUnitSphere(c.face, nu, nv)); nb[i] = EncodeCellId(cr.face, cr.u, cr.v, lvl); }
        }
        return nb;
    }
    TerrainSample GeoProjection::SampleTerrain(const Vec3d& unit_dir, uint32_t world_seed) noexcept {
        TerrainSample s{};
        const double cont = FractalFbm3D(unit_dir.x * 1.65, unit_dir.y * 1.65, unit_dir.z * 1.65, world_seed, 5);
        const double ridge = 1.0 - std::abs(FractalFbm3D(unit_dir.x * 4.2, unit_dir.y * 4.2, unit_dir.z * 4.2, world_seed + 777U, 4));
        const double hn = cont - 0.08 + std::pow(ClampDouble(ridge, 0.0, 1.0), 2.4) * 0.38;
        s.elevation_km = (hn < 0.0) ? ClampDouble(hn * 11.0, -10.5, -0.02) : ClampDouble(hn * 9.5, 0.01, 8.85);

        const double abs_lat = std::abs(ClampDouble(unit_dir.y, -1.0, 1.0));
        const double lapse = (s.elevation_km > 0.0) ? (s.elevation_km * 6.5) : 0.0;
        s.temperature_c = 29.0 - 44.0 * std::pow(abs_lat, 1.35) - lapse + FractalFbm3D(unit_dir.x * 2.5, unit_dir.y * 2.5, unit_dir.z * 2.5, world_seed + 1313U, 3) * 4.0;
        const double dry = std::exp(-std::pow((abs_lat - 0.44) / 0.16, 2.0)) * 0.42;
        s.moisture = ClampDouble(FractalFbm3D(unit_dir.x * 3.1, unit_dir.y * 3.1, unit_dir.z * 3.1, world_seed + 2525U, 4) * 0.35 + 0.55 - dry, 0.02, 1.0);

        if (s.elevation_km < 0.0) {
            if (s.temperature_c < -12.0 && abs_lat > 0.86) s.biome = BiomeType::PolarIce;
            else if (s.elevation_km > -0.6) s.biome = BiomeType::ShallowSea;
            else s.biome = BiomeType::DeepOcean;
        } else if (s.elevation_km > 4.6) s.biome = BiomeType::SnowPeak;
        else if (s.elevation_km > 3.1) s.biome = BiomeType::AlpineMountain;
        else if (s.temperature_c < -8.0) s.biome = BiomeType::PolarIce;
        else if (s.temperature_c < 1.5) s.biome = BiomeType::Tundra;
        else if (s.temperature_c < 10.0) s.biome = (s.moisture > 0.35) ? BiomeType::BorealForest : BiomeType::TemperateGrassland;
        else if (s.temperature_c < 21.0) s.biome = (s.moisture < 0.24) ? BiomeType::Desert : ((s.moisture < 0.52) ? BiomeType::TemperateGrassland : BiomeType::TemperateForest);
        else s.biome = (s.moisture < 0.26) ? BiomeType::Desert : ((s.moisture < 0.58) ? BiomeType::TropicalSavanna : BiomeType::TropicalRainforest);

        s.color = EvaluateLayerColor(s, unit_dir, GeoRenderLayer::NaturalTerrain);
        return s;
    }

    std::array<float, 4> GeoProjection::EvaluateLayerColor(const TerrainSample& sample, const Vec3d& unit_dir, GeoRenderLayer layer) noexcept {
        if (layer == GeoRenderLayer::ElevationOnly) {
            if (sample.elevation_km < 0.0) return LerpColor({ 0.22f, 0.55f, 0.85f, 1.0f }, { 0.03f, 0.10f, 0.28f, 1.0f }, static_cast<float>(ClampDouble((-sample.elevation_km) / 8.0, 0.0, 1.0)));
            const float t = static_cast<float>(ClampDouble(sample.elevation_km / 6.5, 0.0, 1.0));
            return (t < 0.4f) ? LerpColor({ 0.20f, 0.62f, 0.25f, 1.0f }, { 0.82f, 0.76f, 0.32f, 1.0f }, t / 0.4f) : LerpColor({ 0.82f, 0.76f, 0.32f, 1.0f }, { 0.96f, 0.96f, 0.98f, 1.0f }, (t - 0.4f) / 0.6f);
        }
        if (layer == GeoRenderLayer::PoliticalGrid) {
            const LatLon ll = UnitSphereToLatLon(unit_dir);
            if (std::abs(std::fmod(ll.lat_deg + 90.0, 15.0)) < 0.45 || std::abs(std::fmod(ll.lon_deg + 180.0, 15.0)) < 0.45) return { 0.95f, 0.82f, 0.30f, 1.0f };
            return (sample.elevation_km < 0.0) ? std::array<float, 4>{ 0.08f, 0.14f, 0.22f, 1.0f } : std::array<float, 4>{ 0.22f, 0.24f, 0.26f, 1.0f };
        }
        switch (sample.biome) {
        case BiomeType::DeepOcean: return LerpColor({ 0.07f, 0.25f, 0.52f, 1.0f }, { 0.02f, 0.08f, 0.24f, 1.0f }, static_cast<float>(ClampDouble((-sample.elevation_km) / 9.0, 0.0, 1.0)));
        case BiomeType::ShallowSea: return { 0.14f, 0.46f, 0.72f, 1.0f };
        case BiomeType::PolarIce: return { 0.90f, 0.95f, 0.99f, 1.0f };
        case BiomeType::Tundra: return { 0.54f, 0.60f, 0.55f, 1.0f };
        case BiomeType::BorealForest: return { 0.15f, 0.36f, 0.22f, 1.0f };
        case BiomeType::TemperateGrassland: return { 0.48f, 0.66f, 0.28f, 1.0f };
        case BiomeType::TemperateForest: return { 0.22f, 0.52f, 0.24f, 1.0f };
        case BiomeType::Desert: return { 0.84f, 0.72f, 0.44f, 1.0f };
        case BiomeType::TropicalSavanna: return { 0.66f, 0.72f, 0.28f, 1.0f };
        case BiomeType::TropicalRainforest: return { 0.10f, 0.44f, 0.16f, 1.0f };
        case BiomeType::AlpineMountain: return { 0.46f, 0.43f, 0.40f, 1.0f };
        case BiomeType::SnowPeak: return { 0.96f, 0.97f, 0.99f, 1.0f };
        }
        return { 0.5f, 0.5f, 0.5f, 1.0f };
    }

    int32_t GeoProjection::ComputeAltitudeBand(double altitude_units, double band_step_units) noexcept {
        const double step = (band_step_units > 1e-4) ? band_step_units : 2.0;
        if (std::abs(altitude_units) <= step * 8.0) {
            return static_cast<int32_t>(std::floor(altitude_units / step));
        }
        const double sign = (altitude_units >= 0.0) ? 1.0 : -1.0;
        const double extra = std::log2(std::abs(altitude_units) / (step * 8.0) + 1.0) * 8.0;
        return static_cast<int32_t>(sign * (8.0 + std::floor(extra)));
    }

    S2VolumeKey GeoProjection::EncodeVolumeKey(const Vec3d& rel_pos, double body_radius, int s2_level, double band_step_units) noexcept {
        const double len = std::sqrt(rel_pos.x * rel_pos.x + rel_pos.y * rel_pos.y + rel_pos.z * rel_pos.z);
        if (!(len > 1e-9)) {
            return { EncodeCellId(CubeFace::PosX, 0.0, 0.0, s2_level), ComputeAltitudeBand(-body_radius, band_step_units) };
        }
        const Vec3d dir{ rel_pos.x / len, rel_pos.y / len, rel_pos.z / len };
        const CubeCoord cc = UnitSphereToCubeUV(dir);
        return { EncodeCellId(cc.face, cc.u, cc.v, s2_level), ComputeAltitudeBand(len - body_radius, band_step_units) };
    }

    std::array<S2VolumeKey, 15> GeoProjection::GetVolumeNeighbors(const S2VolumeKey& key) noexcept {
        const auto edge = GetEdgeNeighbors(key.s2_cell_id);
        std::array<S2VolumeKey, 15> out{};
        size_t idx = 0;
        const int32_t dbands[3] = { 0, -1, 1 };
        for (int32_t db : dbands) {
            const int32_t b = key.altitude_band + db;
            out.at(idx++) = { key.s2_cell_id, b };
            for (uint64_t nb_cell : edge) {
                out.at(idx++) = { nb_cell, b };
            }
        }
        return out;
    }
    const char* GeoProjection::GetBiomeName(BiomeType biome) noexcept {
        switch (biome) {
        case BiomeType::DeepOcean: return "深海盆地"; case BiomeType::ShallowSea: return "大陸棚淺海";
        case BiomeType::PolarIce: return "極地冰原"; case BiomeType::Tundra: return "寒帶苔原";
        case BiomeType::BorealForest: return "亞寒帶針葉林"; case BiomeType::TemperateGrassland: return "溫帶草原";
        case BiomeType::TemperateForest: return "溫帶闊葉混交林"; case BiomeType::Desert: return "乾旱荒漠";
        case BiomeType::TropicalSavanna: return "熱帶疏林草原"; case BiomeType::TropicalRainforest: return "熱帶雨林";
        case BiomeType::AlpineMountain: return "高山裸岩帶"; case BiomeType::SnowPeak: return "終年積雪冰峰";
        }
        return "未知地貌";
    }
} // namespace geo