#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>
#include "core/WorldTypes.h"
#include "geo/GeoProjection.h"

namespace core {

    struct TagCelestialBody {};
    struct TagSurfaceUnit {};
    struct TagPhenomenon {};
    struct TagStunned {};
    struct TagFrozen {};
    struct TagSuperArmor {};
    struct TagExhausted {};
    struct TagAllied {};
    struct TagPlayerPossessed {};
    struct TagTimeErased {};

    struct UnitIntent {
        std::array<float, 3> target_pos{ 0.0f, 0.0f, 0.0f };
        uint32_t target_entity_id = kInvalidEntityId;
        float move_speed = 4.5f;
        uint8_t action_mode = 0; // 0=待命, 1=移動, 2=追擊交戰
        std::array<uint8_t, 3> reserved{ 0, 0, 0 };
    };

    struct CombatStats {
        float hp = 100.0f;
        float max_hp = 100.0f;
        float stamina = 100.0f;
        float attack_damage = 18.0f;
        float armor_poise = 50.0f;     // >0 具備金霸體，歸零轉為紅脫力
        uint16_t active_start_frame = 2;
        uint16_t active_end_frame = 6;
    };

    struct ProceduralRigRef {
        uint32_t rig_preset_id = 0U;
        float shell_transparency = 0.0f; // 0.0=不透明外殼, 1.0=完全透視內部結構
    };

    struct VisualSlotsComp {
        std::array<uint16_t, 4> preset_ids{ 0U, 0U, 0U, 0U };
        uint8_t active_mask = 0x0FU;
        std::array<uint8_t, 3> reserved{ 0, 0, 0 };
    };

        struct AudioSlotsComp {
        std::array<uint16_t, 4> preset_ids{ 0U, 0U, 0U, 0U };
        uint8_t active_mask = 0x0FU;
        uint8_t channel_mask = 0x00U;
        std::array<uint8_t, 2> reserved{ 0, 0 };
    };

    struct MotionSlotsComp {
        std::array<uint16_t, 4> preset_ids{ 0U, 0U, 0U, 0U };
        uint8_t active_mask = 0x0FU;
        std::array<uint8_t, 3> reserved{ 0, 0, 0 };
    };

    struct DeformParamsComp {
        std::array<float, 4> params{ 0.0f, 0.0f, 0.0f, 0.0f };
    };

    struct RuleScheduleComp {
        uint16_t rule_preset_id = 0U;
        uint8_t phase_mode = 0U;
        uint8_t active = 0U;
        float start_norm = 0.0f;
        float trigger_norm = 0.5f;
        float end_norm = 1.0f;
        float duration_sec = 1.0f;
    };

    struct PhysicsBodyRef {
        uint32_t body_raw_id = 0U;
        uint8_t is_dynamic = 1;
        std::array<uint8_t, 3> reserved{ 0, 0, 0 };
    };

    struct KinematicTrajectory {
        std::array<double, 3> start_pos{ 0.0, 0.0, 0.0 };
        std::array<double, 3> end_pos{ 0.0, 0.0, 0.0 };
        std::array<float, 3> velocity{ 0.0f, 0.0f, 0.0f };
        std::array<float, 3> angular_vel_deg{ 0.0f, 0.0f, 0.0f };
        std::array<float, 3> start_euler_deg{ 0.0f, 0.0f, 0.0f };
        float gravity_y = -9.81f;
        double start_time_sec = 0.0;
        double end_time_sec = 0.0;
        uint32_t trajectory_seq = 1U;
        uint8_t motion_mode = 0;
        std::array<uint8_t, 3> reserved{ 0, 0, 0 };
    };

    struct UniversePos {
        std::array<double, 4> xyzw{ 0.0, 0.0, 0.0, 1.0 };
    };

    struct PlanetPos {
        std::array<float, 4> xyzw{ 0.0f, 0.0f, 0.0f, 1.0f };
    };

    struct SpatialAnchor {
        uint64_t s2_cell_id = 0;
        uint32_t anchor_body_id = kInvalidEntityId;
        uint8_t use_local_frame = 0;
        std::array<uint8_t, 3> reserved{ 0, 0, 0 };
    };

    struct RotationQuat {
        std::array<float, 4> xyzw{ 0.0f, 0.0f, 0.0f, 1.0f };
        std::array<float, 3> euler_deg{ 0.0f, 0.0f, 0.0f };
    };

    struct ScaleComp {
        std::array<float, 3> xyz{ 1.0f, 1.0f, 1.0f };
        float uniform_scale = 1.0f;
    };

    struct ColorRGBA {
        std::array<float, 4> rgba{ 1.0f, 1.0f, 1.0f, 1.0f };
    };

    struct EntityIdentity {
        uint32_t entity_id = kInvalidEntityId;
        uint32_t generation = 1U;
        uint32_t node_ref = 0;
        CelestialBodyKind body_kind = CelestialBodyKind::None;
        std::array<uint8_t, 3> reserved{ 0, 0, 0 };
    };

    static_assert(std::is_trivially_copyable_v<TagCelestialBody>, "TagCelestialBody must be POD");
    static_assert(std::is_trivially_copyable_v<TagSurfaceUnit>, "TagSurfaceUnit must be POD");
    static_assert(std::is_trivially_copyable_v<TagPhenomenon>, "TagPhenomenon must be POD");
    static_assert(std::is_trivially_copyable_v<TagStunned>, "TagStunned must be POD");
    static_assert(std::is_trivially_copyable_v<TagFrozen>, "TagFrozen must be POD");
    static_assert(std::is_trivially_copyable_v<TagSuperArmor>, "TagSuperArmor must be POD");
    static_assert(std::is_trivially_copyable_v<TagExhausted>, "TagExhausted must be POD");
    static_assert(std::is_trivially_copyable_v<TagAllied>, "TagAllied must be POD");
    static_assert(std::is_trivially_copyable_v<TagPlayerPossessed>, "TagPlayerPossessed must be POD");
    static_assert(std::is_trivially_copyable_v<TagTimeErased>, "TagTimeErased must be POD");
    static_assert(std::is_trivially_copyable_v<UniversePos>, "UniversePos must be POD");
    static_assert(std::is_trivially_copyable_v<PlanetPos>, "PlanetPos must be POD");
    static_assert(std::is_trivially_copyable_v<SpatialAnchor>, "SpatialAnchor must be POD");
    static_assert(std::is_trivially_copyable_v<RotationQuat>, "RotationQuat must be POD");
    static_assert(std::is_trivially_copyable_v<ScaleComp>, "ScaleComp must be POD");
    static_assert(std::is_trivially_copyable_v<ColorRGBA>, "ColorRGBA must be POD");
    static_assert(std::is_trivially_copyable_v<EntityIdentity>, "EntityIdentity must be POD");
    static_assert(std::is_trivially_copyable_v<OrbitParams>, "OrbitParams must be POD");
    static_assert(std::is_trivially_copyable_v<UnitIntent>, "UnitIntent must be POD");
    static_assert(std::is_trivially_copyable_v<CombatStats>, "CombatStats must be POD");
    static_assert(std::is_trivially_copyable_v<ProceduralRigRef>, "ProceduralRigRef must be POD");
    static_assert(std::is_trivially_copyable_v<PhysicsBodyRef>, "PhysicsBodyRef must be POD");
    static_assert(std::is_trivially_copyable_v<KinematicTrajectory>, "KinematicTrajectory must be POD");
    static_assert(std::is_trivially_copyable_v<AudioSlotsComp>, "AudioSlotsComp must be POD");
    static_assert(std::is_trivially_copyable_v<VisualSlotsComp>, "VisualSlotsComp must be POD");
    static_assert(std::is_trivially_copyable_v<MotionSlotsComp>, "MotionSlotsComp must be POD");
    static_assert(std::is_trivially_copyable_v<DeformParamsComp>, "DeformParamsComp must be POD");
    static_assert(std::is_trivially_copyable_v<RuleScheduleComp>, "RuleScheduleComp must be POD");

    class EcsWorld {
    public:
        EcsWorld();
        ~EcsWorld();

        EcsWorld(const EcsWorld&) = delete;
        EcsWorld& operator=(const EcsWorld&) = delete;

        void SeedDefaultWorld();
        void SeedBlankUniverse();
        void SeedConcreteLobby();

        void SetScaleConfig(const WorldScaleConfig& cfg) noexcept;
        const WorldScaleConfig& GetScaleConfig() const noexcept;

        // 步驟 6.8：宇宙年代、儒略日與史料天文錨點插值修正
        void SetJulianDay(double jd) noexcept;
        double GetJulianDay() const noexcept;
        double GetCosmicYearsAgo() const noexcept;
        void SetEphemerisAnchors(const std::vector<EphemerisAnchor>& anchors);

        void StepTick(uint64_t tick, double sim_time_sec);

        uint32_t SpawnObject(
            const std::string& name,
            const std::array<float, 3>& pos,
            const std::array<float, 3>& rot_deg,
            const std::array<float, 3>& scale,
            const std::array<float, 4>& color,
            uint32_t forced_entity_id = kInvalidEntityId,
            uint32_t anchor_body_id = kInvalidEntityId
        );

        uint32_t SpawnCelestialBody(
            const std::string& name,
            CelestialBodyKind kind,
            uint32_t parent_id,
            const OrbitParams& orbit,
            const std::array<float, 4>& color,
            uint32_t forced_entity_id = kInvalidEntityId
        );

        bool DestroyEntity(uint32_t entity_id);
        void ClearAll();

        bool SetEntityAnchor(uint32_t entity_id, uint32_t anchor_body_id);

        bool UpdateTransform(
            uint32_t entity_id,
            const std::array<float, 3>& pos,
            const std::array<float, 3>& rot_deg,
            const std::array<float, 3>& scale
        );

        bool UpdateColor(uint32_t entity_id, const std::array<float, 4>& color);
        bool UpdateName(uint32_t entity_id, const std::string& name);

        bool SyncPhysicsPose(uint32_t entity_id, const std::array<float, 3>& pos, bool stunned);
        void SetEntityStunned(uint32_t entity_id, bool stunned);
        bool SetEntityCombatStats(uint32_t entity_id, const CombatStats& stats, bool enable_super_armor);
        bool SetEntityUnitIntent(uint32_t entity_id, const UnitIntent& intent);
        bool SetEntityPossessed(uint32_t entity_id, bool possessed);
        bool SetEntityShellTransparency(uint32_t entity_id, float transparency);
        bool SetEntityAudioSlots(uint32_t entity_id, const AudioSlotsComp& slots);
        AudioSlotsComp GetEntityAudioSlots(uint32_t entity_id) const noexcept;
        bool SetEntityVisualSlots(uint32_t entity_id, const VisualSlotsComp& slots);
        VisualSlotsComp GetEntityVisualSlots(uint32_t entity_id) const noexcept;
        bool SetEntityMotionSlots(uint32_t entity_id, const MotionSlotsComp& slots);
        MotionSlotsComp GetEntityMotionSlots(uint32_t entity_id) const noexcept;
        bool SetEntityDeformParams(uint32_t entity_id, const DeformParamsComp& deform);
        DeformParamsComp GetEntityDeformParams(uint32_t entity_id) const noexcept;
        bool SetEntityRuleSchedule(uint32_t entity_id, const RuleScheduleComp& rule);
        RuleScheduleComp GetEntityRuleSchedule(uint32_t entity_id) const noexcept;
        uint32_t SetEntityTrajectory(uint32_t entity_id, const KinematicTrajectory& traj);
        bool FinishEntityTrajectory(uint32_t entity_id, uint32_t expected_seq, std::array<float, 3>& out_final_pos);
        bool HasActiveTrajectories() const noexcept;
        std::vector<std::pair<uint32_t, KinematicTrajectory>> ExportActiveTrajectories() const;

        // 圖論四元組保留字謂詞熱重載（含 SPAWN_AT_TIME 創世規則）
        bool ApplyQuadRule(const std::string& subject, const std::string& predicate, const std::string& object);
        bool RemoveQuadRule(const std::string& subject, const std::string& predicate, const std::string& object);

        uint32_t GetEntityGeneration(uint32_t entity_id) const noexcept;

        void ExportSnapshots(std::vector<ServerSceneObject>& out_entities) const;
        void RestoreFromSnapshot(const WorldSnapshot& snapshot);
        void CloneFrom(const EcsWorld& src);
        size_t EntityCount() const noexcept;

    private:
        struct Impl;
        std::unique_ptr<Impl> impl_;
    };

} // namespace core