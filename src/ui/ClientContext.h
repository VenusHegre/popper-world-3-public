#pragma once

#include <SDL3/SDL.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>
#include "core/WorldTypes.h"
#include "render/CameraMath.h"
#include "render/Renderer3D.h"
#include "ui/InputRouter.h"

namespace net { class NetClientPool; }

namespace ui {

    struct ViewportCameraState {
        render::DoubleVec3 position_ssb{ 0.0, 5.0, -15.0 };
        float yaw = 0.0f;
        float pitch = -15.0f;
        float fov = 60.0f;
        float near_clip = 0.05f;
        float far_clip = 100000.0f;
        float move_speed = 12.0f;
        float zoom_step = 1.5f;
        float view_min_x = 0.0f, view_min_y = 0.0f;
        float view_max_x = 1280.0f, view_max_y = 720.0f;
        bool is_scene_hovered = false;
    };

    class SnapshotInterpolator {
    public:
        core::WorldSnapshot UpdateAndSample(const core::WorldSnapshot& incoming, float delta_time) {
            const bool same_stream = has_prev_ &&
                (incoming.timeline_id == curr_.timeline_id) &&
                (incoming.branch_id == curr_.branch_id) &&
                (incoming.causal_revision == curr_.causal_revision);

            if (!same_stream) {
                prev_ = incoming; curr_ = incoming; has_prev_ = true; accum_sec_ = 0.0f;
                return curr_;
            }
            if (incoming.tick != curr_.tick) {
                if (incoming.tick > curr_.tick && (incoming.tick - curr_.tick) <= 8ULL) {
                    prev_ = curr_; curr_ = incoming; accum_sec_ = 0.0f;
                } else {
                    prev_ = incoming; curr_ = incoming; accum_sec_ = 0.0f;
                }
            } else {
                curr_ = incoming;
            }
            if (curr_.paused || prev_.tick == curr_.tick) return curr_;

            const float step_dur = (1.0f / 16.0f) / std::clamp(curr_.time_scale, 0.1f, 50.0f);
            accum_sec_ += delta_time;
            const double alpha = std::clamp(static_cast<double>(accum_sec_ / std::max(0.001f, step_dur)), 0.0, 1.0);
            const float alphaf = static_cast<float>(alpha);

            core::WorldSnapshot out = curr_;
            for (auto& obj : out.objects) {
                const auto* prev_obj = prev_.FindObjectById(obj.entity_id);
                if (!prev_obj || prev_obj->generation != obj.generation) continue;
                for (size_t k = 0; k < 3; ++k) {
                    obj.universe_pos[k] = prev_obj->universe_pos[k] + (obj.universe_pos[k] - prev_obj->universe_pos[k]) * alpha;
                }
                obj.position.x = prev_obj->position.x + (obj.position.x - prev_obj->position.x) * alphaf;
                obj.position.y = prev_obj->position.y + (obj.position.y - prev_obj->position.y) * alphaf;
                obj.position.z = prev_obj->position.z + (obj.position.z - prev_obj->position.z) * alphaf;
                auto lerp_ang = [alphaf](float a, float b) noexcept {
                    return a + (std::fmod(b - a + 540.0f, 360.0f) - 180.0f) * alphaf;
                };
                obj.rotation.x = lerp_ang(prev_obj->rotation.x, obj.rotation.x);
                obj.rotation.y = lerp_ang(prev_obj->rotation.y, obj.rotation.y);
                obj.rotation.z = lerp_ang(prev_obj->rotation.z, obj.rotation.z);
            }
            return out;
        }

    private:
        bool has_prev_ = false;
        float accum_sec_ = 0.0f;
        core::WorldSnapshot prev_{};
        core::WorldSnapshot curr_{};
    };

    // 獨立內嵌遊戲視口實例（支援單開全螢幕、多開畫中畫、獨立焦點與獨立五區 HUD）
    struct WorldViewportInstance {
        uint32_t viewport_id = 1U;
        bool open = true;
        std::string server_key = "local";
        std::string title_label = "主世界";
        std::string branch_label = "主分支";
        bool show_chronology_panel = false;
        bool show_data_panel = false;
        bool show_book_panel = false;
        bool show_world_panel = false;
        bool show_sqlite_panel = false;
        bool show_data_comp_panel = false;
        bool show_rule_comp_panel = false;
        bool show_motion_comp_panel = false;
        bool show_visual_comp_panel = false;
        bool show_audio_comp_panel = false;
        std::vector<HotkeySlot> hotkeys{
            { "1", "", "", false }, { "2", "", "", false }, { "3", "", "", false }, { "4", "", "", false },
            { "5", "", "", false }, { "6", "", "", false }, { "7", "", "", false }, { "8", "", "", false },
            { "9", "", "", false }, { "0", "", "", false }, { "-", "", "", false }, { "=", "", "", false },
            { "Q", "", "", false }, { "E", "", "", false }, { "R", "", "", false }, { "T", "", "", false },
            { "G", "", "", false }, { "Z", "", "", false }, { "X", "", "", false }, { "C", "", "", false },
            { "V", "", "", false }, { "B", "", "", false }, { "A1", "", "", false }, { "A2", "", "", false }
        };
        core::TimelineID timeline_id = core::kDefaultTimelineId;
        core::BranchID branch_id = core::kMainBranchId;
        uint64_t target_tick = 0ULL;
        bool follow_live = true;
        bool foresight_mode = false;
        uint32_t foresight_entity_id = core::kInvalidEntityId;

        ViewportCameraState camera{};
        InputRouterState input_state{};
        SnapshotInterpolator interpolator{};
        core::WorldSnapshot cached_snapshot{};

        bool is_maximized = false;
        bool is_fullscreen = false;
        bool is_minimized = false;
        bool restore_geometry_pending = false;
        bool bring_to_front_pending = false;
        bool geometry_initialized = false;
        float win_x = 0.0f, win_y = 44.0f;
        float win_w = 1120.0f, win_h = 780.0f;
        render::Renderer3D* renderer = nullptr;
        render::OffscreenViewportTarget render_target{};
        render::OffscreenViewportTarget preview_target{};
        render::OffscreenViewportTarget visual_preview_target{};
        SDL_GPUTextureSamplerBinding imgui_tex_binding{};
        uint64_t last_rendered_tick = UINT64_MAX;
        double last_cam_x = 1e30, last_cam_y = 1e30, last_cam_z = 1e30;
        float last_cam_yaw = -999.0f, last_cam_pitch = -999.0f;
        uint32_t last_selected_id = UINT32_MAX;
        uint32_t last_render_w = 0U, last_render_h = 0U;
        uint64_t perf_last_tick = UINT64_MAX;
        double perf_last_sample_time = -1.0;
        uint64_t perf_accum_ticks = 0;
        float perf_e_rate = 0.0f;
        float perf_f_rate = 60.0f;
        uint64_t perf_last_ev_count = 0ULL;
        float graph_pan_x = 0.0f;
        float graph_pan_y = 0.0f;
        float graph_zoom = 1.0f;
        uint16_t saved_hud_mask = 0x1FFU;
    };

    // 可擴充之訪客權限分層（預留未來細分多層權限，最高層等同管理員）
    enum class GuestPermissionTier : uint8_t {
        StandardGuest = 0,   // 標準訪客：單一視口、僅能進出大廳與受許可世界
        AdminEquivalent = 255 // 最高訪客：權限等同管理員，解鎖創世與多視口操作
    };

    struct ServerBookmark {
        std::string key{};
        std::string ip{};
        uint16_t port = 27015;
    };

    struct ClientContext {
        render::Renderer3D* renderer = nullptr;
        net::NetClientPool* net_pool = nullptr;
        std::unordered_map<std::string, GuestPermissionTier> server_guest_tiers{};

        bool HasAdminPrivilege(const std::string& server_key) const noexcept {
            if (server_key.empty() || server_key == "local") return true;
            auto it = server_guest_tiers.find(server_key);
            return (it != server_guest_tiers.end() && it->second == GuestPermissionTier::AdminEquivalent);
        }

        std::vector<WorldViewportInstance> viewports{};
        std::vector<ServerBookmark> server_history{};
        bool server_history_loaded = false;
uint32_t next_viewport_id = 1U;
        uint32_t active_viewport_id = 0U;
        uint32_t fullscreen_vp_id = 0U;
        bool master_fullscreen = false;
        bool hover_activate_viewport = false;
        bool auto_hide_shell_bar = false;
        bool auto_hide_vp_title = false;
        core::LangCode global_lang = core::LangCode::ZhTW;
        std::string lobby_server_key = "local";
        core::TimelineID lobby_timeline_id = 0U;
        core::BranchID lobby_branch_id = 0U;
        bool request_grid_tile = false;
        bool show_license_popup = false;
        bool show_old_world_popup = false;
        bool show_new_world_popup = false;
        bool show_settings_popup = false;
        bool global_edge_pan = false;
        bool ui_hidden_all = false;
        core::TimelineID next_world_tid = 1U;
        uint32_t corner_drag_vp = 0U;
        int corner_drag_mode = 0;
        float corner_anchor_x = 0.0f;
        float corner_anchor_y = 0.0f;

        bool app_running = true;
        bool audio_presets_dirty = true;
        uint32_t visual_presets_version = 1U;
        uint32_t audio_presets_version = 1U;
        std::string sqlite_status = "SQLite: 未初始化";
        std::string flatbuffers_status = "FlatBuffers: 未初始化";

        WorldViewportInstance* FindActiveViewport() noexcept {
            if (active_viewport_id == 0U) return nullptr;
            for (auto& vp : viewports) {
                if (vp.open && vp.viewport_id == active_viewport_id) return &vp;
            }
            active_viewport_id = 0U;
            return nullptr;
        }
    };

} // namespace ui

