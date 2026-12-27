#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include "core/WorldTypes.h"

namespace core {

    struct DormantRecord {
        uint64_t dormant_id = 0;
        std::string name{};
        CelestialBodyKind body_kind = CelestialBodyKind::None;
        uint32_t anchor_body_id = kInvalidEntityId;
        uint64_t s2_cell_id = 0;
        std::array<double, 3> local_or_ssb_pos{ 0.0, 0.0, 0.0 };
        std::array<float, 3> scale{ 1.0f, 1.0f, 1.0f };
        std::array<float, 4> color{ 0.8f, 0.8f, 0.8f, 1.0f };
        uint32_t faction_id = 0;
        int32_t era_id = 0;
        LangCode lang = LangCode::ZhTW;
        uint8_t state_flags = EntityStateFlags::StateActive;
        bool excluded_from_sim = false;
    };

    struct CrossTreeQuery {
        bool filter_faction = false; uint32_t faction_id = 0;
        bool filter_era = false;     int32_t era_id = 0;
        bool filter_lang = false;    LangCode lang = LangCode::ZhTW;
        uint8_t required_flags = 0;
        bool exclude_erased = true;
    };

    // 十字樹 (Cross-Tree)：針對陣營、時代、語系與狀態遮罩等正交非空間維度建立快速交集索引
    class CrossTreeIndex {
    public:
        void Insert(const DormantRecord& rec);
        void Remove(uint64_t dormant_id);
        void Clear() noexcept;
        std::vector<uint64_t> QueryIntersection(const CrossTreeQuery& q) const;

    private:
        std::unordered_set<uint64_t> all_ids_{};
        std::unordered_map<uint32_t, std::unordered_set<uint64_t>> by_faction_{};
        std::unordered_map<int32_t, std::unordered_set<uint64_t>> by_era_{};
        std::unordered_map<uint8_t, std::unordered_set<uint64_t>> by_lang_{};
        std::unordered_map<uint8_t, std::unordered_set<uint64_t>> by_flag_bit_{};
    };

    // 億級休眠實體庫：未受擾動的龐大實體群與無效化人事物僅存於輕量庫，被事件或 AOI 觸發時才動態喚醒
    class DormantEntityPool {
    public:
        uint64_t Store(DormantRecord rec);
        bool WakeUp(uint64_t dormant_id, DormantRecord& out_rec);
        size_t WakeUpByQuery(const CrossTreeQuery& q, size_t max_count, std::vector<DormantRecord>& out_woken);
        const DormantRecord* Find(uint64_t dormant_id) const noexcept;
        std::vector<uint64_t> QueryIds(const CrossTreeQuery& q) const;
        void Clear() noexcept;
        size_t Size() const noexcept { return records_.size(); }

    private:
        uint64_t next_id_ = 1ULL;
        std::unordered_map<uint64_t, DormantRecord> records_{};
        CrossTreeIndex cross_tree_{};
    };

} // namespace core