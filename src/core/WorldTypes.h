#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace core {

    constexpr uint32_t kInvalidEntityId = 0U;

    using TimelineID = uint32_t;
    using BranchID = uint32_t;
    constexpr TimelineID kDefaultTimelineId = 1U;
    constexpr BranchID kMainBranchId = 0U;
    constexpr BranchID kForesightBranchMask = 0x80000000U; // 步驟 6.7：高位元保留給超前預知分身
    constexpr uint64_t kForesightLeadTicks = 160ULL;       // 領先主世界 160 Ticks (10 秒)

    inline bool IsForesightBranch(BranchID bid) noexcept { return (bid & kForesightBranchMask) != 0U; }
    inline BranchID MakeForesightBranchId(BranchID source_branch_id) noexcept { return kForesightBranchMask | (source_branch_id & ~kForesightBranchMask); }
    inline BranchID GetForesightSourceBranch(BranchID foresight_bid) noexcept { return foresight_bid & ~kForesightBranchMask; }

    // 步驟 6.8：權威控制四語系架構 (繁中 / 英文 / 日文 / 緬文)
    enum class LangCode : uint8_t {
        ZhTW = 0,
        En   = 1,
        Ja   = 2,
        My   = 3
    };

    struct LanguagePolicy {
        LangCode host_lang = LangCode::ZhTW;
        bool lock_global_lang = false;
    };

    struct TimelineKey {
        TimelineID timeline_id = kDefaultTimelineId;
        BranchID branch_id = kMainBranchId;
        bool operator==(const TimelineKey& other) const noexcept {
            return timeline_id == other.timeline_id && branch_id == other.branch_id;
        }
    };

    struct TimelineKeyHash {
        size_t operator()(const TimelineKey& k) const noexcept {
            return (static_cast<size_t>(k.timeline_id) << 32) ^ static_cast<size_t>(k.branch_id);
        }
    };

    enum EntityStateFlags : uint8_t {
        StateNone = 0,
        StateActive = 1 << 0,
        StateCelestial = 1 << 1,
        StateSurface = 1 << 2,
        StateStunned = 1 << 3,
        StateFrozen = 1 << 4,
        StateTimeErased = 1 << 5
    };

    // 步驟 7.2：非即時模式資訊圖層位元遮罩（對應 CCL 分類與渲染/模擬雙軌開關）
    enum SimLayerMask : uint32_t {
        LayerNone       = 0U,
        LayerTerrain    = 1U << 0, // 300 自然科學：地形氣候與水文
        LayerPopulation = 1U << 1, // 540 社會科學：人口與聚落分布
        LayerPolity     = 1U << 2, // 570 政治與外交：政權疆界
        LayerEconomy    = 1U << 3, // 550 經濟與資源：產季與貿易
        LayerReligion   = 1U << 4, // 200 宗教與思想：信仰圈
        LayerCulture    = 1U << 5, // 800/900 語文與藝術
        LayerAllDefault = 0x3FU
    };

    enum class CelestialBodyKind : uint8_t { None = 0, Star = 1, Planet = 2, Moon = 3 };

    struct WorldScaleConfig {
        double meters_per_unit = 1000.0;
        double surface_switch_altitude = 100.0;
        int rebase_s2_level = 12;
    };

    struct OrbitParams {
        uint32_t parent_entity_id = kInvalidEntityId;
        double semi_major_axis = 0.0;
        double eccentricity = 0.0;
        double inclination_deg = 0.0;
        double raan_deg = 0.0;
        double arg_periapsis_deg = 0.0;
        double mean_anomaly_epoch_deg = 0.0;
        double orbital_period_sec = 0.0;
        double body_radius = 0.5;
        double rotation_period_sec = 0.0;
        double axial_tilt_deg = 0.0;
        double initial_rotation_deg = 0.0;
    };

    // 步驟 6.8：史料天文錨點（消除長期多體攝動偏差，保留波普爾世界三可修正性）
    struct EphemerisAnchor {
        int64_t id = 0;
        uint32_t body_entity_id = kInvalidEntityId;
        double julian_day = 2451545.0; // J2000.0 預設曆元
        std::array<double, 3> offset_ssb{ 0.0, 0.0, 0.0 };
        std::string source_note{};
    };

    struct ServerVec3 { float x = 0.0f; float y = 0.0f; float z = 0.0f; };

    struct ServerSceneObject {
        uint32_t entity_id = kInvalidEntityId;
        uint32_t generation = 1U;
        std::string name{};
        std::array<double, 3> universe_pos{ 0.0, 0.0, 0.0 };
        ServerVec3 position{ 0.0f, 0.0f, 0.0f };
        ServerVec3 rotation{ 0.0f, 0.0f, 0.0f };
        ServerVec3 scale{ 1.0f, 1.0f, 1.0f };
        std::array<float, 4> color{ 1.0f, 1.0f, 1.0f, 1.0f };
        uint32_t anchor_body_id = kInvalidEntityId;
        uint64_t s2_cell_id = 0;
        uint8_t use_local_frame = 0;
        uint8_t state_flags = EntityStateFlags::StateActive;
        CelestialBodyKind body_kind = CelestialBodyKind::None;
        OrbitParams orbit{};
        std::array<uint16_t, 4> visual_preset_ids{ 0U, 0U, 0U, 0U };
        uint8_t visual_active_mask = 0x0FU;
        std::array<uint16_t, 4> motion_preset_ids{ 0U, 0U, 0U, 0U };
        uint8_t motion_active_mask = 0x0FU;
        std::array<float, 4> deform_params{ 0.0f, 0.0f, 0.0f, 0.0f };
    };

    struct ViewportSubscription {
        uint32_t slot_id = 0;
        TimelineID timeline_id = kDefaultTimelineId;
        BranchID branch_id = kMainBranchId;
        uint64_t target_tick = 0;
        bool follow_live = true;
    };

    // 步驟 7.4：無頭伺服器產生的輕量 POD 音訊觸發事件（嚴禁伺服器連結任何音訊驅動）
    enum class AudioEventKind : uint8_t {
        ModalImpact = 0,   // 物理碰撞模態合成（敲擊/摩擦/爆裂）
        ScoreNote = 1,     // 資料驅動樂譜音符（弦樂/鍵盤/打擊）
        SpeechSyllable = 2 // 四語系程序化音素發聲
    };

    struct AudioTriggerEvent {
        uint32_t source_entity_id = kInvalidEntityId;
        AudioEventKind kind = AudioEventKind::ModalImpact;
        uint8_t material_or_timbre = 0; // 0=Oscillator, 1=Modal, 2=Noise
        LangCode lang = LangCode::ZhTW;
        uint8_t filter_mode = 0;         // 0=無, 1=山洞混響, 2=對講機帶通, 3=時削/冰凍低通
        uint16_t preset_id = 0U;         // 主動方或目標共鳴體 ID (0=沿用舊欄位回退)
        uint16_t target_preset_id = 0U;  // 被動方共鳴體 ID (雙材質碰撞共鳴)
        uint8_t excitation_type = 0U;    // 0=脈衝, 1=鈍擊, 2=利刃, 3=摩擦, 4=連續氣流
        std::array<uint8_t, 3> reserved{ 0, 0, 0 };
        float frequency_hz = 440.0f;
        float amplitude = 0.5f;
        float duration_sec = 0.25f;
        std::array<float, 3> world_pos{ 0.0f, 0.0f, 0.0f };
    };
    struct WorldSnapshot {
        TimelineID timeline_id = kDefaultTimelineId;
        BranchID branch_id = kMainBranchId;
        uint64_t tick = 0;
        double sim_time_sec = 0.0;
        double julian_day = 2451545.0;
        double cosmic_years_ago = 0.0;
        float time_scale = 1.0f;
        bool paused = false;
        uint64_t processed_commands = 0;
        uint64_t processed_events = 0;
        uint32_t physics_body_count = 0;
        uint32_t last_hit_count = 0;
        uint64_t causal_revision = 0;
        LanguagePolicy lang_policy{};
        WorldScaleConfig scale_config{};
        uint32_t render_layer_mask = SimLayerMask::LayerAllDefault;
        uint32_t sim_layer_mask = SimLayerMask::LayerAllDefault;
        uint32_t strategy_turn = 0U;
        std::vector<ServerSceneObject> objects{};
        std::vector<AudioTriggerEvent> audio_events{};

        const ServerSceneObject* FindObjectById(uint32_t id) const noexcept {
            if (id == kInvalidEntityId) return nullptr;
            for (const auto& obj : objects) {
                if (obj.entity_id == id) return &obj;
            }
            return nullptr;
        }
    };


} // namespace core