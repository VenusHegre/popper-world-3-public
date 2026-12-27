#pragma once

#include <cstdint>
#include "core/CommandQueue.h"
#include "core/WorldTypes.h"

namespace core {

    class ICommandSink {
    public:
        virtual ~ICommandSink() = default;
        virtual bool SubmitCommand(const WorldCommand& cmd) noexcept = 0;
        virtual WorldSnapshot GetLatestSnapshot() const = 0;
        virtual WorldSnapshot GetSnapshotForTimeline(TimelineID tid, BranchID bid) const {
            (void)tid; (void)bid;
            return GetLatestSnapshot();
        }
        virtual WorldSnapshot GetSnapshotAtTick(TimelineID tid, BranchID bid, uint64_t target_tick) const { (void)target_tick; return GetSnapshotForTimeline(tid, bid); } virtual bool IsConnected() const noexcept = 0;
        virtual const char* GetBackendStatusText() const noexcept = 0;
    };

} // namespace core