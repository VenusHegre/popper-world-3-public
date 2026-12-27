#define NOMINMAX
#include "ui/InputRouter.h"
#include "ui/ClientContext.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <imgui.h>
#include <imgui_internal.h>

namespace ui {

    namespace {
        constexpr float kPi = 3.14159265358979323846f;
        constexpr float kTopBarHeight = 42.0f;

        struct Vec3d {
            double x = 0.0;
            double y = 0.0;
            double z = 0.0;
        };

        // 直接取渲染管線 View 矩陣的轉置（逆旋轉）三個列向量，保證與螢幕顯示 100% 嚴格正交對齊
        void ComputeCameraBasis(float yaw_deg, float pitch_deg, Vec3d& out_right, Vec3d& out_up, Vec3d& out_fwd) noexcept {
            const std::array<float, 16> v = render::CameraMath::BuildCameraRelativeViewMatrix(yaw_deg, pitch_deg);
            out_right = { static_cast<double>(v[0]), static_cast<double>(v[4]), static_cast<double>(v[8]) };
            out_up    = { static_cast<double>(v[1]), static_cast<double>(v[5]), static_cast<double>(v[9]) };
            out_fwd   = { static_cast<double>(v[2]), static_cast<double>(v[6]), static_cast<double>(v[10]) };
        }

        Vec3d ComputeForward(float yaw_deg, float pitch_deg) noexcept {
            Vec3d r{}, u{}, f{};
            ComputeCameraBasis(yaw_deg, pitch_deg, r, u, f);
            return f;
        }

        Vec3d ComputeHorizontalForward(float yaw_deg) noexcept {
            Vec3d r{}, u{}, f{};
            ComputeCameraBasis(yaw_deg, 0.0f, r, u, f);
            return f;
        }

        Vec3d ComputeRight(float yaw_deg) noexcept {
            Vec3d r{}, u{}, f{};
            ComputeCameraBasis(yaw_deg, 0.0f, r, u, f);
            return r;
        }
        bool ProjectEntityScreenBounds(
            const render::Renderer3D& renderer,
            const core::ServerSceneObject& obj,
            const ViewportCameraState& camera,
            int screen_w,
            int screen_h,
            float& out_min_x,
            float& out_min_y,
            float& out_max_x,
            float& out_max_y
        ) noexcept {
            const float hx = std::max(0.15f, obj.scale.x * 0.5f);
            const float hy = std::max(0.15f, obj.scale.y * 0.5f);
            const float hz = std::max(0.15f, obj.scale.z * 0.5f);

            const float rad_y = obj.rotation.y * kPi / 180.0f;
            const float cy = std::cos(rad_y);
            const float sy = std::sin(rad_y);

            bool any_valid = false;
            out_min_x = 1e9f;
            out_min_y = 1e9f;
            out_max_x = -1e9f;
            out_max_y = -1e9f;

            const std::array<float, 2> signs{ -1.0f, 1.0f };
            for (float sx : signs) {
                for (float sy_sign : signs) {
                    for (float sz : signs) {
                        const float lx = sx * hx;
                        const float ly = sy_sign * hy;
                        const float lz = sz * hz;
                        const float rx = lx * cy - lz * sy;
                        const float rz = lx * sy + lz * cy;

                        const render::DoubleVec3 corner_ssb{
                            obj.universe_pos.at(0) + static_cast<double>(rx),
                            obj.universe_pos.at(1) + static_cast<double>(ly),
                            obj.universe_pos.at(2) + static_cast<double>(rz)
                        };

                        SDL_FPoint pt{};
                        if (renderer.ProjectWorldToScreen(
                            corner_ssb,
                            camera.position_ssb,
                            camera.yaw,
                            camera.pitch,
                            camera.fov,
                            screen_w,
                            screen_h,
                            pt
                        )) {
                            out_min_x = std::min(out_min_x, pt.x);
                            out_min_y = std::min(out_min_y, pt.y);
                            out_max_x = std::max(out_max_x, pt.x);
                            out_max_y = std::max(out_max_y, pt.y);
                            any_valid = true;
                        }
                    }
                }
            }
            return any_valid;
        }
        uint32_t PickNearestEntityId(
            const render::Renderer3D& renderer,
            float click_x,
            float click_y,
            int screen_w,
            int screen_h,
            const core::WorldSnapshot& snapshot,
            const ViewportCameraState& camera
        ) noexcept {
            uint32_t best_id = core::kInvalidEntityId;
            float best_dist_sq = 36.0f * 36.0f;

            for (const auto& obj : snapshot.objects) {
                const render::DoubleVec3 obj_ssb{
                    obj.universe_pos.at(0),
                    obj.universe_pos.at(1),
                    obj.universe_pos.at(2)
                };
                SDL_FPoint pt{};
                if (!renderer.ProjectWorldToScreen(
                    obj_ssb,
                    camera.position_ssb,
                    camera.yaw,
                    camera.pitch,
                    camera.fov,
                    screen_w,
                    screen_h,
                    pt
                )) {
                    continue;
                }
                const float dx = pt.x - click_x;
                const float dy = pt.y - click_y;
                const float d2 = dx * dx + dy * dy;
                if (d2 < best_dist_sq) {
                    best_dist_sq = d2;
                    best_id = obj.entity_id;
                }
            }
            return best_id;
        }
    } // namespace

    const char* InputRouter::GetModeName(ControlMode mode) noexcept {
        switch (mode) {
        case ControlMode::GrandStrategy: case ControlMode::GodMode: return "非即時 (上帝/大戰略/AVG)";
        case ControlMode::RTS:           return "RTS";
        case ControlMode::MMO:           return "MMO";
        case ControlMode::ActFps:        return "ACT/FPS";
        }
        return "未知";
    }

    void InputRouter::HandleEvent(
        const SDL_Event& event,
        SDL_Window* window,
        const render::Renderer3D& renderer,
        core::ICommandSink& sink,
        const core::WorldSnapshot& snapshot,
        ViewportCameraState& camera,
        InputRouterState& state
    ) const {
        ImGuiIO& io = ImGui::GetIO();

        if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN) {
            if (io.WantCaptureMouse) {
                return;
            }
            int w = 0, h = 0;
            if (window) {
                SDL_GetWindowSize(window, &w, &h);
            }

            if (event.button.button == SDL_BUTTON_RIGHT) {
                if (state.mode == ControlMode::MMO && state.is_mmo_trail_casting) {
                    state.is_mmo_trail_casting = false;
                    state.mmo_trail_elapsed_sec = 0.0f;
                    state.mmo_cast_trail.clear();
                    state.PushLog("[MMO] 已右鍵取消軌跡施法");
                    return;
                }
                if (state.mode == ControlMode::GrandStrategy) {
                    const uint32_t hit_id = PickNearestEntityId(renderer, event.button.x, event.button.y, w, h, snapshot, camera);
                    if (const auto* hit_obj = snapshot.FindObjectById(hit_id)) {
                        state.selected_entity_id = hit_id;
                        state.multi_selected_ids = { hit_id };
                        state.popup_npc_interact = true;
                        state.PushLog("[大戰略] 檢視目標: " + hit_obj->name);
            }
        }
                else if (state.mode == ControlMode::ActFps && state.act_crosshair_locked) {
                    state.act_crosshair_locked = false;
                    if (window) SDL_SetWindowRelativeMouseMode(window, false);
                    state.PushLog("[ACT/FPS] 已解除準心鎖定");
                }
                else {
            state.is_right_dragging = true;
            if (window) SDL_SetWindowRelativeMouseMode(window, true);
            if (state.mode == ControlMode::RTS && !state.multi_selected_ids.empty()) {
                const Vec3d fwd = ComputeHorizontalForward(camera.yaw);
                for (uint32_t uid : state.multi_selected_ids) {
                    if (const auto* u = snapshot.FindObjectById(uid); u && u->body_kind == core::CelestialBodyKind::None) {
                        core::WorldCommand ic{}; ic.type = core::CommandType::SetUnitIntent; ic.timeline_id = snapshot.timeline_id; ic.branch_id = snapshot.branch_id;
                        ic.target_entity_id = uid; ic.enum_val = 1; ic.scalar = 5.0f;
                        ic.vec3_a = { u->position.x + static_cast<float>(fwd.x * 6.0), u->position.y, u->position.z + static_cast<float>(fwd.z * 6.0) };
                        sink.SubmitCommand(ic);
                    }
                }
                state.PushLog("[RTS] 已指派單位移動意圖 (UnitIntent)");
            }
            else if (state.mode == ControlMode::MMO) {
                if (const auto* target = snapshot.FindObjectById(state.selected_entity_id)) {
                    state.popup_npc_interact = true;
                    state.PushLog("[MMO] 叫出目標互動面板: " + target->name);
                }
            }
            }
            }
            else if (event.button.button == SDL_BUTTON_LEFT) {
                if (state.mode == ControlMode::RTS) {
                    if (event.button.clicks >= 2) {
                        const uint32_t hit_id = PickNearestEntityId(renderer, event.button.x, event.button.y, w, h, snapshot, camera);
                        if (const auto* hit_obj = snapshot.FindObjectById(hit_id)) {
                            const std::string target_name = hit_obj->name;
                            state.multi_selected_ids.clear();
                            for (const auto& obj : snapshot.objects) {
                                if (obj.name == target_name) {
                                    state.multi_selected_ids.push_back(obj.entity_id);
                                }
                            }
                            state.selected_entity_id = hit_id;
                            state.PushLog("[RTS] 雙擊同類全選 (" + target_name + ") 共 " + std::to_string(state.multi_selected_ids.size()) + " 個");
                        }
                    }
                    else {
                        state.is_box_selecting = true;
                        state.box_start = { event.button.x, event.button.y };
                        state.box_current = { event.button.x, event.button.y };
                    }
                }
                else if (state.mode == ControlMode::GrandStrategy) {
                    const uint32_t hit_id = PickNearestEntityId(renderer, event.button.x, event.button.y, w, h, snapshot, camera);
                    state.selected_entity_id = hit_id;
                    state.multi_selected_ids.clear();
                    if (hit_id != core::kInvalidEntityId) {
                        state.multi_selected_ids.push_back(hit_id);
                    }
                }
                else if (state.mode == ControlMode::MMO) {
                    const uint32_t hit_id = PickNearestEntityId(renderer, event.button.x, event.button.y, w, h, snapshot, camera);
                    if (const auto* hit_obj = snapshot.FindObjectById(hit_id)) {
                        state.selected_entity_id = hit_id;
                        state.multi_selected_ids = { hit_id };
                        if (event.button.clicks >= 2) {
                            state.popup_npc_interact = true;
                            state.PushLog("[MMO] 雙擊持續攻擊/開啟互動: " + hit_obj->name);
                        }
                    }
                    else {
                        state.is_mmo_trail_casting = true;
                        state.mmo_trail_elapsed_sec = 0.0f;
                        state.mmo_cast_trail.clear();
                        state.mmo_cast_trail.push_back({ event.button.x, event.button.y });
                    }
                }
                else if (state.mode == ControlMode::ActFps) {
                    if (!state.act_crosshair_locked) {
                        state.act_crosshair_locked = true;
                        if (window) SDL_SetWindowRelativeMouseMode(window, true);
                        state.PushLog("[ACT/FPS] 已鎖定準心（右鍵解除，滾輪切換第一/第三人稱）");
                    } else {
                        const Vec3d fwd = ComputeForward(camera.yaw, camera.pitch);
                        core::WorldCommand fc{}; fc.type = core::CommandType::FireProjectile; fc.timeline_id = snapshot.timeline_id; fc.branch_id = snapshot.branch_id;
                        fc.target_entity_id = state.selected_entity_id;
                        fc.vec3_a = { static_cast<float>(camera.position_ssb.x + fwd.x * 1.2), static_cast<float>(camera.position_ssb.y + fwd.y * 1.2), static_cast<float>(camera.position_ssb.z + fwd.z * 1.2) };
                        fc.vec3_b = { static_cast<float>(fwd.x * 24.0), static_cast<float>(fwd.y * 24.0), static_cast<float>(fwd.z * 24.0) };
                        sink.SubmitCommand(fc);
                        state.PushLog("[ACT/FPS] 發射遠程彈道投射物");
                    }
                }
            }
            else if (event.button.button == SDL_BUTTON_MIDDLE) {
                if (state.mode == ControlMode::MMO) {
                    camera.yaw += 180.0f;
                    if (camera.yaw > 180.0f) camera.yaw -= 360.0f;
                    if (camera.yaw < -180.0f) camera.yaw += 360.0f;
                }
            }
        }
        else if (event.type == SDL_EVENT_MOUSE_BUTTON_UP) {
            if (event.button.button == SDL_BUTTON_RIGHT) {
                if (state.is_right_dragging) {
                    state.is_right_dragging = false;
                    if (window) {
                        SDL_SetWindowRelativeMouseMode(window, false);
                    }
                }
            }
            else if (event.button.button == SDL_BUTTON_LEFT) {
                if (state.mode == ControlMode::RTS && state.is_box_selecting) {
                    state.is_box_selecting = false;
                    state.box_current = { event.button.x, event.button.y };

                    const float min_x = std::min(state.box_start.x, state.box_current.x);
                    const float max_x = std::max(state.box_start.x, state.box_current.x);
                    const float min_y = std::min(state.box_start.y, state.box_current.y);
                    const float max_y = std::max(state.box_start.y, state.box_current.y);

                    int w = 0, h = 0;
                    if (window) {
                        SDL_GetWindowSize(window, &w, &h);
                    }

                    state.multi_selected_ids.clear();
                    if ((max_x - min_x) < 6.0f && (max_y - min_y) < 6.0f) {
                        const uint32_t hit_id = PickNearestEntityId(renderer, event.button.x, event.button.y, w, h, snapshot, camera);
                        state.selected_entity_id = hit_id;
                        if (hit_id != core::kInvalidEntityId) {
                            state.multi_selected_ids.push_back(hit_id);
                        }
                    }
                    else {
                        for (const auto& obj : snapshot.objects) {
                            float emin_x = 0.0f, emin_y = 0.0f, emax_x = 0.0f, emax_y = 0.0f;
                            if (ProjectEntityScreenBounds(
                                renderer,
                                obj,
                                camera,
                                w,
                                h,
                                emin_x, emin_y, emax_x, emax_y
                            )) {
                                const bool overlap = !(emax_x < min_x || emin_x > max_x || emax_y < min_y || emin_y > max_y);
                    if (overlap) {
                        state.multi_selected_ids.push_back(obj.entity_id);
                    }
                }
            }
            if (!state.multi_selected_ids.empty()) {
                state.selected_entity_id = state.multi_selected_ids.front();
                state.PushLog("[RTS] 框選單位共 " + std::to_string(state.multi_selected_ids.size()) + " 個");
            }
                    }
                }
                else if (state.mode == ControlMode::MMO && state.is_mmo_trail_casting) {
                    state.is_mmo_trail_casting = false;
                    if (state.mmo_cast_trail.size() >= 4) {
                        state.PushLog("[MMO] 完成軌跡施放技能 (取樣點數: " + std::to_string(state.mmo_cast_trail.size()) + ")");
                    }
                    state.mmo_cast_trail.clear();
                }
            }
        }
        else if (event.type == SDL_EVENT_MOUSE_MOTION) {
            if (state.is_right_dragging || (state.mode == ControlMode::ActFps && state.act_crosshair_locked)) {
                camera.yaw += event.motion.xrel * state.mouse_sensitivity;
                camera.pitch -= event.motion.yrel * state.mouse_sensitivity;
                camera.pitch = std::clamp(camera.pitch, -89.0f, 89.0f);
            }
            else if (state.mode == ControlMode::RTS && state.is_box_selecting) {
                state.box_current = { event.motion.x, event.motion.y };
            }
            else if (state.mode == ControlMode::MMO && state.is_mmo_trail_casting) {
                state.mmo_cast_trail.push_back({ event.motion.x, event.motion.y });
            }
        }
        else if (event.type == SDL_EVENT_MOUSE_WHEEL) {
            if (io.WantCaptureMouse && !camera.is_scene_hovered) return;
            if (state.mode == ControlMode::ActFps) {
                state.act_third_person_dist = std::clamp(state.act_third_person_dist - event.wheel.y * 1.5f, 0.0f, 12.0f);
                return;
            }
            if (std::abs(event.wheel.y) < 0.05f) return;
            const int dir = (event.wheel.y > 0.0f) ? 1 : -1;
            double tx = 0.0, ty = 0.0, tz = 0.0, min_dist = 0.05;
            const auto* anchor = snapshot.FindObjectById(state.selected_entity_id);
            if (anchor) {
                tx = anchor->universe_pos.at(0); ty = anchor->universe_pos.at(1); tz = anchor->universe_pos.at(2);
                min_dist = std::max(0.05, 0.5 * static_cast<double>(std::max({ anchor->scale.x, anchor->scale.y, anchor->scale.z })) + 0.15);
            }
            const double vx = camera.position_ssb.x - tx, vy = camera.position_ssb.y - ty, vz = camera.position_ssb.z - tz;
            const double dist = std::sqrt(vx * vx + vy * vy + vz * vz);
            const double mul = std::pow(1.07, -static_cast<double>(dir));
            const double next_d = std::max(min_dist, (dist > 1e-6) ? (dist * mul) : min_dist);
            if (dist > 1e-6) {
                const double r = next_d / dist;
                camera.position_ssb = { tx + vx * r, ty + vy * r, tz + vz * r };
            } else {
                const Vec3d f = ComputeForward(camera.yaw, camera.pitch);
                camera.position_ssb = { tx - f.x * min_dist, ty - f.y * min_dist, tz - f.z * min_dist };
            }
        }
        else if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat) {
            if (event.key.scancode == SDL_SCANCODE_RETURN && (event.key.mod & SDL_KMOD_ALT) != 0 && window) {
                SDL_SetWindowFullscreen(window, (SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN) == 0);
                return;
            }
            if ((event.key.scancode == SDL_SCANCODE_RETURN || event.key.scancode == SDL_SCANCODE_KP_ENTER) && !io.WantCaptureKeyboard) {
                state.show_bottom_hud = true; state.focus_chat_input = true; return;
            }
            if (!io.WantCaptureKeyboard) {
                const auto* sel_obj = snapshot.FindObjectById(state.selected_entity_id);
                const bool can_possess = (sel_obj != nullptr && sel_obj->body_kind == core::CelestialBodyKind::None);
                auto switch_mode = [&](ControlMode next_m, bool possess_flag, bool lock_aim) {
                    if (state.selected_entity_id != core::kInvalidEntityId) {
                        core::WorldCommand pc{}; pc.type = core::CommandType::SetPlayerPossessed;
                        pc.timeline_id = snapshot.timeline_id; pc.branch_id = snapshot.branch_id;
                        pc.target_entity_id = state.selected_entity_id; pc.flag = possess_flag;
                        sink.SubmitCommand(pc);
                    }
                    state.mode = next_m; state.act_crosshair_locked = lock_aim;
                    if (window) SDL_SetWindowRelativeMouseMode(window, lock_aim);
                    state.PushLog(std::string("[模式切換] ") + GetModeName(next_m));
                };
                if (event.key.scancode == SDL_SCANCODE_F1) { switch_mode(ControlMode::GodMode, false, false); return; }
                if (event.key.scancode == SDL_SCANCODE_F2) { switch_mode(ControlMode::GrandStrategy, false, false); return; }
                if (event.key.scancode == SDL_SCANCODE_F3 && can_possess) { switch_mode(ControlMode::RTS, false, false); return; }
                if (event.key.scancode == SDL_SCANCODE_F4 && can_possess) { switch_mode(ControlMode::MMO, true, false); return; }
                if (event.key.scancode == SDL_SCANCODE_F5 && can_possess) { switch_mode(ControlMode::ActFps, true, true); return; }
                if (event.key.scancode == SDL_SCANCODE_F && (state.mode == ControlMode::MMO || state.mode == ControlMode::ActFps) && sel_obj) {
                    state.popup_npc_interact = true; state.PushLog("[互動] 與目標互動: " + sel_obj->name); return;
                }
            }
            if (event.key.scancode == SDL_SCANCODE_SPACE && !io.WantCaptureKeyboard) {
                if (state.mode == ControlMode::GrandStrategy || state.mode == ControlMode::RTS) {
                    core::WorldCommand cmd{}; cmd.type = core::CommandType::SetServerPaused;
                    cmd.timeline_id = snapshot.timeline_id; cmd.branch_id = snapshot.branch_id;
                    cmd.client_tick = snapshot.tick; cmd.flag = !snapshot.paused; sink.SubmitCommand(cmd);
                } else if (state.mode == ControlMode::MMO) { state.PushLog("[MMO] 觸發跳躍 / 輕功"); }
            }
        }
    }

    void InputRouter::UpdateContinuous(SDL_Window* window, float delta_time, core::ICommandSink& sink, const core::WorldSnapshot& snapshot, ViewportCameraState& camera, InputRouterState& state) const {
        (void)sink; (void)snapshot;
        ImGuiIO& io = ImGui::GetIO();
        if (state.is_mmo_trail_casting) {
            state.mmo_trail_elapsed_sec += delta_time;
            if (state.enable_mmo_trail_timeout && state.mmo_trail_elapsed_sec >= state.mmo_trail_timeout_sec) {
                state.is_mmo_trail_casting = false; state.mmo_trail_elapsed_sec = 0.0f; state.mmo_cast_trail.clear();
                state.PushLog("[MMO] 軌跡施法逾時已自動取消");
            }
        }
        const double speed = static_cast<double>(camera.move_speed * delta_time);
        Vec3d right{}, cam_up{}, fwd{}; ComputeCameraBasis(camera.yaw, camera.pitch, right, cam_up, fwd);
        const Vec3d h_fwd = ComputeHorizontalForward(camera.yaw);
        bool manual_move = false;
        if (!io.WantCaptureKeyboard) {
            if (const bool* ks = SDL_GetKeyboardState(nullptr)) {
                if (ks[SDL_SCANCODE_W]) { camera.position_ssb.x += fwd.x * speed; camera.position_ssb.y += fwd.y * speed; camera.position_ssb.z += fwd.z * speed; manual_move = true; }
                if (ks[SDL_SCANCODE_S]) { camera.position_ssb.x -= fwd.x * speed; camera.position_ssb.y -= fwd.y * speed; camera.position_ssb.z -= fwd.z * speed; manual_move = true; }
                if (ks[SDL_SCANCODE_D]) { camera.position_ssb.x += right.x * speed; camera.position_ssb.y += right.y * speed; camera.position_ssb.z += right.z * speed; manual_move = true; }
                if (ks[SDL_SCANCODE_A]) { camera.position_ssb.x -= right.x * speed; camera.position_ssb.y -= right.y * speed; camera.position_ssb.z -= right.z * speed; manual_move = true; }
                if (ks[SDL_SCANCODE_E]) { camera.position_ssb.x += cam_up.x * speed; camera.position_ssb.y += cam_up.y * speed; camera.position_ssb.z += cam_up.z * speed; manual_move = true; }
                if (ks[SDL_SCANCODE_Q]) { camera.position_ssb.x -= cam_up.x * speed; camera.position_ssb.y -= cam_up.y * speed; camera.position_ssb.z -= cam_up.z * speed; manual_move = true; }
            }
        }
        const bool allow_edge = (state.mode == ControlMode::GrandStrategy || state.mode == ControlMode::RTS);
        if (!state.is_right_dragging && state.enable_edge_pan && allow_edge && window && (SDL_GetWindowFlags(window) & SDL_WINDOW_INPUT_FOCUS) != 0) {
            float mx = 0.0f, my = 0.0f; SDL_GetMouseState(&mx, &my);
            const float x0 = camera.view_min_x, y0 = camera.view_min_y, x1 = camera.view_max_x, y1 = camera.view_max_y;
            if ((x1 - x0) > 60.0f && (y1 - y0) > 60.0f && mx >= (x0 - 2.0f) && mx <= (x1 + 2.0f) && my >= (y0 - 2.0f) && my <= (y1 + 2.0f)) {
                const float m = state.edge_pan_margin;
                if (mx <= x0 + m) { camera.position_ssb.x -= right.x * speed; camera.position_ssb.z -= right.z * speed; }
                else if (mx >= x1 - m) { camera.position_ssb.x += right.x * speed; camera.position_ssb.z += right.z * speed; }
                if (my <= y0 + m) { camera.position_ssb.x += h_fwd.x * speed; camera.position_ssb.z += h_fwd.z * speed; }
                else if (my >= y1 - m) { camera.position_ssb.x -= h_fwd.x * speed; camera.position_ssb.z -= h_fwd.z * speed; }
            }
        }
    }
} // namespace ui

