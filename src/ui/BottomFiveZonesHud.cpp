#include "ui/GameHUD.h"
#include <algorithm>
#include <cstdio>
#include <imgui.h>

namespace ui {
    void DrawBottomFiveZonePanels(core::ICommandSink& sink, WorldViewportInstance& vp, bool is_active) {
        auto& st = vp.input_state;
        if (!st.ui_edit_mode || !ImGui::IsMouseDown(ImGuiMouseButton_Left)) { st.bottom_drag_zone = -1; st.bottom_drag_mode = 0; }
        const ImVec2 wp = ImGui::GetWindowPos(), ws = ImGui::GetWindowSize();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const bool vis[5] = { st.show_chat_panel, st.show_self_info_panel, st.show_skill_bar_panel, st.show_target_info_panel, st.show_func_btn_panel };
        const char* names[5] = { "聊天及指令輸入面板", "當前操作實體資訊", nullptr, "選中目標資訊", nullptr };
        const bool resizable[5] = { true, true, false, true, false };
        float ax[5]{}, ay[5]{}, zw[5]{}, zh[5]{};

        for (int i = 0; i < 5; ++i) {
            if (!vis[i]) continue;
            zw[i] = resizable[i] ? std::clamp(st.bottom_sizes[i].x, 140.0f, std::max(140.0f, ws.x - 16.0f)) : st.bottom_sizes[i].x;
            zh[i] = resizable[i] ? std::clamp(st.bottom_sizes[i].y, 68.0f, std::max(68.0f, ws.y - 48.0f)) : st.bottom_sizes[i].y;
            ax[i] = (st.bottom_offsets[i].x >= 0.0f) ? (wp.x + st.bottom_offsets[i].x) : (wp.x + ws.x + st.bottom_offsets[i].x);
            ay[i] = (st.bottom_offsets[i].y >= 0.0f) ? (wp.y + st.bottom_offsets[i].y) : (wp.y + ws.y + st.bottom_offsets[i].y);
            ax[i] = std::clamp(ax[i], wp.x + 6.0f, std::max(wp.x + 6.0f, wp.x + ws.x - zw[i] - 6.0f));
            ay[i] = std::clamp(ay[i], wp.y + 28.0f, std::max(wp.y + 28.0f, wp.y + ws.y - zh[i] - 6.0f));

            if (st.ui_edit_mode) {
                bool hover_c = false;
                if (resizable[i]) {
                    ImGui::SetCursorScreenPos(ImVec2(ax[i] + zw[i] - 14.0f, ay[i] + zh[i] - 14.0f));
                    ImGui::InvisibleButton(("##BRes_" + std::to_string(vp.viewport_id) + "_" + std::to_string(i)).c_str(), ImVec2(14.0f, 14.0f));
                    hover_c = ImGui::IsItemHovered();
                    if (ImGui::IsItemActivated()) { st.bottom_drag_zone = i; st.bottom_drag_mode = 2; }
                }
                ImGui::SetCursorScreenPos(ImVec2(ax[i], ay[i]));
                ImGui::InvisibleButton(("##BMov_" + std::to_string(vp.viewport_id) + "_" + std::to_string(i)).c_str(), ImVec2(zw[i], zh[i]));
                if (ImGui::IsItemActivated() && st.bottom_drag_zone == -1) { st.bottom_drag_zone = i; st.bottom_drag_mode = 1; }
                if (st.bottom_drag_zone == i) {
                    const ImVec2 d = ImGui::GetIO().MouseDelta;
                    if (st.bottom_drag_mode == 2 && resizable[i]) {
                        zw[i] = std::clamp(zw[i] + d.x, 140.0f, std::max(140.0f, (wp.x + ws.x - 6.0f) - ax[i]));
                        zh[i] = std::clamp(zh[i] + d.y, 68.0f, std::max(68.0f, (wp.y + ws.y - 6.0f) - ay[i]));
                    } else if (st.bottom_drag_mode == 1) {
                        ax[i] = std::clamp(ax[i] + d.x, wp.x + 6.0f, std::max(wp.x + 6.0f, wp.x + ws.x - zw[i] - 6.0f));
                        ay[i] = std::clamp(ay[i] + d.y, wp.y + 28.0f, std::max(wp.y + 28.0f, wp.y + ws.y - zh[i] - 6.0f));
                    }
                }
                st.bottom_sizes[i] = { zw[i], zh[i] };
                st.bottom_offsets[i].x = (st.bottom_offsets[i].x >= 0.0f) ? (ax[i] - wp.x) : (ax[i] - (wp.x + ws.x));
                st.bottom_offsets[i].y = (st.bottom_offsets[i].y >= 0.0f) ? (ay[i] - wp.y) : (ay[i] - (wp.y + ws.y));
                if (hover_c || (st.bottom_drag_zone == i && st.bottom_drag_mode == 2)) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNWSE);
            }
            if (names[i]) {
                const ImU32 bg = st.ui_edit_mode ? IM_COL32(45, 140, 220, 95) : IM_COL32(18, 24, 34, 165);
                const ImU32 bd = st.ui_edit_mode ? IM_COL32(95, 205, 255, 245) : IM_COL32(75, 95, 120, 185);
                dl->AddRectFilled(ImVec2(ax[i], ay[i]), ImVec2(ax[i] + zw[i], ay[i] + zh[i]), bg, 4.0f);
                dl->AddRect(ImVec2(ax[i], ay[i]), ImVec2(ax[i] + zw[i], ay[i] + zh[i]), bd, 4.0f, 0, st.ui_edit_mode ? 2.0f : 1.0f);
                dl->AddText(ImVec2(ax[i] + 6.0f, ay[i] + 4.0f), IM_COL32(235, 244, 255, 255), names[i]);
                if (st.ui_edit_mode) dl->AddTriangleFilled(ImVec2(ax[i] + zw[i], ay[i] + zh[i]), ImVec2(ax[i] + zw[i] - 10.0f, ay[i] + zh[i]), ImVec2(ax[i] + zw[i], ay[i] + zh[i] - 10.0f), IM_COL32(140, 230, 255, 255));
            } else if (st.ui_edit_mode) {
                dl->AddRect(ImVec2(ax[i] - 2.0f, ay[i] - 2.0f), ImVec2(ax[i] + zw[i] + 2.0f, ay[i] + zh[i] + 2.0f), IM_COL32(95, 205, 255, 220), 3.0f, 0, 1.5f);
            }
        }
        if (vis[0] && !st.ui_edit_mode) {
            ImGui::SetCursorScreenPos(ImVec2(ax[0] + 6.0f, ay[0] + 22.0f));
            ImGui::BeginChild(("##ChatScroll_" + std::to_string(vp.viewport_id)).c_str(), ImVec2(zw[0] - 12.0f, std::max(18.0f, zh[0] - 50.0f)), false);
            for (const auto& line : st.chat_logs) ImGui::TextWrapped("%s", line.c_str());
            if (ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 4.0f) ImGui::SetScrollHereY(1.0f);
            ImGui::EndChild();
            ImGui::SetCursorScreenPos(ImVec2(ax[0] + 6.0f, ay[0] + zh[0] - 25.0f));
            ImGui::SetNextItemWidth(zw[0] - 12.0f);
            if (is_active && st.focus_chat_input) { ImGui::SetKeyboardFocusHere(); st.focus_chat_input = false; }
            if (ImGui::InputTextWithHint(("##ChatIn_" + std::to_string(vp.viewport_id)).c_str(), "按 Enter 輸入訊息或指令...", st.chat_input_buf, sizeof(st.chat_input_buf), ImGuiInputTextFlags_EnterReturnsTrue) && st.chat_input_buf[0] != '\0') {
                const std::string msg = st.chat_input_buf; st.PushLog("[我] " + msg);
                core::WorldCommand cmd{}; cmd.type = core::CommandType::ApplyQuadRule; cmd.timeline_id = vp.timeline_id; cmd.branch_id = vp.branch_id;
                cmd.SetText(("世界頻道|發言|" + msg).c_str()); sink.SubmitCommand(cmd); st.chat_input_buf[0] = '\0';
            }
        }
        if (vis[1]) {
            ImGui::SetCursorScreenPos(ImVec2(ax[1] + 6.0f, ay[1] + 24.0f)); ImGui::Text("模式: %s", InputRouter::GetModeName(st.mode));
            ImGui::SetCursorScreenPos(ImVec2(ax[1] + 6.0f, ay[1] + 42.0f)); ImGui::Text("視角: (%.1f, %.1f, %.1f)", vp.camera.position_ssb.x, vp.camera.position_ssb.y, vp.camera.position_ssb.z);
        }
        if (vis[2]) {
            for (int k = 0; k < 12; ++k) {
                const char* lbl = (k < (int)vp.hotkeys.size()) ? vp.hotkeys[(size_t)k].key_label.c_str() : "?";
                ImGui::SetCursorScreenPos(ImVec2(ax[2] + k * 29.0f, ay[2]));
                if (ImGui::Button((std::string(lbl) + "##Skill_" + std::to_string(vp.viewport_id) + "_" + std::to_string(k)).c_str(), ImVec2(26.0f, 24.0f)) && !st.ui_edit_mode) st.PushLog(std::string("[快捷鍵] 觸發 ") + lbl);
            }
        }
        if (vis[3]) {
            const auto* tgt = vp.cached_snapshot.FindObjectById(st.selected_entity_id);
            ImGui::SetCursorScreenPos(ImVec2(ax[3] + 6.0f, ay[3] + 24.0f));
            if (tgt) {
                ImGui::Text("#%u %s", tgt->entity_id, tgt->name.c_str());
                ImGui::SetCursorScreenPos(ImVec2(ax[3] + 6.0f, ay[3] + 42.0f)); ImGui::Text("座標: %.1f, %.1f, %.1f", tgt->position.x, tgt->position.y, tgt->position.z);
            } else ImGui::TextDisabled("未選中目標");
        }
                        if (vis[4]) {
            const float step = 28.0f;
            float cur_y = ay[4];
            auto next_y = [&]() { cur_y = std::max(wp.y + 28.0f, cur_y - step); return cur_y; };
            const float c_y = next_y(), g_y = next_y(), w_y = next_y(), q_y = next_y();
            const float a_y = next_y(), v_y = next_y(), m_y = next_y(), r_y = next_y();
            const float d_y = next_y(), o_y = next_y();

            ImGui::SetCursorScreenPos(ImVec2(ax[4], o_y));
            if (ImGui::Button(("O##ObjBtn_" + std::to_string(vp.viewport_id)).c_str(), ImVec2(26.0f, 24.0f)) && !st.ui_edit_mode) st.popup_data_table = !st.popup_data_table;
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("實體 (O)");
            ImGui::SetCursorScreenPos(ImVec2(ax[4], d_y));
            if (ImGui::Button(("D##DataDBtn_" + std::to_string(vp.viewport_id)).c_str(), ImVec2(26.0f, 24.0f)) && !st.ui_edit_mode) vp.show_data_comp_panel = !vp.show_data_comp_panel;
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("資料組件 (D)");
            ImGui::SetCursorScreenPos(ImVec2(ax[4], r_y));
            if (ImGui::Button(("R##RuleRBtn_" + std::to_string(vp.viewport_id)).c_str(), ImVec2(26.0f, 24.0f)) && !st.ui_edit_mode) vp.show_rule_comp_panel = !vp.show_rule_comp_panel;
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("規則組件 (R)");
            ImGui::SetCursorScreenPos(ImVec2(ax[4], m_y));
            if (ImGui::Button(("M##MotionMBtn_" + std::to_string(vp.viewport_id)).c_str(), ImVec2(26.0f, 24.0f)) && !st.ui_edit_mode) vp.show_motion_comp_panel = !vp.show_motion_comp_panel;
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("動態組件 (M)");
            ImGui::SetCursorScreenPos(ImVec2(ax[4], v_y));
            if (ImGui::Button(("V##VisualVBtn_" + std::to_string(vp.viewport_id)).c_str(), ImVec2(26.0f, 24.0f)) && !st.ui_edit_mode) vp.show_visual_comp_panel = !vp.show_visual_comp_panel;
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("圖形組件 (V)");
            ImGui::SetCursorScreenPos(ImVec2(ax[4], a_y));
            if (ImGui::Button(("A##AudioABtn_" + std::to_string(vp.viewport_id)).c_str(), ImVec2(26.0f, 24.0f)) && !st.ui_edit_mode) vp.show_audio_comp_panel = !vp.show_audio_comp_panel;
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("音訊組件 (A)");
            ImGui::SetCursorScreenPos(ImVec2(ax[4], q_y));
            if (ImGui::Button(("Q##SqliteBtn_" + std::to_string(vp.viewport_id)).c_str(), ImVec2(26.0f, 24.0f)) && !st.ui_edit_mode) vp.show_sqlite_panel = !vp.show_sqlite_panel;
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("SQLite 原始資料表 (Q)");
            ImGui::SetCursorScreenPos(ImVec2(ax[4], w_y));
            if (ImGui::Button(("W##WorldBtn_" + std::to_string(vp.viewport_id)).c_str(), ImVec2(26.0f, 24.0f)) && !st.ui_edit_mode) vp.show_world_panel = !vp.show_world_panel;
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("世界資料 (W)");
            ImGui::SetCursorScreenPos(ImVec2(ax[4], g_y));
            if (ImGui::Button(("G##GraphBtn_" + std::to_string(vp.viewport_id)).c_str(), ImVec2(26.0f, 24.0f)) && !st.ui_edit_mode) st.popup_mmo_panels = !st.popup_mmo_panels;
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("圖論 (G)");
            ImGui::SetCursorScreenPos(ImVec2(ax[4], c_y));
            if (ImGui::Button(("C##ChronoBtn_" + std::to_string(vp.viewport_id)).c_str(), ImVec2(26.0f, 24.0f)) && !st.ui_edit_mode) vp.show_chronology_panel = !vp.show_chronology_panel;
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("時間軸 (C)");
            ImGui::SetCursorScreenPos(ImVec2(ax[4], ay[4]));
            if (ImGui::Button(("S##SysBtn_" + std::to_string(vp.viewport_id)).c_str(), ImVec2(26.0f, 24.0f)) && !st.ui_edit_mode) st.popup_system = !st.popup_system;
            if (ImGui::IsItemHovered()) ImGui::SetTooltip("系統設定 (S / ESC)");
        }
    }
} // namespace ui






