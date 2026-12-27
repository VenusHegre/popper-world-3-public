#pragma once

#include "core/ICommandSink.h"
#include "core/WorldServer.h"

namespace core {

    class LocalThreadBackend final : public ICommandSink {
    public:
        explicit LocalThreadBackend(WorldServer& server) noexcept : server_(server) {}
        bool SubmitCommand(const WorldCommand& cmd) noexcept override { return server_.SubmitCommand(cmd); }
        WorldSnapshot GetLatestSnapshot() const override { return server_.GetSnapshot(); }
        WorldSnapshot GetSnapshotForTimeline(TimelineID tid, BranchID bid) const override {
            return server_.GetSnapshotForTimeline(tid, bid);
        }
        WorldSnapshot GetSnapshotAtTick(TimelineID tid, BranchID bid, uint64_t target_tick) const override { return server_.GetSnapshotAtTick(tid, bid, target_tick); } bool IsConnected() const noexcept override { return true; }
        const char* GetBackendStatusText() const noexcept override { return "Android/本機執行緒直連 (16 Hz)"; }
    private:
        WorldServer& server_;
    };

} // namespace core