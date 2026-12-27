#include "core/Database.h"
#include "ui/ClientContext.h"
#include "ui/PanelClamp.h"
#include <algorithm>
#include <cstdio>
#include <imgui.h>
#include <sqlite3.h>
#include <string>
#include <vector>

namespace ui {
void DrawSqliteRawWindow(core::Database& db, WorldViewportInstance& vp, bool is_active) {
    if (!vp.show_sqlite_panel) return;
    const ImVec2 p_pos = ImGui::GetWindowPos(), p_sz = ImGui::GetWindowSize();
    ClampSubPanelInParent(p_pos, p_sz, 700.0f, 400.0f);
    if (!ImGui::Begin(("SQLite \u539f\u59cb\u8cc7\u6599\u8868 (Q)##SqliteRaw_" + std::to_string(vp.viewport_id)).c_str(), &vp.show_sqlite_panel)) {
        KeepSubPanelInsideAndTop(p_pos, p_sz, is_active); ImGui::End(); return;
    }
    if (!db.IsOpen()) { ImGui::TextDisabled("SQLite \u8cc7\u6599\u5eab\u672a\u958b\u555f"); KeepSubPanelInsideAndTop(p_pos, p_sz, is_active); ImGui::End(); return; }

    static int tbl_idx = 0, edit_col = -1; static int64_t edit_rowid = -1; static bool need_focus = false; static char edit_buf[512]{};
    std::vector<std::string> tables;
    db.WithConnection([&](sqlite3* conn) {
        sqlite3_stmt* st = nullptr;
        if (conn && sqlite3_prepare_v2(conn, "SELECT name FROM sqlite_master WHERE type='table' AND name NOT LIKE 'sqlite_%' ORDER BY name;", -1, &st, nullptr) == SQLITE_OK) {
            while (sqlite3_step(st) == SQLITE_ROW) { if (const auto* s = sqlite3_column_text(st, 0)) tables.emplace_back(reinterpret_cast<const char*>(s)); }
            sqlite3_finalize(st);
        }
    });
    if (tables.empty()) { ImGui::TextDisabled("\u7121\u53ef\u7528\u8cc7\u6599\u8868"); KeepSubPanelInsideAndTop(p_pos, p_sz, is_active); ImGui::End(); return; }
    tbl_idx = std::clamp(tbl_idx, 0, static_cast<int>(tables.size()) - 1);
    const std::string& cur_tbl = tables[static_cast<size_t>(tbl_idx)];

    ImGui::BeginChild("##SqLeftList", ImVec2(175.0f, 0.0f), true);
    ImGui::TextUnformatted("\u8cc7\u6599\u8868\u5217\u8868"); ImGui::Separator();
    for (int i = 0; i < static_cast<int>(tables.size()); ++i) {
        if (ImGui::Selectable((tables[static_cast<size_t>(i)] + "##SqT_" + std::to_string(i)).c_str(), i == tbl_idx)) { tbl_idx = i; edit_rowid = -1; }
    }
    ImGui::EndChild(); ImGui::SameLine();

    ImGui::BeginChild("##SqRightContent", ImVec2(0.0f, 0.0f), true);
    ImGui::Text("%s  (\u96d9\u64ca\u5132\u5b58\u683c\u4fee\u6539\u6b04\u4f4d)", cur_tbl.c_str()); ImGui::Separator();
    std::vector<std::string> cols; std::vector<int64_t> rowids; std::vector<std::vector<std::string>> rows;
    db.WithConnection([&](sqlite3* conn) {
        sqlite3_stmt* st = nullptr;
        if (conn && sqlite3_prepare_v2(conn, ("SELECT rowid, * FROM \"" + cur_tbl + "\" LIMIT 200;").c_str(), -1, &st, nullptr) == SQLITE_OK) {
            const int n = sqlite3_column_count(st);
            for (int c = 1; c < n; ++c) cols.emplace_back(sqlite3_column_name(st, c) ? sqlite3_column_name(st, c) : "");
            while (sqlite3_step(st) == SQLITE_ROW) {
                rowids.push_back(sqlite3_column_int64(st, 0)); std::vector<std::string> r;
                for (int c = 1; c < n; ++c) { const auto* v = sqlite3_column_text(st, c); r.emplace_back(v ? reinterpret_cast<const char*>(v) : ""); }
                rows.push_back(std::move(r));
            } sqlite3_finalize(st);
        }
    });
    const ImGuiTableFlags tf = ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_Resizable | ImGuiTableFlags_ScrollX | ImGuiTableFlags_ScrollY;
    if (!cols.empty() && ImGui::BeginTable("SqRawGrid", static_cast<int>(cols.size()) + 1, tf)) {
        for (const auto& col : cols) ImGui::TableSetupColumn(col.c_str());
        ImGui::TableSetupColumn("\u64cd\u4f5c", ImGuiTableColumnFlags_WidthFixed, 46.0f); ImGui::TableHeadersRow();
        for (size_t r = 0; r < rows.size(); ++r) {
            const int64_t rid = rowids[r]; ImGui::TableNextRow(); ImGui::PushID(static_cast<int>(rid));
            for (size_t c = 0; c < cols.size(); ++c) {
                ImGui::TableSetColumnIndex(static_cast<int>(c)); ImGui::PushID(static_cast<int>(c)); const std::string& val = rows[r][c];
                if (edit_rowid == rid && edit_col == static_cast<int>(c)) {
                    ImGui::SetNextItemWidth(-1.0f); if (need_focus) { ImGui::SetKeyboardFocusHere(); need_focus = false; }
                    if (ImGui::InputText("##SqEd", edit_buf, sizeof(edit_buf), ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll) || (!ImGui::IsItemActive() && ImGui::IsMouseClicked(ImGuiMouseButton_Left))) {
                        db.WithConnection([&](sqlite3* conn) { sqlite3_stmt* up = nullptr; if (conn && sqlite3_prepare_v2(conn, ("UPDATE \"" + cur_tbl + "\" SET \"" + cols[c] + "\" = ? WHERE rowid = ?;").c_str(), -1, &up, nullptr) == SQLITE_OK) { sqlite3_bind_text(up, 1, edit_buf, -1, SQLITE_TRANSIENT); sqlite3_bind_int64(up, 2, rid); sqlite3_step(up); sqlite3_finalize(up); } });
                        edit_rowid = -1; edit_col = -1;
                    }
                } else {
                    ImGui::Selectable((val.empty() ? " " : val + "##sqc").c_str(), false, ImGuiSelectableFlags_AllowDoubleClick);
                    if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) { edit_rowid = rid; edit_col = static_cast<int>(c); need_focus = true; std::snprintf(edit_buf, sizeof(edit_buf), "%s", val.c_str()); }
                } ImGui::PopID();
            }
            ImGui::TableSetColumnIndex(static_cast<int>(cols.size()));
            if (ImGui::SmallButton("\u522a\u9664")) db.WithConnection([&](sqlite3* conn) { sqlite3_stmt* dl = nullptr; if (conn && sqlite3_prepare_v2(conn, ("DELETE FROM \"" + cur_tbl + "\" WHERE rowid = ?;").c_str(), -1, &dl, nullptr) == SQLITE_OK) { sqlite3_bind_int64(dl, 1, rid); sqlite3_step(dl); sqlite3_finalize(dl); } });
            ImGui::PopID();
        } ImGui::EndTable();
    }
    ImGui::EndChild(); KeepSubPanelInsideAndTop(p_pos, p_sz, is_active && !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId)); ImGui::End();
}
}