#include "ui/GameHUD.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <imgui.h>

namespace ui {
    void DrawSideAndPopupPanels(core::ICommandSink& sink, core::Database& db, GraphEditor& graph_editor, WorldViewportInstance& vp, bool is_active);
    void DrawBottomFiveZonePanels(core::ICommandSink& sink, WorldViewportInstance& vp, bool is_active);

    void DrawViewportEmbeddedHud(core::ICommandSink& sink, core::Database& db, GraphEditor& graph_editor, WorldViewportInstance& vp, bool is_active) {
        DrawSideAndPopupPanels(sink, db, graph_editor, vp, is_active);
    }

    void DrawViewportBottomFiveZones(core::ICommandSink& sink, WorldViewportInstance& vp, bool is_active) {
        static float zone_sizes[3][2] = { {175.0f, 220.0f}, {175.0f, 115.0f}, {175.0f, 115.0f} };
        static uint32_t drag_vp = 0U;
        static int drag_zone = -1, drag_mode = 0;
        if (!vp.input_state.ui_edit_mode || !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            drag_vp = 0U; drag_zone = -1; drag_mode = 0;
        }
        const ImVec2 wp = ImGui::GetWindowPos(), ws = ImGui::GetWindowSize();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        struct ZoneHud { const char* name; bool enabled; SDL_FPoint* pos; float* sz; };
        ZoneHud zones[3] = {
            { "地區/隊伍資訊面板", vp.input_state.show_region_party_panel, &vp.input_state.region_offset, zone_sizes[0] },
            { "小地圖", vp.input_state.show_minimap_panel, &vp.input_state.minimap_offset, zone_sizes[1] },
            { "任務資訊面板", vp.input_state.show_quest_panel, &vp.input_state.quest_offset, zone_sizes[2] }
        };
        for (int i = 0; i < 3; ++i) {
            if (!zones[i].enabled) continue;
            float zw = std::clamp(zones[i].sz[0], 90.0f, std::max(90.0f, ws.x - 16.0f));
            float zh = std::clamp(zones[i].sz[1], 50.0f, std::max(50.0f, ws.y - 64.0f));
            float ax = (zones[i].pos->x >= 0.0f) ? (wp.x + zones[i].pos->x) : (wp.x + ws.x + zones[i].pos->x);
            float ay = wp.y + zones[i].pos->y;
            ax = std::clamp(ax, wp.x + 6.0f, std::max(wp.x + 6.0f, wp.x + ws.x - zw - 6.0f));
            ay = std::clamp(ay, wp.y + 28.0f, std::max(wp.y + 28.0f, wp.y + ws.y - zh - 38.0f));
            if (vp.input_state.ui_edit_mode) {
                ImGui::SetCursorScreenPos(ImVec2(ax + zw - 16.0f, ay + zh - 16.0f));
                ImGui::InvisibleButton(("##ZResize_" + std::to_string(vp.viewport_id) + "_" + std::to_string(i)).c_str(), ImVec2(16.0f, 16.0f));
                const bool hover_corner = ImGui::IsItemHovered();
                if (ImGui::IsItemActivated()) { drag_vp = vp.viewport_id; drag_zone = i; drag_mode = 2; }
                ImGui::SetCursorScreenPos(ImVec2(ax, ay));
                ImGui::InvisibleButton(("##ZMove_" + std::to_string(vp.viewport_id) + "_" + std::to_string(i)).c_str(), ImVec2(zw, zh));
                if (ImGui::IsItemActivated() && drag_vp == 0U) { drag_vp = vp.viewport_id; drag_zone = i; drag_mode = 1; }
                if (drag_vp == vp.viewport_id && drag_zone == i) {
                    const ImVec2 d = ImGui::GetIO().MouseDelta;
                    if (drag_mode == 2) {
                        zw = std::clamp(zw + d.x, 90.0f, std::max(90.0f, (wp.x + ws.x - 6.0f) - ax));
                        zh = std::clamp(zh + d.y, 50.0f, std::max(50.0f, (wp.y + ws.y - 38.0f) - ay));
                    } else if (drag_mode == 1) {
                        ax = std::clamp(ax + d.x, wp.x + 6.0f, std::max(wp.x + 6.0f, wp.x + ws.x - zw - 6.0f));
                        ay = std::clamp(ay + d.y, wp.y + 28.0f, std::max(wp.y + 28.0f, wp.y + ws.y - zh - 38.0f));
                    }
                }
                zones[i].sz[0] = zw; zones[i].sz[1] = zh;
                zones[i].pos->x = (zones[i].pos->x >= 0.0f) ? (ax - wp.x) : (ax - (wp.x + ws.x));
                zones[i].pos->y = ay - wp.y;
                if (hover_corner || (drag_vp == vp.viewport_id && drag_zone == i && drag_mode == 2)) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNWSE);
            }
            const ImU32 bg_col = vp.input_state.ui_edit_mode ? IM_COL32(45, 140, 220, 95) : IM_COL32(18, 24, 34, 165);
            const ImU32 bd_col = vp.input_state.ui_edit_mode ? IM_COL32(95, 205, 255, 245) : IM_COL32(75, 95, 120, 185);
            dl->AddRectFilled(ImVec2(ax, ay), ImVec2(ax + zw, ay + zh), bg_col, 4.0f);
            dl->AddRect(ImVec2(ax, ay), ImVec2(ax + zw, ay + zh), bd_col, 4.0f, 0, vp.input_state.ui_edit_mode ? 2.0f : 1.0f);
            if (vp.input_state.ui_edit_mode) dl->AddTriangleFilled(ImVec2(ax + zw, ay + zh), ImVec2(ax + zw - 12.0f, ay + zh), ImVec2(ax + zw, ay + zh - 12.0f), IM_COL32(140, 230, 255, 255));
            dl->AddText(ImVec2(ax + 6.0f, ay + 6.0f), IM_COL32(235, 244, 255, 255), zones[i].name);
        }

        DrawBottomFiveZonePanels(sink, vp, is_active);

        const double now = ImGui::GetTime();
        const uint64_t cur_tick = vp.cached_snapshot.tick, cur_ev = vp.cached_snapshot.processed_events;
        static uint64_t last_ev_count = 0ULL;
        if (vp.perf_last_sample_time < 0.0) { vp.perf_last_sample_time = now; vp.perf_last_tick = cur_tick; last_ev_count = cur_ev; }
        else {
            if (cur_tick != vp.perf_last_tick) { vp.perf_accum_ticks += (cur_tick > vp.perf_last_tick) ? (cur_tick - vp.perf_last_tick) : 1ULL; vp.perf_last_tick = cur_tick; }
            if (cur_ev > last_ev_count) { vp.perf_accum_ticks += (cur_ev - last_ev_count); last_ev_count = cur_ev; }
            else if (cur_ev < last_ev_count) { last_ev_count = cur_ev; }
            const double dt = now - vp.perf_last_sample_time;
            if (dt >= 1.0) {
                vp.perf_e_rate = (float)((double)vp.perf_accum_ticks / dt);
                vp.perf_accum_ticks = 0; vp.perf_last_sample_time = now;
                if (ImGui::GetIO().Framerate > 0.1f) vp.perf_f_rate = ImGui::GetIO().Framerate;
            }
        }
        if (vp.input_state.show_tef_panel) {
            ImGui::SetCursorScreenPos(ImVec2(wp.x + 12.0f, wp.y + ws.y - 22.0f));
            ImGui::Text("T:%llu  E:%.0f  F:%.0f", (unsigned long long)cur_tick, std::round(vp.perf_e_rate), std::round(vp.perf_f_rate));
        }
    }
} // namespace ui
