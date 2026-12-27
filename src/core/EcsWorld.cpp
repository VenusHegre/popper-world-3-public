#include "core/EcsWorld.h"
#include "core/CelestialOrbitsSystem.h"
#include "core/CosmologicalTime.h"
#include "core/WorldSeeder.h"
#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <flecs.h>

namespace core {

    namespace {
        struct SpawnAtTimeRule {
            std::string entity_name;
            double trigger_years_ago = 0.0;
            bool is_celestial = true;
            double orbit_a = 0.0;
            double body_radius = 1.2;
            bool spawned = false;
        };
    } // namespace

    struct EcsWorld::Impl {
        flecs::world world{};
        flecs::query< const EntityIdentity, const OrbitParams> orbit_read_query{};
        flecs::query< const EntityIdentity, const OrbitParams, UniversePos, PlanetPos, SpatialAnchor, RotationQuat> orbit_write_query{};
        flecs::query< const EntityIdentity, UniversePos, PlanetPos, SpatialAnchor> surface_sync_query{};
        flecs::query< const EntityIdentity, const UniversePos, const PlanetPos, const RotationQuat, const ScaleComp, const ColorRGBA, const SpatialAnchor> snapshot_query{};
        flecs::query< const EntityIdentity, UniversePos, PlanetPos, const UnitIntent> ai_intent_query{};
        flecs::query< const EntityIdentity, UniversePos, PlanetPos, RotationQuat, const KinematicTrajectory> active_traj_query{};
        flecs::query< const EntityIdentity, const KinematicTrajectory> export_traj_query{};

        std::unordered_map< uint32_t, flecs::entity> id_to_entity{};
        std::unordered_map< uint32_t, std::string> entity_name_table{};
        std::unordered_map< uint32_t, uint32_t> generation_table{};
        std::unordered_map< uint32_t, uint32_t> traj_seq_table{};
        std::unordered_map< uint32_t, CelestialTransform> celestial_cache{};

        WorldScaleConfig scale_config{};
        double last_sim_time_sec = 0.0;
        double current_julian_day = CosmologicalTimeMapper::kJ2000JulianDay;
        std::unordered_map< uint32_t, std::vector< EphemerisAnchor>> ephemeris_anchors{};
        std::vector< SpawnAtTimeRule> genesis_rules{};
        uint32_t next_entity_id = 1U;

        Impl() {
            world.component< TagCelestialBody>(); world.component< TagSurfaceUnit>(); world.component< TagPhenomenon>();
            world.component< TagStunned>().add(flecs::Sparse); world.component< TagFrozen>().add(flecs::Sparse);
            world.component< TagSuperArmor>().add(flecs::Sparse); world.component< TagExhausted>().add(flecs::Sparse);
            world.component< TagPlayerPossessed>().add(flecs::Sparse); world.component< TagAllied>().add(flecs::Sparse);
            world.component< UniversePos>(); world.component< PlanetPos>(); world.component< SpatialAnchor>();
            world.component< RotationQuat>(); world.component< ScaleComp>(); world.component< ColorRGBA>();
            world.component< EntityIdentity>(); world.component< OrbitParams>(); world.component< KinematicTrajectory>().add(flecs::Sparse);
            world.component< AudioSlotsComp>(); world.component< VisualSlotsComp>(); world.component< MotionSlotsComp>(); world.component< DeformParamsComp>(); world.component< RuleScheduleComp>();

            orbit_read_query = world.query< const EntityIdentity, const OrbitParams>();
            orbit_write_query = world.query< const EntityIdentity, const OrbitParams, UniversePos, PlanetPos, SpatialAnchor, RotationQuat>();
            surface_sync_query = world.query< const EntityIdentity, UniversePos, PlanetPos, SpatialAnchor>();
            snapshot_query = world.query< const EntityIdentity, const UniversePos, const PlanetPos, const RotationQuat, const ScaleComp, const ColorRGBA, const SpatialAnchor>();
            ai_intent_query = world.query_builder< const EntityIdentity, UniversePos, PlanetPos, const UnitIntent>().without< TagPlayerPossessed>().without< TagStunned>().build();
            active_traj_query = world.query< const EntityIdentity, UniversePos, PlanetPos, RotationQuat, const KinematicTrajectory>();
            export_traj_query = world.query< const EntityIdentity, const KinematicTrajectory>();
        }

        uint32_t AllocateEntityId(uint32_t forced_id) noexcept {
            if (forced_id != kInvalidEntityId) { if (forced_id >= next_entity_id) next_entity_id = forced_id + 1U; return forced_id; }
            return next_entity_id++;
        }
        uint32_t BumpGeneration(uint32_t entity_id) noexcept {
            uint32_t& gen = generation_table[entity_id]; gen = (gen == 0U) ? 1U : (gen + 1U); return gen;
        }
    };

    EcsWorld::EcsWorld() : impl_(std::make_unique< Impl>()) { SeedDefaultWorld(); }
    EcsWorld::~EcsWorld() = default;

    void EcsWorld::SetScaleConfig(const WorldScaleConfig& cfg) noexcept {
        impl_-> scale_config.meters_per_unit = std::max(0.001, cfg.meters_per_unit);
        impl_-> scale_config.surface_switch_altitude = std::max(0.1, cfg.surface_switch_altitude);
        impl_-> scale_config.rebase_s2_level = std::clamp(cfg.rebase_s2_level, 1, 24);
    }
    const WorldScaleConfig& EcsWorld::GetScaleConfig() const noexcept { return impl_-> scale_config; }

    void EcsWorld::SeedConcreteLobby() { WorldSeeder::SeedConcreteLobby(*this); }
    void EcsWorld::SeedBlankUniverse() { impl_-> genesis_rules.clear(); WorldSeeder::SeedBlankUniverse(*this); }
    void EcsWorld::SeedDefaultWorld() { WorldSeeder::SeedDefaultWorld(*this); }

    void EcsWorld::SetJulianDay(double jd) noexcept { impl_-> current_julian_day = jd; }
    double EcsWorld::GetJulianDay() const noexcept { return impl_-> current_julian_day; }
    double EcsWorld::GetCosmicYearsAgo() const noexcept { return CosmologicalTimeMapper::JulianDayToYearsAgo(impl_-> current_julian_day); }

    void EcsWorld::SetEphemerisAnchors(const std::vector< EphemerisAnchor>& anchors) {
        impl_-> ephemeris_anchors.clear();
        for (const auto& a : anchors) impl_-> ephemeris_anchors[a.body_entity_id].push_back(a);
        for (auto& kv : impl_-> ephemeris_anchors) {
            std::sort(kv.second.begin(), kv.second.end(), [](const EphemerisAnchor& x, const EphemerisAnchor& y) { return x.julian_day < y.julian_day; });
        }
    }

    uint32_t EcsWorld::SpawnObject(const std::string& name, const std::array< float, 3>& pos, const std::array< float, 3>& rot_deg,
                                   const std::array< float, 3>& scale, const std::array< float, 4>& color, uint32_t forced_id, uint32_t anchor_id) {
        const uint32_t eid = impl_-> AllocateEntityId(forced_id);
        if (impl_-> id_to_entity.find(eid) != impl_-> id_to_entity.end()) DestroyEntity(eid);
        const uint32_t gen = impl_-> BumpGeneration(eid);
        flecs::entity e = impl_-> world.entity();

        UniversePos upos{ { static_cast< double>(pos[0]), static_cast< double>(pos[1]), static_cast< double>(pos[2]), 1.0 } };
        PlanetPos ppos{ { pos[0], pos[1], pos[2], 1.0f } };
        SpatialAnchor anchor{ CelestialOrbitsSystem::ComputeSpatialCellId(upos.xyzw[0], upos.xyzw[1], upos.xyzw[2], impl_-> scale_config.rebase_s2_level), anchor_id, static_cast< uint8_t>(anchor_id != kInvalidEntityId ? 1 : 0), {0,0,0} };
        RotationQuat rot{ {0,0,0,1}, rot_deg };
        ScaleComp scl{ scale, scale[0] };
        ColorRGBA col{ color };
        EntityIdentity ident{ eid, gen, eid, CelestialBodyKind::None, {0,0,0} };

        e.add< TagSurfaceUnit>().set< UniversePos>(upos).set< PlanetPos>(ppos).set< SpatialAnchor>(anchor).set< RotationQuat>(rot).set< ScaleComp>(scl).set< ColorRGBA>(col).set(ident);
        impl_-> id_to_entity.emplace(eid, e); impl_-> entity_name_table.emplace(eid, name); return eid;
    }

    uint32_t EcsWorld::SpawnCelestialBody(const std::string& name, CelestialBodyKind kind, uint32_t parent_id, const OrbitParams& orbit,
                                          const std::array< float, 4>& color, uint32_t forced_id) {
        const uint32_t eid = impl_-> AllocateEntityId(forced_id);
        if (impl_-> id_to_entity.find(eid) != impl_-> id_to_entity.end()) DestroyEntity(eid);
        const uint32_t gen = impl_-> BumpGeneration(eid);
        flecs::entity e = impl_-> world.entity();

        OrbitParams orb_copy = orbit; orb_copy.parent_entity_id = parent_id;
        const float df = static_cast< float>(std::max(0.2, orb_copy.body_radius * 2.0));
        ScaleComp scl{ { df, df, df }, df };
        EntityIdentity ident{ eid, gen, eid, kind, {0,0,0} };

        e.add< TagCelestialBody>().set< UniversePos>(UniversePos{}).set< PlanetPos>(PlanetPos{}).set< SpatialAnchor>(SpatialAnchor{})
            .set< RotationQuat>(RotationQuat{}).set< ScaleComp>(scl).set< ColorRGBA>(ColorRGBA{ color }).set(ident).set< OrbitParams>(orb_copy);
        impl_-> id_to_entity.emplace(eid, e); impl_-> entity_name_table.emplace(eid, name); return eid;
    }
    void EcsWorld::StepTick(uint64_t tick, double sim_time_sec) {
        (void)tick;
        const double dt_step = sim_time_sec - impl_-> last_sim_time_sec;
        impl_-> last_sim_time_sec = sim_time_sec;
        impl_-> current_julian_day += dt_step / 86400.0;

        const double years_ago = GetCosmicYearsAgo();
        for (auto& rule : impl_-> genesis_rules) {
            if (rule.spawned && years_ago > rule.trigger_years_ago * 1.0001 + 1.0) {
                rule.spawned = false; uint32_t rem = kInvalidEntityId;
                for (const auto& kv : impl_-> entity_name_table) if (kv.second == rule.entity_name) { rem = kv.first; break; }
                if (rem != kInvalidEntityId) DestroyEntity(rem);
            }
            if (!rule.spawned && years_ago <= rule.trigger_years_ago) {
                rule.spawned = true;
                if (rule.is_celestial) {
                    OrbitParams orb{}; uint32_t star_id = kInvalidEntityId;
                    impl_-> orbit_read_query.each([&](const EntityIdentity& id, const OrbitParams&) { if (star_id == kInvalidEntityId && id.body_kind == CelestialBodyKind::Star) star_id = id.entity_id; });
                    orb.parent_entity_id = star_id; orb.semi_major_axis = rule.orbit_a;
                    orb.orbital_period_sec = (rule.orbit_a > 0.1) ? (rule.orbit_a * 1.6) : 0.0; orb.body_radius = rule.body_radius;
                    SpawnCelestialBody(rule.entity_name, (star_id == kInvalidEntityId) ? CelestialBodyKind::Star : CelestialBodyKind::Planet, star_id, orb, { 0.45f, 0.78f, 0.98f, 1.0f });
                } else {
                    SpawnObject(rule.entity_name, { 0.0f, 1.0f, 0.0f }, { 0.0f, 0.0f, 0.0f }, { 1.0f, 1.0f, 1.0f }, { 0.95f, 0.85f, 0.40f, 1.0f });
                }
            }
        }
        impl_-> celestial_cache.clear();
        std::unordered_map< uint32_t, std::array< double, 3>> offsets; std::unordered_map< uint32_t, uint32_t> parents;
        impl_-> orbit_read_query.each([&](const EntityIdentity& id, const OrbitParams& orb) {
            offsets.emplace(id.entity_id, CelestialOrbitsSystem::EvaluateKeplerOffset(orb, sim_time_sec));
            parents.emplace(id.entity_id, orb.parent_entity_id);
        });

        impl_-> orbit_write_query.each([&](const EntityIdentity& id, const OrbitParams& orb, UniversePos& upos, PlanetPos& ppos, SpatialAnchor& anc, RotationQuat& rot) {
            std::array< double, 3> ssb{ 0.0, 0.0, 0.0 }; uint32_t cur = id.entity_id; int g = 0;
            while (cur != kInvalidEntityId && g < 8) {
                if (auto it = offsets.find(cur); it != offsets.end()) { ssb[0] += it-> second[0]; ssb[1] += it-> second[1]; ssb[2] += it-> second[2]; }
                auto pit = parents.find(cur); if (pit == parents.end()) break; cur = pit-> second; ++g;
            }
            double spin_deg = orb.initial_rotation_deg;
            if (std::abs(orb.rotation_period_sec) > 1e-6) spin_deg = std::fmod(spin_deg + (360.0 / orb.rotation_period_sec) * sim_time_sec, 360.0);
            rot.euler_deg = { 0.0f, static_cast< float>(spin_deg), static_cast< float>(orb.axial_tilt_deg) };

            const auto corr = CelestialOrbitsSystem::EvaluateAnchorCorrection(id.entity_id, impl_-> current_julian_day, impl_-> ephemeris_anchors);
            ssb[0] += corr[0]; ssb[1] += corr[1]; ssb[2] += corr[2];
            upos.xyzw = { ssb[0], ssb[1], ssb[2], 1.0 }; ppos.xyzw = { static_cast< float>(ssb[0]), static_cast< float>(ssb[1]), static_cast< float>(ssb[2]), 1.0f };
            anc.s2_cell_id = CelestialOrbitsSystem::ComputeSpatialCellId(ssb[0], ssb[1], ssb[2], impl_-> scale_config.rebase_s2_level);
            impl_-> celestial_cache.emplace(id.entity_id, CelestialTransform{ { ssb[0], ssb[1], ssb[2] }, orb.body_radius, spin_deg * CelestialOrbitsSystem::kDegToRad, orb.axial_tilt_deg * CelestialOrbitsSystem::kDegToRad });
        });

        const int s2_lvl = impl_-> scale_config.rebase_s2_level; const double sw_alt = impl_-> scale_config.surface_switch_altitude;
        impl_-> surface_sync_query.each([&](const EntityIdentity& id, UniversePos& upos, PlanetPos& ppos, SpatialAnchor& anc) {
            if (id.body_kind != CelestialBodyKind::None) return;
            if (anc.anchor_body_id == kInvalidEntityId) {
                anc.use_local_frame = 0; upos.xyzw = { static_cast< double>(ppos.xyzw[0]), static_cast< double>(ppos.xyzw[1]), static_cast< double>(ppos.xyzw[2]), 1.0 };
                anc.s2_cell_id = CelestialOrbitsSystem::ComputeSpatialCellId(upos.xyzw[0], upos.xyzw[1], upos.xyzw[2], s2_lvl); return;
            }
            auto bit = impl_-> celestial_cache.find(anc.anchor_body_id); if (bit == impl_-> celestial_cache.end()) return;
            const CelestialTransform& body = bit-> second; Vec3d rel{};
            if (anc.use_local_frame == 1) {
                const Vec3d oc = CelestialOrbitsSystem::ComputeCellSurfaceOrigin(anc.s2_cell_id, body.radius);
                rel = CelestialOrbitsSystem::RotateBodyToInertial({ oc.x + ppos.xyzw[0], oc.y + ppos.xyzw[1], oc.z + ppos.xyzw[2] }, body.spin_rad, body.tilt_rad);
                upos.xyzw = { body.ssb_pos.x + rel.x, body.ssb_pos.y + rel.y, body.ssb_pos.z + rel.z, 1.0 };
            } else { rel = { upos.xyzw[0] - body.ssb_pos.x, upos.xyzw[1] - body.ssb_pos.y, upos.xyzw[2] - body.ssb_pos.z }; }

            const double alt = std::sqrt(rel.x * rel.x + rel.y * rel.y + rel.z * rel.z) - body.radius;
            const Vec3d p_rot = CelestialOrbitsSystem::RotateInertialToBody(rel, body.spin_rad, body.tilt_rad);
            if (alt > sw_alt) {
                anc.use_local_frame = 0; anc.s2_cell_id = CelestialOrbitsSystem::ComputeSpatialCellId(p_rot.x, p_rot.y, p_rot.z, s2_lvl);
                ppos.xyzw = { static_cast< float>(rel.x), static_cast< float>(rel.y), static_cast< float>(rel.z), 1.0f };
            } else {
                anc.use_local_frame = 1; const uint64_t nc = CelestialOrbitsSystem::ComputeSpatialCellId(p_rot.x, p_rot.y, p_rot.z, s2_lvl); anc.s2_cell_id = nc;
                const Vec3d oc = CelestialOrbitsSystem::ComputeCellSurfaceOrigin(nc, body.radius);
                ppos.xyzw = { static_cast< float>(p_rot.x - oc.x), static_cast< float>(p_rot.y - oc.y), static_cast< float>(p_rot.z - oc.z), 1.0f };
            }
        });
        const float dt_ai = static_cast<float>(std::clamp(dt_step, 0.0, 0.25));
        impl_-> ai_intent_query.each([&](flecs::entity, const EntityIdentity& id, UniversePos& upos, PlanetPos& ppos, const UnitIntent& intent) {
            if (id.body_kind != CelestialBodyKind::None || intent.action_mode == 0) return;
            std::array<double, 3> goal{ intent.target_pos[0], intent.target_pos[1], intent.target_pos[2] };
            if (intent.action_mode == 2 && intent.target_entity_id != kInvalidEntityId) {
                if (auto tit = impl_-> id_to_entity.find(intent.target_entity_id); tit != impl_-> id_to_entity.end() && tit-> second.is_valid()) {
                    if (const auto* tu = tit-> second.try_get<UniversePos>()) goal = { tu-> xyzw[0], tu-> xyzw[1], tu-> xyzw[2] };
                }
            }
            const double dx = goal[0] - upos.xyzw[0], dy = goal[1] - upos.xyzw[1], dz = goal[2] - upos.xyzw[2];
            const double dist = std::sqrt(dx * dx + dy * dy + dz * dz);
            if (dist > 0.25) {
                const double step = std::min(dist, static_cast<double>(intent.move_speed * dt_ai));
                upos.xyzw[0] += (dx / dist) * step; upos.xyzw[1] += (dy / dist) * step; upos.xyzw[2] += (dz / dist) * step;
                ppos.xyzw[0] += static_cast<float>((dx / dist) * step);
                ppos.xyzw[1] += static_cast<float>((dy / dist) * step);
                ppos.xyzw[2] += static_cast<float>((dz / dist) * step);
            }
        });
        impl_-> active_traj_query.each([&](flecs::entity e, const EntityIdentity& id, UniversePos& upos, PlanetPos& ppos, RotationQuat& rot, const KinematicTrajectory& tr) {
            if (tr.motion_mode == 0) return;
            const double dur = std::max(1e-4, tr.end_time_sec - tr.start_time_sec);
            const double el = std::clamp(sim_time_sec - tr.start_time_sec, 0.0, dur);
            const double alpha = el / dur;
            double nx = tr.start_pos[0] + static_cast<double>(tr.velocity[0]) * el;
            double ny = tr.start_pos[1] + static_cast<double>(tr.velocity[1]) * el + 0.5 * static_cast<double>(tr.gravity_y) * el * el;
            double nz = tr.start_pos[2] + static_cast<double>(tr.velocity[2]) * el;
            if (el >= dur - 1e-6) {
                nx = tr.end_pos[0]; ny = tr.end_pos[1]; nz = tr.end_pos[2];
            } else if (tr.gravity_y < 0.0f && ny < tr.end_pos[1]) {
                ny = tr.end_pos[1];
            }
            upos.xyzw = { nx, ny, nz, 1.0 };
            ppos.xyzw = { static_cast<float>(nx), static_cast<float>(ny), static_cast<float>(nz), 1.0f };
            if (tr.motion_mode == 2 || tr.motion_mode == 3) {
                rot.euler_deg = {
                    static_cast<float>(std::fmod(tr.start_euler_deg[0] + tr.angular_vel_deg[0] * el, 360.0)),
                    static_cast<float>(std::fmod(tr.start_euler_deg[1] + tr.angular_vel_deg[1] * el, 360.0)),
                    static_cast<float>(std::fmod(tr.start_euler_deg[2] + tr.angular_vel_deg[2] * el, 360.0))
                };
            }
            if (alpha >= 1.0) e.remove<KinematicTrajectory>();
            (void)id;
        });
        impl_-> world.progress(1.0f / 16.0f);
    }
    bool EcsWorld::DestroyEntity(uint32_t eid) {
        if (eid == kInvalidEntityId) return false;
        auto it = impl_-> id_to_entity.find(eid); if (it == impl_-> id_to_entity.end()) return false;
        if (it-> second.is_valid()) it-> second.destruct();
        impl_-> id_to_entity.erase(it); impl_-> entity_name_table.erase(eid); impl_-> BumpGeneration(eid); return true;
    }
    void EcsWorld::ClearAll() {
        for (auto& kv : impl_-> id_to_entity) { if (kv.second.is_valid()) kv.second.destruct(); impl_-> BumpGeneration(kv.first); }
        impl_-> id_to_entity.clear(); impl_-> entity_name_table.clear(); impl_-> traj_seq_table.clear(); impl_-> celestial_cache.clear(); impl_-> next_entity_id = 1U;
    }
    bool EcsWorld::SetEntityAnchor(uint32_t eid, uint32_t aid) {
        auto it = impl_-> id_to_entity.find(eid); if (it == impl_-> id_to_entity.end() || !it-> second.is_valid()) return false;
        if (auto* a = it-> second.try_get_mut< SpatialAnchor>()) { a-> anchor_body_id = aid; a-> use_local_frame = (aid != kInvalidEntityId) ? 1 : 0; return true; }
        return false;
    }
    bool EcsWorld::UpdateTransform(uint32_t eid, const std::array< float, 3>& pos, const std::array< float, 3>& rot_deg, const std::array< float, 3>& scale) {
        auto it = impl_-> id_to_entity.find(eid); if (it == impl_-> id_to_entity.end() || !it-> second.is_valid()) return false;
        flecs::entity e = it-> second;
        if (auto* p = e.try_get_mut< PlanetPos>()) p-> xyzw = { pos[0], pos[1], pos[2], 1.0f };
        if (auto* u = e.try_get_mut< UniversePos>()) u-> xyzw = { static_cast< double>(pos[0]), static_cast< double>(pos[1]), static_cast< double>(pos[2]), 1.0 };
        if (auto* a = e.try_get_mut< SpatialAnchor>(); a && a-> anchor_body_id == kInvalidEntityId) a-> s2_cell_id = CelestialOrbitsSystem::ComputeSpatialCellId(pos[0], pos[1], pos[2], impl_-> scale_config.rebase_s2_level);
        if (auto* r = e.try_get_mut< RotationQuat>()) r-> euler_deg = rot_deg;
        if (auto* s = e.try_get_mut< ScaleComp>()) { s-> xyz = scale; s-> uniform_scale = scale[0]; }
        return true;
    }
    bool EcsWorld::UpdateColor(uint32_t eid, const std::array< float, 4>& c) {
        auto it = impl_-> id_to_entity.find(eid); if (it == impl_-> id_to_entity.end() || !it-> second.is_valid()) return false;
        if (auto* col = it-> second.try_get_mut< ColorRGBA>()) { col-> rgba = c; return true; } return false;
    }
    bool EcsWorld::UpdateName(uint32_t eid, const std::string& n) {
        if (impl_-> id_to_entity.find(eid) == impl_-> id_to_entity.end()) return false;
        impl_-> entity_name_table[eid] = n; return true;
    }
    bool EcsWorld::SyncPhysicsPose(uint32_t eid, const std::array< float, 3>& pos, bool stunned) {
        auto it = impl_-> id_to_entity.find(eid); if (it == impl_-> id_to_entity.end() || !it-> second.is_valid()) return false;
        flecs::entity e = it-> second;
        if (auto* p = e.try_get_mut< PlanetPos>()) p-> xyzw = { pos[0], pos[1], pos[2], 1.0f };
        const SpatialAnchor* anc = e.try_get< SpatialAnchor>();
        if (auto* u = e.try_get_mut< UniversePos>()) {
            if (anc && anc-> anchor_body_id != kInvalidEntityId && anc-> use_local_frame == 1) {
                if (auto bit = impl_-> celestial_cache.find(anc-> anchor_body_id); bit != impl_-> celestial_cache.end()) {
                    const Vec3d oc = CelestialOrbitsSystem::ComputeCellSurfaceOrigin(anc-> s2_cell_id, bit-> second.radius);
                    const Vec3d rel = CelestialOrbitsSystem::RotateBodyToInertial({ oc.x + pos[0], oc.y + pos[1], oc.z + pos[2] }, bit-> second.spin_rad, bit-> second.tilt_rad);
                    u-> xyzw = { bit-> second.ssb_pos.x + rel.x, bit-> second.ssb_pos.y + rel.y, bit-> second.ssb_pos.z + rel.z, 1.0 };
                }
            } else u-> xyzw = { static_cast< double>(pos[0]), static_cast< double>(pos[1]), static_cast< double>(pos[2]), 1.0 };
        }
        if (auto* a = e.try_get_mut< SpatialAnchor>(); a && a-> anchor_body_id == kInvalidEntityId) a-> s2_cell_id = CelestialOrbitsSystem::ComputeSpatialCellId(pos[0], pos[1], pos[2], impl_-> scale_config.rebase_s2_level);
        if (stunned) e.add< TagStunned>(); else e.remove< TagStunned>();
        return true;
    }
    bool EcsWorld::SetEntityCombatStats(uint32_t eid, const CombatStats& stats, bool enable_super_armor) {
        auto it = impl_-> id_to_entity.find(eid); if (it == impl_-> id_to_entity.end() || !it-> second.is_valid()) return false;
        it-> second.set<CombatStats>(stats);
        if (enable_super_armor) { it-> second.add<TagSuperArmor>(); it-> second.remove<TagExhausted>(); }
        else { it-> second.remove<TagSuperArmor>(); if (stats.armor_poise <= 0.0f) it-> second.add<TagExhausted>(); }
        return true;
    }
    bool EcsWorld::SetEntityUnitIntent(uint32_t eid, const UnitIntent& intent) {
        auto it = impl_-> id_to_entity.find(eid); if (it == impl_-> id_to_entity.end() || !it-> second.is_valid()) return false;
        it-> second.set<UnitIntent>(intent); return true;
    }
    bool EcsWorld::SetEntityPossessed(uint32_t eid, bool possessed) {
        auto it = impl_-> id_to_entity.find(eid); if (it == impl_-> id_to_entity.end() || !it-> second.is_valid()) return false;
        if (possessed) it-> second.add<TagPlayerPossessed>(); else it-> second.remove<TagPlayerPossessed>();
        return true;
    }
    bool EcsWorld::SetEntityShellTransparency(uint32_t eid, float transparency) {
        auto it = impl_-> id_to_entity.find(eid); if (it == impl_-> id_to_entity.end() || !it-> second.is_valid()) return false;
        ProceduralRigRef rig{}; if (const auto* cur = it-> second.try_get<ProceduralRigRef>()) rig = *cur;
        rig.shell_transparency = std::clamp(transparency, 0.0f, 1.0f);
        it-> second.set<ProceduralRigRef>(rig);
        if (auto* col = it-> second.try_get_mut<ColorRGBA>()) col-> rgba[3] = std::max(0.15f, 1.0f - rig.shell_transparency * 0.75f);
        return true;
    }
    bool EcsWorld::SetEntityAudioSlots(uint32_t eid, const AudioSlotsComp& slots) {
        auto it = impl_-> id_to_entity.find(eid); if (it == impl_-> id_to_entity.end() || !it-> second.is_valid()) return false;
        it-> second.set<AudioSlotsComp>(slots); return true;
    }
    AudioSlotsComp EcsWorld::GetEntityAudioSlots(uint32_t eid) const noexcept {
        auto it = impl_-> id_to_entity.find(eid); if (it == impl_-> id_to_entity.end() || !it-> second.is_valid()) return AudioSlotsComp{};
        if (const auto* s = it-> second.try_get<AudioSlotsComp>()) return *s;
        return AudioSlotsComp{};
    }
    bool EcsWorld::SetEntityVisualSlots(uint32_t eid, const VisualSlotsComp& slots) {
        auto it = impl_-> id_to_entity.find(eid); if (it == impl_-> id_to_entity.end() || !it-> second.is_valid()) return false;
        it-> second.set<VisualSlotsComp>(slots); return true;
    }
    VisualSlotsComp EcsWorld::GetEntityVisualSlots(uint32_t eid) const noexcept {
        auto it = impl_-> id_to_entity.find(eid); if (it == impl_-> id_to_entity.end() || !it-> second.is_valid()) return VisualSlotsComp{};
        if (const auto* s = it-> second.try_get<VisualSlotsComp>()) return *s;
        return VisualSlotsComp{};
    }
    bool EcsWorld::SetEntityMotionSlots(uint32_t eid, const MotionSlotsComp& slots) {
        auto it = impl_-> id_to_entity.find(eid); if (it == impl_-> id_to_entity.end() || !it-> second.is_valid()) return false;
        it-> second.set<MotionSlotsComp>(slots); return true;
    }
    MotionSlotsComp EcsWorld::GetEntityMotionSlots(uint32_t eid) const noexcept {
        auto it = impl_-> id_to_entity.find(eid); if (it == impl_-> id_to_entity.end() || !it-> second.is_valid()) return MotionSlotsComp{};
        if (const auto* s = it-> second.try_get<MotionSlotsComp>()) return *s;
        return MotionSlotsComp{};
    }
    bool EcsWorld::SetEntityDeformParams(uint32_t eid, const DeformParamsComp& deform) {
        auto it = impl_-> id_to_entity.find(eid); if (it == impl_-> id_to_entity.end() || !it-> second.is_valid()) return false;
        it-> second.set<DeformParamsComp>(deform); return true;
    }
    DeformParamsComp EcsWorld::GetEntityDeformParams(uint32_t eid) const noexcept {
        auto it = impl_-> id_to_entity.find(eid); if (it == impl_-> id_to_entity.end() || !it-> second.is_valid()) return DeformParamsComp{};
        if (const auto* d = it-> second.try_get<DeformParamsComp>()) return *d;
        return DeformParamsComp{};
    }
    bool EcsWorld::SetEntityRuleSchedule(uint32_t eid, const RuleScheduleComp& rule) {
        auto it = impl_-> id_to_entity.find(eid); if (it == impl_-> id_to_entity.end() || !it-> second.is_valid()) return false;
        it-> second.set<RuleScheduleComp>(rule); return true;
    }
    RuleScheduleComp EcsWorld::GetEntityRuleSchedule(uint32_t eid) const noexcept {
        auto it = impl_-> id_to_entity.find(eid); if (it == impl_-> id_to_entity.end() || !it-> second.is_valid()) return RuleScheduleComp{};
        if (const auto* r = it-> second.try_get<RuleScheduleComp>()) return *r;
        return RuleScheduleComp{};
    }
    uint32_t EcsWorld::SetEntityTrajectory(uint32_t eid, const KinematicTrajectory& traj) {
        auto it = impl_-> id_to_entity.find(eid);
        if (it == impl_-> id_to_entity.end() || !it-> second.is_valid()) return 0U;
        uint32_t& seq = impl_-> traj_seq_table[eid];
        seq = (seq == 0U) ? 1U : (seq + 1U);
        KinematicTrajectory copy = traj;
        copy.trajectory_seq = seq;
        if (const auto* r = it-> second.try_get<RotationQuat>()) copy.start_euler_deg = r-> euler_deg;
        it-> second.set<KinematicTrajectory>(copy);
        return seq;
    }
    bool EcsWorld::FinishEntityTrajectory(uint32_t eid, uint32_t expected_seq, std::array<float, 3>& out_final_pos) {
        auto it = impl_-> id_to_entity.find(eid);
        if (it == impl_-> id_to_entity.end() || !it-> second.is_valid()) return false;
        const auto sit = impl_-> traj_seq_table.find(eid);
        if (sit == impl_-> traj_seq_table.end() || sit-> second != expected_seq) return false;
        const auto* tr = it-> second.try_get<KinematicTrajectory>();
        std::array<double, 3> fin{ 0.0, 0.0, 0.0 };
        if (tr) {
            fin = tr-> end_pos;
            if (auto* r = it-> second.try_get_mut<RotationQuat>()) {
                const double dur = std::max(0.0, tr-> end_time_sec - tr-> start_time_sec);
                r-> euler_deg = {
                    static_cast<float>(std::fmod(tr-> start_euler_deg[0] + tr-> angular_vel_deg[0] * dur, 360.0)),
                    static_cast<float>(std::fmod(tr-> start_euler_deg[1] + tr-> angular_vel_deg[1] * dur, 360.0)),
                    static_cast<float>(std::fmod(tr-> start_euler_deg[2] + tr-> angular_vel_deg[2] * dur, 360.0))
                };
            }
            it-> second.remove<KinematicTrajectory>();
        } else if (const auto* u = it-> second.try_get<UniversePos>()) {
            fin = { u-> xyzw[0], u-> xyzw[1], u-> xyzw[2] };
        }
        if (auto* u = it-> second.try_get_mut<UniversePos>()) u-> xyzw = { fin[0], fin[1], fin[2], 1.0 };
        if (auto* p = it-> second.try_get_mut<PlanetPos>()) p-> xyzw = { static_cast<float>(fin[0]), static_cast<float>(fin[1]), static_cast<float>(fin[2]), 1.0f };
        out_final_pos = { static_cast<float>(fin[0]), static_cast<float>(fin[1]), static_cast<float>(fin[2]) };
        return true;
    }
    bool EcsWorld::HasActiveTrajectories() const noexcept {
        bool any = false;
        impl_-> export_traj_query.each([&](const EntityIdentity&, const KinematicTrajectory& tr) { if (tr.motion_mode != 0) any = true; });
        return any;
    }
    std::vector<std::pair<uint32_t, KinematicTrajectory>> EcsWorld::ExportActiveTrajectories() const {
        std::vector<std::pair<uint32_t, KinematicTrajectory>> out;
        impl_-> export_traj_query.each([&](const EntityIdentity& id, const KinematicTrajectory& tr) {
            if (tr.motion_mode != 0) out.emplace_back(id.entity_id, tr);
        });
        return out;
    }
    void EcsWorld::SetEntityStunned(uint32_t eid, bool s) {
        auto it = impl_-> id_to_entity.find(eid); if (it == impl_-> id_to_entity.end() || !it-> second.is_valid()) return;
        if (s) it-> second.add< TagStunned>(); else it-> second.remove< TagStunned>();
    }
    uint32_t EcsWorld::GetEntityGeneration(uint32_t eid) const noexcept { auto it = impl_-> generation_table.find(eid); return (it != impl_-> generation_table.end()) ? it-> second : 0U; }
    size_t EcsWorld::EntityCount() const noexcept { return impl_-> id_to_entity.size(); }

    void EcsWorld::ExportSnapshots(std::vector< ServerSceneObject>& out) const {
        out.clear(); out.reserve(impl_-> id_to_entity.size());
        impl_-> snapshot_query.each([&](flecs::entity e, const EntityIdentity& id, const UniversePos& u, const PlanetPos& p, const RotationQuat& r, const ScaleComp& s, const ColorRGBA& c, const SpatialAnchor& a) {
            ServerSceneObject sn{}; sn.entity_id = id.entity_id; sn.generation = id.generation;
            auto nit = impl_-> entity_name_table.find(id.entity_id); sn.name = (nit != impl_-> entity_name_table.end()) ? nit-> second : ("Entity_" + std::to_string(id.entity_id));
            sn.universe_pos = { u.xyzw[0], u.xyzw[1], u.xyzw[2] }; sn.position = { p.xyzw[0], p.xyzw[1], p.xyzw[2] }; sn.rotation = { r.euler_deg[0], r.euler_deg[1], r.euler_deg[2] };
            sn.scale = { s.xyz[0], s.xyz[1], s.xyz[2] }; sn.color = c.rgba; sn.anchor_body_id = a.anchor_body_id; sn.s2_cell_id = a.s2_cell_id; sn.use_local_frame = a.use_local_frame;
            uint8_t fl = EntityStateFlags::StateActive;
            if (e.has< TagCelestialBody>()) fl |= EntityStateFlags::StateCelestial;
            if (e.has< TagSurfaceUnit>()) fl |= EntityStateFlags::StateSurface;
            if (e.has< TagStunned>()) fl |= EntityStateFlags::StateStunned;
            if (e.has< TagFrozen>()) fl |= EntityStateFlags::StateFrozen;
            sn.state_flags = fl; sn.body_kind = id.body_kind;
            if (const auto* orb = e.try_get< OrbitParams>()) sn.orbit = *orb; else sn.orbit.body_radius = 0.5;
            if (const auto* vs = e.try_get< VisualSlotsComp>()) {
                sn.visual_preset_ids = vs-> preset_ids; sn.visual_active_mask = vs-> active_mask;
            }
            if (const auto* ms = e.try_get< MotionSlotsComp>()) {
                sn.motion_preset_ids = ms-> preset_ids; sn.motion_active_mask = ms-> active_mask;
            }
            if (const auto* df = e.try_get< DeformParamsComp>()) {
                sn.deform_params = df-> params;
            }
            out.push_back(std::move(sn));
        });
        std::sort(out.begin(), out.end(), [](const ServerSceneObject& a, const ServerSceneObject& b) { return a.entity_id < b.entity_id; });
    }

    void EcsWorld::RestoreFromSnapshot(const WorldSnapshot& snap) {
        ClearAll(); SetScaleConfig(snap.scale_config); SetJulianDay(snap.julian_day);
        for (const auto& o : snap.objects) {
            uint32_t eid = (o.body_kind == CelestialBodyKind::None)
                ? SpawnObject(o.name, { o.position.x, o.position.y, o.position.z }, { o.rotation.x, o.rotation.y, o.rotation.z }, { o.scale.x, o.scale.y, o.scale.z }, o.color, o.entity_id, o.anchor_body_id)
                : SpawnCelestialBody(o.name, o.body_kind, o.orbit.parent_entity_id, o.orbit, o.color, o.entity_id);
            if (auto it = impl_-> id_to_entity.find(eid); it != impl_-> id_to_entity.end() && it-> second.is_valid()) {
                flecs::entity e = it-> second; impl_-> generation_table[eid] = o.generation;
                if (auto* id = e.try_get_mut< EntityIdentity>()) id-> generation = o.generation;
                if (auto* u = e.try_get_mut< UniversePos>()) u-> xyzw = { o.universe_pos[0], o.universe_pos[1], o.universe_pos[2], 1.0 };
                if (auto* p = e.try_get_mut< PlanetPos>()) p-> xyzw = { o.position.x, o.position.y, o.position.z, 1.0f };
                if (auto* a = e.try_get_mut< SpatialAnchor>()) { a-> anchor_body_id = o.anchor_body_id; a-> s2_cell_id = o.s2_cell_id; a-> use_local_frame = o.use_local_frame; }
                if ((o.state_flags & EntityStateFlags::StateStunned) != 0) e.add< TagStunned>();
                if ((o.state_flags & EntityStateFlags::StateFrozen) != 0) e.add< TagFrozen>();
            }
        }
    }

    void EcsWorld::CloneFrom(const EcsWorld& src) { if (this == &src) return; WorldSnapshot t{}; t.scale_config = src.GetScaleConfig(); src.ExportSnapshots(t.objects); RestoreFromSnapshot(t); }
    namespace {
        uint32_t ResolveTok(const std::string& tok, const std::unordered_map< uint32_t, flecs::entity>& im, const std::unordered_map< uint32_t, std::string>& nm) {
            if (tok.empty()) return kInvalidEntityId;
            size_t pos = (tok[0] == '#') ? 1 : 0; bool dig = (pos < tok.size());
            for (size_t i = pos; i < tok.size(); ++i) if (tok[i] < '0' || tok[i] > '9') { dig = false; break; }
            if (dig) { uint32_t id = static_cast< uint32_t>(std::stoul(tok.substr(pos))); if (im.find(id) != im.end()) return id; }
            for (const auto& kv : nm) if (kv.second == tok && im.find(kv.first) != im.end()) return kv.first;
            return kInvalidEntityId;
        }
        bool ParseFloats(const std::string& s, float* out, int n) {
            int c = 0; size_t st = 0;
            while (st <= s.size() && c < n) {
                size_t cm = s.find(',', st); std::string p = (cm == std::string::npos) ? s.substr(st) : s.substr(st, cm - st);
                try { out[c] = std::stof(p); } catch (...) { return false; }
                ++c; if (cm == std::string::npos) break; st = cm + 1;
            }
            return c == n;
        }
    } // namespace

    bool EcsWorld::RemoveQuadRule(const std::string& s, const std::string& p, const std::string& o) {
        (void)o; const uint32_t sid = ResolveTok(s, impl_-> id_to_entity, impl_-> entity_name_table);
        if (sid == kInvalidEntityId) return false; flecs::entity e = impl_-> id_to_entity.at(sid); if (!e.is_valid()) return false;
        if (p == "ORBITS") { if (auto* orb = e.try_get_mut< OrbitParams>()) orb-> parent_entity_id = kInvalidEntityId; return true; }
        if (p == "ALLY_OF") { e.remove< TagAllied>(); return true; }
        if (p == "ANCHORED_TO") return SetEntityAnchor(sid, kInvalidEntityId);
        if (p == "SET_COLOR") return UpdateColor(sid, { 1.0f, 1.0f, 1.0f, 1.0f });
        if (p == "SET_SCALE") { if (auto* sc = e.try_get_mut< ScaleComp>()) { sc-> xyz = { 1.0f, 1.0f, 1.0f }; sc-> uniform_scale = 1.0f; return true; } }
        return false;
    }

    bool EcsWorld::ApplyQuadRule(const std::string& s, const std::string& p, const std::string& o) {
        if (p == "SPAWN_AT_TIME" && !s.empty()) {
            SpawnAtTimeRule r{}; r.entity_name = s; float prm[4]{ 0.0f, 1.0f, 18.0f, 1.5f };
            if (ParseFloats(o, prm, 4)) { r.trigger_years_ago = prm[0]; r.is_celestial = (prm[1] > 0.5f); r.orbit_a = prm[2]; r.body_radius = std::max(0.2, static_cast< double>(prm[3])); }
            else { try { r.trigger_years_ago = std::stod(o); } catch (...) { return false; } }
            impl_-> genesis_rules.push_back(std::move(r)); return true;
        }
        const uint32_t sid = ResolveTok(s, impl_-> id_to_entity, impl_-> entity_name_table);
        if (sid == kInvalidEntityId) return false; flecs::entity e = impl_-> id_to_entity.at(sid); if (!e.is_valid()) return false;
        if (p == "ORBITS") { const uint32_t oid = ResolveTok(o, impl_-> id_to_entity, impl_-> entity_name_table); if (oid == kInvalidEntityId || oid == sid) return false; if (auto* orb = e.try_get_mut< OrbitParams>()) { orb-> parent_entity_id = oid; return true; } return false; }
        if (p == "ALLY_OF") { const uint32_t oid = ResolveTok(o, impl_-> id_to_entity, impl_-> entity_name_table); if (oid == kInvalidEntityId || oid == sid) return false; e.add< TagAllied>(); return true; }
        if (p == "ANCHORED_TO") { const uint32_t oid = ResolveTok(o, impl_-> id_to_entity, impl_-> entity_name_table); if (oid == kInvalidEntityId || oid == sid) return false; return SetEntityAnchor(sid, oid); }
        if (p == "SET_COLOR") { float rgba[4]{ 1,1,1,1 }; return ParseFloats(o, rgba, 4) && UpdateColor(sid, { rgba[0], rgba[1], rgba[2], rgba[3] }); }
        if (p == "SET_SCALE") { float xyz[3]{ 1,1,1 }; if (!ParseFloats(o, xyz, 3)) return false; if (auto* sc = e.try_get_mut< ScaleComp>()) { sc-> xyz = { std::max(0.05f, xyz[0]), std::max(0.05f, xyz[1]), std::max(0.05f, xyz[2]) }; sc-> uniform_scale = sc-> xyz[0]; return true; } }
        return false;
    }
} // namespace core