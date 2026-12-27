#include "core/WorldServer.h"
#include <algorithm>
#include <chrono>
#include "core/Database.h"
#include <sqlite3.h>
#include <cstdio>

namespace core {

    namespace {
        bool IsHistoricalRewriteCommand(CommandType t) noexcept {
            return t == CommandType::SpawnCube || t == CommandType::DestroyEntity ||
                   t == CommandType::UpdateEntityTransform || t == CommandType::UpdateEntityColor ||
                   t == CommandType::TriggerAttackHitbox || t == CommandType::ApplyQuadRule ||
                   t == CommandType::RemoveQuadRule;
        }
    }

    WorldServer::WorldServer() {
        std::lock_guard<std::mutex> lock(pool_mutex_);
        WorldInstance* main_inst = GetOrCreateInstance(kDefaultTimelineId, kMainBranchId);
        if (main_inst) {
            RecordKeyFrame(*main_inst);
            RefreshInstanceSnapshot(*main_inst);
            latest_snapshot_ = main_inst->cached_snapshot;
        }
    }

    WorldServer::~WorldServer() { Stop(); }

    WorldInstance* WorldServer::GetOrCreateInstance(TimelineID tid, BranchID bid) {
        const TimelineKey key{ tid, bid };
        auto it = instances_.find(key);
        if (it != instances_.end()) return it->second.get();
        auto inst = std::make_unique<WorldInstance>();
        inst->timeline_id = tid; inst->branch_id = bid;
inst->physics_sim.Initialize();
        if (Database* db = attached_db_.load(std::memory_order_acquire)) {
            inst->ecs_world.SetEphemerisAnchors(db->QueryEphemerisAnchors());
            inst->reactive_graph.BuildFromQuads(db->QueryAllQuads("全部"));
        }
        SyncPhysicsFromEcs(*inst);
        RefreshInstanceSnapshot(*inst);
        WorldInstance* raw = inst.get();
        instances_.emplace(key, std::move(inst));
        return raw;
    }

    void WorldServer::SyncPhysicsFromEcs(WorldInstance& inst) {
        inst.physics_sim.ResetWorld();
        std::vector<ServerSceneObject> init_list;
        inst.ecs_world.ExportSnapshots(init_list);
        for (const auto& item : init_list) {
            if (item.body_kind == CelestialBodyKind::None) {
                inst.physics_sim.RegisterBoxBody(item.entity_id, { item.position.x, item.position.y, item.position.z },
                    { item.scale.x * 0.5f, item.scale.y * 0.5f, item.scale.z * 0.5f }, false);
            }
        }
    }

    void WorldServer::RecordKeyFrame(WorldInstance& inst) {
        RefreshInstanceSnapshot(inst);
        KeyFrameEntry kf{};
        kf.tick = inst.local_tick; kf.sim_time_sec = inst.sim_time_sec;
        kf.snapshot = inst.cached_snapshot;
        kf.pending_events = inst.event_scheduler.ExportPendingEvents();
        kf.active_trajectories = inst.ecs_world.ExportActiveTrajectories();
        kf.next_event_seq = inst.event_scheduler.NextSequenceId();
        inst.keyframes.push_back(std::move(kf));
        while (inst.keyframes.size() > kMaxKeyFrames) inst.keyframes.pop_front();
    }

    void WorldServer::RecordCommandLog(WorldInstance& inst, const WorldCommand& cmd) {
        inst.command_log.push_back({ inst.local_tick, cmd });
        while (inst.command_log.size() > kMaxCommandLogEntries) inst.command_log.pop_front();
    }

    void WorldServer::RestoreInstanceFromSnapshot(WorldInstance& inst, const WorldSnapshot& snap) {
        inst.local_tick = snap.tick; inst.sim_time_sec = snap.sim_time_sec;
        inst.time_scale = snap.time_scale; inst.paused = snap.paused;
        inst.ecs_world.RestoreFromSnapshot(snap);
        SyncPhysicsFromEcs(inst);
        RefreshInstanceSnapshot(inst);
    }

    void WorldServer::LaunchEntityTrajectory(WorldInstance& inst, uint32_t eid, const std::array<double, 3>& sp, const std::array<float, 3>& vel, const std::array<float, 3>& he, uint8_t mode) {
        const uint32_t gen = inst.ecs_world.GetEntityGeneration(eid);
        if (gen == 0U) return;
        const float g = -9.81f;
        const float est_t = std::clamp((vel[1] + std::sqrt(std::max(0.0f, vel[1] * vel[1] + 2.0f * 9.81f * std::max(0.0f, static_cast<float>(sp[1]) + 1.5f)))) / 9.81f, 0.05f, 8.0f);
        const float raw_tx = static_cast<float>(sp[0]) + vel[0] * est_t;
        const float raw_tz = static_cast<float>(sp[2]) + vel[2] * est_t;
        const float pre_y = inst.physics_sim.ResolveLandingCenterY(eid, raw_tx, static_cast<float>(sp[1]), raw_tz, he);
        const auto safe_xz = inst.physics_sim.ResolveNonOverlappingXZ(eid, raw_tx, pre_y, raw_tz, he);
        const float tx = safe_xz[0];
        const float tz = safe_xz[1];
        const float land_y = inst.physics_sim.ResolveLandingCenterY(eid, tx, static_cast<float>(sp[1]), tz, he);
        const float dy = static_cast<float>(sp[1]) - land_y;
        const float dur = std::max(0.0625f, (vel[1] + std::sqrt(std::max(0.0f, vel[1] * vel[1] + 2.0f * 9.81f * std::max(0.0f, dy)))) / 9.81f);
        KinematicTrajectory tr{};
        tr.start_pos = sp; tr.end_pos = { static_cast<double>(tx), static_cast<double>(land_y), static_cast<double>(tz) };
        tr.velocity = vel; tr.gravity_y = g; tr.start_time_sec = inst.sim_time_sec; tr.end_time_sec = inst.sim_time_sec + dur; tr.motion_mode = mode;
        if (mode == 2 || mode == 3) tr.angular_vel_deg = { vel[2] * 45.0f, (vel[0] - vel[2]) * 30.0f, -vel[0] * 45.0f };
        inst.physics_sim.SyncBodyTransform(eid, { tx, land_y, tz });
        const uint32_t seq = inst.ecs_world.SetEntityTrajectory(eid, tr);
        const uint64_t ticks = std::max<uint64_t>(1ULL, static_cast<uint64_t>(std::ceil((dur * kTickRateHz) / std::max(0.1f, inst.time_scale))));
        inst.event_scheduler.Schedule(inst.local_tick + ticks, DiscreteEventType::FinishTrajectory, eid, gen, 0.0f, seq);
    }

    void WorldServer::RescheduleActiveTrajectories(WorldInstance& inst) {
        for (const auto& kv : inst.ecs_world.ExportActiveTrajectories()) {
            const uint32_t gen = inst.ecs_world.GetEntityGeneration(kv.first);
            if (gen == 0U) continue;
            const double rem_sec = std::max(0.01, kv.second.end_time_sec - inst.sim_time_sec);
            const uint32_t seq = inst.ecs_world.SetEntityTrajectory(kv.first, kv.second);
            const uint64_t ticks = std::max<uint64_t>(1ULL, static_cast<uint64_t>(std::ceil((rem_sec * kTickRateHz) / std::max(0.1f, inst.time_scale))));
            inst.event_scheduler.Schedule(inst.local_tick + ticks, DiscreteEventType::FinishTrajectory, kv.first, gen, 0.0f, seq);
        }
    }

    void WorldServer::Start() {
        bool expected = false;
        if (!running_.compare_exchange_strong(expected, true, std::memory_order_acq_rel)) return;
        LoadAllSavedWorlds();
        worker_thread_ = std::thread(&WorldServer::ThreadMain, this);
    }

    void WorldServer::Stop() {
        bool expected = true;
        if (!running_.compare_exchange_strong(expected, false, std::memory_order_acq_rel)) return;
        wake_cv_.notify_all();
        if (worker_thread_.joinable()) worker_thread_.join();
    }

    bool WorldServer::SubmitCommand(const WorldCommand& cmd) noexcept {
        const bool ok = command_queue_.Push(cmd);
        if (ok && sleeping_.load(std::memory_order_acquire)) wake_cv_.notify_one();
        return ok;
    }

    WorldSnapshot WorldServer::GetSnapshot() const {
        std::lock_guard<std::mutex> lock(pool_mutex_);
        return latest_snapshot_;
    }

    WorldSnapshot WorldServer::GetSnapshotForTimeline(TimelineID tid, BranchID bid) const {
        return GetSnapshotAtTick(tid, bid, 0ULL);
    }

    WorldSnapshot WorldServer::GetSnapshotAtTick(TimelineID tid, BranchID bid, uint64_t target_tick) const {
        std::lock_guard<std::mutex> lock(pool_mutex_);
        auto it = instances_.find({ tid, bid });
        if (it == instances_.end()) return latest_snapshot_;
        const WorldInstance& inst = *(it->second);
        if (target_tick == 0ULL || target_tick >= inst.local_tick || inst.keyframes.empty()) {
            return inst.cached_snapshot;
        }
        const KeyFrameEntry* best_kf = &inst.keyframes.front();
        for (const auto& kf : inst.keyframes) {
            if (kf.tick <= target_tick) best_kf = &kf;
            else break;
        }
        WorldSnapshot hist = best_kf->snapshot;
        hist.causal_revision = inst.causal_revision;
        return hist;
    }

    std::vector<TimelineKey> WorldServer::ListActiveTimelines() const {
        std::lock_guard<std::mutex> lock(pool_mutex_);
        std::vector<TimelineKey> keys; keys.reserve(instances_.size());
        for (const auto& kv : instances_) keys.push_back(kv.first);
        return keys;
    }

    std::vector<ViewportSubscription> WorldServer::ListViewportWatches() const {
        std::lock_guard<std::mutex> lock(pool_mutex_);
        std::vector<ViewportSubscription> list; list.reserve(viewport_watches_.size());
        for (const auto& kv : viewport_watches_) list.push_back(kv.second);
        return list;
    }
    void WorldServer::ThreadMain() {
        using clock = std::chrono::steady_clock;
        auto next_tick_time = clock::now() + std::chrono::microseconds(kTickPeriodUs);

        while (running_.load(std::memory_order_acquire)) {
            WorldCommand cmd{};
            bool any_cmd = false;
            std::unordered_map<TimelineKey, bool, TimelineKeyHash> cmd_dirty_map;

            while (command_queue_.Pop(cmd)) {
                ApplyCommand(cmd);
                processed_commands_.fetch_add(1, std::memory_order_relaxed);
                cmd_dirty_map[{ cmd.timeline_id, cmd.branch_id }] = true;
                any_cmd = true;
            }

            const auto now = clock::now();
            bool any_tick = false;
            int catchup_steps = 0;
            if (now - next_tick_time > std::chrono::milliseconds(250)) next_tick_time = now;
            while (now >= next_tick_time) {
                {
                    std::lock_guard<std::mutex> lock(pool_mutex_);
                    for (auto& kv : instances_) {
                        if (IsForesightBranch(kv.first.branch_id)) continue;
                        WorldInstance& inst = *(kv.second);
                        if (!inst.paused) {
                            StepInstanceTick(inst, cmd_dirty_map[kv.first], true);
                            RefreshInstanceSnapshot(inst);
                            any_tick = true;
                        } else if (cmd_dirty_map[kv.first]) {
                            RefreshInstanceSnapshot(inst);
                        }
                    }
                    UpdateForesightInstances();
                    if (Database* db = attached_db_.load(std::memory_order_acquire)) {
                        for (auto& kv : instances_) {
                            if (IsForesightBranch(kv.first.branch_id)) continue;
                            WorldInstance& inst = *(kv.second);
                            if (!inst.dirty) continue;
                            const bool debounce_ok = (inst.local_tick >= inst.last_dirty_tick + 32ULL);
                            
                            if (debounce_ok) {
                                RefreshInstanceSnapshot(inst);
                                char slot[64]; std::snprintf(slot, sizeof(slot), "world_T%u_B%u", inst.timeline_id, inst.branch_id);
                                if (db->SaveWorldSnapshot(inst.cached_snapshot, slot)) {
                                    inst.dirty = false; inst.last_save_tick = inst.local_tick;
                                }
                            }
                        }
                    }
                    auto active_it = instances_.find(active_timeline_);
                    if (active_it != instances_.end()) {
                        current_tick_.store(active_it->second->local_tick, std::memory_order_release);
                        paused_.store(active_it->second->paused, std::memory_order_release);
                    }
                }

                next_tick_time += std::chrono::microseconds(kTickPeriodUs);
            }
            if (any_cmd || any_tick) PublishActiveSnapshot();
            bool all_paused = true;
            {
                std::lock_guard<std::mutex> lock(pool_mutex_);
                for (const auto& kv : instances_) {
                    if (!IsForesightBranch(kv.first.branch_id) && !kv.second->paused) { all_paused = false; break; }
                }
            }
            if (all_paused && command_queue_.Empty()) {
                std::unique_lock<std::mutex> wlock(wake_mutex_);
                sleeping_.store(true, std::memory_order_release);
                wake_cv_.wait(wlock, [&]() { return !running_.load(std::memory_order_acquire) || !command_queue_.Empty(); });
                sleeping_.store(false, std::memory_order_release);
                next_tick_time = clock::now() + std::chrono::microseconds(kTickPeriodUs);
            } else {
                std::this_thread::sleep_for(std::chrono::milliseconds(2));
            }
        }
    }

    void WorldServer::StepInstanceTick(WorldInstance& inst, bool has_external_cmd, bool has_observer) {
        ++inst.local_tick;
        const float dt_f = (1.0f / static_cast<float>(kTickRateHz)) * inst.time_scale;
        inst.sim_time_sec += static_cast<double>(dt_f);

        const bool had_due_events = inst.event_scheduler.HasDueEvents(inst.local_tick);
        inst.event_scheduler.ProcessDueEvents(
            inst.local_tick,
            [&](uint32_t eid) -> uint32_t { return inst.ecs_world.GetEntityGeneration(eid); },
            [&](const ScheduledEvent& ev) {
                if (ev.type == DiscreteEventType::EndStun) {
                    inst.ecs_world.SetEntityStunned(ev.target_entity_id, false);
                } else if (ev.type == DiscreteEventType::FinishTrajectory) {
                    std::array<float, 3> fin_pos{};
                    if (inst.ecs_world.FinishEntityTrajectory(ev.target_entity_id, ev.param_u32, fin_pos)) {
                        inst.physics_sim.SyncBodyTransform(ev.target_entity_id, fin_pos);
                    }
                } else if (ev.type == DiscreteEventType::DestroyTransientEntity) {
                    inst.ecs_world.DestroyEntity(ev.target_entity_id);
                    inst.physics_sim.RemoveBody(ev.target_entity_id);
                } else if (ev.type == DiscreteEventType::RulePhaseTrigger) {
                    ++inst.processed_events;
                    const uint8_t phase = static_cast<uint8_t>(ev.param_u32 & 0xFFU);
                    if (phase == 1U) {
                        if (const auto* obj = inst.cached_snapshot.FindObjectById(ev.target_entity_id)) {
                            const auto hits = inst.physics_sim.QueryAttackHitbox(ev.target_entity_id, { obj->position.x, obj->position.y, obj->position.z }, std::max(0.5f, ev.param_f), { 0.0f, 2.0f, 0.0f }, 0.35f);
                            inst.last_hit_count = static_cast<uint32_t>(hits.size());
                            AudioTriggerEvent ae{}; ae.source_entity_id = ev.target_entity_id; ae.kind = AudioEventKind::ModalImpact;
                            ae.frequency_hz = 360.0f; ae.amplitude = 0.65f; ae.duration_sec = 0.25f;
                            ae.world_pos = { obj->position.x, obj->position.y, obj->position.z };
                            inst.pending_audio_events.push_back(ae);
                        }
                    } else if (phase == 2U) {
                        RuleScheduleComp rs = inst.ecs_world.GetEntityRuleSchedule(ev.target_entity_id);
                        rs.active = 0U;
                        inst.ecs_world.SetEntityRuleSchedule(ev.target_entity_id, rs);
                    }
                } else if (ev.type == DiscreteEventType::CustomTrigger && ev.param_u32 == 1U) {
                    for (auto& trk : inst.active_projectiles) {
                        if (trk.shooter_id != ev.target_entity_id || trk.shooter_gen != ev.expected_generation) continue;
                        if (inst.local_tick > trk.end_tick) break;
                        const uint64_t step_idx = (inst.local_tick >= trk.spawn_tick + 1ULL) ? (inst.local_tick - trk.spawn_tick - 1ULL) : 0ULL;
                        const float ratio = std::clamp(ev.param_f, 0.15f, 1.0f);
                        const float t0 = static_cast<float>(step_idx) / static_cast<float>(kTickRateHz);
                        const float t1 = static_cast<float>(trk.end_tick - trk.spawn_tick) / static_cast<float>(kTickRateHz);
                        const std::array<float, 3> seg_start{ trk.origin[0] + trk.velocity[0] * t0, trk.origin[1] + trk.velocity[1] * t0, trk.origin[2] + trk.velocity[2] * t0 };
                        const std::array<float, 3> seg_end{ trk.origin[0] + trk.velocity[0] * t1, trk.origin[1] + trk.velocity[1] * t1, trk.origin[2] + trk.velocity[2] * t1 };
                        const std::array<float, 3> imp{ trk.velocity[0] * 0.35f * ratio, trk.velocity[1] * 0.35f * ratio, trk.velocity[2] * 0.35f * ratio };
                        const auto hits = inst.physics_sim.QueryAttackObb(trk.shooter_id, seg_start, seg_end, { 0.35f * ratio + 0.12f, 0.35f * ratio + 0.12f, 0.35f * ratio + 0.12f }, imp, 0.35f * ratio);
                        if (!hits.empty()) {
                            inst.last_hit_count = static_cast< uint32_t>(hits.size());
                            trk.end_tick = inst.local_tick;
                            for (const auto& h : hits) {
                                const uint32_t tgen = inst.ecs_world.GetEntityGeneration(h.target_entity_id);
                                if (tgen != 0U) {
                                    inst.ecs_world.SetEntityStunned(h.target_entity_id, true);
                                    const uint64_t stun_ticks = std::max< uint64_t>(1ULL, static_cast< uint64_t>(h.hitstun_sec * kTickRateHz));
                                    inst.event_scheduler.Schedule(inst.local_tick + stun_ticks, DiscreteEventType::EndStun, h.target_entity_id, tgen);
                                    if (const auto* tobj = inst.cached_snapshot.FindObjectById(h.target_entity_id); tobj && h.target_entity_id != 1U) {
                                        LaunchEntityTrajectory(inst, h.target_entity_id, tobj->universe_pos, { imp[0] * 2.5f, std::max(2.5f, imp[1] * 2.5f + 2.2f), imp[2] * 2.5f }, { tobj->scale.x * 0.5f, tobj->scale.y * 0.5f, tobj->scale.z * 0.5f }, 2);
                                    }
                                }
                            }
                        }
                        break;
                    }
                }
            }
        );

        if (inst.reactive_graph.HasDirtyNodes()) {
            inst.reactive_graph.PropagateWave(128, [&](const std::string& src, const ReactiveEdge& edge, int) {
                inst.ecs_world.ApplyQuadRule(src, edge.predicate, edge.target_node);
            });
        }
        if (has_observer || has_external_cmd || had_due_events) {
            inst.ecs_world.StepTick(inst.local_tick, inst.sim_time_sec);
        }

        if (inst.physics_sim.HasActiveBodies() || has_external_cmd || had_due_events) {
            inst.physics_sim.StepSimulation(dt_f, 2);
            std::vector<sim::PhysicsBodyState> dyn_states;
            inst.physics_sim.ExportDynamicStates(dyn_states);
            for (const auto& st : dyn_states) inst.ecs_world.SyncPhysicsPose(st.entity_id, st.position, false);
        }

        if (inst.physics_sim.HasActiveBodies() || has_external_cmd || had_due_events) {
            inst.dirty = true; inst.last_dirty_tick = inst.local_tick;
        }
        if ((inst.local_tick % kKeyFrameIntervalTicks) == 0ULL) RecordKeyFrame(inst);
    }

    void WorldServer::ReplayFromTick(WorldInstance& inst, uint64_t rewrite_tick, const WorldCommand* injected_cmd) {
        const uint64_t final_tick = inst.local_tick;
        const KeyFrameEntry* best_kf = nullptr;
        for (const auto& kf : inst.keyframes) {
            if (kf.tick <= rewrite_tick) best_kf = &kf;
            else break;
        }
        if (!best_kf) return;

        RestoreInstanceFromSnapshot(inst, best_kf-> snapshot);
        for (const auto& kv : best_kf-> active_trajectories) inst.ecs_world.SetEntityTrajectory(kv.first, kv.second);
        inst.event_scheduler.ImportPendingEvents(best_kf-> pending_events, best_kf-> next_event_seq);
        while (!inst.keyframes.empty() && inst.keyframes.back().tick > best_kf-> tick) inst.keyframes.pop_back();

        std::deque< CommandLogEntry> updated_log;
        bool injected_done = (injected_cmd == nullptr);
        for (const auto& entry : inst.command_log) {
            if (!injected_done && entry.tick >= rewrite_tick) {
                updated_log.push_back({ rewrite_tick, *injected_cmd });
                injected_done = true;
            }
            updated_log.push_back(entry);
        }
        if (!injected_done) updated_log.push_back({ rewrite_tick, *injected_cmd });
        inst.command_log = std::move(updated_log);

        size_t log_idx = 0;
        while (log_idx < inst.command_log.size() && inst.command_log[log_idx].tick < inst.local_tick) ++log_idx;

        const uint64_t target_end = (injected_cmd != nullptr) ? final_tick : rewrite_tick;
        const uint64_t max_steps = (target_end > inst.local_tick) ? std::min< uint64_t>(target_end - inst.local_tick, 3600ULL) : 0ULL;
        for (uint64_t s = 0; s < max_steps; ++s) {
            bool had_cmd = false;
            while (log_idx < inst.command_log.size() && inst.command_log[log_idx].tick == inst.local_tick) {
                ExecuteCommandOnInstance(inst, inst.command_log[log_idx].cmd, false);
                had_cmd = true;
                ++log_idx;
            }
            StepInstanceTick(inst, had_cmd, true);
        }
        ++inst.causal_revision;
    }

    void WorldServer::UpdateForesightInstances() {
        for (auto& kv : instances_) {
            if (!IsForesightBranch(kv.first.branch_id)) continue;
            WorldInstance& ghost = *(kv.second);
            auto src_it = instances_.find({ kv.first.timeline_id, GetForesightSourceBranch(kv.first.branch_id) });
            if (src_it == instances_.end()) continue;
            WorldInstance& src = *(src_it->second);
            const uint64_t target_ghost_tick = src.local_tick + kForesightLeadTicks;
            if (ghost.local_tick < src.local_tick || ghost.causal_revision != src.causal_revision) {
                ghost.ecs_world.CloneFrom(src.ecs_world);
                ghost.local_tick = src.local_tick; ghost.sim_time_sec = src.sim_time_sec;
                ghost.time_scale = src.time_scale; ghost.causal_revision = src.causal_revision;
                SyncPhysicsFromEcs(ghost);
                ghost.event_scheduler.ImportPendingEvents(src.event_scheduler.ExportPendingEvents(), src.event_scheduler.NextSequenceId());
            }
            const uint64_t steps = std::min<uint64_t>(target_ghost_tick - ghost.local_tick, 32ULL);
            for (uint64_t i = 0; i < steps; ++i) StepInstanceTick(ghost, false, true);
            RefreshInstanceSnapshot(ghost);
        }
    }
    void WorldServer::JumpInstanceToTick(WorldInstance& inst, uint64_t target_tick) {
        if (target_tick == inst.local_tick) return;
        if (target_tick > inst.local_tick) {
            const uint64_t steps = std::min< uint64_t>(target_tick - inst.local_tick, 2400ULL);
            for (uint64_t i = 0; i < steps; ++i) StepInstanceTick(inst, false, true);
            return;
        }
        ReplayFromTick(inst, target_tick, nullptr);
    }

    BranchID WorldServer::ForkInstanceBranch(WorldInstance& src, uint64_t base_tick) {
        if (base_tick < src.local_tick) JumpInstanceToTick(src, base_tick);
        BranchID max_branch = src.branch_id;
        for (const auto& kv : instances_) {
            if (!IsForesightBranch(kv.first.branch_id) && kv.first.timeline_id == src.timeline_id && kv.first.branch_id > max_branch) max_branch = kv.first.branch_id;
        }
        const BranchID new_bid = max_branch + 1U;
        auto forked = std::make_unique<WorldInstance>();
        forked->timeline_id = src.timeline_id; forked->branch_id = new_bid;
        forked->local_tick = src.local_tick; forked->sim_time_sec = src.sim_time_sec;
        forked->time_scale = src.time_scale; forked->paused = src.paused; forked->spawned_counter = src.spawned_counter;
        forked->ecs_world.CloneFrom(src.ecs_world); forked->physics_sim.Initialize(); SyncPhysicsFromEcs(*forked);
        forked->event_scheduler.ImportPendingEvents(src.event_scheduler.ExportPendingEvents(), src.event_scheduler.NextSequenceId());
        RecordKeyFrame(*forked); RefreshInstanceSnapshot(*forked);
        instances_.emplace(TimelineKey{ src.timeline_id, new_bid }, std::move(forked));
        if (Database* db = attached_db_.load(std::memory_order_acquire)) {
            db->InsertQuad("時空線#" + std::to_string(src.timeline_id) + "_分支" + std::to_string(src.branch_id), "世界線分歧",
                "時空線#" + std::to_string(src.timeline_id) + "_分支" + std::to_string(new_bid), "已知鏈", src.local_tick, "Copy-on-Write 派生");
        }
        return new_bid;
    }

    void WorldServer::ApplyCommand(const WorldCommand& cmd) {
        std::lock_guard<std::mutex> lock(pool_mutex_);
        if (cmd.type == CommandType::SetViewportWatch) {
            viewport_watches_[cmd.aux_id] = { cmd.aux_id, cmd.timeline_id, cmd.branch_id, cmd.target_tick, cmd.flag };
            GetOrCreateInstance(cmd.timeline_id, cmd.branch_id);
            return;
        }
        if (cmd.type == CommandType::EnableForesight) {
            const BranchID ghost_bid = MakeForesightBranchId(cmd.branch_id);
            if (cmd.flag) GetOrCreateInstance(cmd.timeline_id, ghost_bid); else instances_.erase({ cmd.timeline_id, ghost_bid });
            return;
        }
        WorldInstance* inst = GetOrCreateInstance(cmd.timeline_id, cmd.branch_id);
        if (!inst) return;
        if (cmd.target_tick > 0ULL && cmd.target_tick < inst->local_tick && IsHistoricalRewriteCommand(cmd.type)) {
            ReplayFromTick(*inst, cmd.target_tick, &cmd); RefreshInstanceSnapshot(*inst); return;
        }
        ExecuteCommandOnInstance(*inst, cmd, true);
        RefreshInstanceSnapshot(*inst);
    }
    void WorldServer::ExecuteCommandOnInstance(WorldInstance& inst, const WorldCommand& cmd, bool record_log) {
        if (cmd.type != CommandType::None && cmd.type != CommandType::SetViewportWatch) { inst.dirty = true; inst.last_dirty_tick = inst.local_tick; // auto-dirty
        }
        if (record_log && IsHistoricalRewriteCommand(cmd.type)) {
            RecordCommandLog(inst, cmd); inst.dirty = true; inst.last_dirty_tick = inst.local_tick;
        }
        switch (cmd.type) {
        case CommandType::None: case CommandType::SetViewportWatch: case CommandType::EnableForesight: break;
        case CommandType::SpawnCube: {
            std::string name = (cmd.text.at(0) != '\0') ? std::string(cmd.text.data()) : ("未命名動態方塊_" + std::to_string(inst.spawned_counter++));
            const uint32_t eid = inst.ecs_world.SpawnObject(name, cmd.vec3_a, cmd.vec3_b, cmd.vec3_c, cmd.color, cmd.target_entity_id);
            if ((cmd.state_flags & EntityStateFlags::StateStunned) != 0) inst.ecs_world.SetEntityStunned(eid, true);
            const std::array<float, 3> he{ cmd.vec3_c.at(0) * 0.5f, cmd.vec3_c.at(1) * 0.5f, cmd.vec3_c.at(2) * 0.5f };
            inst.physics_sim.RegisterBoxBody(eid, cmd.vec3_a, he, false);
            if (eid != 1U) LaunchEntityTrajectory(inst, eid, { cmd.vec3_a[0], cmd.vec3_a[1], cmd.vec3_a[2] }, { 0.0f, 0.0f, 0.0f }, he, 1); if (Database* db = attached_db_.load(std::memory_order_acquire)) { RefreshInstanceSnapshot(inst); char slot[64]; std::snprintf(slot, sizeof(slot), "world_T%u_B%u", inst.timeline_id, inst.branch_id); db->SaveWorldSnapshot(inst.cached_snapshot, slot); inst.dirty = false; inst.last_save_tick = inst.local_tick; }
            break;
        }
        case CommandType::SpawnCelestialBody: {
            std::string name = (cmd.text.at(0) != '\0') ? std::string(cmd.text.data()) : ("架空天體_" + std::to_string(inst.spawned_counter++));
            OrbitParams orb{}; orb.parent_entity_id = cmd.aux_id;
            orb.semi_major_axis = cmd.dvec4_a.at(0); orb.eccentricity = std::clamp(cmd.dvec4_a.at(1), 0.0, 0.95);
            orb.inclination_deg = cmd.dvec4_a.at(2); orb.raan_deg = cmd.dvec4_a.at(3);
            orb.arg_periapsis_deg = cmd.dvec4_b.at(0); orb.mean_anomaly_epoch_deg = cmd.dvec4_b.at(1);
            orb.orbital_period_sec = cmd.dvec4_b.at(2); orb.body_radius = std::max(0.2, cmd.dvec4_b.at(3));
            orb.rotation_period_sec = cmd.dvec4_c.at(0); orb.axial_tilt_deg = cmd.dvec4_c.at(1); orb.initial_rotation_deg = cmd.dvec4_c.at(2);
            CelestialBodyKind kind = static_cast<CelestialBodyKind>(cmd.enum_val);
            if (kind == CelestialBodyKind::None) kind = cmd.flag ? CelestialBodyKind::Moon : CelestialBodyKind::Planet;
            inst.ecs_world.SpawnCelestialBody(name, kind, orb.parent_entity_id, orb, cmd.color, cmd.target_entity_id);
            inst.ecs_world.StepTick(inst.local_tick, inst.sim_time_sec);
            break;
        }
        case CommandType::DestroyEntity: if (cmd.target_entity_id != kInvalidEntityId) { inst.ecs_world.DestroyEntity(cmd.target_entity_id); inst.physics_sim.RemoveBody(cmd.target_entity_id); if (Database* db = attached_db_.load(std::memory_order_acquire)) { RefreshInstanceSnapshot(inst); char slot[64]; std::snprintf(slot, sizeof(slot), "world_T%u_B%u", inst.timeline_id, inst.branch_id); db->SaveWorldSnapshot(inst.cached_snapshot, slot); inst.dirty = false; } } break;
        case CommandType::ClearScene: {
            inst.ecs_world.ClearAll(); inst.physics_sim.ResetWorld(); inst.event_scheduler.Clear();
            if (Database* db = attached_db_.load(std::memory_order_acquire)) {
                char slot[64]; std::snprintf(slot, sizeof(slot), "world_T%u_B%u", inst.timeline_id, inst.branch_id);
                db->WithConnection([&](sqlite3* conn) {
                    sqlite3_stmt* st = nullptr;
                    if (conn && sqlite3_prepare_v2(conn, "DELETE FROM world_snapshots_v2 WHERE slot_name = ?;", -1, &st, nullptr) == SQLITE_OK) {
                        sqlite3_bind_text(st, 1, slot, -1, SQLITE_TRANSIENT);
                        sqlite3_step(st); sqlite3_finalize(st);
                    }
                });
                inst.dirty = false;
            }
            break;
        }
        case CommandType::UpdateEntityTransform:
            if (cmd.target_entity_id != kInvalidEntityId) {
                const std::array<float, 3> s{ std::max(0.01f, cmd.vec3_c.at(0)), std::max(0.01f, cmd.vec3_c.at(1)), std::max(0.01f, cmd.vec3_c.at(2)) };
                if (inst.ecs_world.UpdateTransform(cmd.target_entity_id, cmd.vec3_a, cmd.vec3_b, s)) inst.physics_sim.SyncBodyTransform(cmd.target_entity_id, cmd.vec3_a);
            }
            break;
        case CommandType::UpdateEntityColor: if (cmd.target_entity_id != kInvalidEntityId) inst.ecs_world.UpdateColor(cmd.target_entity_id, cmd.color); break;
        case CommandType::UpdateEntityName: if (cmd.target_entity_id != kInvalidEntityId) inst.ecs_world.UpdateName(cmd.target_entity_id, cmd.text.data()); break;
        case CommandType::SetWorldScaleConfig: inst.ecs_world.SetScaleConfig({ cmd.dvec4_a.at(0), cmd.dvec4_a.at(1), static_cast<int>(cmd.dvec4_a.at(2)) }); break;
        case CommandType::SetEntityAnchor: if (cmd.target_entity_id != kInvalidEntityId) inst.ecs_world.SetEntityAnchor(cmd.target_entity_id, cmd.aux_id); break;
        case CommandType::SetServerPaused: inst.paused = cmd.flag; if (TimelineKey{ inst.timeline_id, inst.branch_id } == active_timeline_) paused_.store(inst.paused, std::memory_order_release); break;
        case CommandType::SetTimeScale: inst.time_scale = std::clamp(cmd.scalar, 0.1f, 50.0f); RescheduleActiveTrajectories(inst); break;
        case CommandType::StepSingleTick: StepInstanceTick(inst, true, true); break;
        case CommandType::TriggerAttackHitbox: {
            const float reach = (cmd.scalar > 0.1f) ? cmd.scalar : 4.5f;
            const std::array<float, 3> dir{ (cmd.vec3_c[0] != 0.0f || cmd.vec3_c[1] != 0.0f || cmd.vec3_c[2] != 0.0f) ? cmd.vec3_c[0] : 0.0f, cmd.vec3_c[1], (cmd.vec3_c[0] != 0.0f || cmd.vec3_c[1] != 0.0f || cmd.vec3_c[2] != 0.0f) ? cmd.vec3_c[2] : 1.0f };
            const std::array<float, 3> seg_end{ cmd.vec3_a[0] + dir[0] * reach, cmd.vec3_a[1] + dir[1] * reach, cmd.vec3_a[2] + dir[2] * reach };
            const auto hits = inst.physics_sim.QueryAttackObb(cmd.target_entity_id, cmd.vec3_a, seg_end, { 0.85f, 0.85f, reach * 0.5f }, cmd.vec3_b, 0.8f);
            inst.last_hit_count = static_cast<uint32_t>(hits.size());
            if (!hits.empty()) {
                auto pick_mat = [&](uint32_t eid) -> uint16_t {
                    const auto sl = inst.ecs_world.GetEntityAudioSlots(eid);
                    for (int k = 0; k < 4; ++k) {
                        if ((sl.active_mask & (1U << k)) != 0U && sl.preset_ids[k] > 0U) return sl.preset_ids[k];
                    }
                    return 0U;
                };
                AudioTriggerEvent ae{}; ae.source_entity_id = cmd.target_entity_id; ae.kind = AudioEventKind::ModalImpact;
                ae.preset_id = pick_mat(cmd.target_entity_id);
                ae.target_preset_id = pick_mat(hits.front().target_entity_id);
                ae.excitation_type = 1U; ae.material_or_timbre = 1; ae.frequency_hz = 280.0f;
                ae.amplitude = 0.75f; ae.duration_sec = 0.35f; ae.world_pos = cmd.vec3_a;
                inst.pending_audio_events.push_back(ae);
            }
            for (const auto& h : hits) {
                const uint32_t gen = inst.ecs_world.GetEntityGeneration(h.target_entity_id);
                if (gen != 0U) {
                    inst.ecs_world.SetEntityStunned(h.target_entity_id, true);
                    inst.event_scheduler.Schedule(inst.local_tick + std::max<uint64_t>(1ULL, static_cast<uint64_t>(h.hitstun_sec * kTickRateHz)), DiscreteEventType::EndStun, h.target_entity_id, gen);
                }
            }
            break;
        }
        case CommandType::JumpToTick: JumpInstanceToTick(inst, cmd.target_tick); break;
        case CommandType::ForkTimeline: active_timeline_ = { inst.timeline_id, ForkInstanceBranch(inst, (cmd.target_tick > 0ULL) ? cmd.target_tick : inst.local_tick) }; break;
        case CommandType::SwitchTimeline: GetOrCreateInstance(cmd.timeline_id, static_cast<BranchID>(cmd.aux_id)); active_timeline_ = { cmd.timeline_id, static_cast<BranchID>(cmd.aux_id) }; break;
        case CommandType::RequestSaveSnapshot: if (Database* db = attached_db_.load(std::memory_order_acquire)) { RefreshInstanceSnapshot(inst); db->SaveWorldSnapshot(inst.cached_snapshot, (cmd.text.at(0) != '\0') ? std::string(cmd.text.data()) : "default"); } break;
        case CommandType::RequestLoadSnapshot:
            if (Database* db = attached_db_.load(std::memory_order_acquire)) {
                struct DirectLoadSink final : ICommandSink {
                    WorldServer& srv; WorldInstance& target;
                    DirectLoadSink(WorldServer& s, WorldInstance& t) : srv(s), target(t) {}
                    bool SubmitCommand(const WorldCommand& c) noexcept override { WorldCommand cp = c; cp.timeline_id = target.timeline_id; cp.branch_id = target.branch_id; srv.ExecuteCommandOnInstance(target, cp, false); return true; }
                    WorldSnapshot GetLatestSnapshot() const override { return target.cached_snapshot; }
                    bool IsConnected() const noexcept override { return true; }
                    const char* GetBackendStatusText() const noexcept override { return ""; }
                } direct_sink(*this, inst);
                db->LoadWorldSnapshot(direct_sink, inst.local_tick, (cmd.text.at(0) != '\0') ? std::string(cmd.text.data()) : "default");
            }
            break;
        case CommandType::ApplyQuadRule:
        case CommandType::RemoveQuadRule: {
            std::string raw(cmd.text.data());
            const size_t p1 = raw.find('|'), p2 = (p1 != std::string::npos) ? raw.find('|', p1 + 1) : std::string::npos;
            if (p1 != std::string::npos && p2 != std::string::npos) {
                const bool ok = (cmd.type == CommandType::ApplyQuadRule)
                    ? inst.ecs_world.ApplyQuadRule(raw.substr(0, p1), raw.substr(p1 + 1, p2 - p1 - 1), raw.substr(p2 + 1))
                    : inst.ecs_world.RemoveQuadRule(raw.substr(0, p1), raw.substr(p1 + 1, p2 - p1 - 1), raw.substr(p2 + 1));
                const std::string s_str = raw.substr(0, p1), p_str = raw.substr(p1 + 1, p2 - p1 - 1), o_str = raw.substr(p2 + 1);
                if (cmd.type == CommandType::ApplyQuadRule && p_str == "PLAY_SCORE") {
                    float hz = 440.0f; try { hz = std::stof(o_str); } catch (...) {}
                    AudioTriggerEvent ae{}; ae.kind = AudioEventKind::ScoreNote; ae.material_or_timbre = 0; ae.frequency_hz = hz; ae.amplitude = 0.55f; ae.duration_sec = 0.45f;
                    inst.pending_audio_events.push_back(ae);
                }
                if (ok) {
                    if (cmd.type == CommandType::ApplyQuadRule) inst.reactive_graph.AddEdge(0, s_str, p_str, o_str, "因果網");
                    inst.reactive_graph.MarkDirty(s_str);
                    inst.ecs_world.StepTick(inst.local_tick, inst.sim_time_sec);
                }
            }
            break;
        }
case CommandType::StartBlankUniverse: {
            inst.ecs_world.SeedBlankUniverse();
            inst.physics_sim.ResetWorld();
            inst.event_scheduler.Clear();
            if (Database* db = attached_db_.load(std::memory_order_acquire)) {
                inst.ecs_world.SetEphemerisAnchors(db->QueryEphemerisAnchors());
                for (const auto& q : db->QueryAllQuads("全部")) {
                    if (q.predicate == "SPAWN_AT_TIME") inst.ecs_world.ApplyQuadRule(q.subject, q.predicate, q.object);
                }
            }
            inst.ecs_world.StepTick(inst.local_tick, inst.sim_time_sec);
            SyncPhysicsFromEcs(inst);
            break;
        }
        case CommandType::SetCosmicTime: {
            inst.ecs_world.SetJulianDay(cmd.dvec4_a.at(0));
            inst.ecs_world.StepTick(inst.local_tick, inst.sim_time_sec);
            SyncPhysicsFromEcs(inst);
            break;
        }
        case CommandType::SetLanguagePolicy: {
            const uint8_t code = std::min<uint8_t>(cmd.enum_val, 3U);
            latest_snapshot_.lang_policy.host_lang = static_cast<LangCode>(code);
            latest_snapshot_.lang_policy.lock_global_lang = cmd.flag;
            inst.cached_snapshot.lang_policy = latest_snapshot_.lang_policy;
            break;
        }
        case CommandType::AddEphemerisAnchor: {
            if (Database* db = attached_db_.load(std::memory_order_acquire); db && cmd.target_entity_id != kInvalidEntityId) {
                db->InsertEphemerisAnchor(
                    cmd.target_entity_id,
                    cmd.dvec4_a.at(0),
                    { cmd.dvec4_a.at(1), cmd.dvec4_a.at(2), cmd.dvec4_a.at(3) },
                    cmd.text.data()
                );
                inst.ecs_world.SetEphemerisAnchors(db->QueryEphemerisAnchors());
                inst.ecs_world.StepTick(inst.local_tick, inst.sim_time_sec);
            }
            break;
        }
        case CommandType::AdvanceStrategyTurn: {
            const double days = std::clamp(cmd.dvec4_a.at(0), 0.1, 36525.0);
            ++inst.strategy_turn;
            inst.ecs_world.SetJulianDay(inst.ecs_world.GetJulianDay() + days);
            inst.sim_time_sec += days * 86400.0;
            if (Database* db = attached_db_.load(std::memory_order_acquire)) {
                auto match_ccl = [&](const std::string& ccl) -> bool {
                    if (ccl.empty() || ccl == "000") return true;
                    const char ch = ccl[0];
                    if (ch == '3') return (inst.sim_layer_mask & SimLayerMask::LayerTerrain) != 0U;
                    if (ch == '5') return (inst.sim_layer_mask & (SimLayerMask::LayerPopulation | SimLayerMask::LayerPolity | SimLayerMask::LayerEconomy)) != 0U;
                    if (ch == '2') return (inst.sim_layer_mask & SimLayerMask::LayerReligion) != 0U;
                    if (ch == '8' || ch == '9') return (inst.sim_layer_mask & SimLayerMask::LayerCulture) != 0U;
                    return true;
                };
                for (const auto& q : db->QueryAllQuads("全部")) {
                    if (match_ccl(q.ccl_code)) inst.reactive_graph.MarkDirty(q.subject);
                }
            }
            if (inst.reactive_graph.HasDirtyNodes()) {
                inst.reactive_graph.PropagateWave(256, [&](const std::string& s, const ReactiveEdge& e, int) { inst.ecs_world.ApplyQuadRule(s, e.predicate, e.target_node); });
            }
            inst.ecs_world.StepTick(inst.local_tick, inst.sim_time_sec);
            SyncPhysicsFromEcs(inst);
            break;
        }
        case CommandType::SetCombatStats:
            if (cmd.target_entity_id != kInvalidEntityId) {
                CombatStats cs{}; cs.hp = std::max(1.0f, cmd.vec3_a.at(0)); cs.max_hp = cs.hp;
                cs.attack_damage = std::max(0.0f, cmd.vec3_a.at(1)); cs.armor_poise = std::max(0.0f, cmd.vec3_a.at(2));
                inst.ecs_world.SetEntityCombatStats(cmd.target_entity_id, cs, cmd.flag);
            }
            break;
        case CommandType::SetUnitIntent:
            if (cmd.target_entity_id != kInvalidEntityId) {
                UnitIntent ui{}; ui.target_pos = cmd.vec3_a; ui.target_entity_id = cmd.aux_id;
                ui.move_speed = (cmd.scalar > 0.1f) ? cmd.scalar : 4.5f; ui.action_mode = cmd.enum_val;
                inst.ecs_world.SetEntityUnitIntent(cmd.target_entity_id, ui);
            }
            break;
        case CommandType::SetPlayerPossessed:
            if (cmd.target_entity_id != kInvalidEntityId) inst.ecs_world.SetEntityPossessed(cmd.target_entity_id, cmd.flag);
            break;
        case CommandType::FireProjectile: {
            const uint32_t atk_gen = inst.ecs_world.GetEntityGeneration(cmd.target_entity_id);
            if (atk_gen != 0U) {
                constexpr uint64_t kSteps = 4ULL;
                ActiveProjectileTrack trk{};
                trk.shooter_id = cmd.target_entity_id;
                trk.shooter_gen = atk_gen;
                trk.spawn_tick = inst.local_tick;
                trk.end_tick = inst.local_tick + kSteps;
                trk.origin = cmd.vec3_a;
                trk.velocity = cmd.vec3_b;
                inst.active_projectiles.push_back(trk);
                for (uint64_t s = 0ULL; s < kSteps; ++s) {
                    const float ratio = 1.0f - (static_cast< float>(s) / static_cast< float>(kSteps));
                    inst.event_scheduler.Schedule(inst.local_tick + s + 1ULL, DiscreteEventType::CustomTrigger, cmd.target_entity_id, atk_gen, ratio, 1U);
                }
            }
            AudioTriggerEvent ae{}; ae.source_entity_id = cmd.target_entity_id; ae.kind = AudioEventKind::ModalImpact;
            ae.material_or_timbre = 2; ae.frequency_hz = 620.0f; ae.amplitude = 0.65f; ae.duration_sec = 0.18f; ae.world_pos = cmd.vec3_a;
            inst.pending_audio_events.push_back(ae);
            break;
        }
        case CommandType::SetShellTransparency:
            if (cmd.target_entity_id != kInvalidEntityId) inst.ecs_world.SetEntityShellTransparency(cmd.target_entity_id, cmd.scalar);
            break;
        case CommandType::SetAudioSlots:
            if (cmd.target_entity_id != kInvalidEntityId) {
                AudioSlotsComp sl{};
                for (size_t k = 0; k < 4; ++k) sl.preset_ids[k] = static_cast<uint16_t>(cmd.dvec4_a[k]);
                sl.active_mask = static_cast<uint8_t>(cmd.aux_id & 0xFFU);
                sl.channel_mask = static_cast<uint8_t>(cmd.aux_id >> 8);
                inst.ecs_world.SetEntityAudioSlots(cmd.target_entity_id, sl);
            }
            break;
        case CommandType::SetVisualSlots:
            if (cmd.target_entity_id != kInvalidEntityId) {
                VisualSlotsComp vs{};
                for (size_t k = 0; k < 4; ++k) vs.preset_ids[k] = static_cast<uint16_t>(cmd.dvec4_a[k]);
                vs.active_mask = static_cast<uint8_t>(cmd.aux_id & 0x0FU);
                inst.ecs_world.SetEntityVisualSlots(cmd.target_entity_id, vs);
            }
            break;
        case CommandType::SetMotionSlots:
            if (cmd.target_entity_id != kInvalidEntityId) {
                MotionSlotsComp ms{};
                for (size_t k = 0; k < 4; ++k) ms.preset_ids[k] = static_cast<uint16_t>(cmd.dvec4_a[k]);
                ms.active_mask = static_cast<uint8_t>(cmd.aux_id & 0x0FU);
                inst.ecs_world.SetEntityMotionSlots(cmd.target_entity_id, ms);
            }
            break;
        case CommandType::SetDeformParams:
            if (cmd.target_entity_id != kInvalidEntityId) {
                DeformParamsComp df{}; df.params = cmd.color;
                inst.ecs_world.SetEntityDeformParams(cmd.target_entity_id, df);
            }
            break;
        case CommandType::SetRuleSchedule:
            if (cmd.target_entity_id != kInvalidEntityId) {
                const uint32_t gen = inst.ecs_world.GetEntityGeneration(cmd.target_entity_id);
                if (gen != 0U) {
                    RuleScheduleComp rs{};
                    rs.rule_preset_id = static_cast<uint16_t>(cmd.aux_id & 0xFFFFU);
                    rs.phase_mode = static_cast<uint8_t>((cmd.aux_id >> 16) & 0xFFU);
                    rs.active = 1U;
                    rs.start_norm = std::clamp(cmd.vec3_a[0], 0.0f, 1.0f);
                    rs.trigger_norm = std::clamp(cmd.vec3_a[1], rs.start_norm, 1.0f);
                    rs.end_norm = std::clamp(cmd.vec3_a[2], rs.trigger_norm, 1.0f);
                    rs.duration_sec = std::clamp(cmd.scalar > 0.01f ? cmd.scalar : 1.0f, 0.05f, 300.0f);
                    inst.ecs_world.SetEntityRuleSchedule(cmd.target_entity_id, rs);
                    const double scale_hz = static_cast<double>(kTickRateHz) / std::max(0.1, static_cast<double>(inst.time_scale));
                    const uint64_t t_trig = std::max<uint64_t>(1ULL, static_cast<uint64_t>(std::llround(rs.trigger_norm * rs.duration_sec * scale_hz)));
                    const uint64_t t_end = std::max<uint64_t>(t_trig + 1ULL, static_cast<uint64_t>(std::llround(rs.end_norm * rs.duration_sec * scale_hz)));
                    inst.event_scheduler.Schedule(inst.local_tick + t_trig, DiscreteEventType::RulePhaseTrigger, cmd.target_entity_id, gen, 1.5f, 1U);
                    inst.event_scheduler.Schedule(inst.local_tick + t_end, DiscreteEventType::RulePhaseTrigger, cmd.target_entity_id, gen, 0.0f, 2U);
                }
            }
            break;
        case CommandType::SpawnTransientEvent: {
            std::string name = (cmd.text.at(0) != '\0') ? std::string(cmd.text.data()) : ("暫態事件_" + std::to_string(inst.spawned_counter++));
            const uint32_t eid = inst.ecs_world.SpawnObject(name, cmd.vec3_a, cmd.vec3_b, cmd.vec3_c, cmd.color, cmd.target_entity_id);
            const uint32_t gen = inst.ecs_world.GetEntityGeneration(eid);
            const float life_sec = std::clamp(cmd.scalar > 0.01f ? cmd.scalar : 1.0f, 0.0625f, 120.0f);
            const uint64_t life_ticks = std::max<uint64_t>(1ULL, static_cast<uint64_t>(std::ceil((life_sec * kTickRateHz) / std::max(0.1f, inst.time_scale))));
            if (gen != 0U) inst.event_scheduler.Schedule(inst.local_tick + life_ticks, DiscreteEventType::DestroyTransientEntity, eid, gen);
            break;
        }
        }
    }

    void WorldServer::RefreshInstanceSnapshot(WorldInstance& inst) {
        WorldSnapshot snap{};
        snap.timeline_id = inst.timeline_id; snap.branch_id = inst.branch_id; snap.tick = inst.local_tick;
snap.sim_time_sec = inst.sim_time_sec;
        snap.julian_day = inst.ecs_world.GetJulianDay();
        snap.cosmic_years_ago = inst.ecs_world.GetCosmicYearsAgo();
        snap.time_scale = inst.time_scale; snap.paused = inst.paused;
        snap.lang_policy = latest_snapshot_.lang_policy;
        snap.processed_commands = processed_commands_.load(std::memory_order_relaxed);
        snap.processed_events = inst.processed_events;
        snap.physics_body_count = static_cast<uint32_t>(inst.physics_sim.BodyCount());
        snap.last_hit_count = inst.last_hit_count; snap.causal_revision = inst.causal_revision;
        snap.scale_config = inst.ecs_world.GetScaleConfig();
        snap.render_layer_mask = inst.render_layer_mask;
        snap.sim_layer_mask = inst.sim_layer_mask;
        snap.strategy_turn = inst.strategy_turn;
        snap.audio_events = std::move(inst.pending_audio_events);
        inst.pending_audio_events.clear();
        inst.ecs_world.ExportSnapshots(snap.objects);
        inst.cached_snapshot = std::move(snap);
    }

    void WorldServer::ScheduleProjectileTrajectory(WorldInstance& inst, ActiveProjectileTrack& trk, uint64_t from_tick) {
        const uint64_t total_ticks = std::max<uint64_t>(1ULL, trk.end_tick - trk.spawn_tick);
        for (uint64_t tk = from_tick; tk < trk.end_tick; ++tk) {
            const uint64_t elapsed_ticks = tk - trk.spawn_tick;
            const float ratio = std::max(0.1f, 1.0f - static_cast<float>(elapsed_ticks) / static_cast<float>(total_ticks));
            const float t_mid = (static_cast<float>(elapsed_ticks) + 0.5f) / static_cast<float>(kTickRateHz);
            const std::array<float, 3> seg_center{ trk.origin[0] + trk.velocity[0] * t_mid, trk.origin[1] + trk.velocity[1] * t_mid, trk.origin[2] + trk.velocity[2] * t_mid };
            const auto hits = inst.physics_sim.QueryAttackHitbox(trk.shooter_id, seg_center, 0.65f * ratio + 0.15f, { 0.0f, 0.0f, 0.0f }, 0.35f * ratio, false);
            if (!hits.empty()) {
                const uint32_t tid = hits.front().target_entity_id;
                const uint32_t tgen = inst.ecs_world.GetEntityGeneration(tid);
                if (tgen != 0U) {
                    inst.event_scheduler.Schedule(tk + 1ULL, DiscreteEventType::CustomTrigger, tid, tgen, ratio, trk.shooter_id);
                    trk.end_tick = tk + 1ULL;
                }
                break;
            }
        }
    }

    void WorldServer::RecomputeActiveProjectiles(WorldInstance& inst) {
        for (auto& trk : inst.active_projectiles) {
            if (inst.local_tick < trk.end_tick) {
                trk.end_tick = trk.spawn_tick + 6ULL;
                ScheduleProjectileTrajectory(inst, trk, inst.local_tick);
            }
        }
    }

    void WorldServer::PublishActiveSnapshot() {
        std::lock_guard<std::mutex> lock(pool_mutex_);
        auto it = instances_.find(active_timeline_);
        if (it != instances_.end()) {
            RefreshInstanceSnapshot(*(it->second));
            latest_snapshot_ = it->second->cached_snapshot;
            current_tick_.store(it->second->local_tick, std::memory_order_release);
            paused_.store(it->second->paused, std::memory_order_release);
        }
    }
    void WorldServer::SaveAllDirtyWorlds(bool force_all) {
        Database* db = attached_db_.load(std::memory_order_acquire);
        if (!db) return;
        std::lock_guard< std::mutex> lock(pool_mutex_);
        for (auto& kv : instances_) {
            if (IsForesightBranch(kv.first.branch_id)) continue;
            WorldInstance& inst = *(kv.second);
            if (!force_all && !inst.dirty) continue;
            RefreshInstanceSnapshot(inst);
            char slot[64]; std::snprintf(slot, sizeof(slot), "world_T%u_B%u", inst.timeline_id, inst.branch_id);
            if (db->SaveWorldSnapshot(inst.cached_snapshot, slot)) {
                inst.dirty = false; inst.last_save_tick = inst.local_tick;
            }
        }
    }

    void WorldServer::LoadAllSavedWorlds() {
        Database* db = attached_db_.load(std::memory_order_acquire);
        if (!db) return;
        std::vector<std::string> slots;
        db->WithConnection([&](sqlite3* conn) {
            sqlite3_stmt* st = nullptr;
            if (conn && sqlite3_prepare_v2(conn, "SELECT DISTINCT slot_name FROM world_snapshots_v2 WHERE slot_name LIKE 'world_T%_B%';", -1, &st, nullptr) == SQLITE_OK) {
                while (sqlite3_step(st) == SQLITE_ROW) {
                    if (const auto* s = sqlite3_column_text(st, 0)) slots.emplace_back(reinterpret_cast<const char*>(s));
                }
                sqlite3_finalize(st);
            }
        });
        std::lock_guard<std::mutex> lock(pool_mutex_);
        bool has_lobby = false, has_any = false;
        TimelineKey first_key = active_timeline_;
        for (const auto& slot : slots) {
            TimelineID tid = 0U; BranchID bid = 0U;
            if (std::sscanf(slot.c_str(), "world_T%u_B%u", &tid, &bid) == 2 && !IsForesightBranch(bid)) {
                WorldInstance* inst = GetOrCreateInstance(tid, bid);
                if (!inst) continue;
                WorldSnapshot snap{}; snap.timeline_id = tid; snap.branch_id = bid;
                snap.scale_config = inst->ecs_world.GetScaleConfig(); snap.julian_day = inst->ecs_world.GetJulianDay();
                db->WithConnection([&](sqlite3* conn) {
                    sqlite3_stmt* st = nullptr;
                    const char* sql = "SELECT entity_id,name,body_kind,pos_x,pos_y,pos_z,rot_x,rot_y,rot_z,scl_x,scl_y,scl_z,col_r,col_g,col_b,col_a,orb_parent,orb_a,orb_e,orb_i,orb_raan,orb_argp,orb_m0,orb_period,orb_radius,orb_rot_period,orb_tilt,orb_init_rot,anchor_body,state_flags,saved_tick,saved_sim_time FROM world_snapshots_v2 WHERE slot_name=? ORDER BY entity_id ASC;";
                    if (conn && sqlite3_prepare_v2(conn, sql, -1, &st, nullptr) == SQLITE_OK) {
                        sqlite3_bind_text(st, 1, slot.c_str(), -1, SQLITE_TRANSIENT);
                        while (sqlite3_step(st) == SQLITE_ROW) {
                            ServerSceneObject o{};
                            o.entity_id = static_cast<uint32_t>(sqlite3_column_int64(st, 0));
                            const auto* nm = sqlite3_column_text(st, 1);
                            o.name = nm ? reinterpret_cast<const char*>(nm) : ("Entity_" + std::to_string(o.entity_id));
                            o.body_kind = static_cast<CelestialBodyKind>(sqlite3_column_int(st, 2));
                            o.position = { (float)sqlite3_column_double(st, 3), (float)sqlite3_column_double(st, 4), (float)sqlite3_column_double(st, 5) };
                            o.universe_pos = { sqlite3_column_double(st, 3), sqlite3_column_double(st, 4), sqlite3_column_double(st, 5) };
                            o.rotation = { (float)sqlite3_column_double(st, 6), (float)sqlite3_column_double(st, 7), (float)sqlite3_column_double(st, 8) };
                            o.scale = { (float)sqlite3_column_double(st, 9), (float)sqlite3_column_double(st, 10), (float)sqlite3_column_double(st, 11) };
                            o.color = { (float)sqlite3_column_double(st, 12), (float)sqlite3_column_double(st, 13), (float)sqlite3_column_double(st, 14), (float)sqlite3_column_double(st, 15) };
                            o.orbit.parent_entity_id = static_cast<uint32_t>(sqlite3_column_int64(st, 16));
                            o.orbit.semi_major_axis = sqlite3_column_double(st, 17); o.orbit.eccentricity = sqlite3_column_double(st, 18);
                            o.orbit.inclination_deg = sqlite3_column_double(st, 19); o.orbit.raan_deg = sqlite3_column_double(st, 20);
                            o.orbit.arg_periapsis_deg = sqlite3_column_double(st, 21); o.orbit.mean_anomaly_epoch_deg = sqlite3_column_double(st, 22);
                            o.orbit.orbital_period_sec = sqlite3_column_double(st, 23); o.orbit.body_radius = sqlite3_column_double(st, 24);
                            o.orbit.rotation_period_sec = sqlite3_column_double(st, 25); o.orbit.axial_tilt_deg = sqlite3_column_double(st, 26);
                            o.orbit.initial_rotation_deg = sqlite3_column_double(st, 27);
                            o.anchor_body_id = static_cast<uint32_t>(sqlite3_column_int64(st, 28));
                            o.state_flags = static_cast<uint8_t>(sqlite3_column_int(st, 29));
                            snap.tick = 0ULL;
                            snap.sim_time_sec = 0.0;
                            snap.objects.push_back(std::move(o));
                        }
                        sqlite3_finalize(st);
                    }
                });
                RestoreInstanceFromSnapshot(*inst, snap); RecordKeyFrame(*inst);
                inst->dirty = false; inst->last_save_tick = inst->local_tick;
                std::printf("[WorldServer] Loaded %s entities=%zu\n", slot.c_str(), inst->cached_snapshot.objects.size());
                if (!has_any) { first_key = { tid, bid }; has_any = true; }
                if (tid == 0U && bid == 0U) has_lobby = true;
            }
        }
        if (has_lobby) active_timeline_ = { 0U, 0U }; else if (has_any) active_timeline_ = first_key;
        if (auto it = instances_.find(active_timeline_); it != instances_.end()) {
            latest_snapshot_ = it->second->cached_snapshot;
            current_tick_.store(it->second->local_tick, std::memory_order_release);
        }
    }
} // namespace core
