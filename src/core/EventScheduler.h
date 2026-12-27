#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <queue>
#include <vector>
#include "core/WorldTypes.h"

namespace core {

    enum class DiscreteEventType : uint16_t {
        None = 0,
        EndStun = 1,
        EndExhausted = 2,
        EndFrozen = 3,
        CustomTrigger = 4,
        FinishTrajectory = 5,
        RulePhaseTrigger = 6,
        DestroyTransientEntity = 7
    };

    struct ScheduledEvent {
        uint64_t trigger_tick = 0;
        uint64_t sequence_id = 0;
        DiscreteEventType type = DiscreteEventType::None;
        uint32_t target_entity_id = kInvalidEntityId;
        uint32_t expected_generation = 0U;
        float param_f = 0.0f;
        uint32_t param_u32 = 0U;

        // Min-Heap 比較子：觸發刻度越小越優先；同刻度依序號 FIFO
        bool operator>(const ScheduledEvent& other) const noexcept {
            if (trigger_tick != other.trigger_tick) {
                return trigger_tick > other.trigger_tick;
            }
            return sequence_id > other.sequence_id;
        }
    };

    class EventScheduler {
    public:
        static constexpr size_t kMaxEventsPerTick = 4096;

        using GenerationLookupFn = std::function<uint32_t(uint32_t)>;
        using EventDispatchFn = std::function<void(const ScheduledEvent&)>;

        void Schedule(
            uint64_t trigger_tick,
            DiscreteEventType type,
            uint32_t target_entity_id,
            uint32_t expected_generation,
            float param_f = 0.0f,
            uint32_t param_u32 = 0U
        );

        size_t ProcessDueEvents(
            uint64_t current_tick,
            const GenerationLookupFn& get_generation,
            const EventDispatchFn& on_dispatch
        );

        void Clear() noexcept;

        bool Empty() const noexcept { return queue_.empty(); }
        size_t PendingCount() const noexcept { return queue_.size(); }
        bool HasDueEvents(uint64_t current_tick) const noexcept;
        uint64_t PeekNextEventTick() const noexcept;

        // 供 Copy-on-Write 分支與快照複製匯出/還原佇列內容
        std::vector<ScheduledEvent> ExportPendingEvents() const;
        void ImportPendingEvents(const std::vector<ScheduledEvent>& events, uint64_t next_seq);
        uint64_t NextSequenceId() const noexcept { return next_sequence_id_; }

    private:
        std::priority_queue<
            ScheduledEvent,
            std::vector<ScheduledEvent>,
            std::greater<ScheduledEvent>
        > queue_{};
        uint64_t next_sequence_id_ = 1ULL;
    };

} // namespace core