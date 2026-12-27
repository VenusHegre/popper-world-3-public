#include "ui/GraphEditor.h"
#include "ui/ClientContext.h"
#include "ui/PanelClamp.h"
#include <algorithm>
#include <cstdio>
#include <imgui.h>
#include <sqlite3.h>

namespace ui {
namespace {
struct SlotDef { char cat = '0'; int64_t comp_id = 0; std::string tag; bool enabled = true; };
struct ArchDef { int64_t id = 0; std::string name; int cat_idx = 2, life_mode = 0, life_ticks = 16; std::vector<SlotDef> slots{}; };
struct CompChoice { char cat; int64_t id; std::string label; };

void EnsureArchTables(sqlite3* c) {
    if (!c) return;
    sqlite3_exec(c, "CREATE TABLE IF NOT EXISTS archetype_presets (id INTEGER PRIMARY KEY AUTOINCREMENT, name TEXT NOT NULL, v_id INTEGER DEFAULT 0, m_id INTEGER DEFAULT 0, p_id INTEGER DEFAULT 0, category_idx INTEGER DEFAULT 2, lifecycle_mode INTEGER DEFAULT 0, lifetime_ticks INTEGER DEFAULT 16);", nullptr, nullptr, nullptr);
    sqlite3_exec(c, "CREATE TABLE IF NOT EXISTS archetype_slots (arch_id INTEGER NOT NULL, slot_idx INTEGER NOT NULL, cat TEXT NOT NULL, comp_id INTEGER NOT NULL, semantic_tag TEXT DEFAULT '', default_enabled INTEGER DEFAULT 1, PRIMARY KEY(arch_id, slot_idx));", nullptr, nullptr, nullptr);
    sqlite3_exec(c, "ALTER TABLE archetype_presets ADD COLUMN category_idx INTEGER NOT NULL DEFAULT 2;", nullptr, nullptr, nullptr);
    sqlite3_exec(c, "ALTER TABLE archetype_presets ADD COLUMN lifecycle_mode INTEGER NOT NULL DEFAULT 0;", nullptr, nullptr, nullptr);
    sqlite3_exec(c, "ALTER TABLE archetype_presets ADD COLUMN lifetime_ticks INTEGER NOT NULL DEFAULT 16;", nullptr, nullptr, nullptr);
    sqlite3_exec(c, "ALTER TABLE archetype_slots ADD COLUMN semantic_tag TEXT NOT NULL DEFAULT '';", nullptr, nullptr, nullptr);
    sqlite3_exec(c, "ALTER TABLE archetype_slots ADD COLUMN default_enabled INTEGER NOT NULL DEFAULT 1;", nullptr, nullptr, nullptr);
}
} // namespace

void DrawEntityArchetypePanelImpl(bool* p_open, core::Database& db, core::ICommandSink& sink, const core::WorldSnapshot& snap, InputRouterState& input_state, bool is_active, uint32_t viewport_id) {
    if (p_open && !(*p_open)) return;
    const ImVec2 p_pos = ImGui::GetWindowPos(), p_sz = ImGui::GetWindowSize();
    ClampSubPanelInParent(p_pos, p_sz, 760.0f, 460.0f);
    if (!ImGui::Begin(("實體／原型裝配 (O)##EntityO_" + std::to_string(viewport_id)).c_str(), p_open)) {
        KeepSubPanelInsideAndTop(p_pos, p_sz, is_active); ImGui::End(); return;
    }
    if (db.IsOpen()) db.WithConnection([](sqlite3* c) { EnsureArchTables(c); });
    static const char* kArchCats[8] = { "1. 天體與宇宙", "2. 地貌與建築", "3. 生物與人形", "4. 載具與機甲", "5. 裝備與紡織服飾", "6. 書籍/樂器與資源", "7. 場域與時空現象", "8. 技能與暫態事件" };
    static const char* kLifeModes[2] = { "常駐單位 (Unit)", "限時事件 (TransientEvent)" };
    static std::vector<ArchDef> archs; static std::vector<CompChoice> choices;
    static int left_tab = 0, arch_sel = 0; static ArchDef cur{ 0, "新原型", 2, 0, 16, {} }; static char nbuf[64] = "新原型";
    archs.clear(); choices.clear(); choices.push_back({ '0', 0, "無 (None)" });
    if (db.IsOpen()) db.WithConnection([&](sqlite3* cx) {
        sqlite3_stmt* st = nullptr;
        auto load_opt = [&](const char* sql, char cat) {
            if (cx && sqlite3_prepare_v2(cx, sql, -1, &st, nullptr) == SQLITE_OK) {
                while (sqlite3_step(st) == SQLITE_ROW) { const auto* s = sqlite3_column_text(st, 1); int64_t id = sqlite3_column_int64(st, 0); choices.push_back({ cat, id, "[" + std::string(1, cat) + "] #" + std::to_string(id) + " " + (s ? (const char*)s : "") }); }
                sqlite3_finalize(st);
            }
        };
        load_opt("SELECT id,name FROM data_presets ORDER BY id;", 'D'); load_opt("SELECT id,name FROM rule_presets ORDER BY id;", 'R');
        load_opt("SELECT id,name FROM motion_presets ORDER BY id;", 'M'); load_opt("SELECT id,name FROM visual_presets ORDER BY id;", 'V');
        load_opt("SELECT id,name FROM audio_presets ORDER BY id;", 'A'); load_opt("SELECT id,name FROM archetype_presets ORDER BY id;", 'O');
        if (cx && sqlite3_prepare_v2(cx, "SELECT id,name,COALESCE(category_idx,2),COALESCE(lifecycle_mode,0),COALESCE(lifetime_ticks,16) FROM archetype_presets ORDER BY id;", -1, &st, nullptr) == SQLITE_OK) {
            while (sqlite3_step(st) == SQLITE_ROW) {
                const auto* nm = sqlite3_column_text(st, 1);
                ArchDef a{ sqlite3_column_int64(st, 0), nm ? (const char*)nm : "", std::clamp(sqlite3_column_int(st, 2), 0, 7), std::clamp(sqlite3_column_int(st, 3), 0, 1), std::max(1, sqlite3_column_int(st, 4)), {} };
                sqlite3_stmt* sst = nullptr;
                if (sqlite3_prepare_v2(cx, "SELECT cat,comp_id,COALESCE(semantic_tag,''),COALESCE(default_enabled,1) FROM archetype_slots WHERE arch_id=? ORDER BY slot_idx;", -1, &sst, nullptr) == SQLITE_OK) {
                    sqlite3_bind_int64(sst, 1, a.id);
                    while (sqlite3_step(sst) == SQLITE_ROW) { const auto* cs = sqlite3_column_text(sst, 0); const auto* ts = sqlite3_column_text(sst, 2); a.slots.push_back({ (cs && cs[0]) ? cs[0] : '0', sqlite3_column_int64(sst, 1), ts ? (const char*)ts : "", sqlite3_column_int(sst, 3) != 0 }); }
                    sqlite3_finalize(sst);
                } archs.push_back(std::move(a));
            } sqlite3_finalize(st);
        }
    });
    if (!archs.empty() && cur.id == 0) { arch_sel = std::clamp(arch_sel, 0, (int)archs.size() - 1); cur = archs[(size_t)arch_sel]; std::snprintf(nbuf, sizeof(nbuf), "%s", cur.name.c_str()); }
    ImGui::BeginChild("##ArchL", ImVec2(190.0f, 0.0f), true);
    if (ImGui::BeginTabBar("##OTabs")) {
        if (ImGui::BeginTabItem("原型藍圖")) { left_tab = 0; ImGui::EndTabItem(); }
        if (ImGui::BeginTabItem("世界實體")) { left_tab = 1; ImGui::EndTabItem(); }
        ImGui::EndTabBar();
    }
    ImGui::BeginChild("##OList", ImVec2(0.0f, std::max(50.0f, ImGui::GetContentRegionAvail().y - 34.0f)), false);
    for (int i = 0; i < (int)archs.size(); ++i) {
        if (ImGui::Selectable(("#" + std::to_string(archs[(size_t)i].id) + " " + archs[(size_t)i].name + "##oa_" + std::to_string(i)).c_str(), arch_sel == i)) {
            arch_sel = i; cur = archs[(size_t)i]; std::snprintf(nbuf, sizeof(nbuf), "%s", cur.name.c_str());
        }
    }
    ImGui::EndChild();
    if (!archs.empty() && ImGui::Button("生成進世界##OSpawn", ImVec2(-1.0f, 26.0f))) {
        const auto& a = archs[(size_t)std::clamp(arch_sel, 0, (int)archs.size() - 1)];
        uint32_t max_id = 0U; for (const auto& o : snap.objects) max_id = std::max(max_id, o.entity_id);
        core::WorldCommand cmd{}; cmd.timeline_id = snap.timeline_id; cmd.branch_id = snap.branch_id; cmd.target_entity_id = max_id + 1U;
        cmd.type = (a.life_mode == 1) ? core::CommandType::SpawnTransientEvent : core::CommandType::SpawnCube;
        cmd.vec3_a = { 0.0f, 2.0f, 0.0f }; cmd.vec3_c = { 1.0f, 1.0f, 1.0f }; cmd.color = { 0.45f, 0.85f, 0.98f, 1.0f };
        cmd.scalar = static_cast<float>(a.life_ticks) / 16.0f; cmd.SetText((a.name + "_" + std::to_string(cmd.target_entity_id)).c_str());
        sink.SubmitCommand(cmd);
    }
    ImGui::EndChild(); ImGui::SameLine();

    ImGui::BeginChild("##ArchR", ImVec2(0.0f, 0.0f), true);
    if (left_tab == 0) {
        ImGui::InputText("原型名稱", nbuf, sizeof(nbuf)); cur.name = nbuf[0] ? nbuf : "新原型";
        ImGui::Combo("原型大類 (八大分類)", &cur.cat_idx, kArchCats, 8);
        ImGui::Combo("生命週期模式", &cur.life_mode, kLifeModes, 2);
        if (cur.life_mode == 1) { ImGui::InputInt("預設壽命 (lifetime_ticks)", &cur.life_ticks); cur.life_ticks = std::max(1, cur.life_ticks); }
        if (ImGui::SmallButton("+ 新增 D/R/M/V/A/O 插槽")) cur.slots.push_back({ 'D', 0, "預設插槽", true });
        if (ImGui::BeginTable("OSlotTbl", 5, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY, ImVec2(0.0f, std::max(110.0f, ImGui::GetContentRegionAvail().y - 38.0f)))) {
            ImGui::TableSetupColumn("槽", ImGuiTableColumnFlags_WidthFixed, 34.0f); ImGui::TableSetupColumn("語意標籤", ImGuiTableColumnFlags_WidthFixed, 110.0f);
            ImGui::TableSetupColumn("綁定組件 / 子原型"); ImGui::TableSetupColumn("啟用", ImGuiTableColumnFlags_WidthFixed, 42.0f); ImGui::TableSetupColumn("刪", ImGuiTableColumnFlags_WidthFixed, 36.0f);
            ImGui::TableHeadersRow(); int del_i = -1;
            for (int k = 0; k < (int)cur.slots.size(); ++k) {
                auto& sl = cur.slots[(size_t)k]; ImGui::TableNextRow(); ImGui::PushID(k);
                ImGui::TableSetColumnIndex(0); ImGui::Text("#%d", k + 1);
                ImGui::TableSetColumnIndex(1); char tbuf[48]{}; std::snprintf(tbuf, sizeof(tbuf), "%s", sl.tag.c_str());
                ImGui::SetNextItemWidth(-1.0f); if (ImGui::InputText("##tag", tbuf, sizeof(tbuf))) sl.tag = tbuf;
                ImGui::TableSetColumnIndex(2); ImGui::SetNextItemWidth(-1.0f);
                const char* prev = "無 (None)"; for (const auto& c : choices) if (c.cat == sl.cat && c.id == sl.comp_id) { prev = c.label.c_str(); break; }
                if (ImGui::BeginCombo("##cmp", prev)) {
                    for (const auto& c : choices) if (!(c.cat == 'O' && c.id == cur.id) && ImGui::Selectable(c.label.c_str(), c.cat == sl.cat && c.id == sl.comp_id)) { sl.cat = c.cat; sl.comp_id = c.id; }
                    ImGui::EndCombo();
                }
                ImGui::TableSetColumnIndex(3); ImGui::Checkbox("##en", &sl.enabled);
                ImGui::TableSetColumnIndex(4); if (ImGui::SmallButton("X")) del_i = k;
                ImGui::PopID();
            }
            if (del_i >= 0) cur.slots.erase(cur.slots.begin() + del_i);
            ImGui::EndTable();
        }
        auto save_o = [&](int64_t tid) {
            if (!db.IsOpen()) return;
            db.WithConnection([&](sqlite3* cx) {
                sqlite3_stmt* st = nullptr; int64_t aid = tid;
                if (tid == 0 && sqlite3_prepare_v2(cx, "INSERT INTO archetype_presets (name,category_idx,lifecycle_mode,lifetime_ticks) VALUES (?,?,?,?);", -1, &st, nullptr) == SQLITE_OK) { sqlite3_bind_text(st, 1, cur.name.c_str(), -1, SQLITE_TRANSIENT); sqlite3_bind_int(st, 2, cur.cat_idx); sqlite3_bind_int(st, 3, cur.life_mode); sqlite3_bind_int(st, 4, cur.life_ticks); sqlite3_step(st); sqlite3_finalize(st); aid = sqlite3_last_insert_rowid(cx); cur.id = aid; }
                else if (tid > 0 && sqlite3_prepare_v2(cx, "UPDATE archetype_presets SET name=?,category_idx=?,lifecycle_mode=?,lifetime_ticks=? WHERE id=?;", -1, &st, nullptr) == SQLITE_OK) { sqlite3_bind_text(st, 1, cur.name.c_str(), -1, SQLITE_TRANSIENT); sqlite3_bind_int(st, 2, cur.cat_idx); sqlite3_bind_int(st, 3, cur.life_mode); sqlite3_bind_int(st, 4, cur.life_ticks); sqlite3_bind_int64(st, 5, tid); sqlite3_step(st); sqlite3_finalize(st); }
                if (sqlite3_prepare_v2(cx, "DELETE FROM archetype_slots WHERE arch_id=?;", -1, &st, nullptr) == SQLITE_OK) { sqlite3_bind_int64(st, 1, aid); sqlite3_step(st); sqlite3_finalize(st); }
                if (sqlite3_prepare_v2(cx, "INSERT INTO archetype_slots (arch_id,slot_idx,cat,comp_id,semantic_tag,default_enabled) VALUES (?,?,?,?,?,?);", -1, &st, nullptr) == SQLITE_OK) {
                    for (int k = 0; k < (int)cur.slots.size(); ++k) { char cs[2]{ cur.slots[(size_t)k].cat, '\0' }; sqlite3_reset(st); sqlite3_bind_int64(st, 1, aid); sqlite3_bind_int(st, 2, k); sqlite3_bind_text(st, 3, cs, -1, SQLITE_TRANSIENT); sqlite3_bind_int64(st, 4, cur.slots[(size_t)k].comp_id); sqlite3_bind_text(st, 5, cur.slots[(size_t)k].tag.c_str(), -1, SQLITE_TRANSIENT); sqlite3_bind_int(st, 6, cur.slots[(size_t)k].enabled ? 1 : 0); sqlite3_step(st); }
                    sqlite3_finalize(st);
                }
            });
        };
        const float bw3 = (ImGui::GetContentRegionAvail().x - 8.0f) / 3.0f;
        if (ImGui::Button("新增原型##OAdd", ImVec2(bw3, 26.0f))) { save_o(0); arch_sel = (int)archs.size(); }
        ImGui::SameLine(); if (ImGui::Button("儲存修改##OSave", ImVec2(bw3, 26.0f)) && cur.id > 0) save_o(cur.id);
        ImGui::SameLine(); if (ImGui::Button("刪除原型##ODel", ImVec2(bw3, 26.0f)) && cur.id > 0 && db.IsOpen()) { db.WithConnection([&](sqlite3* cx) { sqlite3_stmt* s = nullptr; if (sqlite3_prepare_v2(cx, "DELETE FROM archetype_presets WHERE id=?;", -1, &s, nullptr) == SQLITE_OK) { sqlite3_bind_int64(s, 1, cur.id); sqlite3_step(s); sqlite3_finalize(s); } }); cur.id = 0; }
    } else {
        for (const auto& obj : snap.objects) { if (ImGui::Selectable(("#" + std::to_string(obj.entity_id) + " " + obj.name + "##oe").c_str(), input_state.selected_entity_id == obj.entity_id)) input_state.selected_entity_id = obj.entity_id; }
    }
    ImGui::EndChild(); KeepSubPanelInsideAndTop(p_pos, p_sz, is_active); ImGui::End();
}
} // namespace ui