#include "ui/ViewportWindowManager.h"
#include "ui/GameHUD.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <imgui.h>
#include "net/NetClientPool.h"
#include <sqlite3.h>

namespace ui {
    uint32_t GetVisualPresetsAssetVersion() noexcept;
    namespace {

        void UpdateAnchoredCornerDrag(ClientContext& ctx, WorldViewportInstance& vp, float work_x, float work_y, float work_w, float work_h) {
            if (ctx.corner_drag_vp != vp.viewport_id) return;
            if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) { ctx.corner_drag_vp = 0U; ctx.corner_drag_mode = 0; return; }
            const ImVec2 mp = ImGui::GetMousePos();
            const float min_w = 260.0f, min_h = 200.0f;
            const float max_x = work_x + work_w + 4096.0f, max_y = work_y + work_h + 4096.0f;
            const float min_x = work_x - 4096.0f, min_y = work_y - 4096.0f;

            if (ctx.corner_drag_mode == 1) {
                const float nx = std::clamp(mp.x, min_x, ctx.corner_anchor_x - min_w);
                const float ny = std::clamp(mp.y, min_y, ctx.corner_anchor_y - min_h);
                vp.win_x = nx; vp.win_y = ny; vp.win_w = ctx.corner_anchor_x - nx; vp.win_h = ctx.corner_anchor_y - ny;
            } else if (ctx.corner_drag_mode == 2) {
                const float rx = std::clamp(mp.x, ctx.corner_anchor_x + min_w, max_x);
                const float ny = std::clamp(mp.y, min_y, ctx.corner_anchor_y - min_h);
                vp.win_x = ctx.corner_anchor_x; vp.win_y = ny; vp.win_w = rx - ctx.corner_anchor_x; vp.win_h = ctx.corner_anchor_y - ny;
            } else if (ctx.corner_drag_mode == 3) {
                const float nx = std::clamp(mp.x, min_x, ctx.corner_anchor_x - min_w);
                const float by = std::clamp(mp.y, ctx.corner_anchor_y + min_h, max_y);
                vp.win_x = nx; vp.win_y = ctx.corner_anchor_y; vp.win_w = ctx.corner_anchor_x - nx; vp.win_h = by - ctx.corner_anchor_y;
            } else if (ctx.corner_drag_mode == 4) {
                const float rx = std::clamp(mp.x, ctx.corner_anchor_x + min_w, max_x);
                const float by = std::clamp(mp.y, ctx.corner_anchor_y + min_h, max_y);
                vp.win_x = ctx.corner_anchor_x; vp.win_y = ctx.corner_anchor_y; vp.win_w = rx - ctx.corner_anchor_x; vp.win_h = by - ctx.corner_anchor_y;
            }
        }

        void DetectFourCornersPreBegin(ClientContext& ctx, WorldViewportInstance& vp, bool is_active) {
            (void)is_active;
            if (vp.is_maximized || vp.is_minimized) return;
            const ImVec2 p(vp.win_x, vp.win_y);
            const ImVec2 s(vp.win_w, vp.win_h);
            const ImVec2 mp = ImGui::GetMousePos();
            const float g = 16.0f;
            ImDrawList* fg = ImGui::GetForegroundDrawList();

            const bool tl = (mp.x >= p.x - 2.0f && mp.x <= p.x + g && mp.y >= p.y - 2.0f && mp.y <= p.y + g);
            const bool tr = (mp.x >= p.x + s.x - g && mp.x <= p.x + s.x + 2.0f && mp.y >= p.y - 2.0f && mp.y <= p.y + g);
            const bool bl = (mp.x >= p.x - 2.0f && mp.x <= p.x + g && mp.y >= p.y + s.y - g && mp.y <= p.y + s.y + 2.0f);
            const bool br = (mp.x >= p.x + s.x - g && mp.x <= p.x + s.x + 2.0f && mp.y >= p.y + s.y - g && mp.y <= p.y + s.y + 2.0f);

            if (tl || (ctx.corner_drag_vp == vp.viewport_id && ctx.corner_drag_mode == 1)) {
                ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNWSE);
                fg->AddTriangleFilled(p, ImVec2(p.x + g, p.y), ImVec2(p.x, p.y + g), IM_COL32(90, 210, 255, 230));
                if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) { ctx.corner_drag_vp = vp.viewport_id; ctx.corner_drag_mode = 1; ctx.corner_anchor_x = p.x + s.x; ctx.corner_anchor_y = p.y + s.y; }
            } else if (tr || (ctx.corner_drag_vp == vp.viewport_id && ctx.corner_drag_mode == 2)) {
                ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNESW);
                fg->AddTriangleFilled(ImVec2(p.x + s.x, p.y), ImVec2(p.x + s.x - g, p.y), ImVec2(p.x + s.x, p.y + g), IM_COL32(90, 210, 255, 230));
                if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) { ctx.corner_drag_vp = vp.viewport_id; ctx.corner_drag_mode = 2; ctx.corner_anchor_x = p.x; ctx.corner_anchor_y = p.y + s.y; }
            } else if (bl || (ctx.corner_drag_vp == vp.viewport_id && ctx.corner_drag_mode == 3)) {
                ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNESW);
                fg->AddTriangleFilled(ImVec2(p.x, p.y + s.y), ImVec2(p.x + g, p.y + s.y), ImVec2(p.x, p.y + s.y - g), IM_COL32(90, 210, 255, 230));
                if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) { ctx.corner_drag_vp = vp.viewport_id; ctx.corner_drag_mode = 3; ctx.corner_anchor_x = p.x + s.x; ctx.corner_anchor_y = p.y; }
            } else if (br || (ctx.corner_drag_vp == vp.viewport_id && ctx.corner_drag_mode == 4)) {
                ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNWSE);
                fg->AddTriangleFilled(ImVec2(p.x + s.x, p.y + s.y), ImVec2(p.x + s.x - g, p.y + s.y), ImVec2(p.x + s.x, p.y + s.y - g), IM_COL32(90, 210, 255, 230));
                if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) { ctx.corner_drag_vp = vp.viewport_id; ctx.corner_drag_mode = 4; ctx.corner_anchor_x = p.x; ctx.corner_anchor_y = p.y; }
            }
        }
    } // namespace
    void RenderAllWorldViewports(
        core::ICommandSink& default_sink, core::Database& db, GraphEditor& graph_editor,
        ClientContext& ctx, float delta_time, float elapsed_sec
    ) {
        if (!ctx.renderer || !ctx.renderer-> IsReady()) return;
        const uint32_t cur_vis_ver = GetVisualPresetsAssetVersion();
        if (ctx.visual_presets_version != cur_vis_ver) {
            ctx.visual_presets_version = cur_vis_ver;
            for (auto& v : ctx.viewports) v.last_rendered_tick = UINT64_MAX;
        }
        ctx.renderer->ReloadPresetsFromDb(db, ctx.visual_presets_version);
        static bool vp_session_restored = false;
        static std::string last_vp_sig{};
        if (!vp_session_restored && db.IsOpen()) {
            vp_session_restored = true;
            std::vector<WorldViewportInstance> restored;
            uint32_t saved_active = 0U;
            db.WithConnection([&](sqlite3* conn) {
                if (!conn) return;
                sqlite3_exec(conn, "CREATE TABLE IF NOT EXISTS open_viewports (idx INTEGER PRIMARY KEY, skey TEXT, title TEXT, branch TEXT, tid INTEGER, bid INTEGER, wx REAL, wy REAL, ww REAL, wh REAL, is_max INTEGER, is_min INTEGER, is_act INTEGER);", nullptr, nullptr, nullptr);
                sqlite3_stmt* st = nullptr;
                if (sqlite3_prepare_v2(conn, "SELECT skey, title, branch, tid, bid, wx, wy, ww, wh, is_max, is_min, is_act FROM open_viewports ORDER BY idx ASC;", -1, &st, nullptr) == SQLITE_OK) {
                    while (sqlite3_step(st) == SQLITE_ROW) {
                        WorldViewportInstance v{};
                        v.viewport_id = ctx.next_viewport_id++;
                        const char* sk = reinterpret_cast<const char*>(sqlite3_column_text(st, 0));
                        const char* tt = reinterpret_cast<const char*>(sqlite3_column_text(st, 1));
                        const char* br = reinterpret_cast<const char*>(sqlite3_column_text(st, 2));
                        v.server_key = sk ? sk : "local";
                        v.title_label = tt ? tt : "初始世界";
                        v.branch_label = br ? br : "主分支";
                        v.timeline_id = static_cast<core::TimelineID>(sqlite3_column_int64(st, 3));
                        v.branch_id = static_cast<core::BranchID>(sqlite3_column_int64(st, 4));
                        v.win_x = static_cast<float>(sqlite3_column_double(st, 5));
                        v.win_y = static_cast<float>(sqlite3_column_double(st, 6));
                        v.win_w = std::max(260.0f, static_cast<float>(sqlite3_column_double(st, 7)));
                        v.win_h = std::max(200.0f, static_cast<float>(sqlite3_column_double(st, 8)));
                        v.is_maximized = sqlite3_column_int(st, 9) != 0;
                        v.is_minimized = sqlite3_column_int(st, 10) != 0;
                        v.geometry_initialized = true;
                        v.restore_geometry_pending = true;
                        if (sqlite3_column_int(st, 11) != 0) saved_active = v.viewport_id;
                        restored.push_back(std::move(v));
                    }
                    sqlite3_finalize(st);
                }
            });
            if (!restored.empty()) {
                for (auto& old_v : ctx.viewports) ctx.renderer->DestroyOffscreenTarget(old_v.render_target);
                ctx.viewports = std::move(restored);
                ctx.active_viewport_id = (saved_active != 0U) ? saved_active : ctx.viewports.back().viewport_id;
            }
        }
        if (ctx.fullscreen_vp_id == 0U && !ImGui::IsAnyItemHovered() && !ImGui::IsWindowHovered(ImGuiHoveredFlags_AnyWindow) && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
            ctx.active_viewport_id = 0U;
        }
        for (size_t i = 0; i < ctx.viewports.size(); ) {
            if (!ctx.viewports[i].open) {
                ctx.renderer->DestroyOffscreenTarget(ctx.viewports[i].render_target); ctx.renderer->DestroyOffscreenTarget(ctx.viewports[i].preview_target); ctx.renderer->DestroyOffscreenTarget(ctx.viewports[i].visual_preview_target);
                ctx.viewports.erase(ctx.viewports.begin() + static_cast< ptrdiff_t>(i));
            } else { ++i; }
        }
        ctx.FindActiveViewport();
        if (ctx.viewports.empty()) return;
        if (ctx.active_viewport_id == 0U) ctx.active_viewport_id = ctx.viewports.back().viewport_id;
        if (auto* avp = ctx.FindActiveViewport(); avp && ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
            if (avp->input_state.popup_hotkey_table) avp->input_state.popup_hotkey_table = false;
            else if (avp->input_state.popup_system) avp->input_state.popup_system = false;
            else if (avp->show_chronology_panel) avp->show_chronology_panel = false;
            else if (avp->show_data_panel) avp->show_data_panel = false;
            else if (avp->show_book_panel) avp->show_book_panel = false;
            else if (avp->show_world_panel) avp->show_world_panel = false;
            else if (avp->show_sqlite_panel) avp->show_sqlite_panel = false;
            else if (avp->show_data_comp_panel) avp->show_data_comp_panel = false;
            else if (avp->show_rule_comp_panel) avp->show_rule_comp_panel = false;
            else if (avp->show_motion_comp_panel) avp->show_motion_comp_panel = false;
            else if (avp->show_visual_comp_panel) avp->show_visual_comp_panel = false;
            else if (avp->show_audio_comp_panel) avp->show_audio_comp_panel = false;
            else if (avp->input_state.CloseAnyOpenPopup()) {}
            else avp->input_state.popup_system = true;
        }

        ImGuiViewport* mvp = ImGui::GetMainViewport();
        if (!mvp || mvp-> Size.x < 320.0f || mvp-> Size.y < 240.0f) return;
        const ImVec2 mpos = ImGui::GetMousePos();
        const bool shell_open = !ctx.auto_hide_shell_bar || ctx.show_new_world_popup || ctx.show_old_world_popup || ctx.show_license_popup || (mpos.y <= mvp->Pos.y + 44.0f);
        const float kTopShellH = shell_open ? 44.0f : 0.0f;
        const float work_x = mvp-> Pos.x, work_y = mvp-> Pos.y + kTopShellH;
        const float work_w = std::max(260.0f, mvp-> Size.x), work_h = std::max(200.0f, mvp-> Size.y - kTopShellH);
        const uint32_t fullscreen_id = ctx.fullscreen_vp_id;

        const size_t n = ctx.viewports.size();
        const int cols = (n == 1) ? 1 : ((n <= 4) ? 2 : 3);
        const int rows = static_cast< int>((n + static_cast< size_t>(cols) - 1) / static_cast< size_t>(cols));
        const float cell_w = work_w / static_cast< float>(cols), cell_h = work_h / static_cast< float>(rows);

        for (size_t idx = 0; idx < n; ++idx) {
            auto& vp = ctx.viewports[idx]; vp.renderer = ctx.renderer;
            if (fullscreen_id != 0U && vp.viewport_id != fullscreen_id) continue;
            const bool is_active = (vp.viewport_id == ctx.active_viewport_id);

        if (!vp.geometry_initialized) {
            const float cascade = static_cast<float>((idx % 5U) * 28U);
            vp.win_x = work_x + cascade;
            vp.win_y = work_y + cascade;
            vp.win_w = std::max(260.0f, work_w * 0.52f);
            vp.win_h = std::max(200.0f, work_h * 0.88f);
            vp.restore_geometry_pending = true;
            if (mvp->Size.x > 1300.0f || mvp->Size.y > 740.0f) {
                vp.geometry_initialized = true;
            }
        } else if (ctx.request_grid_tile) {
            vp.win_x = work_x + (static_cast<int>(idx) % cols) * cell_w;
            vp.win_y = work_y + (static_cast<int>(idx) / cols) * cell_h;
            vp.win_w = cell_w;
            vp.win_h = cell_h;
            vp.restore_geometry_pending = true;
        }
            UpdateAnchoredCornerDrag(ctx, vp, work_x, work_y, work_w, work_h);
            if (vp.viewport_id != ctx.fullscreen_vp_id) DetectFourCornersPreBegin(ctx, vp, is_active);

            const float edge_vis = 64.0f;
            const float cw = std::max(260.0f, vp.win_w), ch = std::max(200.0f, vp.win_h);
            const float cx = std::clamp(vp.win_x, work_x - cw + edge_vis, work_x + work_w - edge_vis);
            const float cy = std::clamp(vp.win_y, mvp->Pos.y - ch + 28.0f, work_y + work_h - 28.0f);
            const bool clamped = (std::abs(cx - vp.win_x) > 0.5f || std::abs(cy - vp.win_y) > 0.5f || std::abs(cw - vp.win_w) > 0.5f || std::abs(ch - vp.win_h) > 0.5f);
            vp.win_x = cx; vp.win_y = cy; vp.win_w = cw; vp.win_h = ch;
            const bool drag_corner = (ctx.corner_drag_vp == vp.viewport_id);

            if (vp.viewport_id == ctx.fullscreen_vp_id) { ImGui::SetNextWindowPos(mvp-> Pos, ImGuiCond_Always); ImGui::SetNextWindowSize(mvp-> Size, ImGuiCond_Always); }
            else if (vp.is_maximized) { ImGui::SetNextWindowPos(ImVec2(work_x, work_y), ImGuiCond_Always); ImGui::SetNextWindowSize(ImVec2(work_w, work_h), ImGuiCond_Always); }
            else if (vp.is_minimized) { ImGui::SetNextWindowPos(ImVec2(vp.win_x, vp.win_y), ImGuiCond_Once); ImGui::SetNextWindowSize(ImVec2(std::max(260.0f, vp.win_w), 32.0f), ImGuiCond_Always); }
            else if (ctx.request_grid_tile || vp.restore_geometry_pending || clamped || drag_corner) {
                ImGui::SetNextWindowPos(ImVec2(vp.win_x, vp.win_y), ImGuiCond_Always); ImGui::SetNextWindowSize(ImVec2(vp.win_w, vp.win_h), ImGuiCond_Always);
                vp.restore_geometry_pending = false;
            } else { ImGui::SetNextWindowPos(ImVec2(vp.win_x, vp.win_y), ImGuiCond_Once); ImGui::SetNextWindowSize(ImVec2(vp.win_w, vp.win_h), ImGuiCond_FirstUseEver); }

            core::WorldSnapshot raw_snap = (ctx.net_pool && !vp.server_key.empty())
                ? ctx.net_pool-> GetSnapshotFrom(vp.server_key, vp.timeline_id, vp.branch_id, vp.follow_live ? 0ULL : vp.target_tick)
                : (vp.follow_live ? default_sink.GetSnapshotForTimeline(vp.timeline_id, vp.branch_id) : default_sink.GetSnapshotAtTick(vp.timeline_id, vp.branch_id, vp.target_tick));
            raw_snap.timeline_id = vp.timeline_id;
            raw_snap.branch_id = vp.branch_id;
            vp.cached_snapshot = vp.interpolator.UpdateAndSample(raw_snap, delta_time);

            ImGui::PushStyleColor(ImGuiCol_Border, is_active ? ImVec4(0.25f, 0.75f, 1.0f, 1.0f) : ImVec4(0.30f, 0.32f, 0.36f, 0.8f));
            ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, (vp.viewport_id == ctx.fullscreen_vp_id) ? 0.0f : (is_active ? 2.5f : 1.0f));

            const bool is_lobby = (vp.server_key == ctx.lobby_server_key && vp.timeline_id == ctx.lobby_timeline_id && vp.branch_id == ctx.lobby_branch_id); char win_title[160]; if (is_lobby) std::snprintf(win_title, sizeof(win_title), "入口(%s-%s T#%u-B%u)##WorldVp_%u", vp.title_label.c_str(), vp.branch_label.c_str(), vp.timeline_id, vp.branch_id, vp.viewport_id); else std::snprintf(win_title, sizeof(win_title), "%s-%s (T#%u-B%u)##WorldVp_%u", vp.title_label.c_str(), vp.branch_label.c_str(), vp.timeline_id, vp.branch_id, vp.viewport_id);
            ImGuiWindowFlags wflags = ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoCollapse;
            const bool hover_vp_top = (mpos.x >= vp.win_x && mpos.x <= vp.win_x + vp.win_w && mpos.y >= vp.win_y && mpos.y <= vp.win_y + 28.0f);
            const bool hide_vp_title = (vp.viewport_id == ctx.fullscreen_vp_id) || (ctx.auto_hide_vp_title && !vp.is_minimized && !hover_vp_top && ctx.corner_drag_vp != vp.viewport_id);
            if (hide_vp_title) wflags |= ImGuiWindowFlags_NoTitleBar;
            if (vp.viewport_id == ctx.fullscreen_vp_id) wflags |= ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize;
            else if (vp.is_maximized) wflags |= ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize;
            else if (vp.is_minimized || drag_corner) wflags |= ImGuiWindowFlags_NoResize | (drag_corner ? ImGuiWindowFlags_NoMove : 0);

            if (vp.bring_to_front_pending) { ImGui::SetNextWindowFocus(); vp.bring_to_front_pending = false; }
            bool keep_open = vp.open;
            const float corner_guard = 18.0f;
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(ImGui::GetStyle().FramePadding.x + corner_guard * 0.5f, ImGui::GetStyle().FramePadding.y));
            const bool vp_open = ImGui::Begin(win_title, drag_corner ? nullptr : &keep_open, wflags);
            ImGui::PopStyleVar();
            if (vp_open) {
                const ImVec2 cp = ImGui::GetWindowPos(), cs = ImGui::GetWindowSize();
                if (vp.viewport_id != ctx.fullscreen_vp_id && !vp.is_maximized && !vp.is_minimized && !drag_corner) { vp.win_x = cp.x; vp.win_y = cp.y; vp.win_w = cs.x; vp.win_h = cs.y; }
                ImDrawList* wdl = ImGui::GetWindowDrawList();
                bool draw_title_btns = false;
                float title_h = 0.0f, btn_sz = 0.0f, max_btn_x = 0.0f, min_btn_x = 0.0f, btn_y = 0.0f;
                bool hover_max = false, hover_min = false;
                if (!hide_vp_title) {
                    draw_title_btns = true;
                    title_h = ImGui::GetFrameHeight(); const ImVec2 mp = ImGui::GetMousePos();
                    const bool win_hovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
                    const bool in_title_bar = win_hovered && (mp.x >= cp.x + corner_guard && mp.x <= cp.x + cs.x - corner_guard && mp.y >= cp.y && mp.y <= cp.y + title_h);
                    btn_sz = title_h - 4.0f; max_btn_x = cp.x + cs.x - title_h - corner_guard - btn_sz - 4.0f; min_btn_x = max_btn_x - btn_sz - 3.0f; btn_y = cp.y + 2.0f;
                    hover_max = win_hovered && (mp.x >= max_btn_x && mp.x <= max_btn_x + btn_sz && mp.y >= btn_y && mp.y <= btn_y + btn_sz);
                    hover_min = win_hovered && (mp.x >= min_btn_x && mp.x <= min_btn_x + btn_sz && mp.y >= btn_y && mp.y <= btn_y + btn_sz);
                    if (hover_min) ImGui::SetTooltip(vp.is_minimized ? "展開子視窗" : "縮起子視窗");
                    if (hover_max) ImGui::SetTooltip(vp.is_maximized ? "還原子視窗大小" : "全畫面（放大至母視窗功能列之下）");
                    if (hover_min && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) { vp.is_minimized = !vp.is_minimized; if (vp.is_minimized) vp.is_maximized = false; else vp.restore_geometry_pending = true; }
                    if ((hover_max && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) || (in_title_bar && !hover_max && !hover_min && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))) {
                        vp.is_maximized = !vp.is_maximized; if (vp.is_maximized) vp.is_minimized = false; else vp.restore_geometry_pending = true;
                    }
                }
                if (ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows) && (ctx.hover_activate_viewport || ImGui::IsMouseClicked(ImGuiMouseButton_Left) || ImGui::IsMouseClicked(ImGuiMouseButton_Right))) ctx.active_viewport_id = vp.viewport_id;

                if (!vp.is_minimized) {
                    DrawViewportEmbeddedHud(default_sink, db, graph_editor, vp, is_active);
                    ImVec2 avail = ImGui::GetContentRegionAvail();
                    const float fw = std::max(64.0f, avail.x);
                    const float fh = std::max(48.0f, avail.y);
                    const uint32_t rw = static_cast< uint32_t>(fw), rh = static_cast< uint32_t>(fh);
                    ctx.renderer-> EnsureOffscreenTarget(vp.render_target, rw, rh);
                    const bool need_3d_redraw = (vp.cached_snapshot.tick != vp.last_rendered_tick) || (rw != vp.last_render_w) || (rh != vp.last_render_h) || (vp.input_state.selected_entity_id != vp.last_selected_id) || (std::abs(vp.camera.position_ssb.x - vp.last_cam_x) > 1e-4) || (std::abs(vp.camera.position_ssb.y - vp.last_cam_y) > 1e-4) || (std::abs(vp.camera.position_ssb.z - vp.last_cam_z) > 1e-4) || (std::abs(vp.camera.yaw - vp.last_cam_yaw) > 1e-3f) || (std::abs(vp.camera.pitch - vp.last_cam_pitch) > 1e-3f);
                    if (need_3d_redraw) {
                        ctx.renderer-> RenderToOffscreenTarget(vp.render_target, vp.cached_snapshot, vp.camera.position_ssb, vp.camera.yaw, vp.camera.pitch, vp.camera.fov, vp.input_state.selected_entity_id, elapsed_sec);
                        vp.last_rendered_tick = vp.cached_snapshot.tick;
                        vp.last_cam_x = vp.camera.position_ssb.x; vp.last_cam_y = vp.camera.position_ssb.y; vp.last_cam_z = vp.camera.position_ssb.z;
                        vp.last_cam_yaw = vp.camera.yaw; vp.last_cam_pitch = vp.camera.pitch;
                        vp.last_selected_id = vp.input_state.selected_entity_id;
                        vp.last_render_w = rw; vp.last_render_h = rh;
                    }
                    const ImVec2 img_p0 = ImGui::GetCursorScreenPos();
                    vp.camera.view_min_x = img_p0.x; vp.camera.view_min_y = img_p0.y;
                    vp.camera.view_max_x = img_p0.x + fw; vp.camera.view_max_y = img_p0.y + fh;
                    if (vp.render_target.color_texture) {
                        const auto tex_id = reinterpret_cast<ImTextureID>(vp.render_target.color_texture);
                        ImGui::Image(tex_id, ImVec2(fw, fh));
                        vp.camera.is_scene_hovered = ImGui::IsItemHovered();
                        if (is_active && ImGui::IsItemHovered() && ImGui::IsMouseDragging(ImGuiMouseButton_Right)) {
                            ImVec2 d = ImGui::GetIO().MouseDelta; vp.camera.yaw += d.x * 0.22f; vp.camera.pitch = std::clamp(vp.camera.pitch - d.y * 0.22f, -89.0f, 89.0f);
                        }
                    }
                    DrawViewportBottomFiveZones(default_sink, vp, is_active);
                }
                if (draw_title_btns) {
                    wdl-> PushClipRect(cp, ImVec2(cp.x + cs.x, cp.y + title_h), false);
                    if (hover_min) wdl-> AddRectFilled(ImVec2(min_btn_x, btn_y), ImVec2(min_btn_x + btn_sz, btn_y + btn_sz), IM_COL32(70, 140, 210, 180), 3.0f);
                    wdl-> AddLine(ImVec2(min_btn_x + 4.0f, btn_y + btn_sz * 0.55f), ImVec2(min_btn_x + btn_sz - 4.0f, btn_y + btn_sz * 0.55f), IM_COL32(235, 240, 248, 240), 1.6f);
                    if (hover_max) wdl-> AddRectFilled(ImVec2(max_btn_x, btn_y), ImVec2(max_btn_x + btn_sz, btn_y + btn_sz), IM_COL32(70, 140, 210, 180), 3.0f);
                    wdl-> AddRect(ImVec2(max_btn_x + 4.0f, btn_y + 4.0f), ImVec2(max_btn_x + btn_sz - 4.0f, btn_y + btn_sz - 4.0f), IM_COL32(235, 240, 248, 240), 0.0f, 0, 1.5f);
                    if (vp.is_maximized) wdl-> AddRect(ImVec2(max_btn_x + 6.0f, btn_y + 2.0f), ImVec2(max_btn_x + btn_sz - 2.0f, btn_y + btn_sz - 6.0f), IM_COL32(235, 240, 248, 200), 0.0f, 0, 1.2f);
                    wdl-> PopClipRect();
                }
            }
            if (!drag_corner) vp.open = keep_open;
            ImGui::End(); ImGui::PopStyleVar(); ImGui::PopStyleColor();
        }
        ctx.request_grid_tile = false;
        if (db.IsOpen()) {
            std::string cur_sig = std::to_string(ctx.active_viewport_id) + "|";
            for (const auto& v : ctx.viewports) {
                char buf[256];
                std::snprintf(buf, sizeof(buf), "%s;%s;%s;%u;%u;%.0f;%.0f;%.0f;%.0f;%d;%d|",
                    v.server_key.c_str(), v.title_label.c_str(), v.branch_label.c_str(),
                    v.timeline_id, v.branch_id, v.win_x, v.win_y, v.win_w, v.win_h,
                    v.is_maximized ? 1 : 0, v.is_minimized ? 1 : 0);
                cur_sig += buf;
            }
            if (cur_sig != last_vp_sig) {
                last_vp_sig = cur_sig;
                db.WithConnection([&](sqlite3* conn) {
                    if (!conn) return;
                    sqlite3_exec(conn, "DELETE FROM open_viewports;", nullptr, nullptr, nullptr);
                    sqlite3_stmt* ins = nullptr;
                    if (sqlite3_prepare_v2(conn, "INSERT INTO open_viewports (idx,skey,title,branch,tid,bid,wx,wy,ww,wh,is_max,is_min,is_act) VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?);", -1, &ins, nullptr) == SQLITE_OK) {
                        for (int k = 0; k < static_cast<int>(ctx.viewports.size()); ++k) {
                            const auto& v = ctx.viewports[static_cast<size_t>(k)];
                            sqlite3_reset(ins);
                            sqlite3_bind_int(ins, 1, k);
                            sqlite3_bind_text(ins, 2, v.server_key.c_str(), -1, SQLITE_TRANSIENT);
                            sqlite3_bind_text(ins, 3, v.title_label.c_str(), -1, SQLITE_TRANSIENT);
                            sqlite3_bind_text(ins, 4, v.branch_label.c_str(), -1, SQLITE_TRANSIENT);
                            sqlite3_bind_int64(ins, 5, static_cast<sqlite3_int64>(v.timeline_id));
                            sqlite3_bind_int64(ins, 6, static_cast<sqlite3_int64>(v.branch_id));
                            sqlite3_bind_double(ins, 7, v.win_x);
                            sqlite3_bind_double(ins, 8, v.win_y);
                            sqlite3_bind_double(ins, 9, v.win_w);
                            sqlite3_bind_double(ins, 10, v.win_h);
                            sqlite3_bind_int(ins, 11, v.is_maximized ? 1 : 0);
                            sqlite3_bind_int(ins, 12, v.is_minimized ? 1 : 0);
                            sqlite3_bind_int(ins, 13, (v.viewport_id == ctx.active_viewport_id) ? 1 : 0);
                            sqlite3_step(ins);
                        }
                        sqlite3_finalize(ins);
                    }
                });
            }
        }
    }
} // namespace ui


