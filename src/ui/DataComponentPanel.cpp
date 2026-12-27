#include "ui/ComponentSchemaPanel.h"
#include "ui/DataBlueprint.h"
#include "ui/PanelClamp.h"
#include <algorithm>
#include <cstdio>
#include <set>
#include <imgui.h>
#include <sqlite3.h>

namespace ui {
namespace {
void EnsureDataSchema(sqlite3* c) {
    if (!c) return;
    sqlite3_exec(c, "CREATE TABLE IF NOT EXISTS data_presets (id INTEGER PRIMARY KEY AUTOINCREMENT, name TEXT NOT NULL, hp REAL DEFAULT 100.0, attack REAL DEFAULT 18.0, move_speed REAL DEFAULT 4.5, mass REAL DEFAULT 70.0, flags INTEGER DEFAULT 2, collider_type INTEGER DEFAULT 0, offset_x REAL DEFAULT 0.0, offset_y REAL DEFAULT 0.0, offset_z REAL DEFAULT 0.0, extent_x REAL DEFAULT 0.5, extent_y REAL DEFAULT 0.9, extent_z REAL DEFAULT 0.5, max_targets INTEGER DEFAULT 1);", nullptr, nullptr, nullptr);
    const char* alters[] = {
        "ALTER TABLE data_presets ADD COLUMN flags INTEGER NOT NULL DEFAULT 2;",
        "ALTER TABLE data_presets ADD COLUMN collider_type INTEGER NOT NULL DEFAULT 0;",
        "ALTER TABLE data_presets ADD COLUMN offset_x REAL NOT NULL DEFAULT 0.0;",
        "ALTER TABLE data_presets ADD COLUMN offset_y REAL NOT NULL DEFAULT 0.0;",
        "ALTER TABLE data_presets ADD COLUMN offset_z REAL NOT NULL DEFAULT 0.0;",
        "ALTER TABLE data_presets ADD COLUMN extent_x REAL NOT NULL DEFAULT 0.5;",
        "ALTER TABLE data_presets ADD COLUMN extent_y REAL NOT NULL DEFAULT 0.9;",
        "ALTER TABLE data_presets ADD COLUMN extent_z REAL NOT NULL DEFAULT 0.5;",
        "ALTER TABLE data_presets ADD COLUMN max_targets INTEGER NOT NULL DEFAULT 1;"
    };
    for (const char* sql : alters) {
        char* err = nullptr;
        if (sqlite3_exec(c, sql, nullptr, nullptr, &err) != SQLITE_OK && err) {
            std::string m(err); sqlite3_free(err);
            if (m.find("duplicate column") == std::string::npos) std::fprintf(stderr, "[DataPanel] %s\n", m.c_str());
        }
    }
}
void BindData(sqlite3_stmt* s, int idx, const DataBlueprintDef& d) {
    sqlite3_bind_text(s, idx, d.name.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_double(s, idx + 1, d.hp); sqlite3_bind_double(s, idx + 2, d.attack);
    sqlite3_bind_double(s, idx + 3, d.move_speed); sqlite3_bind_double(s, idx + 4, d.mass);
    sqlite3_bind_int64(s, idx + 5, static_cast<sqlite3_int64>(d.flags)); sqlite3_bind_int(s, idx + 6, d.collider_type);
    sqlite3_bind_double(s, idx + 7, d.offset_x); sqlite3_bind_double(s, idx + 8, d.offset_y); sqlite3_bind_double(s, idx + 9, d.offset_z);
    sqlite3_bind_double(s, idx + 10, d.extent_x); sqlite3_bind_double(s, idx + 11, d.extent_y); sqlite3_bind_double(s, idx + 12, d.extent_z);
    sqlite3_bind_int(s, idx + 13, d.max_targets);
}
} // namespace

void DrawDataComponentPanel(core::Database& db, WorldViewportInstance& vp, bool is_active) {
    if (!vp.show_data_comp_panel) return;
    const ImVec2 p_pos = ImGui::GetWindowPos(), p_sz = ImGui::GetWindowSize();
    ClampSubPanelInParent(p_pos, p_sz, 640.0f, 460.0f);
    if (!ImGui::Begin(("資料組件 (D)##DataD_" + std::to_string(vp.viewport_id)).c_str(), &vp.show_data_comp_panel)) {
        KeepSubPanelInsideAndTop(p_pos, p_sz, is_active); ImGui::End(); return;
    }
    if (db.IsOpen()) db.WithConnection([](sqlite3* c) { EnsureDataSchema(c); });
    static std::vector<DataBlueprintDef> items; static int sel = 0; static DataBlueprintDef cur{}; static char nbuf[64] = "標準人形資料";
    items.clear();
    if (db.IsOpen()) db.WithConnection([&](sqlite3* cx) {
        sqlite3_stmt* st = nullptr;
        if (cx && sqlite3_prepare_v2(cx, "SELECT id,name,hp,attack,move_speed,mass,flags,collider_type,offset_x,offset_y,offset_z,extent_x,extent_y,extent_z,max_targets FROM data_presets ORDER BY id ASC;", -1, &st, nullptr) == SQLITE_OK) {
            while (sqlite3_step(st) == SQLITE_ROW) {
                const auto* nm = sqlite3_column_text(st, 1);
                items.push_back({ sqlite3_column_int64(st, 0), nm ? (const char*)nm : "", (float)sqlite3_column_double(st, 2), (float)sqlite3_column_double(st, 3), (float)sqlite3_column_double(st, 4), (float)sqlite3_column_double(st, 5), (uint32_t)sqlite3_column_int64(st, 6), sqlite3_column_int(st, 7), (float)sqlite3_column_double(st, 8), (float)sqlite3_column_double(st, 9), (float)sqlite3_column_double(st, 10), (float)sqlite3_column_double(st, 11), (float)sqlite3_column_double(st, 12), (float)sqlite3_column_double(st, 13), sqlite3_column_int(st, 14) });
            } sqlite3_finalize(st);
        }
    });
    if (!items.empty() && cur.id == 0) { sel = std::clamp(sel, 0, (int)items.size() - 1); cur = items[(size_t)sel]; std::snprintf(nbuf, sizeof(nbuf), "%s", cur.name.c_str()); }

    ImGui::BeginChild("##DataL", ImVec2(175.0f, 0.0f), true);
    ImGui::BeginChild("##DataLst", ImVec2(0.0f, std::max(50.0f, ImGui::GetContentRegionAvail().y - 34.0f)), false);
    for (int i = 0; i < (int)items.size(); ++i) {
        if (ImGui::Selectable(("#" + std::to_string(i + 1) + " " + items[(size_t)i].name + "##di_" + std::to_string(items[(size_t)i].id)).c_str(), sel == i)) {
            sel = i; cur = items[(size_t)i]; std::snprintf(nbuf, sizeof(nbuf), "%s", cur.name.c_str());
        }
    }
    ImGui::EndChild();
    const float bw = (ImGui::GetContentRegionAvail().x - 4.0f) * 0.5f;
    if (ImGui::Button("新增##DAdd", ImVec2(bw, 26.0f)) && db.IsOpen()) {
        cur.name = nbuf[0] ? nbuf : "新資料藍圖";
        db.WithConnection([&](sqlite3* cx) { sqlite3_stmt* s = nullptr; if (cx && sqlite3_prepare_v2(cx, "INSERT INTO data_presets (name,hp,attack,move_speed,mass,flags,collider_type,offset_x,offset_y,offset_z,extent_x,extent_y,extent_z,max_targets) VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?,?);", -1, &s, nullptr) == SQLITE_OK) { BindData(s, 1, cur); sqlite3_step(s); sqlite3_finalize(s); cur.id = sqlite3_last_insert_rowid(cx); } });
        sel = (int)items.size();
    }
    ImGui::SameLine(0.0f, 4.0f);
    if (ImGui::Button("刪除##DDel", ImVec2(bw, 26.0f)) && !items.empty() && db.IsOpen()) {
        const int64_t did = items[(size_t)std::clamp(sel, 0, (int)items.size() - 1)].id;
        db.WithConnection([&](sqlite3* cx) { sqlite3_stmt* s = nullptr; if (cx && sqlite3_prepare_v2(cx, "DELETE FROM data_presets WHERE id=?;", -1, &s, nullptr) == SQLITE_OK) { sqlite3_bind_int64(s, 1, did); sqlite3_step(s); sqlite3_finalize(s); } });
        cur.id = 0; sel = 0;
    }
    ImGui::EndChild(); ImGui::SameLine();

    ImGui::BeginChild("##DataR", ImVec2(0.0f, 0.0f), true);
    ImGui::InputText("名稱", nbuf, sizeof(nbuf)); cur.name = nbuf[0] ? nbuf : "新資料藍圖";
    DrawReflectedFields(&cur, GetDataFieldDescs(), "DataPanel");
    cur.max_targets = std::max(1, cur.max_targets);
    ImGui::Separator();
    if (ImGui::Button("儲存修改##DSave", ImVec2(-1.0f, 26.0f)) && !items.empty() && db.IsOpen()) {
        const int64_t tid = items[(size_t)std::clamp(sel, 0, (int)items.size() - 1)].id;
        db.WithConnection([&](sqlite3* cx) { sqlite3_stmt* s = nullptr; if (cx && sqlite3_prepare_v2(cx, "UPDATE data_presets SET name=?,hp=?,attack=?,move_speed=?,mass=?,flags=?,collider_type=?,offset_x=?,offset_y=?,offset_z=?,extent_x=?,extent_y=?,extent_z=?,max_targets=? WHERE id=?;", -1, &s, nullptr) == SQLITE_OK) { BindData(s, 1, cur); sqlite3_bind_int64(s, 15, tid); sqlite3_step(s); sqlite3_finalize(s); } });
    }
    ImGui::EndChild(); KeepSubPanelInsideAndTop(p_pos, p_sz, is_active); ImGui::End();
}

} // namespace ui