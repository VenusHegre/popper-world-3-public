#include "ui/ComponentSchemaPanel.h"
#include "ui/MotionBlueprint.h"
#include "ui/PanelClamp.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <imgui.h>
#include <sqlite3.h>

namespace ui {
namespace {
void EnsureMotionSchema(sqlite3* c) {
    if (!c) return;
    sqlite3_exec(c, "CREATE TABLE IF NOT EXISTS motion_presets (id INTEGER PRIMARY KEY AUTOINCREMENT, name TEXT NOT NULL, period_or_freq REAL DEFAULT 1.0, phase_offset REAL DEFAULT 0.0, ease_curve INTEGER DEFAULT 0, motion_category INTEGER DEFAULT 0, rig_action INTEGER DEFAULT 0, angle_start_deg REAL DEFAULT -35.0, angle_end_deg REAL DEFAULT 45.0, stride_or_ik_weight REAL DEFAULT 1.0, deform_mode INTEGER DEFAULT 1, deform_amp REAL DEFAULT 0.15, cloth_stiffness REAL DEFAULT 0.5, dynamics_mode INTEGER DEFAULT 0, semi_major_axis_m REAL DEFAULT 149597870700.0, eccentricity REAL DEFAULT 0.0167, inclination_deg REAL DEFAULT 0.0);", nullptr, nullptr, nullptr);
}
void BindMotion(sqlite3_stmt* s, int i, const MotionBlueprintDef& m) {
    sqlite3_bind_text(s, i, m.name.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_double(s, i+1, m.period_or_freq); sqlite3_bind_double(s, i+2, m.phase_offset);
    sqlite3_bind_int(s, i+3, m.ease_curve); sqlite3_bind_int(s, i+4, m.motion_category);
    sqlite3_bind_int(s, i+5, m.rig_action); sqlite3_bind_double(s, i+6, m.angle_start_deg);
    sqlite3_bind_double(s, i+7, m.angle_end_deg); sqlite3_bind_double(s, i+8, m.stride_or_ik_weight);
    sqlite3_bind_int(s, i+9, m.deform_mode); sqlite3_bind_double(s, i+10, m.deform_amp);
    sqlite3_bind_double(s, i+11, m.cloth_stiffness); sqlite3_bind_int(s, i+12, m.dynamics_mode);
    sqlite3_bind_double(s, i+13, m.semi_major_axis_m); sqlite3_bind_double(s, i+14, m.eccentricity);
    sqlite3_bind_double(s, i+15, m.inclination_deg);
}
} // namespace

void DrawMotionComponentPanel(core::Database& db, WorldViewportInstance& vp, bool is_active) {
    if (!vp.show_motion_comp_panel) return;
    const ImVec2 p_pos = ImGui::GetWindowPos(), p_sz = ImGui::GetWindowSize();
    ClampSubPanelInParent(p_pos, p_sz, 680.0f, 520.0f);
    if (!ImGui::Begin(("動態組件 (M)##MotionM_" + std::to_string(vp.viewport_id)).c_str(), &vp.show_motion_comp_panel)) {
        KeepSubPanelInsideAndTop(p_pos, p_sz, is_active); ImGui::End(); return;
    }
    if (db.IsOpen()) db.WithConnection([](sqlite3* c) { EnsureMotionSchema(c); });
    static std::vector<MotionBlueprintDef> items; static int sel = 0; static MotionBlueprintDef cur{}; static char nbuf[64] = "標準揮砍動態";
    items.clear();
    if (db.IsOpen()) db.WithConnection([&](sqlite3* cx) {
        sqlite3_stmt* st = nullptr;
        if (cx && sqlite3_prepare_v2(cx, "SELECT id,name,period_or_freq,phase_offset,ease_curve,motion_category,rig_action,angle_start_deg,angle_end_deg,stride_or_ik_weight,deform_mode,deform_amp,cloth_stiffness,dynamics_mode,semi_major_axis_m,eccentricity,inclination_deg FROM motion_presets ORDER BY id ASC;", -1, &st, nullptr) == SQLITE_OK) {
            while (sqlite3_step(st) == SQLITE_ROW) {
                const auto* nm = sqlite3_column_text(st, 1);
                items.push_back({ sqlite3_column_int64(st, 0), nm ? (const char*)nm : "", (float)sqlite3_column_double(st, 2), (float)sqlite3_column_double(st, 3), sqlite3_column_int(st, 4), sqlite3_column_int(st, 5), sqlite3_column_int(st, 6), (float)sqlite3_column_double(st, 7), (float)sqlite3_column_double(st, 8), (float)sqlite3_column_double(st, 9), sqlite3_column_int(st, 10), (float)sqlite3_column_double(st, 11), (float)sqlite3_column_double(st, 12), sqlite3_column_int(st, 13), sqlite3_column_double(st, 14), (float)sqlite3_column_double(st, 15), sqlite3_column_double(st, 16) });
            } sqlite3_finalize(st);
        }
    });
    if (!items.empty() && cur.id == 0) { sel = std::clamp(sel, 0, (int)items.size() - 1); cur = items[(size_t)sel]; std::snprintf(nbuf, sizeof(nbuf), "%s", cur.name.c_str()); }

    ImGui::BeginChild("##MotL", ImVec2(175.0f, 0.0f), true);
    ImGui::BeginChild("##MotLst", ImVec2(0.0f, std::max(50.0f, ImGui::GetContentRegionAvail().y - 34.0f)), false);
    for (int i = 0; i < (int)items.size(); ++i) {
        if (ImGui::Selectable(("#" + std::to_string(i + 1) + " " + items[(size_t)i].name + "##mi_" + std::to_string(items[(size_t)i].id)).c_str(), sel == i)) {
            sel = i; cur = items[(size_t)i]; std::snprintf(nbuf, sizeof(nbuf), "%s", cur.name.c_str());
        }
    }
    ImGui::EndChild();
    const float bw = (ImGui::GetContentRegionAvail().x - 4.0f) * 0.5f;
    if (ImGui::Button("新增##MAdd", ImVec2(bw, 26.0f)) && db.IsOpen()) {
        cur.name = nbuf[0] ? nbuf : "新動態藍圖";
        db.WithConnection([&](sqlite3* cx) { sqlite3_stmt* s = nullptr; if (cx && sqlite3_prepare_v2(cx, "INSERT INTO motion_presets (name,period_or_freq,phase_offset,ease_curve,motion_category,rig_action,angle_start_deg,angle_end_deg,stride_or_ik_weight,deform_mode,deform_amp,cloth_stiffness,dynamics_mode,semi_major_axis_m,eccentricity,inclination_deg) VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?);", -1, &s, nullptr) == SQLITE_OK) { BindMotion(s, 1, cur); sqlite3_step(s); sqlite3_finalize(s); cur.id = sqlite3_last_insert_rowid(cx); } });
        sel = (int)items.size();
    }
    ImGui::SameLine(0.0f, 4.0f);
    if (ImGui::Button("刪除##MDel", ImVec2(bw, 26.0f)) && !items.empty() && db.IsOpen()) {
        const int64_t did = items[(size_t)std::clamp(sel, 0, (int)items.size() - 1)].id;
        db.WithConnection([&](sqlite3* cx) { sqlite3_stmt* s = nullptr; if (cx && sqlite3_prepare_v2(cx, "DELETE FROM motion_presets WHERE id=?;", -1, &s, nullptr) == SQLITE_OK) { sqlite3_bind_int64(s, 1, did); sqlite3_step(s); sqlite3_finalize(s); } });
        cur.id = 0; sel = 0;
    }
    ImGui::EndChild(); ImGui::SameLine();

    ImGui::BeginChild("##MotR", ImVec2(0.0f, 0.0f), true, ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::InputText("名稱", nbuf, sizeof(nbuf)); cur.name = nbuf[0] ? nbuf : "新動態藍圖";
    DrawReflectedFields(&cur, GetMotionFieldDescs(cur.motion_category), "MotionPanel");
    if (ImGui::Button("儲存修改##MSave", ImVec2(-1.0f, 26.0f)) && !items.empty() && db.IsOpen()) {
        const int64_t tid = items[(size_t)std::clamp(sel, 0, (int)items.size() - 1)].id;
        db.WithConnection([&](sqlite3* cx) { sqlite3_stmt* s = nullptr; if (cx && sqlite3_prepare_v2(cx, "UPDATE motion_presets SET name=?,period_or_freq=?,phase_offset=?,ease_curve=?,motion_category=?,rig_action=?,angle_start_deg=?,angle_end_deg=?,stride_or_ik_weight=?,deform_mode=?,deform_amp=?,cloth_stiffness=?,dynamics_mode=?,semi_major_axis_m=?,eccentricity=?,inclination_deg=? WHERE id=?;", -1, &s, nullptr) == SQLITE_OK) { BindMotion(s, 1, cur); sqlite3_bind_int64(s, 17, tid); sqlite3_step(s); sqlite3_finalize(s); } });
    }
    const ImVec2 av = ImGui::GetContentRegionAvail();
    const float pw = std::max(80.0f, av.x), ph = std::max(88.0f, av.y - 2.0f);
    if (vp.renderer && vp.renderer->IsReady()) {
        const float t = static_cast<float>(ImGui::GetTime());
        const float u = std::fmod(t * cur.period_or_freq + cur.phase_offset, 1.0f);
        core::WorldSnapshot pv{}; core::ServerSceneObject obj{}; obj.entity_id = 1U; obj.color = { 0.35f, 0.85f, 0.98f, 1.0f };
        if (cur.motion_category == 0) obj.rotation = { 0.0f, cur.angle_start_deg + (cur.angle_end_deg - cur.angle_start_deg) * u, 0.0f };
        else if (cur.motion_category == 1) obj.deform_params = { cur.deform_amp, cur.period_or_freq, (float)cur.deform_mode, cur.phase_offset };
        else { float ang = u * 6.2831853f; obj.universe_pos = { std::cos(ang) * 0.8, std::sin(cur.inclination_deg * 0.01745) * std::sin(ang) * 0.8, std::sin(ang) * 0.8 }; }
        pv.objects.push_back(obj);
        vp.renderer->EnsureOffscreenTarget(vp.preview_target, std::max(64u, (uint32_t)pw), std::max(64u, (uint32_t)ph));
        vp.renderer->RenderToOffscreenTarget(vp.preview_target, pv, { 0.0, 1.35, -2.9 }, 0.0f, -24.0f, 45.0f, 0U, t);
    }
    if (vp.preview_target.color_texture) ImGui::Image(reinterpret_cast<ImTextureID>(vp.preview_target.color_texture), ImVec2(pw, ph));
    ImGui::EndChild(); KeepSubPanelInsideAndTop(p_pos, p_sz, is_active); ImGui::End();
}

} // namespace ui