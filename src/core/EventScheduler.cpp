#include "core/EventScheduler.h"

namespace core {

    void EventScheduler::Schedule(
        uint64_t trigger_tick,
        DiscreteEventType type,
        uint32_t target_entity_id,
        uint32_t expected_generation,
        float param_f,
        uint32_t param_u32
    ) {
        if (type == DiscreteEventType::None) {
            return;
        }
        ScheduledEvent ev{};
        ev.trigger_tick = trigger_tick;
        ev.sequence_id = next_sequence_id_++;
        ev.type = type;
        ev.target_entity_id = target_entity_id;
        ev.expected_generation = expected_generation;
        ev.param_f = param_f;
        ev.param_u32 = param_u32;
        queue_.push(ev);
    }

    size_t EventScheduler::ProcessDueEvents(
        uint64_t current_tick,
        const GenerationLookupFn& get_generation,
        const EventDispatchFn& on_dispatch
    ) {
        size_t processed = 0;
        while (!queue_.empty() && queue_.top().trigger_tick <= current_tick) {
            if (processed >= kMaxEventsPerTick) {
                break;
            }
            const ScheduledEvent ev = queue_.top();
            queue_.pop();

            // 鐵律 5：O(1) 因果憑證核對，防止已銷毀或重用實體觸發幽靈事件
            if (ev.target_entity_id != kInvalidEntityId && get_generation) {
                const uint32_t actual_gen = get_generation(ev.target_entity_id);
                if (actual_gen == 0U || actual_gen != ev.expected_generation) {
                    continue;
                }
            }

            if (on_dispatch) {
                on_dispatch(ev);
            }
            ++processed;
        }
        return processed;
    }

    void EventScheduler::Clear() noexcept {
        while (!queue_.empty()) {
            queue_.pop();
        }
        next_sequence_id_ = 1ULL;
    }

    bool EventScheduler::HasDueEvents(uint64_t current_tick) const noexcept {
        return !queue_.empty() && queue_.top().trigger_tick <= current_tick;
    }

    uint64_t EventScheduler::PeekNextEventTick() const noexcept {
        return queue_.empty() ? UINT64_MAX : queue_.top().trigger_tick;
    }

    std::vector<ScheduledEvent> EventScheduler::ExportPendingEvents() const {
        auto copy = queue_;
        std::vector<ScheduledEvent> out;
        out.reserve(copy.size());
        while (!copy.empty()) {
            out.push_back(copy.top());
            copy.pop();
        }
        return out;
    }

    void EventScheduler::ImportPendingEvents(const std::vector<ScheduledEvent>& events, uint64_t next_seq) {
        Clear();
        for (const auto& ev : events) {
            queue_.push(ev);
        }
        next_sequence_id_ = (next_seq > 0ULL) ? next_seq : 1ULL;
    }

} // namespace core