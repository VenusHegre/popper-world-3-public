#include "sim/PhysicsSim.h"

#include <Jolt/Jolt.h>
#include <Jolt/RegisterTypes.h>
#include <Jolt/Core/Factory.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Core/JobSystemThreadPool.h>
#include <Jolt/Physics/PhysicsSettings.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/Collision/Shape/CylinderShape.h>
#include <Jolt/Physics/Collision/CollideShape.h>
#include <Jolt/Physics/Collision/CollisionCollectorImpl.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Body/BodyActivationListener.h>

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <iostream>
#include <mutex>
#include <thread>
#include <unordered_map>

JPH_SUPPRESS_WARNINGS

namespace sim {

    namespace {
        namespace Layers {
            static constexpr JPH::ObjectLayer NON_MOVING = 0;
            static constexpr JPH::ObjectLayer MOVING = 1;
            static constexpr JPH::ObjectLayer NUM_LAYERS = 2;
        }

        namespace BroadPhaseLayers {
            static constexpr JPH::BroadPhaseLayer NON_MOVING(0);
            static constexpr JPH::BroadPhaseLayer MOVING(1);
            static constexpr JPH::uint NUM_LAYERS(2);
        }

        class BPLayerInterfaceImpl final : public JPH::BroadPhaseLayerInterface {
        public:
            BPLayerInterfaceImpl() {
                object_to_broad_phase_.at(Layers::NON_MOVING) = BroadPhaseLayers::NON_MOVING;
                object_to_broad_phase_.at(Layers::MOVING) = BroadPhaseLayers::MOVING;
            }

            JPH::uint GetNumBroadPhaseLayers() const override {
                return BroadPhaseLayers::NUM_LAYERS;
            }

            JPH::BroadPhaseLayer GetBroadPhaseLayer(JPH::ObjectLayer inLayer) const override {
                return object_to_broad_phase_.at(static_cast<size_t>(inLayer));
            }

#if defined(JPH_EXTERNAL_PROFILE) || defined(JPH_PROFILE_ENABLED)
            const char* GetBroadPhaseLayerName(JPH::BroadPhaseLayer inLayer) const override {
                switch (static_cast<JPH::BroadPhaseLayer::Type>(inLayer)) {
                case 0: return "NON_MOVING";
                case 1: return "MOVING";
                default: return "INVALID";
                }
            }
#endif

        private:
            std::array<JPH::BroadPhaseLayer, Layers::NUM_LAYERS> object_to_broad_phase_{};
        };

        class ObjectVsBroadPhaseLayerFilterImpl final : public JPH::ObjectVsBroadPhaseLayerFilter {
        public:
            bool ShouldCollide(JPH::ObjectLayer inLayer1, JPH::BroadPhaseLayer inLayer2) const override {
                switch (inLayer1) {
                case Layers::NON_MOVING:
                    return inLayer2 == BroadPhaseLayers::MOVING;
                case Layers::MOVING:
                    return true;
                default:
                    return false;
                }
            }
        };

        class ObjectLayerPairFilterImpl final : public JPH::ObjectLayerPairFilter {
        public:
            bool ShouldCollide(JPH::ObjectLayer inObject1, JPH::ObjectLayer inObject2) const override {
                switch (inObject1) {
                case Layers::NON_MOVING:
                    return inObject2 == Layers::MOVING;
                case Layers::MOVING:
                    return true;
                default:
                    return false;
                }
            }
        };

        void JoltTraceImpl(const char* inFMT, ...) {
            va_list list;
            va_start(list, inFMT);
            char buffer[512];
            vsnprintf(buffer, sizeof(buffer), inFMT, list);
            va_end(list);
            std::cout << "[Jolt] " << buffer << std::endl;
        }

        std::mutex g_jolt_global_mutex;
        int g_jolt_ref_count = 0;

        void AcquireJoltGlobals() {
            std::lock_guard<std::mutex> lock(g_jolt_global_mutex);
            if (g_jolt_ref_count == 0) {
                JPH::RegisterDefaultAllocator();
                JPH::Trace = JoltTraceImpl;
                JPH::Factory::sInstance = new JPH::Factory();
                JPH::RegisterTypes();
            }
            ++g_jolt_ref_count;
        }

        void ReleaseJoltGlobals() {
            std::lock_guard<std::mutex> lock(g_jolt_global_mutex);
            if (g_jolt_ref_count > 0) {
                --g_jolt_ref_count;
                if (g_jolt_ref_count == 0) {
                    JPH::UnregisterTypes();
                    delete JPH::Factory::sInstance;
                    JPH::Factory::sInstance = nullptr;
                }
            }
        }
    } // namespace

    struct PhysicsSim::Impl {
        bool initialized = false;
        std::unique_ptr<JPH::TempAllocatorImpl> temp_allocator;
        std::unique_ptr<JPH::JobSystemThreadPool> job_system;
        BPLayerInterfaceImpl bp_layer_interface{};
        ObjectVsBroadPhaseLayerFilterImpl obj_vs_bp_filter{};
        ObjectLayerPairFilterImpl obj_pair_filter{};
        std::unique_ptr<JPH::PhysicsSystem> physics_system;

        JPH::BodyID floor_body_id{};
        std::unordered_map<uint32_t, JPH::BodyID> entity_to_body;
        std::unordered_map<uint32_t, uint32_t> body_raw_to_entity;
        std::unordered_map<uint32_t, bool> entity_is_dynamic;
    };

    PhysicsSim::PhysicsSim() : impl_(std::make_unique<Impl>()) {}

    PhysicsSim::~PhysicsSim() {
        Shutdown();
    }

    bool PhysicsSim::Initialize() {
        if (impl_->initialized) {
            return true;
        }

        AcquireJoltGlobals();

        impl_->temp_allocator = std::make_unique<JPH::TempAllocatorImpl>(4 * 1024 * 1024);
        const uint32_t num_threads = std::max(1u, std::min(4u, std::thread::hardware_concurrency() > 1 ? std::thread::hardware_concurrency() - 1 : 1u));
        impl_->job_system = std::make_unique<JPH::JobSystemThreadPool>(JPH::cMaxPhysicsJobs, JPH::cMaxPhysicsBarriers, static_cast<int>(num_threads));

        constexpr JPH::uint cMaxBodies = 4096;
        constexpr JPH::uint cNumBodyMutexes = 0;
        constexpr JPH::uint cMaxBodyPairs = 4096;
        constexpr JPH::uint cMaxContactConstraints = 2048;

        impl_->physics_system = std::make_unique<JPH::PhysicsSystem>();
        impl_->physics_system->Init(
            cMaxBodies,
            cNumBodyMutexes,
            cMaxBodyPairs,
            cMaxContactConstraints,
            impl_->bp_layer_interface,
            impl_->obj_vs_bp_filter,
            impl_->obj_pair_filter
        );
        impl_->physics_system->SetGravity(JPH::Vec3(0.0f, -9.81f, 0.0f));

        impl_->initialized = true;
        ResetWorld();
        return true;
    }

    void PhysicsSim::Shutdown() {
        if (!impl_->initialized) {
            return;
        }

        if (impl_->physics_system) {
            JPH::BodyInterface& bi = impl_->physics_system->GetBodyInterface();
            for (const auto& kv : impl_->entity_to_body) {
                if (!kv.second.IsInvalid()) {
                    bi.RemoveBody(kv.second);
                    bi.DestroyBody(kv.second);
                }
            }
            if (!impl_->floor_body_id.IsInvalid()) {
                bi.RemoveBody(impl_->floor_body_id);
                bi.DestroyBody(impl_->floor_body_id);
                impl_->floor_body_id = JPH::BodyID();
            }
        }

        impl_->entity_to_body.clear();
        impl_->body_raw_to_entity.clear();
        impl_->entity_is_dynamic.clear();
        impl_->physics_system.reset();
        impl_->job_system.reset();
        impl_->temp_allocator.reset();
        impl_->initialized = false;

        ReleaseJoltGlobals();
    }

    void PhysicsSim::ResetWorld() {
        if (!impl_->initialized || !impl_->physics_system) {
            return;
        }

        JPH::BodyInterface& bi = impl_->physics_system->GetBodyInterface();
        for (const auto& kv : impl_->entity_to_body) {
            if (!kv.second.IsInvalid()) {
                bi.RemoveBody(kv.second);
                bi.DestroyBody(kv.second);
            }
        }
        impl_->entity_to_body.clear();
        impl_->body_raw_to_entity.clear();
        impl_->entity_is_dynamic.clear();

        if (!impl_->floor_body_id.IsInvalid()) {
            bi.RemoveBody(impl_->floor_body_id);
            bi.DestroyBody(impl_->floor_body_id);
            impl_->floor_body_id = JPH::BodyID();
        }

        // 建立平坦沙盒訓練場地碰撞板 (頂面位於 Y = -1.5，支撐場景方塊與角色)
        JPH::BoxShapeSettings floor_shape_settings(JPH::Vec3(120.0f, 1.0f, 120.0f));
        JPH::ShapeSettings::ShapeResult floor_shape_result = floor_shape_settings.Create();
        if (floor_shape_result.IsValid()) {
            JPH::BodyCreationSettings floor_settings(
                floor_shape_result.Get(),
                JPH::RVec3(0.0, -2.5, 0.0),
                JPH::Quat::sIdentity(),
                JPH::EMotionType::Static,
                Layers::NON_MOVING
            );
            floor_settings.mFriction = 0.7f;
            floor_settings.mRestitution = 0.15f;
            impl_->floor_body_id = bi.CreateAndAddBody(floor_settings, JPH::EActivation::DontActivate);
        }
    }

    uint32_t PhysicsSim::RegisterBoxBody(
        uint32_t entity_id,
        const std::array<float, 3>& pos,
        const std::array<float, 3>& half_extents,
        bool is_dynamic
    ) {
        if (!impl_->initialized || !impl_->physics_system) {
            return 0;
        }

        RemoveBody(entity_id);

        const float hx = std::max(0.05f, half_extents.at(0));
        const float hy = std::max(0.05f, half_extents.at(1));
        const float hz = std::max(0.05f, half_extents.at(2));

        JPH::BoxShapeSettings shape_settings(JPH::Vec3(hx, hy, hz));
        JPH::ShapeSettings::ShapeResult shape_res = shape_settings.Create();
        if (!shape_res.IsValid()) {
            return 0;
        }

        JPH::BodyCreationSettings body_settings(
            shape_res.Get(),
            JPH::RVec3(pos.at(0), pos.at(1), pos.at(2)),
            JPH::Quat::sIdentity(),
            is_dynamic ? JPH::EMotionType::Dynamic : JPH::EMotionType::Static,
            is_dynamic ? Layers::MOVING : Layers::NON_MOVING
        );
        body_settings.mAllowSleeping = true;
        body_settings.mLinearDamping = 0.35f;
        body_settings.mAngularDamping = 0.85f;
        body_settings.mFriction = 0.6f;
        body_settings.mRestitution = 0.25f;

        JPH::BodyInterface& bi = impl_->physics_system->GetBodyInterface();
        const JPH::BodyID body_id = bi.CreateAndAddBody(
            body_settings,
            is_dynamic ? JPH::EActivation::Activate : JPH::EActivation::DontActivate
        );

        if (body_id.IsInvalid()) {
            return 0;
        }

        impl_->entity_to_body.emplace(entity_id, body_id);
        impl_->body_raw_to_entity.emplace(body_id.GetIndexAndSequenceNumber(), entity_id);
        impl_->entity_is_dynamic.emplace(entity_id, is_dynamic);
        return body_id.GetIndexAndSequenceNumber();
    }

    void PhysicsSim::RemoveBody(uint32_t entity_id) {
        if (!impl_->initialized || !impl_->physics_system) {
            return;
        }
        auto it = impl_->entity_to_body.find(entity_id);
        if (it == impl_->entity_to_body.end()) {
            return;
        }
        JPH::BodyInterface& bi = impl_->physics_system->GetBodyInterface();
        if (!it->second.IsInvalid()) {
            impl_->body_raw_to_entity.erase(it->second.GetIndexAndSequenceNumber());
            bi.RemoveBody(it->second);
            bi.DestroyBody(it->second);
        }
        impl_->entity_to_body.erase(it);
        impl_->entity_is_dynamic.erase(entity_id);
    }

    void PhysicsSim::SyncBodyTransform(uint32_t entity_id, const std::array<float, 3>& pos) {
        if (!impl_->initialized || !impl_->physics_system) {
            return;
        }
        auto it = impl_->entity_to_body.find(entity_id);
        if (it == impl_->entity_to_body.end() || it->second.IsInvalid()) {
            return;
        }
        JPH::BodyInterface& bi = impl_->physics_system->GetBodyInterface();
        bi.SetPosition(it->second, JPH::RVec3(pos.at(0), pos.at(1), pos.at(2)), JPH::EActivation::Activate);
        bi.SetLinearVelocity(it->second, JPH::Vec3::sZero());
    }

    void PhysicsSim::StepSimulation(float dt_sec, int collision_steps) {
        if (!impl_->initialized || !impl_->physics_system || !impl_->temp_allocator || !impl_->job_system) {
            return;
        }
        const float safe_dt = std::clamp(dt_sec, 0.001f, 0.1f);
        const int steps = std::clamp(collision_steps, 1, 8);
        impl_->physics_system->Update(safe_dt, steps, impl_->temp_allocator.get(), impl_->job_system.get());
    }

    std::vector<HitboxHitResult> PhysicsSim::QueryAttackHitbox(
        uint32_t attacker_entity_id,
        const std::array<float, 3>& center,
        float radius,
        const std::array<float, 3>& knockback_impulse,
        float hitstun_sec,
        bool apply_impulse
    ) {
        std::vector<HitboxHitResult> results;
        if (!impl_->initialized || !impl_->physics_system) {
            return results;
        }

        const float safe_radius = std::max(0.1f, radius);
        JPH::SphereShape hitbox_shape(safe_radius);
        const JPH::RMat44 hitbox_transform = JPH::RMat44::sTranslation(JPH::RVec3(center.at(0), center.at(1), center.at(2)));

        JPH::CollideShapeSettings collide_settings{};
        JPH::AllHitCollisionCollector<JPH::CollideShapeCollector> collector;

        impl_->physics_system->GetNarrowPhaseQuery().CollideShape(
            &hitbox_shape,
            JPH::Vec3::sReplicate(1.0f),
            hitbox_transform,
            collide_settings,
            JPH::RVec3::sZero(),
            collector
        );

        JPH::BodyInterface& bi = impl_->physics_system->GetBodyInterface();
        const JPH::Vec3 impulse_vec(knockback_impulse.at(0), knockback_impulse.at(1), knockback_impulse.at(2));

        for (const JPH::CollideShapeResult& hit : collector.mHits) {
            const uint32_t raw_id = hit.mBodyID2.GetIndexAndSequenceNumber();
            auto it_ent = impl_->body_raw_to_entity.find(raw_id);
            if (it_ent == impl_->body_raw_to_entity.end()) {
                continue;
            }
            const uint32_t target_id = it_ent->second;
            if (target_id == attacker_entity_id) {
                continue;
            }

            // 防止多接觸點對同一目標重複計算
            const bool already_hit = std::any_of(results.begin(), results.end(), [&](const HitboxHitResult& r) {
                return r.target_entity_id == target_id;
                });
            if (already_hit) {
                continue;
            }

            if (apply_impulse && impl_->entity_is_dynamic[target_id]) {
                bi.ActivateBody(hit.mBodyID2);
                bi.AddImpulse(hit.mBodyID2, impulse_vec);
            }

            HitboxHitResult res{};
            res.attacker_entity_id = attacker_entity_id;
            res.target_entity_id = target_id;
            res.hit_point = {
                static_cast<float>(hit.mContactPointOn2.GetX()),
                static_cast<float>(hit.mContactPointOn2.GetY()),
                static_cast<float>(hit.mContactPointOn2.GetZ())
            };
            res.impulse_applied = knockback_impulse;
            res.hitstun_sec = hitstun_sec;
            results.push_back(res);
        }

        return results;
    }

    std::vector<HitboxHitResult> PhysicsSim::QuerySweptCylinderHitbox(
        uint32_t attacker_entity_id,
        const std::array<float, 3>& start_pos,
        const std::array<float, 3>& end_pos,
        float radius,
        const std::array<float, 3>& knockback_impulse,
        float hitstun_sec,
        bool apply_impulse
    ) {
        std::vector<HitboxHitResult> results;
        if (!impl_->initialized || !impl_->physics_system) return results;

        const JPH::Vec3 p0(start_pos[0], start_pos[1], start_pos[2]);
        const JPH::Vec3 p1(end_pos[0], end_pos[1], end_pos[2]);
        const JPH::Vec3 delta = p1 - p0;
        const float len = delta.Length();
        const float safe_r = std::max(0.05f, radius);
        const float half_h = std::max(0.05f, len * 0.5f);

        JPH::CylinderShape cyl_shape(half_h, safe_r);
        const JPH::Vec3 mid = (p0 + p1) * 0.5f;
        const JPH::Quat rot = (len > 1e-4f)
            ? JPH::Quat::sFromTo(JPH::Vec3::sAxisY(), delta / len)
            : JPH::Quat::sIdentity();
        const JPH::RMat44 transform = JPH::RMat44::sRotationTranslation(rot, JPH::RVec3(mid));

        JPH::AllHitCollisionCollector<JPH::CollideShapeCollector> collector;
        impl_->physics_system->GetNarrowPhaseQuery().CollideShape(
            &cyl_shape, JPH::Vec3::sReplicate(1.0f), transform,
            JPH::CollideShapeSettings{}, JPH::RVec3::sZero(), collector
        );

        JPH::BodyInterface& bi = impl_->physics_system->GetBodyInterface();
        const JPH::Vec3 imp_vec(knockback_impulse[0], knockback_impulse[1], knockback_impulse[2]);
        for (const auto& hit : collector.mHits) {
            auto it_ent = impl_->body_raw_to_entity.find(hit.mBodyID2.GetIndexAndSequenceNumber());
            if (it_ent == impl_->body_raw_to_entity.end() || it_ent->second == attacker_entity_id) continue;
            const uint32_t tid = it_ent->second;
            if (std::any_of(results.begin(), results.end(), [tid](const auto& r) { return r.target_entity_id == tid; })) continue;
            if (apply_impulse && impl_->entity_is_dynamic[tid]) {
                bi.ActivateBody(hit.mBodyID2);
                bi.AddImpulse(hit.mBodyID2, imp_vec);
            }
            results.push_back({ attacker_entity_id, tid,
                { (float)hit.mContactPointOn2.GetX(), (float)hit.mContactPointOn2.GetY(), (float)hit.mContactPointOn2.GetZ() },
                knockback_impulse, hitstun_sec });
        }
        return results;
    }

    std::vector<HitboxHitResult> PhysicsSim::QueryAttackObb(
        uint32_t attacker_entity_id,
        const std::array<float, 3>& seg_start,
        const std::array<float, 3>& seg_end,
        const std::array<float, 3>& half_extents,
        const std::array<float, 3>& knockback_impulse,
        float hitstun_sec,
        bool apply_impulse
    ) {
        std::vector<HitboxHitResult> results;
        if (!impl_->initialized || !impl_->physics_system) return results;
        const float dx = seg_end[0] - seg_start[0], dy = seg_end[1] - seg_start[1], dz = seg_end[2] - seg_start[2];
        const float len = std::sqrt(dx * dx + dy * dy + dz * dz);
        const float hx = std::max(0.05f, half_extents[0]);
        const float hy = std::max(0.05f, half_extents[1]);
        const float hz = std::max(0.05f, std::max(half_extents[2], len * 0.5f));
        JPH::BoxShape box_shape(JPH::Vec3(hx, hy, hz));
        const JPH::RVec3 mid(0.5 * (seg_start[0] + seg_end[0]), 0.5 * (seg_start[1] + seg_end[1]), 0.5 * (seg_start[2] + seg_end[2]));
        JPH::Quat rot = JPH::Quat::sIdentity();
        if (len > 1e-4f) rot = JPH::Quat::sFromTo(JPH::Vec3::sAxisZ(), JPH::Vec3(dx / len, dy / len, dz / len));
        JPH::CollideShapeSettings settings{};
        JPH::AllHitCollisionCollector<JPH::CollideShapeCollector> collector;
        impl_->physics_system->GetNarrowPhaseQuery().CollideShape(&box_shape, JPH::Vec3::sReplicate(1.0f), JPH::RMat44::sRotationTranslation(rot, mid), settings, JPH::RVec3::sZero(), collector);
        JPH::BodyInterface& bi = impl_->physics_system->GetBodyInterface();
        const JPH::Vec3 imp(knockback_impulse[0], knockback_impulse[1], knockback_impulse[2]);
        for (const JPH::CollideShapeResult& hit : collector.mHits) {
            auto it = impl_->body_raw_to_entity.find(hit.mBodyID2.GetIndexAndSequenceNumber());
            if (it == impl_->body_raw_to_entity.end() || it->second == attacker_entity_id) continue;
            const uint32_t tid = it->second;
            if (std::any_of(results.begin(), results.end(), [&](const HitboxHitResult& r) { return r.target_entity_id == tid; })) continue;
            if (apply_impulse && impl_->entity_is_dynamic[tid]) { bi.ActivateBody(hit.mBodyID2); bi.AddImpulse(hit.mBodyID2, imp); }
            results.push_back({ attacker_entity_id, tid, { float(hit.mContactPointOn2.GetX()), float(hit.mContactPointOn2.GetY()), float(hit.mContactPointOn2.GetZ()) }, knockback_impulse, hitstun_sec });
        }
        return results;
    }
    void PhysicsSim::ExportDynamicStates(std::vector<PhysicsBodyState>& out_states) const {
        out_states.clear();
        if (!impl_->initialized || !impl_->physics_system) {
            return;
        }
        const JPH::BodyInterface& bi = impl_->physics_system->GetBodyInterface();
        out_states.reserve(impl_->entity_to_body.size());

        for (const auto& kv : impl_->entity_to_body) {
            const uint32_t eid = kv.first;
            const JPH::BodyID bid = kv.second;
            if (bid.IsInvalid()) continue;

            const auto dyn_it = impl_->entity_is_dynamic.find(eid);
            const bool is_dyn = (dyn_it != impl_->entity_is_dynamic.end()) ? dyn_it->second : false;
            if (!is_dyn) continue;

            const JPH::RVec3 p = bi.GetCenterOfMassPosition(bid);
            const JPH::Vec3 v = bi.GetLinearVelocity(bid);

            PhysicsBodyState st{};
            st.entity_id = eid;
            st.position = { static_cast<float>(p.GetX()), static_cast<float>(p.GetY()), static_cast<float>(p.GetZ()) };
            st.velocity = { v.GetX(), v.GetY(), v.GetZ() };
            st.is_dynamic = true;
            out_states.push_back(st);
        }
    }

        float PhysicsSim::ResolveLandingCenterY(
        uint32_t self_entity_id,
        float target_x,
        float start_y,
        float target_z,
        const std::array<float, 3>& half_extents,
        float fallback_floor_top_y
    ) const {
        const float hx = std::max(0.05f, half_extents.at(0) * 0.92f);
        const float hy = std::max(0.05f, half_extents.at(1));
        const float hz = std::max(0.05f, half_extents.at(2) * 0.92f);
        float best_top_y = fallback_floor_top_y;

        if (!impl_->initialized || !impl_->physics_system) {
            return best_top_y + hy;
        }

        const float probe_top = std::max(start_y + hy, fallback_floor_top_y + 1.0f);
        const float probe_bot = fallback_floor_top_y - 0.5f;
        const float probe_half_y = std::max(0.25f, (probe_top - probe_bot) * 0.5f);
        const float probe_mid_y = (probe_top + probe_bot) * 0.5f;

        JPH::BoxShape column_shape(JPH::Vec3(hx, probe_half_y, hz));
        const JPH::RMat44 transform = JPH::RMat44::sTranslation(JPH::RVec3(target_x, probe_mid_y, target_z));
        JPH::AllHitCollisionCollector<JPH::CollideShapeCollector> collector;
        impl_->physics_system->GetNarrowPhaseQuery().CollideShape(
            &column_shape, JPH::Vec3::sReplicate(1.0f), transform,
            JPH::CollideShapeSettings{}, JPH::RVec3::sZero(), collector
        );

        const JPH::BodyLockInterfaceNoLock& lock_if = impl_->physics_system->GetBodyLockInterfaceNoLock();
        for (const JPH::CollideShapeResult& hit : collector.mHits) {
            if (hit.mBodyID2 == impl_->floor_body_id) continue;
            const uint32_t raw_id = hit.mBodyID2.GetIndexAndSequenceNumber();
            auto it = impl_->body_raw_to_entity.find(raw_id);
            if (it == impl_->body_raw_to_entity.end() || it->second == self_entity_id) continue;

            JPH::BodyLockRead lock(lock_if, hit.mBodyID2);
            if (lock.Succeeded()) {
                const JPH::AABox bounds = lock.GetBody().GetWorldSpaceBounds();
                const float obj_top_y = bounds.mMax.GetY();
                if (obj_top_y <= start_y + hy * 0.5f && obj_top_y > best_top_y) {
                    best_top_y = obj_top_y;
                }
            }
        }
        return best_top_y + hy;
    }

    std::array<float, 2> PhysicsSim::ResolveNonOverlappingXZ(
        uint32_t self_entity_id,
        float target_x,
        float center_y,
        float target_z,
        const std::array<float, 3>& half_extents
    ) const {
        if (!impl_->initialized || !impl_->physics_system) return { target_x, target_z };
        const float hx = std::max(0.05f, half_extents.at(0) * 0.96f);
        const float hy = std::max(0.05f, half_extents.at(1) * 0.90f);
        const float hz = std::max(0.05f, half_extents.at(2) * 0.96f);
        JPH::BoxShape box(JPH::Vec3(hx, hy, hz));

        auto has_overlap = [&](float cx, float cz) -> bool {
            JPH::AllHitCollisionCollector<JPH::CollideShapeCollector> collector;
            impl_->physics_system->GetNarrowPhaseQuery().CollideShape(
                &box, JPH::Vec3::sReplicate(1.0f),
                JPH::RMat44::sTranslation(JPH::RVec3(cx, center_y, cz)),
                JPH::CollideShapeSettings{}, JPH::RVec3::sZero(), collector
            );
            for (const auto& hit : collector.mHits) {
                if (hit.mBodyID2 == impl_->floor_body_id) continue;
                auto it = impl_->body_raw_to_entity.find(hit.mBodyID2.GetIndexAndSequenceNumber());
                if (it != impl_->body_raw_to_entity.end() && it->second != self_entity_id) return true;
            }
            return false;
        };

        if (!has_overlap(target_x, target_z)) return { target_x, target_z };
        const float step = std::max(hx, hz) * 2.55f;
        for (int ring = 1; ring <= 8; ++ring) {
            const float r = step * static_cast<float>(ring);
            const int dirs = 8 * ring;
            for (int d = 0; d < dirs; ++d) {
                const float base_ang = static_cast<float>((self_entity_id * 137U) % 360U) * 0.01745329f;
                const float ang = base_ang + (6.2831853f * static_cast<float>(d)) / static_cast<float>(dirs);
                const float nx = target_x + std::cos(ang) * r;
                const float nz = target_z + std::sin(ang) * r;
                if (!has_overlap(nx, nz)) return { nx, nz };
            }
        }
        return { target_x, target_z };
    }

    size_t PhysicsSim::BodyCount() const noexcept {
        return impl_->entity_to_body.size();
    }

    bool PhysicsSim::HasActiveBodies() const noexcept {
        if (!impl_->initialized || !impl_->physics_system) {
            return false;
        }
        return impl_->physics_system->GetNumActiveBodies(JPH::EBodyType::RigidBody) > 0;
    }

} // namespace sim
