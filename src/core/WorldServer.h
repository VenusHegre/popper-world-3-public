#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>
#include "core/CommandQueue.h"
#include "core/DormantPool.h"
#include "core/EcsWorld.h"
#include "core/EventScheduler.h"
#include "core/ICommandSink.h"
#include "core/ReactiveGraph.h"
#include "core/WorldTypes.h"
#include "sim/PhysicsSim.h"
#include "sim/ProceduralRig.h"

namespace core {

    class Database;

    struct CommandLogEntry {
        uint64_t tick = 0;
        WorldCommand cmd{};
    };

    struct ActiveProjectileTrack {
        uint32_t shooter_id = kInvalidEntityId;
        uint32_t shooter_gen = 0U;
        uint64_t spawn_tick = 0ULL;
        uint64_t end_tick = 0ULL;
        std::array<float, 3> origin{};
        std::array<float, 3> velocity{};
    };

    struct KeyFrameEntry {
        uint64_t tick = 0;
        double sim_time_sec = 0.0;
        WorldSnapshot snapshot{};
        std::vector<ScheduledEvent> pending_events{};
        std::vector<std::pair<uint32_t, KinematicTrajectory>> active_trajectories{};
        uint64_t next_event_seq = 1ULL;
    };

    struct WorldInstance {
        TimelineID timeline_id = kDefaultTimelineId;
        BranchID branch_id = kMainBranchId;
        EcsWorld ecs_world{};
        sim::PhysicsSim physics_sim{};
        sim::ProceduralRig procedural_rig{};
        EventScheduler event_scheduler{};
        DormantEntityPool dormant_pool{};
        ReactiveDependencyGraph reactive_graph{};
        uint64_t local_tick = 0;
        double sim_time_sec = 0.0;
        float time_scale = 1.0f;
        bool paused = false;
        uint32_t last_hit_count = 0;
        uint64_t processed_events = 0;
        uint64_t spawned_counter = 0;
        std::vector<ActiveProjectileTrack> active_projectiles{};
        uint64_t causal_revision = 0;
        uint32_t render_layer_mask = SimLayerMask::LayerAllDefault;
        uint32_t sim_layer_mask = SimLayerMask::LayerAllDefault;
        uint32_t strategy_turn = 0U;
        bool dirty = false;
        uint64_t last_dirty_tick = 0ULL;
        uint64_t last_save_tick = 0ULL;
        std::vector<AudioTriggerEvent> pending_audio_events{};
        std::deque<KeyFrameEntry> keyframes{};
        std::deque<CommandLogEntry> command_log{};
        WorldSnapshot cached_snapshot{};

        WorldInstance() = default;
        WorldInstance(const WorldInstance&) = delete;
        WorldInstance& operator=(const WorldInstance&) = delete;
    };

    class WorldServer final : public ICommandSink {
    public:
        static constexpr uint64_t kTickRateHz = 16;
        static constexpr uint64_t kTickPeriodUs = 1000000ULL / kTickRateHz;
        static constexpr uint64_t kKeyFrameIntervalTicks = 600ULL;
        static constexpr size_t kMaxKeyFrames = 60;
        static constexpr size_t kMaxCommandLogEntries = 65536;

        WorldServer();
        ~WorldServer() override;
        WorldServer(const WorldServer&) = delete;
        WorldServer& operator=(const WorldServer&) = delete;

        void AttachDatabase(Database* db) noexcept { attached_db_.store(db, std::memory_order_release); }
        void SaveAllDirtyWorlds(bool force_all = false);
        void LoadAllSavedWorlds();
        void Start();
        void Stop();

        bool SubmitCommand(const WorldCommand& cmd) noexcept override;
        WorldSnapshot GetSnapshot() const;
        WorldSnapshot GetSnapshotForTimeline(TimelineID tid, BranchID bid) const;
        WorldSnapshot GetSnapshotAtTick(TimelineID tid, BranchID bid, uint64_t target_tick) const;
        WorldSnapshot GetLatestSnapshot() const override { return GetSnapshot(); }
        std::vector<TimelineKey> ListActiveTimelines() const;
        std::vector<ViewportSubscription> ListViewportWatches() const;

        bool IsConnected() const noexcept override { return running_.load(std::memory_order_acquire); }
        const char* GetBackendStatusText() const noexcept override { return "WorldServer DES Multi-Timeline"; }
        uint64_t CurrentTick() const noexcept { return current_tick_.load(std::memory_order_acquire); }
        bool IsPaused() const noexcept { return paused_.load(std::memory_order_acquire); }
        bool IsShutdownRequested() const noexcept { return shutdown_requested_.load(std::memory_order_acquire); }

    private:
        void ThreadMain();
        WorldInstance* GetOrCreateInstance(TimelineID tid, BranchID bid);
        void StepInstanceTick(WorldInstance& inst, bool has_external_cmd, bool has_observer);
        void ApplyCommand(const WorldCommand& cmd);
        void ExecuteCommandOnInstance(WorldInstance& inst, const WorldCommand& cmd, bool record_log);
        void RecordCommandLog(WorldInstance& inst, const WorldCommand& cmd);
        void ReplayFromTick(WorldInstance& inst, uint64_t rewrite_tick, const WorldCommand* injected_cmd);
        void UpdateForesightInstances();
        void RecordKeyFrame(WorldInstance& inst);
        void LaunchEntityTrajectory(WorldInstance& inst, uint32_t eid, const std::array<double, 3>& start_pos, const std::array<float, 3>& vel, const std::array<float, 3>& half_ext, uint8_t mode);
        void RescheduleActiveTrajectories(WorldInstance& inst);
        void RestoreInstanceFromSnapshot(WorldInstance& inst, const WorldSnapshot& snap);
        void JumpInstanceToTick(WorldInstance& inst, uint64_t target_tick);
        BranchID ForkInstanceBranch(WorldInstance& src, uint64_t base_tick);
        void ScheduleProjectileTrajectory(WorldInstance& inst, ActiveProjectileTrack& trk, uint64_t from_tick);
        void RecomputeActiveProjectiles(WorldInstance& inst);
        void SyncPhysicsFromEcs(WorldInstance& inst);
        void RefreshInstanceSnapshot(WorldInstance& inst);
        void PublishActiveSnapshot();

        SpscCommandQueue<1024> command_queue_{};
        std::atomic<bool> running_{ false };
        std::atomic<bool> paused_{ false };
        std::atomic<bool> sleeping_{ false };
        std::atomic<bool> shutdown_requested_{ false };
        std::atomic<uint64_t> current_tick_{ 0 };
        std::atomic<uint64_t> processed_commands_{ 0 };
        std::thread worker_thread_{};
        std::atomic<Database*> attached_db_{ nullptr };

        mutable std::mutex pool_mutex_;
        std::mutex wake_mutex_;
        std::condition_variable wake_cv_;
        std::unordered_map<TimelineKey, std::unique_ptr<WorldInstance>, TimelineKeyHash> instances_{};
        std::unordered_map<uint32_t, ViewportSubscription> viewport_watches_{};
        TimelineKey active_timeline_{ kDefaultTimelineId, kMainBranchId };
        WorldSnapshot latest_snapshot_{};
    };

} // namespace core