#include "net/NetProtocol.h"

#include <algorithm>
#include <cstring>
#include <flatbuffers/flatbuffers.h>

namespace net {

    namespace {
        constexpr char kFileIdentifier[5] = "PW03";

        // 警告：FlatBuffers 手動 voffset 必須嚴格維持偶數遞增，新增欄位僅能附加於尾端以確保向後相容
        namespace CmdFields {
            constexpr flatbuffers::voffset_t kType = 4;
            constexpr flatbuffers::voffset_t kTimelineId = 6;
            constexpr flatbuffers::voffset_t kBranchId = 8;
            constexpr flatbuffers::voffset_t kClientTick = 10;
            constexpr flatbuffers::voffset_t kTargetTick = 12;
            constexpr flatbuffers::voffset_t kTargetEntityId = 14;
            constexpr flatbuffers::voffset_t kVec3A = 16;
            constexpr flatbuffers::voffset_t kVec3B = 18;
            constexpr flatbuffers::voffset_t kVec3C = 20;
            constexpr flatbuffers::voffset_t kColor = 22;
            constexpr flatbuffers::voffset_t kDvec4A = 24;
            constexpr flatbuffers::voffset_t kDvec4B = 26;
            constexpr flatbuffers::voffset_t kScalar = 28;
            constexpr flatbuffers::voffset_t kAuxId = 30;
            constexpr flatbuffers::voffset_t kEnumVal = 32;
            constexpr flatbuffers::voffset_t kFlag = 34;
            constexpr flatbuffers::voffset_t kText = 36;
            constexpr flatbuffers::voffset_t kDvec4C = 38;
            constexpr flatbuffers::voffset_t kStateFlags = 40;
        }

        namespace ObjFields {
            constexpr flatbuffers::voffset_t kEntityId = 4;
            constexpr flatbuffers::voffset_t kGeneration = 6;
            constexpr flatbuffers::voffset_t kName = 8;
            constexpr flatbuffers::voffset_t kUniversePos = 10;
            constexpr flatbuffers::voffset_t kPosition = 12;
            constexpr flatbuffers::voffset_t kRotation = 14;
            constexpr flatbuffers::voffset_t kScale = 16;
            constexpr flatbuffers::voffset_t kColor = 18;
            constexpr flatbuffers::voffset_t kAnchorBodyId = 20;
            constexpr flatbuffers::voffset_t kS2CellId = 22;
            constexpr flatbuffers::voffset_t kUseLocalFrame = 24;
            constexpr flatbuffers::voffset_t kStateFlags = 26;
            constexpr flatbuffers::voffset_t kBodyKind = 28;
            constexpr flatbuffers::voffset_t kOrbit = 30;
            constexpr flatbuffers::voffset_t kVisualPresetIds = 32;
            constexpr flatbuffers::voffset_t kVisualActiveMask = 34;
            constexpr flatbuffers::voffset_t kMotionPresetIds = 36;
            constexpr flatbuffers::voffset_t kMotionActiveMask = 38;
            constexpr flatbuffers::voffset_t kDeformParams = 40;
        }

        namespace SnapFields {
            constexpr flatbuffers::voffset_t kTimelineId = 4;
            constexpr flatbuffers::voffset_t kBranchId = 6;
            constexpr flatbuffers::voffset_t kTick = 8;
            constexpr flatbuffers::voffset_t kSimTimeSec = 10;
            constexpr flatbuffers::voffset_t kTimeScale = 12;
            constexpr flatbuffers::voffset_t kPaused = 14;
            constexpr flatbuffers::voffset_t kProcessedCommands = 16;
            constexpr flatbuffers::voffset_t kPhysicsBodyCount = 18;
            constexpr flatbuffers::voffset_t kLastHitCount = 20;
            constexpr flatbuffers::voffset_t kMetersPerUnit = 22;
            constexpr flatbuffers::voffset_t kSwitchAltitude = 24;
            constexpr flatbuffers::voffset_t kRebaseS2Level = 26;
            constexpr flatbuffers::voffset_t kCausalRevision = 28; constexpr flatbuffers::voffset_t kJulianDay = 30; constexpr flatbuffers::voffset_t kCosmicYearsAgo = 32; constexpr flatbuffers::voffset_t kHostLang = 34; constexpr flatbuffers::voffset_t kLockGlobalLang = 36;
            constexpr flatbuffers::voffset_t kObjects = 38; constexpr flatbuffers::voffset_t kRenderLayerMask = 40; constexpr flatbuffers::voffset_t kSimLayerMask = 42; constexpr flatbuffers::voffset_t kStrategyTurn = 44; constexpr flatbuffers::voffset_t kAudioEvents = 46; constexpr flatbuffers::voffset_t kProcessedEvents = 48;
        }

        FLATBUFFERS_MANUALLY_ALIGNED_STRUCT(4) FbVec3f { float x; float y; float z; };
        FLATBUFFERS_STRUCT_END(FbVec3f, 12);
        FLATBUFFERS_MANUALLY_ALIGNED_STRUCT(8) FbVec3d { double x; double y; double z; };
        FLATBUFFERS_STRUCT_END(FbVec3d, 24);
        FLATBUFFERS_MANUALLY_ALIGNED_STRUCT(4) FbColor4f { float r; float g; float b; float a; };
        FLATBUFFERS_STRUCT_END(FbColor4f, 16);

        FLATBUFFERS_MANUALLY_ALIGNED_STRUCT(8) FbOrbitData {
            uint32_t parent_entity_id; uint32_t padding;
            double semi_major_axis; double eccentricity; double inclination_deg;
            double raan_deg; double arg_periapsis_deg; double mean_anomaly_epoch_deg;
            double orbital_period_sec; double body_radius;
            double rotation_period_sec; double axial_tilt_deg; double initial_rotation_deg;
        };
        FLATBUFFERS_STRUCT_END(FbOrbitData, 96);
        FLATBUFFERS_MANUALLY_ALIGNED_STRUCT(4) FbAudioEvent {
            uint32_t source_entity_id; uint8_t kind; uint8_t timbre; uint8_t lang; uint8_t filter_mode;
            uint16_t preset_id; uint16_t target_preset_id; uint8_t excitation_type; uint8_t pad0; uint8_t pad1; uint8_t pad2;
            float frequency_hz; float amplitude; float duration_sec; float px; float py; float pz;
        };
        FLATBUFFERS_STRUCT_END(FbAudioEvent, 40);
        struct CommandTableView : private flatbuffers::Table {
            bool Verify(flatbuffers::Verifier& verifier) const {
                return VerifyTableStart(verifier) &&
                    VerifyField<uint32_t>(verifier, CmdFields::kType, 4) &&
                    VerifyField<uint32_t>(verifier, CmdFields::kTimelineId, 4) &&
                    VerifyField<uint32_t>(verifier, CmdFields::kBranchId, 4) &&
                    VerifyField<uint64_t>(verifier, CmdFields::kClientTick, 8) &&
                    VerifyField<uint64_t>(verifier, CmdFields::kTargetTick, 8) &&
                    VerifyField<uint32_t>(verifier, CmdFields::kTargetEntityId, 4) &&
                    VerifyField<FbVec3f>(verifier, CmdFields::kVec3A, 4) &&
                    VerifyField<FbVec3f>(verifier, CmdFields::kVec3B, 4) &&
                    VerifyField<FbVec3f>(verifier, CmdFields::kVec3C, 4) &&
                    VerifyField<FbColor4f>(verifier, CmdFields::kColor, 4) &&
                    VerifyOffset(verifier, CmdFields::kDvec4A) &&
                    verifier.VerifyVector(GetPointer<const flatbuffers::Vector<double>*>(CmdFields::kDvec4A)) &&
                    VerifyOffset(verifier, CmdFields::kDvec4B) &&
                    verifier.VerifyVector(GetPointer<const flatbuffers::Vector<double>*>(CmdFields::kDvec4B)) &&
                    VerifyField<float>(verifier, CmdFields::kScalar, 4) &&
                    VerifyField<uint32_t>(verifier, CmdFields::kAuxId, 4) &&
                    VerifyField<uint8_t>(verifier, CmdFields::kEnumVal, 1) &&
                    VerifyField<uint8_t>(verifier, CmdFields::kFlag, 1) &&
                    VerifyOffset(verifier, CmdFields::kText) &&
                    verifier.VerifyString(GetPointer<const flatbuffers::String*>(CmdFields::kText)) &&
                    VerifyOffset(verifier, CmdFields::kDvec4C) &&
                    verifier.VerifyVector(GetPointer<const flatbuffers::Vector<double>*>(CmdFields::kDvec4C)) &&
                    VerifyField<uint8_t>(verifier, CmdFields::kStateFlags, 1) &&
                    verifier.EndTable();
            }
            uint32_t type() const { return GetField<uint32_t>(CmdFields::kType, 0); }
            uint32_t timeline_id() const { return GetField<uint32_t>(CmdFields::kTimelineId, core::kDefaultTimelineId); }
            uint32_t branch_id() const { return GetField<uint32_t>(CmdFields::kBranchId, core::kMainBranchId); }
            uint64_t client_tick() const { return GetField<uint64_t>(CmdFields::kClientTick, 0); }
            uint64_t target_tick() const { return GetField<uint64_t>(CmdFields::kTargetTick, 0); }
            uint32_t target_entity_id() const { return GetField<uint32_t>(CmdFields::kTargetEntityId, 0); }
            const FbVec3f* vec3_a() const { return GetStruct<const FbVec3f*>(CmdFields::kVec3A); }
            const FbVec3f* vec3_b() const { return GetStruct<const FbVec3f*>(CmdFields::kVec3B); }
            const FbVec3f* vec3_c() const { return GetStruct<const FbVec3f*>(CmdFields::kVec3C); }
            const FbColor4f* color() const { return GetStruct<const FbColor4f*>(CmdFields::kColor); }
            const flatbuffers::Vector<double>* dvec4_a() const { return GetPointer<const flatbuffers::Vector<double>*>(CmdFields::kDvec4A); }
            const flatbuffers::Vector<double>* dvec4_b() const { return GetPointer<const flatbuffers::Vector<double>*>(CmdFields::kDvec4B); }
            float scalar() const { return GetField<float>(CmdFields::kScalar, 0.0f); }
            uint32_t aux_id() const { return GetField<uint32_t>(CmdFields::kAuxId, 0); }
            uint8_t enum_val() const { return GetField<uint8_t>(CmdFields::kEnumVal, 0); }
            bool flag() const { return GetField<uint8_t>(CmdFields::kFlag, 0) != 0; }
            const flatbuffers::String* text() const { return GetPointer<const flatbuffers::String*>(CmdFields::kText); }
            const flatbuffers::Vector<double>* dvec4_c() const { return GetPointer<const flatbuffers::Vector<double>*>(CmdFields::kDvec4C); }
            uint8_t state_flags() const { return GetField<uint8_t>(CmdFields::kStateFlags, core::EntityStateFlags::StateActive); }
        };
        struct SceneObjectTableView : private flatbuffers::Table {
            bool Verify(flatbuffers::Verifier& verifier) const {
                return VerifyTableStart(verifier) &&
                    VerifyField<uint32_t>(verifier, ObjFields::kEntityId, 4) &&
                    VerifyField<uint32_t>(verifier, ObjFields::kGeneration, 4) &&
                    VerifyOffset(verifier, ObjFields::kName) &&
                    verifier.VerifyString(GetPointer<const flatbuffers::String*>(ObjFields::kName)) &&
                    VerifyField<FbVec3d>(verifier, ObjFields::kUniversePos, 8) &&
                    VerifyField<FbVec3f>(verifier, ObjFields::kPosition, 4) &&
                    VerifyField<FbVec3f>(verifier, ObjFields::kRotation, 4) &&
                    VerifyField<FbVec3f>(verifier, ObjFields::kScale, 4) &&
                    VerifyField<FbColor4f>(verifier, ObjFields::kColor, 4) &&
                    VerifyField<uint32_t>(verifier, ObjFields::kAnchorBodyId, 4) &&
                    VerifyField<uint64_t>(verifier, ObjFields::kS2CellId, 8) &&
                    VerifyField<uint8_t>(verifier, ObjFields::kUseLocalFrame, 1) &&
                    VerifyField<uint8_t>(verifier, ObjFields::kStateFlags, 1) &&
                    VerifyField<uint8_t>(verifier, ObjFields::kBodyKind, 1) &&
                    VerifyField<FbOrbitData>(verifier, ObjFields::kOrbit, 8) &&
                    VerifyOffset(verifier, ObjFields::kVisualPresetIds) &&
                    verifier.VerifyVector(GetPointer<const flatbuffers::Vector<uint16_t>*>(ObjFields::kVisualPresetIds)) &&
                    VerifyField<uint8_t>(verifier, ObjFields::kVisualActiveMask, 1) &&
                    VerifyOffset(verifier, ObjFields::kMotionPresetIds) &&
                    verifier.VerifyVector(GetPointer<const flatbuffers::Vector<uint16_t>*>(ObjFields::kMotionPresetIds)) &&
                    VerifyField<uint8_t>(verifier, ObjFields::kMotionActiveMask, 1) &&
                    VerifyOffset(verifier, ObjFields::kDeformParams) &&
                    verifier.VerifyVector(GetPointer<const flatbuffers::Vector<float>*>(ObjFields::kDeformParams)) &&
                    verifier.EndTable();
            }
            uint32_t entity_id() const { return GetField<uint32_t>(ObjFields::kEntityId, 0); }
            uint32_t generation() const { return GetField<uint32_t>(ObjFields::kGeneration, 1); }
            const flatbuffers::String* name() const { return GetPointer<const flatbuffers::String*>(ObjFields::kName); }
            const FbVec3d* universe_pos() const { return GetStruct<const FbVec3d*>(ObjFields::kUniversePos); }
            const FbVec3f* position() const { return GetStruct<const FbVec3f*>(ObjFields::kPosition); }
            const FbVec3f* rotation() const { return GetStruct<const FbVec3f*>(ObjFields::kRotation); }
            const FbVec3f* scale() const { return GetStruct<const FbVec3f*>(ObjFields::kScale); }
            const FbColor4f* color() const { return GetStruct<const FbColor4f*>(ObjFields::kColor); }
            uint32_t anchor_body_id() const { return GetField<uint32_t>(ObjFields::kAnchorBodyId, 0); }
            uint64_t s2_cell_id() const { return GetField<uint64_t>(ObjFields::kS2CellId, 0); }
            uint8_t use_local_frame() const { return GetField<uint8_t>(ObjFields::kUseLocalFrame, 0); }
            uint8_t state_flags() const { return GetField<uint8_t>(ObjFields::kStateFlags, 0); }
            uint8_t body_kind() const { return GetField<uint8_t>(ObjFields::kBodyKind, 0); }
            const FbOrbitData* orbit() const { return GetStruct<const FbOrbitData*>(ObjFields::kOrbit); }
            const flatbuffers::Vector<uint16_t>* visual_preset_ids() const { return GetPointer<const flatbuffers::Vector<uint16_t>*>(ObjFields::kVisualPresetIds); }
            uint8_t visual_active_mask() const { return GetField<uint8_t>(ObjFields::kVisualActiveMask, 0x0FU); }
            const flatbuffers::Vector<uint16_t>* motion_preset_ids() const { return GetPointer<const flatbuffers::Vector<uint16_t>*>(ObjFields::kMotionPresetIds); }
            uint8_t motion_active_mask() const { return GetField<uint8_t>(ObjFields::kMotionActiveMask, 0x0FU); }
            const flatbuffers::Vector<float>* deform_params() const { return GetPointer<const flatbuffers::Vector<float>*>(ObjFields::kDeformParams); }
        };

        struct SnapshotTableView : private flatbuffers::Table {
            bool Verify(flatbuffers::Verifier& verifier) const {
                const auto* objs = GetPointer<const flatbuffers::Vector<flatbuffers::Offset<SceneObjectTableView>>*>(SnapFields::kObjects);
                return VerifyTableStart(verifier) &&
                    VerifyField<uint32_t>(verifier, SnapFields::kTimelineId, 4) &&
                    VerifyField<uint32_t>(verifier, SnapFields::kBranchId, 4) &&
                    VerifyField<uint64_t>(verifier, SnapFields::kTick, 8) &&
                    VerifyField<double>(verifier, SnapFields::kSimTimeSec, 8) &&
                    VerifyField<float>(verifier, SnapFields::kTimeScale, 4) &&
                    VerifyField<uint8_t>(verifier, SnapFields::kPaused, 1) &&
                    VerifyField<uint64_t>(verifier, SnapFields::kProcessedCommands, 8) &&
                    VerifyField<uint32_t>(verifier, SnapFields::kPhysicsBodyCount, 4) &&
                    VerifyField<uint32_t>(verifier, SnapFields::kLastHitCount, 4) &&
                    VerifyField<double>(verifier, SnapFields::kMetersPerUnit, 8) &&
                    VerifyField<double>(verifier, SnapFields::kSwitchAltitude, 8) &&
                    VerifyField<int32_t>(verifier, SnapFields::kRebaseS2Level, 4) &&
                    VerifyField<uint64_t>(verifier, SnapFields::kCausalRevision, 8) &&
                    VerifyField<double>(verifier, SnapFields::kJulianDay, 8) &&
                    VerifyField<double>(verifier, SnapFields::kCosmicYearsAgo, 8) &&
                    VerifyField<uint8_t>(verifier, SnapFields::kHostLang, 1) &&
                    VerifyField<uint8_t>(verifier, SnapFields::kLockGlobalLang, 1) &&
                    VerifyOffset(verifier, SnapFields::kObjects) &&
                    verifier.VerifyVector(objs) && verifier.VerifyVectorOfTables(objs) && VerifyField<uint32_t>(verifier, SnapFields::kRenderLayerMask, 4) && VerifyField<uint32_t>(verifier, SnapFields::kSimLayerMask, 4) && VerifyField<uint32_t>(verifier, SnapFields::kStrategyTurn, 4) && VerifyOffset(verifier, SnapFields::kAudioEvents) && verifier.VerifyVector(audio_events()) && VerifyField<uint64_t>(verifier, SnapFields::kProcessedEvents, 8) && verifier.EndTable();
            }
            uint32_t timeline_id() const { return GetField<uint32_t>(SnapFields::kTimelineId, core::kDefaultTimelineId); }
            uint32_t branch_id() const { return GetField<uint32_t>(SnapFields::kBranchId, core::kMainBranchId); }
            uint64_t tick() const { return GetField<uint64_t>(SnapFields::kTick, 0); }
            double sim_time_sec() const { return GetField<double>(SnapFields::kSimTimeSec, 0.0); }
            float time_scale() const { return GetField<float>(SnapFields::kTimeScale, 1.0f); }
            bool paused() const { return GetField<uint8_t>(SnapFields::kPaused, 0) != 0; }
            uint64_t processed_commands() const { return GetField<uint64_t>(SnapFields::kProcessedCommands, 0); }
            uint32_t physics_body_count() const { return GetField<uint32_t>(SnapFields::kPhysicsBodyCount, 0); }
            uint32_t last_hit_count() const { return GetField<uint32_t>(SnapFields::kLastHitCount, 0); }
            double meters_per_unit() const { return GetField<double>(SnapFields::kMetersPerUnit, 1000.0); }
            double switch_altitude() const { return GetField<double>(SnapFields::kSwitchAltitude, 100.0); }
            int32_t rebase_s2_level() const { return GetField<int32_t>(SnapFields::kRebaseS2Level, 12); }
            uint64_t causal_revision() const { return GetField<uint64_t>(SnapFields::kCausalRevision, 0); }
            double julian_day() const { return GetField<double>(SnapFields::kJulianDay, 2451545.0); }
            double cosmic_years_ago() const { return GetField<double>(SnapFields::kCosmicYearsAgo, 0.0); }
            uint8_t host_lang() const { return GetField<uint8_t>(SnapFields::kHostLang, 0); }
            bool lock_global_lang() const { return GetField<uint8_t>(SnapFields::kLockGlobalLang, 0) != 0; }
            uint32_t render_layer_mask() const { return GetField<uint32_t>(SnapFields::kRenderLayerMask, core::SimLayerMask::LayerAllDefault); }
            uint32_t sim_layer_mask() const { return GetField<uint32_t>(SnapFields::kSimLayerMask, core::SimLayerMask::LayerAllDefault); }
            uint32_t strategy_turn() const { return GetField<uint32_t>(SnapFields::kStrategyTurn, 0U); } uint64_t processed_events() const { return GetField<uint64_t>(SnapFields::kProcessedEvents, 0ULL); }
            const flatbuffers::Vector<const FbAudioEvent*>* audio_events() const { return GetPointer<const flatbuffers::Vector<const FbAudioEvent*>*>(SnapFields::kAudioEvents); }
            const flatbuffers::Vector<flatbuffers::Offset<SceneObjectTableView>>* objects() const {
                return GetPointer<const flatbuffers::Vector<flatbuffers::Offset<SceneObjectTableView>>*>(SnapFields::kObjects);
            }
        };
    } // namespace
    std::vector<uint8_t> NetProtocol::SerializeCommand(const core::WorldCommand& cmd) {
        flatbuffers::FlatBufferBuilder fbb(256);
        const auto dv_a_off = fbb.CreateVector(cmd.dvec4_a.data(), cmd.dvec4_a.size());
        const auto dv_b_off = fbb.CreateVector(cmd.dvec4_b.data(), cmd.dvec4_b.size());
        const auto dv_c_off = fbb.CreateVector(cmd.dvec4_c.data(), cmd.dvec4_c.size());
        size_t safe_len = 0;
        while (safe_len < cmd.text.size() && cmd.text.at(safe_len) != '\0') ++safe_len;
        const auto txt_off = fbb.CreateString(cmd.text.data(), safe_len);
        const FbVec3f va{ cmd.vec3_a.at(0), cmd.vec3_a.at(1), cmd.vec3_a.at(2) };
        const FbVec3f vb{ cmd.vec3_b.at(0), cmd.vec3_b.at(1), cmd.vec3_b.at(2) };
        const FbVec3f vc{ cmd.vec3_c.at(0), cmd.vec3_c.at(1), cmd.vec3_c.at(2) };
        const FbColor4f col{ cmd.color.at(0), cmd.color.at(1), cmd.color.at(2), cmd.color.at(3) };

        const flatbuffers::uoffset_t start = fbb.StartTable();
        fbb.AddElement<uint32_t>(CmdFields::kType, static_cast<uint32_t>(cmd.type), 0);
        fbb.AddElement<uint32_t>(CmdFields::kTimelineId, cmd.timeline_id, core::kDefaultTimelineId);
        fbb.AddElement<uint32_t>(CmdFields::kBranchId, cmd.branch_id, core::kMainBranchId);
        fbb.AddElement<uint64_t>(CmdFields::kClientTick, cmd.client_tick, 0);
        fbb.AddElement<uint64_t>(CmdFields::kTargetTick, cmd.target_tick, 0);
        fbb.AddElement<uint32_t>(CmdFields::kTargetEntityId, cmd.target_entity_id, 0);
        fbb.AddStruct(CmdFields::kVec3A, &va); fbb.AddStruct(CmdFields::kVec3B, &vb); fbb.AddStruct(CmdFields::kVec3C, &vc);
        fbb.AddStruct(CmdFields::kColor, &col); fbb.AddOffset(CmdFields::kDvec4A, dv_a_off); fbb.AddOffset(CmdFields::kDvec4B, dv_b_off);
        fbb.AddElement<float>(CmdFields::kScalar, cmd.scalar, 0.0f); fbb.AddElement<uint32_t>(CmdFields::kAuxId, cmd.aux_id, 0);
        fbb.AddElement<uint8_t>(CmdFields::kEnumVal, cmd.enum_val, 0); fbb.AddElement<uint8_t>(CmdFields::kFlag, cmd.flag ? 1 : 0, 0);
        fbb.AddOffset(CmdFields::kText, txt_off);
        fbb.AddOffset(CmdFields::kDvec4C, dv_c_off);
        fbb.AddElement<uint8_t>(CmdFields::kStateFlags, cmd.state_flags, core::EntityStateFlags::StateActive);
        fbb.Finish(flatbuffers::Offset<CommandTableView>(fbb.EndTable(start)), kFileIdentifier);
        const uint8_t* ptr = fbb.GetBufferPointer();
        return std::vector<uint8_t>(ptr, ptr + fbb.GetSize());
    }

    bool NetProtocol::DeserializeCommand(const uint8_t* data, size_t size, core::WorldCommand& out_cmd) noexcept {
        if (!data || size < 8 || size > kMaxPacketBytes) return false;
        if (!flatbuffers::BufferHasIdentifier(data, kFileIdentifier)) return false;
        flatbuffers::Verifier verifier(data, size);
        const auto* view = flatbuffers::GetRoot<CommandTableView>(data);
        if (!view || !view->Verify(verifier)) return false;

        out_cmd = core::WorldCommand{};
        out_cmd.type = static_cast<core::CommandType>(view->type());
        out_cmd.timeline_id = view->timeline_id();
        out_cmd.branch_id = view->branch_id();
        out_cmd.client_tick = view->client_tick();
        out_cmd.target_tick = view->target_tick();
        out_cmd.target_entity_id = view->target_entity_id();
        if (const auto* va = view->vec3_a()) out_cmd.vec3_a = { va->x, va->y, va->z };
        if (const auto* vb = view->vec3_b()) out_cmd.vec3_b = { vb->x, vb->y, vb->z };
        if (const auto* vc = view->vec3_c()) out_cmd.vec3_c = { vc->x, vc->y, vc->z };
        if (const auto* col = view->color()) out_cmd.color = { col->r, col->g, col->b, col->a };
        if (const auto* dva = view->dvec4_a()) {
            for (size_t i = 0; i < std::min<size_t>(4, dva->size()); ++i) out_cmd.dvec4_a.at(i) = dva->Get(static_cast<flatbuffers::uoffset_t>(i));
        }
        if (const auto* dvb = view->dvec4_b()) {
            for (size_t i = 0; i < std::min<size_t>(4, dvb->size()); ++i) out_cmd.dvec4_b.at(i) = dvb->Get(static_cast<flatbuffers::uoffset_t>(i));
        }
        out_cmd.scalar = view->scalar(); out_cmd.aux_id = view->aux_id();
        out_cmd.enum_val = view->enum_val(); out_cmd.flag = view->flag();
        if (const auto* dvc = view->dvec4_c()) {
            for (size_t i = 0; i < std::min<size_t>(4, dvc->size()); ++i) out_cmd.dvec4_c.at(i) = dvc->Get(static_cast<flatbuffers::uoffset_t>(i));
        }
        out_cmd.state_flags = view->state_flags();
        if (const auto* txt = view->text()) out_cmd.SetText(txt->c_str());
        return true;
    }
    std::vector<uint8_t> NetProtocol::SerializeSnapshot(const core::WorldSnapshot& snapshot) {
        flatbuffers::FlatBufferBuilder fbb(1024 + snapshot.objects.size() * 224);
        std::vector<flatbuffers::Offset<SceneObjectTableView>> obj_offsets;
        obj_offsets.reserve(snapshot.objects.size());

        for (const auto& obj : snapshot.objects) {
            const auto name_off = fbb.CreateString(obj.name);
            const auto vis_off = fbb.CreateVector(obj.visual_preset_ids.data(), obj.visual_preset_ids.size());
            const auto mot_off = fbb.CreateVector(obj.motion_preset_ids.data(), obj.motion_preset_ids.size());
            const auto def_off = fbb.CreateVector(obj.deform_params.data(), obj.deform_params.size());
            const FbVec3d upos{ obj.universe_pos.at(0), obj.universe_pos.at(1), obj.universe_pos.at(2) };
            const FbVec3f pos{ obj.position.x, obj.position.y, obj.position.z };
            const FbVec3f rot{ obj.rotation.x, obj.rotation.y, obj.rotation.z };
            const FbVec3f scl{ obj.scale.x, obj.scale.y, obj.scale.z };
            const FbColor4f col{ obj.color.at(0), obj.color.at(1), obj.color.at(2), obj.color.at(3) };
            const FbOrbitData orb{ obj.orbit.parent_entity_id, 0U, obj.orbit.semi_major_axis, obj.orbit.eccentricity, obj.orbit.inclination_deg,
                obj.orbit.raan_deg, obj.orbit.arg_periapsis_deg, obj.orbit.mean_anomaly_epoch_deg, obj.orbit.orbital_period_sec,
                obj.orbit.body_radius, obj.orbit.rotation_period_sec, obj.orbit.axial_tilt_deg, obj.orbit.initial_rotation_deg };
            const flatbuffers::uoffset_t o_start = fbb.StartTable();
            fbb.AddElement<uint32_t>(ObjFields::kEntityId, obj.entity_id, 0);
            fbb.AddElement<uint32_t>(ObjFields::kGeneration, obj.generation, 1);
            fbb.AddOffset(ObjFields::kName, name_off); fbb.AddStruct(ObjFields::kUniversePos, &upos);
            fbb.AddStruct(ObjFields::kPosition, &pos); fbb.AddStruct(ObjFields::kRotation, &rot);
            fbb.AddStruct(ObjFields::kScale, &scl); fbb.AddStruct(ObjFields::kColor, &col);
            fbb.AddElement<uint32_t>(ObjFields::kAnchorBodyId, obj.anchor_body_id, 0);
            fbb.AddElement<uint64_t>(ObjFields::kS2CellId, obj.s2_cell_id, 0);
            fbb.AddElement<uint8_t>(ObjFields::kUseLocalFrame, obj.use_local_frame, 0);
            fbb.AddElement<uint8_t>(ObjFields::kStateFlags, obj.state_flags, 0);
            fbb.AddElement<uint8_t>(ObjFields::kBodyKind, static_cast<uint8_t>(obj.body_kind), 0);
            fbb.AddStruct(ObjFields::kOrbit, &orb);
            fbb.AddOffset(ObjFields::kVisualPresetIds, vis_off);
            fbb.AddElement<uint8_t>(ObjFields::kVisualActiveMask, obj.visual_active_mask, 0x0FU);
            fbb.AddOffset(ObjFields::kMotionPresetIds, mot_off);
            fbb.AddElement<uint8_t>(ObjFields::kMotionActiveMask, obj.motion_active_mask, 0x0FU);
            fbb.AddOffset(ObjFields::kDeformParams, def_off);
            obj_offsets.push_back(flatbuffers::Offset<SceneObjectTableView>(fbb.EndTable(o_start)));
        }

        std::vector<FbAudioEvent> fb_aud; fb_aud.reserve(snapshot.audio_events.size());
        for (const auto& a : snapshot.audio_events) fb_aud.push_back({ a.source_entity_id, static_cast<uint8_t>(a.kind), a.material_or_timbre, static_cast<uint8_t>(a.lang), a.filter_mode, a.preset_id, a.target_preset_id, a.excitation_type, 0U, 0U, 0U, a.frequency_hz, a.amplitude, a.duration_sec, a.world_pos[0], a.world_pos[1], a.world_pos[2] });
        const auto aud_off = fbb.CreateVectorOfStructs(fb_aud);
        const auto vec_off = fbb.CreateVector(obj_offsets);
        const flatbuffers::uoffset_t s_start = fbb.StartTable();
        fbb.AddElement<uint32_t>(SnapFields::kTimelineId, snapshot.timeline_id, core::kDefaultTimelineId);
        fbb.AddElement<uint32_t>(SnapFields::kBranchId, snapshot.branch_id, core::kMainBranchId);
        fbb.AddElement<uint64_t>(SnapFields::kTick, snapshot.tick, 0);
        fbb.AddElement<double>(SnapFields::kSimTimeSec, snapshot.sim_time_sec, 0.0);
        fbb.AddElement<float>(SnapFields::kTimeScale, snapshot.time_scale, 1.0f);
        fbb.AddElement<uint8_t>(SnapFields::kPaused, snapshot.paused ? 1 : 0, 0);
        fbb.AddElement<uint64_t>(SnapFields::kProcessedCommands, snapshot.processed_commands, 0);
        fbb.AddElement<uint32_t>(SnapFields::kPhysicsBodyCount, snapshot.physics_body_count, 0);
        fbb.AddElement<uint32_t>(SnapFields::kLastHitCount, snapshot.last_hit_count, 0);
        fbb.AddElement<double>(SnapFields::kMetersPerUnit, snapshot.scale_config.meters_per_unit, 1000.0);
        fbb.AddElement<double>(SnapFields::kSwitchAltitude, snapshot.scale_config.surface_switch_altitude, 100.0);
        fbb.AddElement<int32_t>(SnapFields::kRebaseS2Level, snapshot.scale_config.rebase_s2_level, 12);
        fbb.AddElement<uint64_t>(SnapFields::kCausalRevision, snapshot.causal_revision, 0);
        fbb.AddElement<double>(SnapFields::kJulianDay, snapshot.julian_day, 2451545.0);
        fbb.AddElement<double>(SnapFields::kCosmicYearsAgo, snapshot.cosmic_years_ago, 0.0);
        fbb.AddElement<uint8_t>(SnapFields::kHostLang, static_cast<uint8_t>(snapshot.lang_policy.host_lang), 0);
        fbb.AddElement<uint8_t>(SnapFields::kLockGlobalLang, snapshot.lang_policy.lock_global_lang ? 1 : 0, 0);
        fbb.AddOffset(SnapFields::kObjects, vec_off); fbb.AddElement<uint32_t>(SnapFields::kRenderLayerMask, snapshot.render_layer_mask, core::SimLayerMask::LayerAllDefault); fbb.AddElement<uint32_t>(SnapFields::kSimLayerMask, snapshot.sim_layer_mask, core::SimLayerMask::LayerAllDefault); fbb.AddElement<uint32_t>(SnapFields::kStrategyTurn, snapshot.strategy_turn, 0U); fbb.AddOffset(SnapFields::kAudioEvents, aud_off); fbb.AddElement<uint64_t>(SnapFields::kProcessedEvents, snapshot.processed_events, 0ULL);
        fbb.Finish(flatbuffers::Offset<SnapshotTableView>(fbb.EndTable(s_start)), kFileIdentifier);
        const uint8_t* ptr = fbb.GetBufferPointer();
        return std::vector<uint8_t>(ptr, ptr + fbb.GetSize());
    }

    bool NetProtocol::DeserializeSnapshot(const uint8_t* data, size_t size, core::WorldSnapshot& out_snapshot) {
        if (!data || size < 8 || size > kMaxPacketBytes) return false;
        if (!flatbuffers::BufferHasIdentifier(data, kFileIdentifier)) return false;
        flatbuffers::Verifier verifier(data, size);
        const auto* view = flatbuffers::GetRoot<SnapshotTableView>(data);
        if (!view || !view->Verify(verifier)) return false;

        core::WorldSnapshot snap{};
        snap.timeline_id = view->timeline_id(); snap.branch_id = view->branch_id();
        snap.tick = view->tick(); snap.sim_time_sec = view->sim_time_sec();
        snap.time_scale = view->time_scale(); snap.paused = view->paused();
        snap.processed_commands = view->processed_commands();
        snap.physics_body_count = view->physics_body_count(); snap.last_hit_count = view->last_hit_count();
        snap.scale_config.meters_per_unit = view->meters_per_unit();
        snap.scale_config.surface_switch_altitude = view->switch_altitude();
        snap.scale_config.rebase_s2_level = view->rebase_s2_level();
snap.causal_revision = view->causal_revision();
        snap.julian_day = view->julian_day();
        snap.cosmic_years_ago = view->cosmic_years_ago();
        snap.lang_policy.host_lang = static_cast<core::LangCode>(std::min<uint8_t>(view->host_lang(), 3U));
        snap.lang_policy.lock_global_lang = view->lock_global_lang(); snap.render_layer_mask = view->render_layer_mask(); snap.sim_layer_mask = view->sim_layer_mask(); snap.strategy_turn = view->strategy_turn();
        if (const auto* av = view->audio_events()) {
            snap.audio_events.reserve(av->size());
            for (flatbuffers::uoffset_t i = 0; i < av->size(); ++i) {
                const auto* e = av->Get(i);
                if (e) snap.audio_events.push_back({ e->source_entity_id, static_cast<core::AudioEventKind>(e->kind), e->timbre, static_cast<core::LangCode>(e->lang), e->filter_mode, e->preset_id, e->target_preset_id, e->excitation_type, {0,0,0}, e->frequency_hz, e->amplitude, e->duration_sec, { e->px, e->py, e->pz } });
            }
        }

        if (const auto* objs = view->objects()) {
            snap.objects.reserve(objs->size());
            for (flatbuffers::uoffset_t i = 0; i < objs->size(); ++i) {
                const auto* item = objs->Get(i);
                if (!item) continue;
                core::ServerSceneObject obj{};
                obj.entity_id = item->entity_id(); obj.generation = item->generation();
                if (const auto* nm = item->name()) obj.name = nm->c_str();
                if (const auto* up = item->universe_pos()) obj.universe_pos = { up->x, up->y, up->z };
                if (const auto* p = item->position()) obj.position = { p->x, p->y, p->z };
                if (const auto* r = item->rotation()) obj.rotation = { r->x, r->y, r->z };
                if (const auto* s = item->scale()) obj.scale = { s->x, s->y, s->z };
                if (const auto* c = item->color()) obj.color = { c->r, c->g, c->b, c->a };
                obj.anchor_body_id = item->anchor_body_id(); obj.s2_cell_id = item->s2_cell_id();
                obj.use_local_frame = item->use_local_frame(); obj.state_flags = item->state_flags();
                obj.body_kind = static_cast<core::CelestialBodyKind>(item->body_kind());
                if (const auto* orb = item->orbit()) {
                    obj.orbit = { orb->parent_entity_id, orb->semi_major_axis, orb->eccentricity, orb->inclination_deg,
                        orb->raan_deg, orb->arg_periapsis_deg, orb->mean_anomaly_epoch_deg, orb->orbital_period_sec,
                        orb->body_radius, orb->rotation_period_sec, orb->axial_tilt_deg, orb->initial_rotation_deg };
                }
                if (const auto* vp = item->visual_preset_ids()) { for (size_t k = 0; k < std::min<size_t>(4, vp->size()); ++k) obj.visual_preset_ids.at(k) = vp->Get(static_cast<flatbuffers::uoffset_t>(k)); }
                obj.visual_active_mask = item->visual_active_mask();
                if (const auto* mp = item->motion_preset_ids()) { for (size_t k = 0; k < std::min<size_t>(4, mp->size()); ++k) obj.motion_preset_ids.at(k) = mp->Get(static_cast<flatbuffers::uoffset_t>(k)); }
                obj.motion_active_mask = item->motion_active_mask();
                if (const auto* dp = item->deform_params()) { for (size_t k = 0; k < std::min<size_t>(4, dp->size()); ++k) obj.deform_params.at(k) = dp->Get(static_cast<flatbuffers::uoffset_t>(k)); }
                snap.objects.push_back(std::move(obj));
            }
        }
        out_snapshot = std::move(snap);
        return true;
    }

} // namespace net