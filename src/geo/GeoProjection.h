#pragma once
#include <array>
#include <cstdint>

namespace geo {
    enum class CubeFace : uint8_t { PosX = 0, NegX = 1, PosY = 2, NegY = 3, PosZ = 4, NegZ = 5 };
    enum class BiomeType : uint8_t {
        DeepOcean = 0, ShallowSea, PolarIce, Tundra, BorealForest,
        TemperateGrassland, TemperateForest, Desert, TropicalSavanna,
        TropicalRainforest, AlpineMountain, SnowPeak
    };
    enum class GeoRenderLayer : uint8_t { NaturalTerrain = 0, ElevationOnly, ClimateBiome, PoliticalGrid };
    struct Vec3d { double x = 0.0; double y = 0.0; double z = 0.0; };
    struct LatLon { double lat_deg = 0.0; double lon_deg = 0.0; };
    struct CubeCoord { CubeFace face = CubeFace::PosX; double u = 0.0; double v = 0.0; };
    struct S2VolumeKey {
        uint64_t s2_cell_id = 0;
        int32_t altitude_band = 0;
        bool operator==(const S2VolumeKey& o) const noexcept { return s2_cell_id == o.s2_cell_id && altitude_band == o.altitude_band; }
    };
    struct S2VolumeKeyHash {
        size_t operator()(const S2VolumeKey& k) const noexcept {
            return static_cast<size_t>(k.s2_cell_id ^ (static_cast<uint64_t>(static_cast<uint32_t>(k.altitude_band)) * 0x9E3779B97F4A7C15ULL));
        }
    };
    struct TerrainSample {
        double elevation_km = 0.0; double temperature_c = 15.0; double moisture = 0.5;
        BiomeType biome = BiomeType::TemperateGrassland;
        std::array<float, 4> color{ 0.3f, 0.6f, 0.3f, 1.0f };
    };
    class GeoProjection {
    public:
        static constexpr int kMaxS2Level = 28;
        static Vec3d CubeUVToUnitSphere(CubeFace face, double u, double v) noexcept;
        static CubeCoord UnitSphereToCubeUV(const Vec3d& dir) noexcept;
        static LatLon UnitSphereToLatLon(const Vec3d& dir) noexcept;
        static Vec3d LatLonToUnitSphere(double lat_deg, double lon_deg) noexcept;
        static uint64_t EncodeCellId(CubeFace face, double u, double v, int level = 12) noexcept;
        static CubeCoord DecodeCellId(uint64_t cell_id) noexcept;
        static int GetCellLevel(uint64_t cell_id) noexcept;
        static uint64_t GetParentCellId(uint64_t cell_id, int target_level) noexcept;
        static std::array<uint64_t, 4> GetEdgeNeighbors(uint64_t cell_id) noexcept;
        static int32_t ComputeAltitudeBand(double altitude_units, double band_step_units = 2.0) noexcept;
        static S2VolumeKey EncodeVolumeKey(const Vec3d& rel_pos, double body_radius, int s2_level = 12, double band_step_units = 2.0) noexcept;
        static std::array<S2VolumeKey, 15> GetVolumeNeighbors(const S2VolumeKey& key) noexcept;
        static TerrainSample SampleTerrain(const Vec3d& unit_dir, uint32_t world_seed = 42) noexcept;
        static std::array<float, 4> EvaluateLayerColor(const TerrainSample& sample, const Vec3d& unit_dir, GeoRenderLayer layer) noexcept;
        static const char* GetBiomeName(BiomeType biome) noexcept;
    };
} // namespace geo