#include "core/DormantPool.h"

namespace core {

    void CrossTreeIndex::Insert(const DormantRecord& rec) {
        Remove(rec.dormant_id);
        all_ids_.insert(rec.dormant_id);
        by_faction_[rec.faction_id].insert(rec.dormant_id);
        by_era_[rec.era_id].insert(rec.dormant_id);
        by_lang_[static_cast<uint8_t>(rec.lang)].insert(rec.dormant_id);
        for (uint8_t bit = 0; bit < 8; ++bit) {
            const uint8_t mask = static_cast<uint8_t>(1U << bit);
            if ((rec.state_flags & mask) != 0) by_flag_bit_[mask].insert(rec.dormant_id);
        }
    }

    void CrossTreeIndex::Remove(uint64_t dormant_id) {
        if (all_ids_.erase(dormant_id) == 0) return;
        for (auto& kv : by_faction_) kv.second.erase(dormant_id);
        for (auto& kv : by_era_) kv.second.erase(dormant_id);
        for (auto& kv : by_lang_) kv.second.erase(dormant_id);
        for (auto& kv : by_flag_bit_) kv.second.erase(dormant_id);
    }

    void CrossTreeIndex::Clear() noexcept {
        all_ids_.clear(); by_faction_.clear(); by_era_.clear(); by_lang_.clear(); by_flag_bit_.clear();
    }

    std::vector<uint64_t> CrossTreeIndex::QueryIntersection(const CrossTreeQuery& q) const {
        std::vector<const std::unordered_set<uint64_t>*> sets;
        sets.push_back(&all_ids_);
        if (q.filter_faction) {
            auto it = by_faction_.find(q.faction_id);
            if (it == by_faction_.end()) return {};
            sets.push_back(&it->second);
        }
        if (q.filter_era) {
            auto it = by_era_.find(q.era_id);
            if (it == by_era_.end()) return {};
            sets.push_back(&it->second);
        }
        if (q.filter_lang) {
            auto it = by_lang_.find(static_cast<uint8_t>(q.lang));
            if (it == by_lang_.end()) return {};
            sets.push_back(&it->second);
        }
        for (uint8_t bit = 0; bit < 8; ++bit) {
            const uint8_t mask = static_cast<uint8_t>(1U << bit);
            if ((q.required_flags & mask) != 0) {
                auto it = by_flag_bit_.find(mask);
                if (it == by_flag_bit_.end()) return {};
                sets.push_back(&it->second);
            }
        }
        const std::unordered_set<uint64_t>* smallest = sets.front();
        for (const auto* s : sets) if (s->size() < smallest->size()) smallest = s;

        const auto erased_it = by_flag_bit_.find(EntityStateFlags::StateTimeErased);
        std::vector<uint64_t> out;
        out.reserve(smallest->size());
        for (uint64_t id : *smallest) {
            if (q.exclude_erased && erased_it != by_flag_bit_.end() && erased_it->second.count(id) > 0) continue;
            bool ok = true;
            for (const auto* s : sets) { if (s != smallest && s->count(id) == 0) { ok = false; break; } }
            if (ok) out.push_back(id);
        }
        return out;
    }

    uint64_t DormantEntityPool::Store(DormantRecord rec) {
        if (rec.dormant_id == 0ULL) rec.dormant_id = next_id_++;
        else if (rec.dormant_id >= next_id_) next_id_ = rec.dormant_id + 1ULL;
        const uint64_t assigned_id = rec.dormant_id;
        cross_tree_.Insert(rec);
        records_[assigned_id] = std::move(rec);
        return assigned_id;
    }

    bool DormantEntityPool::WakeUp(uint64_t dormant_id, DormantRecord& out_rec) {
        auto it = records_.find(dormant_id);
        if (it == records_.end() || it->second.excluded_from_sim) return false;
        out_rec = std::move(it->second);
        records_.erase(it);
        cross_tree_.Remove(dormant_id);
        return true;
    }

    size_t DormantEntityPool::WakeUpByQuery(const CrossTreeQuery& q, size_t max_count, std::vector<DormantRecord>& out_woken) {
        const auto ids = cross_tree_.QueryIntersection(q);
        size_t count = 0;
        for (uint64_t id : ids) {
            if (count >= max_count) break;
            DormantRecord rec{};
            if (WakeUp(id, rec)) { out_woken.push_back(std::move(rec)); ++count; }
        }
        return count;
    }

    const DormantRecord* DormantEntityPool::Find(uint64_t dormant_id) const noexcept {
        auto it = records_.find(dormant_id);
        return (it != records_.end()) ? &it->second : nullptr;
    }

    std::vector<uint64_t> DormantEntityPool::QueryIds(const CrossTreeQuery& q) const { return cross_tree_.QueryIntersection(q); }
    void DormantEntityPool::Clear() noexcept { records_.clear(); cross_tree_.Clear(); next_id_ = 1ULL; }

} // namespace core