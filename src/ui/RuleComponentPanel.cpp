#include "ui/ComponentSchemaPanel.h"
#include "ui/RuleBlueprint.h"
#include "ui/PanelClamp.h"
#include <algorithm>
#include <cstdio>
#include <imgui.h>
#include <sqlite3.h>

namespace ui {
namespace {
void EnsureRuleSchema(sqlite3* c) {
    if (!c) return;
    sqlite3_exec(c, "CREATE TABLE IF NOT EXISTS rule_presets (id INTEGER PRIMARY KEY AUTOINCREMENT, name TEXT NOT NULL, duration_ticks INTEGER DEFAULT 16, play_mode INTEGER DEFAULT 0, startup_norm REAL DEFAULT 0.15, active_start_norm REAL DEFAULT 0.25, active_end_norm REAL DEFAULT 0.60, recovery_norm REAL DEFAULT 1.00, trigger_flags INTEGER DEFAULT 1, audio_preset_id INTEGER DEFAULT 0, excitation_type INTEGER DEFAULT 0, spawn_arch_id INTEGER DEFAULT 0);", nullptr, nullptr, nullptr);
}
void BindRule(sqlite3_stmt* s, int i, const RuleBlueprintDef& r) {
    sqlite3_bind_text(s, i, r.name.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(s, i+1, r.duration_ticks); sqlite3_bind_int(s, i+2, r.play_mode);
    sqlite3_bind_double(s, i+3, r.startup_norm); sqlite3_bind_double(s, i+4, r.active_start_norm);
    sqlite3_bind_double(s, i+5, r.active_end_norm); sqlite3_bind_double(s, i+6, r.recovery_norm);
    sqlite3_bind_int64(s, i+7, static_cast<sqlite3_int64>(r.trigger_flags));
    sqlite3_bind_int(s, i+8, r.audio_preset_id); sqlite3_bind_int(s, i+9, r.excitation_type); sqlite3_bind_int(s, i+10, r.spawn_arch_id);
}
} // namespace

void DrawRuleComponentPanel(core::Database& db, WorldViewportInstance& vp, bool is_active) {
    if (!vp.show_rule_comp_panel) return;
    const ImVec2 p_pos = ImGui::GetWindowPos(), p_sz = ImGui::GetWindowSize();
    ClampSubPanelInParent(p_pos, p_sz, 640.0f, 460.0f);
    if (!ImGui::Begin(("規則組件 (R)##RuleR_" + std::to_string(vp.viewport_id)).c_str(), &vp.show_rule_comp_panel)) {
        KeepSubPanelInsideAndTop(p_pos, p_sz, is_active); ImGui::End(); return;
    }
    if (db.IsOpen()) db.WithConnection([](sqlite3* c) { EnsureRuleSchema(c); });
    static std::vector<RuleBlueprintDef> items; static int sel = 0; static RuleBlueprintDef cur{}; static char nbuf[64] = "標準揮砍規則";
    struct RefOpt { int id; std::string label; };
    std::vector<RefOpt> aud_opts{ {0, "無 (None)"} }, arch_opts{ {0, "無 (None)"} };
    items.clear();
    if (db.IsOpen()) db.WithConnection([&](sqlite3* cx) {
        sqlite3_stmt* st = nullptr;
        if (cx && sqlite3_prepare_v2(cx, "SELECT id,name,duration_ticks,play_mode,startup_norm,active_start_norm,active_end_norm,recovery_norm,trigger_flags,audio_preset_id,excitation_type,spawn_arch_id FROM rule_presets ORDER BY id ASC;", -1, &st, nullptr) == SQLITE_OK) {
            while (sqlite3_step(st) == SQLITE_ROW) {
                const auto* nm = sqlite3_column_text(st, 1);
                items.push_back({ sqlite3_column_int64(st, 0), nm ? (const char*)nm : "", sqlite3_column_int(st, 2), sqlite3_column_int(st, 3), (float)sqlite3_column_double(st, 4), (float)sqlite3_column_double(st, 5), (float)sqlite3_column_double(st, 6), (float)sqlite3_column_double(st, 7), (uint32_t)sqlite3_column_int64(st, 8), sqlite3_column_int(st, 9), sqlite3_column_int(st, 10), sqlite3_column_int(st, 11) });
            } sqlite3_finalize(st);
        }
        if (cx && sqlite3_prepare_v2(cx, "SELECT id,name FROM audio_presets ORDER BY id ASC;", -1, &st, nullptr) == SQLITE_OK) {
            while (sqlite3_step(st) == SQLITE_ROW) { const auto* nm = sqlite3_column_text(st, 1); aud_opts.push_back({ sqlite3_column_int(st, 0), "#" + std::to_string(sqlite3_column_int(st, 0)) + " " + (nm ? (const char*)nm : "") }); } sqlite3_finalize(st);
        }
        if (cx && sqlite3_prepare_v2(cx, "SELECT id,name FROM archetype_presets ORDER BY id ASC;", -1, &st, nullptr) == SQLITE_OK) {
            while (sqlite3_step(st) == SQLITE_ROW) { const auto* nm = sqlite3_column_text(st, 1); arch_opts.push_back({ sqlite3_column_int(st, 0), "#" + std::to_string(sqlite3_column_int(st, 0)) + " " + (nm ? (const char*)nm : "") }); } sqlite3_finalize(st);
        }
    });
    if (!items.empty() && cur.id == 0) { sel = std::clamp(sel, 0, (int)items.size() - 1); cur = items[(size_t)sel]; std::snprintf(nbuf, sizeof(nbuf), "%s", cur.name.c_str()); }

    ImGui::BeginChild("##RuleL", ImVec2(175.0f, 0.0f), true);
    ImGui::BeginChild("##RuleLst", ImVec2(0.0f, std::max(50.0f, ImGui::GetContentRegionAvail().y - 34.0f)), false);
    for (int i = 0; i < (int)items.size(); ++i) {
        if (ImGui::Selectable(("#" + std::to_string(i + 1) + " " + items[(size_t)i].name + "##ri_" + std::to_string(items[(size_t)i].id)).c_str(), sel == i)) {
            sel = i; cur = items[(size_t)i]; std::snprintf(nbuf, sizeof(nbuf), "%s", cur.name.c_str());
        }
    }
    ImGui::EndChild();
    const float bw = (ImGui::GetContentRegionAvail().x - 4.0f) * 0.5f;
    if (ImGui::Button("新增##RAdd", ImVec2(bw, 26.0f)) && db.IsOpen()) {
        cur.name = nbuf[0] ? nbuf : "新規則藍圖";
        db.WithConnection([&](sqlite3* cx) { sqlite3_stmt* s = nullptr; if (cx && sqlite3_prepare_v2(cx, "INSERT INTO rule_presets (name,duration_ticks,play_mode,startup_norm,active_start_norm,active_end_norm,recovery_norm,trigger_flags,audio_preset_id,excitation_type,spawn_arch_id) VALUES (?,?,?,?,?,?,?,?,?,?,?);", -1, &s, nullptr) == SQLITE_OK) { BindRule(s, 1, cur); sqlite3_step(s); sqlite3_finalize(s); cur.id = sqlite3_last_insert_rowid(cx); } });
        sel = (int)items.size();
    }
    ImGui::SameLine(0.0f, 4.0f);
    if (ImGui::Button("刪除##RDel", ImVec2(bw, 26.0f)) && !items.empty() && db.IsOpen()) {
        const int64_t did = items[(size_t)std::clamp(sel, 0, (int)items.size() - 1)].id;
        db.WithConnection([&](sqlite3* cx) { sqlite3_stmt* s = nullptr; if (cx && sqlite3_prepare_v2(cx, "DELETE FROM rule_presets WHERE id=?;", -1, &s, nullptr) == SQLITE_OK) { sqlite3_bind_int64(s, 1, did); sqlite3_step(s); sqlite3_finalize(s); } });
        cur.id = 0; sel = 0;
    }
    ImGui::EndChild(); ImGui::SameLine();

    ImGui::BeginChild("##RuleR", ImVec2(0.0f, 0.0f), true);
    ImGui::InputText("名稱", nbuf, sizeof(nbuf)); cur.name = nbuf[0] ? nbuf : "新規則藍圖";
    DrawReflectedFields(&cur, GetRuleFieldDescs(), "RulePanel");
    cur.duration_ticks = std::max(1, cur.duration_ticks);
    cur.active_start_norm = std::max(cur.startup_norm, cur.active_start_norm);
    cur.active_end_norm = std::max(cur.active_start_norm, cur.active_end_norm);
    cur.recovery_norm = std::max(cur.active_end_norm, cur.recovery_norm);

    auto draw_id_combo = [](const char* lbl, int& val, const std::vector<RefOpt>& opts) {
        const char* prev = "無 (None)";
        for (const auto& o : opts) if (o.id == val) { prev = o.label.c_str(); break; }
        if (ImGui::BeginCombo(lbl, prev)) {
            for (const auto& o : opts) if (ImGui::Selectable(o.label.c_str(), o.id == val)) val = o.id;
            ImGui::EndCombo();
        }
    };
    draw_id_combo("關聯 A 音效藍圖 ID", cur.audio_preset_id, aud_opts);
    draw_id_combo("關聯 O 暫態原型 ID", cur.spawn_arch_id, arch_opts);
    ImGui::Separator();
    if (ImGui::Button("儲存修改##RSave", ImVec2(-1.0f, 26.0f)) && !items.empty() && db.IsOpen()) {
        const int64_t tid = items[(size_t)std::clamp(sel, 0, (int)items.size() - 1)].id;
        db.WithConnection([&](sqlite3* cx) { sqlite3_stmt* s = nullptr; if (cx && sqlite3_prepare_v2(cx, "UPDATE rule_presets SET name=?,duration_ticks=?,play_mode=?,startup_norm=?,active_start_norm=?,active_end_norm=?,recovery_norm=?,trigger_flags=?,audio_preset_id=?,excitation_type=?,spawn_arch_id=? WHERE id=?;", -1, &s, nullptr) == SQLITE_OK) { BindRule(s, 1, cur); sqlite3_bind_int64(s, 12, tid); sqlite3_step(s); sqlite3_finalize(s); } });
    }
    ImGui::EndChild(); KeepSubPanelInsideAndTop(p_pos, p_sz, is_active); ImGui::End();
}

} // namespace ui