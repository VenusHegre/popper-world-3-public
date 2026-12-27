#include "ui/ComponentSchemaPanel.h"
#include "ui/PanelClamp.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <set>
#include <sstream>
#include <unordered_map>
#include <imgui.h>
#include <sqlite3.h>
namespace ui {
namespace {
struct SchemaRec { int64_t id = 0; std::string name; int mode = 0; float a = 1.0f, b = 0.0f; };
struct EditorState { int sel = 0, anc = 0, mode = 0; std::set<int64_t> sids{}; char nbuf[64]{}; float pa = 1.0f, pb = 0.0f; bool init = false; };
void EnsureCompSchema(sqlite3* conn) {
    if (!conn) return;
    sqlite3_exec(conn, "CREATE TABLE IF NOT EXISTS component_schemas (id INTEGER PRIMARY KEY AUTOINCREMENT, category TEXT NOT NULL, name TEXT NOT NULL, mode_idx INTEGER NOT NULL DEFAULT 0, param_a REAL NOT NULL DEFAULT 1.0, param_b REAL NOT NULL DEFAULT 0.0);", nullptr, nullptr, nullptr);
    sqlite3_exec(conn, "UPDATE component_schemas SET category='R' WHERE category='P';", nullptr, nullptr, nullptr);
}
void ExportSchemaCsv(const char* cat, const std::vector<SchemaRec>& list) {
    const std::string fn = std::string("component_") + cat + "_presets.csv";
    std::ofstream f(fn, std::ios::binary | std::ios::trunc); if (!f.is_open()) return;
    f << "\xEF\xBB\xBFid,category,name,mode_idx,param_a,param_b\n";
    for (const auto& v : list) f << v.id << "," << cat << "," << v.name << "," << v.mode << "," << v.a << "," << v.b << "\n";
}
void ImportSchemaCsv(sqlite3* c, const char* cat) {
    const std::string fn = std::string("component_") + cat + "_presets.csv";
    std::ifstream f(fn, std::ios::binary); if (!c || !f.is_open()) return;
    std::string ln; bool hd = true;
    while (std::getline(f, ln)) {
        if (!ln.empty() && ln.back() == '\r') ln.pop_back();
        if (hd) { hd = false; if (ln.find("mode_idx") != std::string::npos) continue; }
        std::stringstream ss(ln); std::string t; std::vector<std::string> k; while (std::getline(ss, t, ',')) k.push_back(t);
        if (k.size() < 6) continue;
        sqlite3_stmt* st = nullptr;
        if (sqlite3_prepare_v2(c, "INSERT INTO component_schemas (id,category,name,mode_idx,param_a,param_b) VALUES (?,?,?,?,?,?) ON CONFLICT(id) DO UPDATE SET category=excluded.category,name=excluded.name,mode_idx=excluded.mode_idx,param_a=excluded.param_a,param_b=excluded.param_b;", -1, &st, nullptr) == SQLITE_OK) {
            sqlite3_bind_int64(st, 1, std::atoll(k[0].c_str())); sqlite3_bind_text(st, 2, cat, -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(st, 3, k[2].c_str(), -1, SQLITE_TRANSIENT); sqlite3_bind_int(st, 4, std::atoi(k[3].c_str()));
            sqlite3_bind_double(st, 5, std::atof(k[4].c_str())); sqlite3_bind_double(st, 6, std::atof(k[5].c_str()));
            sqlite3_step(st); sqlite3_finalize(st);
        }
    }
}
void DrawCategoryEditor(core::Database& db, WorldViewportInstance& vp, bool is_active, bool* p_open, const char* title, const char* cat, const char* def_name, const char* m_lbl, const char* const* modes, int n_modes, const char* a_lbl, const char* b_lbl) {
    if (!(*p_open)) return;
    const ImVec2 p_pos = ImGui::GetWindowPos(), p_sz = ImGui::GetWindowSize();
    ClampSubPanelInParent(p_pos, p_sz, 580.0f, 380.0f);
    if (!ImGui::Begin((std::string(title) + "##Comp_" + cat + "_" + std::to_string(vp.viewport_id)).c_str(), p_open)) { KeepSubPanelInsideAndTop(p_pos, p_sz, is_active); ImGui::End(); return; }
    if (db.IsOpen()) db.WithConnection([](sqlite3* c) { EnsureCompSchema(c); });
    static std::unordered_map<std::string, EditorState> states;
    EditorState& st = states[std::string(cat) + "_" + std::to_string(vp.viewport_id)];
    if (!st.init) { st.init = true; std::snprintf(st.nbuf, sizeof(st.nbuf), "%s", def_name); }
    std::vector<SchemaRec> items;
    if (db.IsOpen()) db.WithConnection([&](sqlite3* cx) { sqlite3_stmt* q = nullptr; if (cx && sqlite3_prepare_v2(cx, "SELECT id,name,mode_idx,param_a,param_b FROM component_schemas WHERE category=? ORDER BY id ASC;", -1, &q, nullptr) == SQLITE_OK) { sqlite3_bind_text(q, 1, cat, -1, SQLITE_TRANSIENT); while (sqlite3_step(q) == SQLITE_ROW) { const auto* nm = sqlite3_column_text(q, 1); items.push_back({ sqlite3_column_int64(q, 0), nm ? (const char*)nm : "", sqlite3_column_int(q, 2), (float)sqlite3_column_double(q, 3), (float)sqlite3_column_double(q, 4) }); } sqlite3_finalize(q); } });
    auto sync = [&](int i) { if (i >= 0 && i < (int)items.size()) { const auto& it = items[(size_t)i]; std::snprintf(st.nbuf, sizeof(st.nbuf), "%s", it.name.c_str()); st.mode = std::clamp(it.mode, 0, n_modes - 1); st.pa = it.a; st.pb = it.b; } };
    if (!items.empty() && st.sids.empty()) { st.sel = std::clamp(st.sel, 0, (int)items.size() - 1); st.sids.insert(items[(size_t)st.sel].id); sync(st.sel); }
    ImGui::BeginChild("##CLeft", ImVec2(180.0f, 0.0f), true);
    ImGui::BeginChild("##CList", ImVec2(0.0f, std::max(50.0f, ImGui::GetContentRegionAvail().y - 62.0f)), false);
    for (int i = 0; i < (int)items.size(); ++i) {
        const int64_t iid = items[(size_t)i].id;
        if (ImGui::Selectable(("#" + std::to_string(i + 1) + " " + items[(size_t)i].name + "##ci_" + std::to_string(iid)).c_str(), st.sids.count(iid) > 0)) {
            const ImGuiIO& mio = ImGui::GetIO();
            if (mio.KeyShift) { if (!mio.KeyCtrl) st.sids.clear(); int a = std::clamp(st.anc, 0, (int)items.size() - 1); for (int k = std::min(a, i); k <= std::max(a, i); ++k) st.sids.insert(items[(size_t)k].id); }
            else if (mio.KeyCtrl) { if (st.sids.count(iid)) st.sids.erase(iid); else st.sids.insert(iid); st.anc = i; }
            else { st.sids = { iid }; st.anc = i; }
            st.sel = i; sync(i);
        }
    }
    ImGui::EndChild();
    const float bw2 = (ImGui::GetContentRegionAvail().x - 4.0f) * 0.5f;
    if (ImGui::Button("複製", ImVec2(bw2, 26.0f)) && db.IsOpen()) {
        std::string cp_name = items.empty() ? std::string(def_name) : (items[(size_t)std::clamp(st.sel, 0, (int)items.size() - 1)].name + "_複製");
        db.WithConnection([&](sqlite3* cx) { sqlite3_stmt* ins = nullptr; if (cx && sqlite3_prepare_v2(cx, "INSERT INTO component_schemas (category,name,mode_idx,param_a,param_b) VALUES (?,?,?,?,?);", -1, &ins, nullptr) == SQLITE_OK) { sqlite3_bind_text(ins, 1, cat, -1, SQLITE_TRANSIENT); sqlite3_bind_text(ins, 2, cp_name.c_str(), -1, SQLITE_TRANSIENT); sqlite3_bind_int(ins, 3, st.mode); sqlite3_bind_double(ins, 4, st.pa); sqlite3_bind_double(ins, 5, st.pb); sqlite3_step(ins); sqlite3_finalize(ins); st.sids = { sqlite3_last_insert_rowid(cx) }; } });
        st.sel = (int)items.size(); st.anc = st.sel; std::snprintf(st.nbuf, sizeof(st.nbuf), "%s", cp_name.c_str());
    }
    ImGui::SameLine(0.0f, 4.0f);
    if (ImGui::Button("刪除", ImVec2(bw2, 26.0f)) && !st.sids.empty() && db.IsOpen()) {
        db.WithConnection([&](sqlite3* cx) { for (int64_t did : st.sids) { sqlite3_stmt* del = nullptr; if (cx && sqlite3_prepare_v2(cx, "DELETE FROM component_schemas WHERE id=?;", -1, &del, nullptr) == SQLITE_OK) { sqlite3_bind_int64(del, 1, did); sqlite3_step(del); sqlite3_finalize(del); } } });
        st.sids.clear(); st.sel = st.anc = 0;
    }
    if (ImGui::Button("匯出", ImVec2(bw2, 24.0f))) ExportSchemaCsv(cat, items);
    ImGui::SameLine(0.0f, 4.0f);
    if (ImGui::Button("匯入", ImVec2(bw2, 24.0f)) && db.IsOpen()) { db.WithConnection([&](sqlite3* cx) { ImportSchemaCsv(cx, cat); }); st.sids.clear(); st.sel = st.anc = 0; }
    ImGui::EndChild(); ImGui::SameLine();
    ImGui::BeginChild("##CRight", ImVec2(0.0f, 0.0f), true);
    ImGui::InputText("名稱", st.nbuf, sizeof(st.nbuf)); ImGui::Combo(m_lbl, &st.mode, modes, n_modes);
    ImGui::DragFloat(a_lbl, &st.pa, 0.05f, -10000.0f, 10000.0f, "%.3f"); ImGui::DragFloat(b_lbl, &st.pb, 0.05f, -10000.0f, 10000.0f, "%.3f");
    ImGui::Separator();
    const float rw = (ImGui::GetContentRegionAvail().x - 6.0f) * 0.5f;
    if (ImGui::Button("新增", ImVec2(rw, 26.0f)) && db.IsOpen()) { db.WithConnection([&](sqlite3* cx) { sqlite3_stmt* ins = nullptr; if (cx && sqlite3_prepare_v2(cx, "INSERT INTO component_schemas (category,name,mode_idx,param_a,param_b) VALUES (?,?,?,?,?);", -1, &ins, nullptr) == SQLITE_OK) { sqlite3_bind_text(ins, 1, cat, -1, SQLITE_TRANSIENT); sqlite3_bind_text(ins, 2, st.nbuf[0] ? st.nbuf : def_name, -1, SQLITE_TRANSIENT); sqlite3_bind_int(ins, 3, st.mode); sqlite3_bind_double(ins, 4, st.pa); sqlite3_bind_double(ins, 5, st.pb); sqlite3_step(ins); sqlite3_finalize(ins); st.sids = { sqlite3_last_insert_rowid(cx) }; } }); st.sel = (int)items.size(); st.anc = st.sel; }
    ImGui::SameLine(0.0f, 6.0f);
    if (ImGui::Button("儲存", ImVec2(rw, 26.0f)) && !items.empty() && db.IsOpen()) { st.sel = std::clamp(st.sel, 0, (int)items.size() - 1); const int64_t tid = items[(size_t)st.sel].id; db.WithConnection([&](sqlite3* cx) { sqlite3_stmt* upd = nullptr; if (cx && sqlite3_prepare_v2(cx, "UPDATE component_schemas SET name=?,mode_idx=?,param_a=?,param_b=? WHERE id=?;", -1, &upd, nullptr) == SQLITE_OK) { sqlite3_bind_text(upd, 1, st.nbuf, -1, SQLITE_TRANSIENT); sqlite3_bind_int(upd, 2, st.mode); sqlite3_bind_double(upd, 3, st.pa); sqlite3_bind_double(upd, 4, st.pb); sqlite3_bind_int64(upd, 5, tid); sqlite3_step(upd); sqlite3_finalize(upd); } }); }
    ImGui::EndChild(); KeepSubPanelInsideAndTop(p_pos, p_sz, is_active); ImGui::End();
}
} // namespace
bool ClassifyFieldShared(const std::string& f, const std::string& t) noexcept { (void)f; return t != "unique"; }
std::vector<ComponentSchemaDef> LoadComponentSchemas(core::Database&, char) { return {}; }
void DrawVisualComponentPanelImpl(core::Database&, WorldViewportInstance&, bool);
void DrawAudioComponentPanelImpl(core::Database&, WorldViewportInstance&, bool);
void DrawVisualComponentPanel(core::Database& db, WorldViewportInstance& vp, bool is_active) { if (vp.show_visual_comp_panel) DrawVisualComponentPanelImpl(db, vp, is_active); }
void DrawAudioComponentPanel(core::Database& db, WorldViewportInstance& vp, bool is_active) { if (vp.show_audio_comp_panel) DrawAudioComponentPanelImpl(db, vp, is_active); }
}