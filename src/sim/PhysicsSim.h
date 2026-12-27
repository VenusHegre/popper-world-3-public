#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace sim {

    // 物理碰撞圖層
    enum class PhysicsLayer : uint16_t {
        NonMoving = 0, // 靜態地面 / 地形
        Moving = 1     // 動態方塊 / 角色 / 投射物
    };

    // 剛體狀態同步結構（供 EcsWorld 雙向同步位置與線速度）
    struct PhysicsBodyState {
        uint32_t entity_id = 0;
        std::array<float, 3> position{ 0.0f, 0.0f, 0.0f };
        std::array<float, 3> velocity{ 0.0f, 0.0f, 0.0f };
        bool is_dynamic = true;
    };

    // 格鬥攻擊判定盒查詢結果 (Hitbox vs Hurtbox)
    struct HitboxHitResult {
        uint32_t attacker_entity_id = 0;
        uint32_t target_entity_id = 0;
        std::array<float, 3> hit_point{ 0.0f, 0.0f, 0.0f };
        std::array<float, 3> impulse_applied{ 0.0f, 0.0f, 0.0f };
        float hitstun_sec = 0.45f;
    };

    class PhysicsSim {
    public:
        PhysicsSim();
        ~PhysicsSim();

        PhysicsSim(const PhysicsSim&) = delete;
        PhysicsSim& operator=(const PhysicsSim&) = delete;

        bool Initialize();
        void Shutdown();

        // 重設世界並建立預設地板碰撞體
        void ResetWorld();

        // 註冊或更新實體剛體
        uint32_t RegisterBoxBody(
            uint32_t entity_id,
            const std::array<float, 3>& pos,
            const std::array<float, 3>& half_extents,
            bool is_dynamic
        );

        void RemoveBody(uint32_t entity_id);
        void SyncBodyTransform(uint32_t entity_id, const std::array<float, 3>& pos);

        // 推進物理步進（16 Hz 邏輯 Tick 內執行子步積分）
        void StepSimulation(float dt_sec, int collision_steps = 2);

        // 執行格鬥 Hitbox 空間重疊判定，對命中目標施加擊退衝量並回傳命中清單
        std::vector<HitboxHitResult> QueryAttackHitbox(
            uint32_t attacker_entity_id,
            const std::array<float, 3>& center,
            float radius,
            const std::array<float, 3>& knockback_impulse,
            float hitstun_sec = 0.45f,
            bool apply_impulse = true
        );

        // 執行時空掃掠圓柱體判定（起點沿軌跡前移、逐幀收縮防穿牆）
        std::vector<HitboxHitResult> QuerySweptCylinderHitbox(
            uint32_t attacker_entity_id,
            const std::array<float, 3>& start_pos,
            const std::array<float, 3>& end_pos,
            float radius,
            const std::array<float, 3>& knockback_impulse,
            float hitstun_sec = 0.45f,
            bool apply_impulse = true
        );

        std::vector<HitboxHitResult> QueryAttackObb(
            uint32_t attacker_entity_id,
            const std::array<float, 3>& seg_start,
            const std::array<float, 3>& seg_end,
            const std::array<float, 3>& half_extents,
            const std::array<float, 3>& knockback_impulse,
            float hitstun_sec = 0.45f,
            bool apply_impulse = true
        );

        // 匯出所有動態剛體的最新座標與速度
        void ExportDynamicStates(std::vector<PhysicsBodyState>& out_states) const;

        // 單次幾何查詢：計算指定水平座標與盒體半徑在靜態場景中的最高落點中心高度（支援箱子疊箱子）
        float ResolveLandingCenterY(
            uint32_t self_entity_id,
            float target_x,
            float start_y,
            float target_z,
            const std::array<float, 3>& half_extents,
            float fallback_floor_top_y = -1.5f
        ) const;

        std::array<float, 2> ResolveNonOverlappingXZ(
            uint32_t self_entity_id,
            float target_x,
            float center_y,
            float target_z,
            const std::array<float, 3>& half_extents
        ) const;

        size_t BodyCount() const noexcept;
        bool HasActiveBodies() const noexcept;

    private:
        struct Impl;
        std::unique_ptr<Impl> impl_;
    };

} // namespace sim
