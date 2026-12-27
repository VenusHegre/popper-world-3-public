#include "ui/GameHUD.h"
#include "ui/PanelClamp.h"
#include <cstdio>
#include <imgui.h>

namespace ui {
    void DrawChronologyDrawerWindow(core::ICommandSink&, WorldViewportInstance&, bool);
        void DrawWorldListWindow(core::ICommandSink&, core::Database&, WorldViewportInstance&, bool);
    void DrawSqliteRawWindow(core::Database&, WorldViewportInstance&, bool);
    void DrawDataComponentPanel(core::Database&, WorldViewportInstance&, bool);
    void DrawRuleComponentPanel(core::Database&, WorldViewportInstance&, bool);
    void DrawMotionComponentPanel(core::Database&, WorldViewportInstance&, bool);
    void DrawVisualComponentPanel(core::Database&, WorldViewportInstance&, bool);
    void DrawAudioComponentPanel(core::Database&, WorldViewportInstance&, bool);

    void DrawSideAndPopupPanels(core::ICommandSink& sink, core::Database& db, GraphEditor& graph_editor, WorldViewportInstance& vp, bool is_active) {
        const ImVec2 wp = ImGui::GetWindowPos(), ws = ImGui::GetWindowSize();
        if (vp.input_state.popup_mmo_panels) graph_editor.DrawGraphWindow(&vp.input_state.popup_mmo_panels, db, sink, vp, is_active);
        if (vp.input_state.popup_data_table) graph_editor.DrawWindow(&vp.input_state.popup_data_table, db, sink, vp.cached_snapshot, vp.input_state, is_active, vp.viewport_id);
        if (vp.input_state.popup_system) {
            ClampSubPanelInParent(wp, ws, 320.0f, 330.0f);
            if (ImGui::Begin(("設定##" + std::to_string(vp.viewport_id)).c_str(), &vp.input_state.popup_system)) {
                auto save_ui = [&]() {
                    if (!db.IsOpen()) return;
                    char blob[512]; auto& st_in = vp.input_state;
                    std::snprintf(blob, sizeof(blob), "%d,%d,%d,%d,%d|%.1f,%.1f,%.1f,%.1f|%.1f,%.1f,%.1f,%.1f|%.1f,%.1f,%.1f,%.1f|%.1f,%.1f,%.1f,%.1f|%.1f,%.1f,%.1f,%.1f",
                        st_in.show_chat_panel?1:0, st_in.show_self_info_panel?1:0, st_in.show_skill_bar_panel?1:0, st_in.show_target_info_panel?1:0, st_in.show_func_btn_panel?1:0,
                        st_in.bottom_offsets[0].x, st_in.bottom_offsets[0].y, st_in.bottom_sizes[0].x, st_in.bottom_sizes[0].y,
                        st_in.bottom_offsets[1].x, st_in.bottom_offsets[1].y, st_in.bottom_sizes[1].x, st_in.bottom_sizes[1].y,
                        st_in.bottom_offsets[2].x, st_in.bottom_offsets[2].y, st_in.bottom_sizes[2].x, st_in.bottom_sizes[2].y,
                        st_in.bottom_offsets[3].x, st_in.bottom_offsets[3].y, st_in.bottom_sizes[3].x, st_in.bottom_sizes[3].y,
                        st_in.bottom_offsets[4].x, st_in.bottom_offsets[4].y, st_in.bottom_sizes[4].x, st_in.bottom_sizes[4].y);
                    db.SaveViewportUiSettings(vp.server_key, vp.timeline_id, vp.branch_id,
                        st_in.region_offset.x, st_in.region_offset.y, st_in.minimap_offset.x, st_in.minimap_offset.y,
                        st_in.quest_offset.x, st_in.quest_offset.y, st_in.show_region_party_panel, st_in.show_minimap_panel,
                        st_in.show_quest_panel, st_in.show_bottom_hud, blob);
                };
                const bool was_edit = vp.input_state.ui_edit_mode;
                if (!was_edit) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.22f, 0.52f, 0.82f, 1.0f));
                if (ImGui::Button("熱鍵設定") && was_edit) { vp.input_state.ui_edit_mode = false; save_ui(); }
                if (!was_edit) ImGui::PopStyleColor();
                ImGui::SameLine();
                if (was_edit) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.22f, 0.52f, 0.82f, 1.0f));
                if (ImGui::Button(was_edit ? "完成編輯" : "編輯介面")) { vp.input_state.ui_edit_mode = !was_edit; if (!vp.input_state.ui_edit_mode) save_ui(); }
                if (was_edit) ImGui::PopStyleColor();
                ImGui::Separator();
                if (vp.input_state.ui_edit_mode) {
                    ImGui::Checkbox("地區/隊伍資訊面板", &vp.input_state.show_region_party_panel);
                    ImGui::Checkbox("小地圖", &vp.input_state.show_minimap_panel);
                    ImGui::Checkbox("任務資訊面板", &vp.input_state.show_quest_panel);
                    ImGui::Checkbox("聊天及指令輸入面板", &vp.input_state.show_chat_panel);
                    ImGui::Checkbox("當前操作實體資訊面板", &vp.input_state.show_self_info_panel);
                    ImGui::Checkbox("技能快捷列面板", &vp.input_state.show_skill_bar_panel);
                    ImGui::Checkbox("選中目標資訊面板", &vp.input_state.show_target_info_panel);
                    ImGui::Checkbox("功能按鈕面板", &vp.input_state.show_func_btn_panel);
                    ImGui::Separator();
                    if (ImGui::Button("重設預設介面", ImVec2(-1.0f, 26.0f))) {
                        InputRouterState def{}; auto& cur = vp.input_state;
                        cur.show_region_party_panel = def.show_region_party_panel; cur.show_minimap_panel = def.show_minimap_panel; cur.show_quest_panel = def.show_quest_panel;
                        cur.show_chat_panel = def.show_chat_panel; cur.show_self_info_panel = def.show_self_info_panel; cur.show_skill_bar_panel = def.show_skill_bar_panel;
                        cur.show_target_info_panel = def.show_target_info_panel; cur.show_func_btn_panel = def.show_func_btn_panel;
                        cur.region_offset = def.region_offset; cur.minimap_offset = def.minimap_offset; cur.quest_offset = def.quest_offset;
                        cur.bottom_offsets = def.bottom_offsets; cur.bottom_sizes = def.bottom_sizes;
                        save_ui();
                    }
                } else {
                    if (ImGui::BeginChild("##HotkeyListChild", ImVec2(0.0f, 0.0f), false)) {
                        for (size_t i = 0; i < vp.hotkeys.size(); ++i) ImGui::Text("[%s] %s", vp.hotkeys[i].key_label.c_str(), vp.hotkeys[i].action_name.empty() ? "(未綁定)" : vp.hotkeys[i].action_name.c_str());
                    }
                    ImGui::EndChild();
                }
                KeepSubPanelInsideAndTop(wp, ws, is_active);
            }
            ImGui::End();
        }
        DrawChronologyDrawerWindow(sink, vp, is_active); DrawWorldListWindow(sink, db, vp, is_active); DrawSqliteRawWindow(db, vp, is_active); DrawDataComponentPanel(db, vp, is_active);
        DrawRuleComponentPanel(db, vp, is_active);
        DrawMotionComponentPanel(db, vp, is_active);
        DrawVisualComponentPanel(db, vp, is_active);
        DrawAudioComponentPanel(db, vp, is_active);
    }
} // namespace ui





