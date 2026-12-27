#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <type_traits>
#include "core/WorldTypes.h"

namespace core {

    // 通用 POD 欄位多載對照表（供 AI 與跨模組接線查閱）：
    enum class CommandType : uint32_t {
        None = 0,
        SpawnCube,             // vec3_a: pos, vec3_b: rot_deg, vec3_c: scale, color: rgba, text: name
        DestroyEntity,         // target_entity_id: eid
        ClearScene,            // 無額外參數
        UpdateEntityTransform, // target_entity_id: eid, vec3_a: pos, vec3_b: rot_deg, vec3_c: scale
        UpdateEntityColor,     // target_entity_id: eid, color: rgba
        UpdateEntityName,      // target_entity_id: eid, text: new_name
        SetWorldScaleConfig,   // dvec4_a: [meters_per_unit, surface_switch_altitude, rebase_s2_level, 0]
        SetEntityAnchor,       // target_entity_id: eid, aux_id: anchor_body_id (0 = 解除錨定)
        SetServerPaused,       // flag: paused
        StepSingleTick,        // 無額外參數
        SpawnCelestialBody,    // aux_id: parent_id, enum_val: Kind, dvec4_a: [a,e,i,raan], dvec4_b: [argp,m0,period,radius], dvec4_c: [rot_period,tilt,init_rot,0]
        SetTimeScale,          // scalar: time_scale [0.1, 50.0]
        TriggerAttackHitbox,   // target_entity_id: attacker, vec3_a: center, vec3_b: impulse, scalar: radius
        RequestSaveSnapshot,   // text: slot_name
        RequestLoadSnapshot,   // text: slot_name
        RequestServerShutdown, // 無額外參數
        JumpToTick,            // target_tick: dest_tick
        ForkTimeline,          // target_tick: base_tick (0 = 當前 tick)
        SwitchTimeline,        // timeline_id: tid, aux_id: target_branch_id
        ApplyQuadRule,         // text: "subject|predicate|object"
        RemoveQuadRule,        // text: "subject|predicate|object"
        SetViewportWatch,      // aux_id: slot_id, timeline_id, branch_id, target_tick, flag: follow_live
        EnableForesight,       // timeline_id, target_entity_id: focus_eid, flag: enable
        StartBlankUniverse,    // 步驟 6.8：清空場景並以空白宇宙起手，套用資料庫 SPAWN_AT_TIME 規則
        SetCosmicTime,         // 步驟 6.8：dvec4_a[0]: julian_day
        SetLanguagePolicy,     // 步驟 6.8：enum_val: LangCode, flag: lock_global_lang
        AddEphemerisAnchor,    // 步驟 6.8：target_entity_id: body_id, dvec4_a: [jd, ox, oy, oz], text: note
        AdvanceStrategyTurn,   // 步驟 7.2：dvec4_a[0]: step_days (1=日, 30=月, 365.25=年)
        SetDualLayerMask,      // 步驟 7.2：aux_id: render_mask, target_entity_id: sim_mask
        SetCombatStats,        // 步驟 7.3：target_entity_id: eid, vec3_a: [max_hp, dmg, poise], flag: super_armor
        SetUnitIntent,         // 步驟 7.3：target_entity_id: eid, aux_id: target_eid, vec3_a: dest_pos, enum_val: action_mode
        SetPlayerPossessed,    // 步驟 7.3：target_entity_id: eid, flag: possessed (釋放時保留 UnitIntent)
        FireProjectile,        // 步驟 7.3：target_entity_id: shooter, vec3_a: origin, vec3_b: velocity, scalar: gravity_scale
        SetShellTransparency,  // 步驟 7.3：target_entity_id: eid, scalar: transparency [0.0, 1.0]
        SetAudioSlots,         // 音訊接線：target_entity_id: eid, aux_id: active_mask|(channel_mask<<8), dvec4_a[0..3]: preset_ids
        SetVisualSlots,        // 圖形接線：target_entity_id: eid, aux_id: active_mask, dvec4_a[0..3]: visual_preset_ids
        SetMotionSlots,        // 動態接線：target_entity_id: eid, aux_id: active_mask, dvec4_a[0..3]: motion_preset_ids
        SetDeformParams,       // 變形接線：target_entity_id: eid, color: deform_params[0..3]
        SetRuleSchedule,       // 規則接線：target_entity_id: eid, aux_id: rule_id|(phase_mode<<16), vec3_a: [start_norm, trig_norm, end_norm], scalar: dur_sec
        SpawnTransientEvent,   // 暫態事件實體：vec3_a: pos, vec3_b: rot_deg, vec3_c: scale, color: rgba, scalar: lifetime_sec, text: name
        SolveProceduralIk      // 骨架IK接線：target_entity_id: eid, vec3_a: target_pos, vec3_b: pole_dir, dvec4_a[0..1]: [upper_len, lower_len]
    };

    struct WorldCommand {
        CommandType type = CommandType::None;
        TimelineID timeline_id = kDefaultTimelineId;
        BranchID branch_id = kMainBranchId;
        uint64_t client_tick = 0;
        uint64_t target_tick = 0;
        uint32_t target_entity_id = kInvalidEntityId;

        std::array<float, 3> vec3_a{ 0.0f, 0.0f, 0.0f };
        std::array<float, 3> vec3_b{ 0.0f, 0.0f, 0.0f };
        std::array<float, 3> vec3_c{ 1.0f, 1.0f, 1.0f };
        std::array<float, 4> color{ 1.0f, 1.0f, 1.0f, 1.0f };

        std::array<double, 4> dvec4_a{ 0.0, 0.0, 0.0, 0.0 };
        std::array<double, 4> dvec4_b{ 0.0, 0.0, 0.0, 0.0 };
        std::array<double, 4> dvec4_c{ 0.0, 0.0, 0.0, 0.0 };

        float scalar = 0.0f;
        uint32_t aux_id = kInvalidEntityId;
        uint8_t enum_val = 0;
        uint8_t state_flags = EntityStateFlags::StateActive;
        bool flag = false;
        std::array<char, 256> text{};

        void SetText(const char* str) noexcept {
            text.fill('\0');
            if (!str) return;
            for (size_t i = 0; i + 1 < text.size() && *(str + i) != '\0'; ++i) {
                text.at(i) = *(str + i);
            }
        }
    };

    static_assert(std::is_trivially_copyable_v<WorldCommand>, "WorldCommand must be trivially copyable");

    template <size_t Capacity = 1024>
    class SpscCommandQueue {
        static_assert((Capacity & (Capacity - 1)) == 0, "Capacity must be a power of two");

    public:
        SpscCommandQueue() = default;
        SpscCommandQueue(const SpscCommandQueue&) = delete;
        SpscCommandQueue& operator=(const SpscCommandQueue&) = delete;

        bool Push(const WorldCommand& cmd) noexcept {
            const size_t head = head_.load(std::memory_order_relaxed);
            const size_t next_head = (head + 1) & kMask;
            if (next_head == tail_.load(std::memory_order_acquire)) return false;
            buffer_.at(head) = cmd;
            head_.store(next_head, std::memory_order_release);
            return true;
        }

        bool Pop(WorldCommand& out_cmd) noexcept {
            const size_t tail = tail_.load(std::memory_order_relaxed);
            if (tail == head_.load(std::memory_order_acquire)) return false;
            out_cmd = buffer_.at(tail);
            tail_.store((tail + 1) & kMask, std::memory_order_release);
            return true;
        }

        void Clear() noexcept { tail_.store(head_.load(std::memory_order_acquire), std::memory_order_release); }
        bool Empty() const noexcept { return head_.load(std::memory_order_acquire) == tail_.load(std::memory_order_acquire); }

    private:
        static constexpr size_t kMask = Capacity - 1;
        alignas(64) std::array<WorldCommand, Capacity> buffer_{};
        alignas(64) std::atomic<size_t> head_{ 0 };
        alignas(64) std::atomic<size_t> tail_{ 0 };
    };

} // namespace core
