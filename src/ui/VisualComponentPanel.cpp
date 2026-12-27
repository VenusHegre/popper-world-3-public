#include "ui/ComponentSchemaPanel.h"
#include "ui/VisualBlueprint.h"
#include "ui/PanelClamp.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <imgui.h>
#include <sqlite3.h>

namespace ui {
namespace {
void EnsureVisSchema(sqlite3* c) {
    if (!c) return;
    sqlite3_exec(c, "CREATE TABLE IF NOT EXISTS visual_presets (id INTEGER PRIMARY KEY AUTOINCREMENT, name TEXT NOT NULL, sides INTEGER NOT NULL DEFAULT 16, radius REAL NOT NULL DEFAULT 0.5, height REAL NOT NULL DEFAULT 0.5, r REAL, g REAL, b REAL, a REAL, shape_type INTEGER NOT NULL DEFAULT 0, ratio REAL NOT NULL DEFAULT 1.0, metallic REAL NOT NULL DEFAULT 0.45, roughness REAL NOT NULL DEFAULT 0.6, emissive REAL NOT NULL DEFAULT 0.0, pattern_type INTEGER NOT NULL DEFAULT 0, render_mode INTEGER NOT NULL DEFAULT 0, diffuse_tex_id INTEGER NOT NULL DEFAULT 0, rim_intensity REAL NOT NULL DEFAULT 0.15);", nullptr, nullptr, nullptr);
    sqlite3_exec(c, "ALTER TABLE visual_presets ADD COLUMN diffuse_tex_id INTEGER NOT NULL DEFAULT 0;", nullptr, nullptr, nullptr);
    sqlite3_exec(c, "ALTER TABLE visual_presets ADD COLUMN rim_intensity REAL NOT NULL DEFAULT 0.15;", nullptr, nullptr, nullptr);
}
void BindVis(sqlite3_stmt* s, int i, const VisualBlueprintDef& v) {
    const int sides = (v.base_mesh_id == 0 || v.base_mesh_id == 4) ? 4 : 24;
    sqlite3_bind_text(s, i, v.name.c_str(), -1, SQLITE_TRANSIENT); sqlite3_bind_int(s, i+1, v.base_mesh_id); sqlite3_bind_int(s, i+2, sides);
    sqlite3_bind_double(s, i+3, v.color[0]); sqlite3_bind_double(s, i+4, v.color[1]); sqlite3_bind_double(s, i+5, v.color[2]); sqlite3_bind_double(s, i+6, v.color[3]);
    sqlite3_bind_double(s, i+7, v.spec_intensity); sqlite3_bind_double(s, i+8, 1.0f - v.spec_sharpness); sqlite3_bind_double(s, i+9, v.emissive);
    sqlite3_bind_int(s, i+10, v.pattern_type); sqlite3_bind_int(s, i+11, v.diffuse_tex_id); sqlite3_bind_double(s, i+12, v.rim_intensity);
}
} // namespace
uint32_t g_vis_asset_ver = 1U;
uint32_t GetVisualPresetsAssetVersion() noexcept { return g_vis_asset_ver; }

void DrawVisualComponentPanelImpl(core::Database& db, WorldViewportInstance& vp, bool is_active) {
    const ImVec2 p_pos = ImGui::GetWindowPos(), p_sz = ImGui::GetWindowSize();
    ClampSubPanelInParent(p_pos, p_sz, 640.0f, 510.0f);
    if (!ImGui::Begin(("圖形組件 (V)##VisualV_" + std::to_string(vp.viewport_id)).c_str(), &vp.show_visual_comp_panel)) {
        KeepSubPanelInsideAndTop(p_pos, p_sz, is_active); ImGui::End(); return;
    }
    if (db.IsOpen()) db.WithConnection([](sqlite3* c) { EnsureVisSchema(c); });
    static std::vector<VisualBlueprintDef> items; static int sel = 0; static VisualBlueprintDef cur{}; static char nbuf[64] = "標準材質藍圖";
    items.clear();
    if (db.IsOpen()) db.WithConnection([&](sqlite3* cx) {
        sqlite3_stmt* st = nullptr;
        if (cx && sqlite3_prepare_v2(cx, "SELECT id,name,shape_type,COALESCE(diffuse_tex_id,0),r,g,b,a,COALESCE(metallic,0.45),COALESCE(roughness,0.6),COALESCE(rim_intensity,0.15),COALESCE(emissive,0.0),COALESCE(pattern_type,0) FROM visual_presets ORDER BY id ASC;", -1, &st, nullptr) == SQLITE_OK) {
            while (sqlite3_step(st) == SQLITE_ROW) {
                const auto* nm = sqlite3_column_text(st, 1);
                items.push_back({ sqlite3_column_int64(st, 0), nm ? (const char*)nm : "", std::clamp(sqlite3_column_int(st, 2), 0, 4), sqlite3_column_int(st, 3), { (float)sqlite3_column_double(st, 4), (float)sqlite3_column_double(st, 5), (float)sqlite3_column_double(st, 6), (float)sqlite3_column_double(st, 7) }, (float)sqlite3_column_double(st, 8), 1.0f - (float)sqlite3_column_double(st, 9), (float)sqlite3_column_double(st, 10), (float)sqlite3_column_double(st, 11), std::clamp(sqlite3_column_int(st, 12), 0, 3) });
            } sqlite3_finalize(st);
        }
    });
    if (!items.empty() && cur.id == 0) { sel = std::clamp(sel, 0, (int)items.size() - 1); cur = items[(size_t)sel]; std::snprintf(nbuf, sizeof(nbuf), "%s", cur.name.c_str()); }

    ImGui::BeginChild("##VisL", ImVec2(175.0f, 0.0f), true);
    ImGui::BeginChild("##VisLst", ImVec2(0.0f, std::max(50.0f, ImGui::GetContentRegionAvail().y - 34.0f)), false);
    for (int i = 0; i < (int)items.size(); ++i) {
        if (ImGui::Selectable(("#" + std::to_string(i + 1) + " " + items[(size_t)i].name + "##vi_" + std::to_string(items[(size_t)i].id)).c_str(), sel == i)) {
            sel = i; cur = items[(size_t)i]; std::snprintf(nbuf, sizeof(nbuf), "%s", cur.name.c_str());
        }
    }
    ImGui::EndChild();
    const float bw = (ImGui::GetContentRegionAvail().x - 4.0f) * 0.5f;
    if (ImGui::Button("新增##VAdd", ImVec2(bw, 26.0f)) && db.IsOpen()) {
        cur.name = nbuf[0] ? nbuf : "新圖形藍圖";
        db.WithConnection([&](sqlite3* cx) { sqlite3_stmt* s = nullptr; if (cx && sqlite3_prepare_v2(cx, "INSERT INTO visual_presets (name,shape_type,sides,radius,height,r,g,b,a,metallic,roughness,emissive,pattern_type,diffuse_tex_id,rim_intensity) VALUES (?,?,?,0.5,0.5,?,?,?,?,?,?,?,?,?,?);", -1, &s, nullptr) == SQLITE_OK) { BindVis(s, 1, cur); sqlite3_step(s); sqlite3_finalize(s); cur.id = sqlite3_last_insert_rowid(cx); } });
        sel = (int)items.size(); ++g_vis_asset_ver; vp.last_rendered_tick = UINT64_MAX;
    }
    ImGui::SameLine(0.0f, 4.0f);
    if (ImGui::Button("刪除##VDel", ImVec2(bw, 26.0f)) && !items.empty() && db.IsOpen()) {
        const int64_t did = items[(size_t)std::clamp(sel, 0, (int)items.size() - 1)].id;
        db.WithConnection([&](sqlite3* cx) { sqlite3_stmt* s = nullptr; if (cx && sqlite3_prepare_v2(cx, "DELETE FROM visual_presets WHERE id=?;", -1, &s, nullptr) == SQLITE_OK) { sqlite3_bind_int64(s, 1, did); sqlite3_step(s); sqlite3_finalize(s); } });
        cur.id = 0; sel = 0; ++g_vis_asset_ver; vp.last_rendered_tick = UINT64_MAX;
    }
    ImGui::EndChild(); ImGui::SameLine();

    ImGui::BeginChild("##VisR", ImVec2(0.0f, 0.0f), true, ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::InputText("名稱", nbuf, sizeof(nbuf)); cur.name = nbuf[0] ? nbuf : "新圖形藍圖";
    DrawReflectedFields(&cur, GetVisualFieldDescs(), "VisualPanel");
    static float rot_y = 25.0f;
    if (ImGui::Button("儲存修改##VSave", ImVec2(-1.0f, 26.0f)) && !items.empty() && db.IsOpen()) {
        const int64_t tid = items[(size_t)std::clamp(sel, 0, (int)items.size() - 1)].id;
        db.WithConnection([&](sqlite3* cx) { sqlite3_stmt* s = nullptr; if (cx && sqlite3_prepare_v2(cx, "UPDATE visual_presets SET name=?,shape_type=?,sides=?,r=?,g=?,b=?,a=?,metallic=?,roughness=?,emissive=?,pattern_type=?,diffuse_tex_id=?,rim_intensity=? WHERE id=?;", -1, &s, nullptr) == SQLITE_OK) { BindVis(s, 1, cur); sqlite3_bind_int64(s, 14, tid); sqlite3_step(s); sqlite3_finalize(s); } });
        ++g_vis_asset_ver; vp.last_rendered_tick = UINT64_MAX;
    }
    const ImVec2 av = ImGui::GetContentRegionAvail();
    const float pw = std::max(80.0f, av.x), ph = std::max(88.0f, av.y - 2.0f);
    if (vp.renderer && vp.renderer->IsReady()) {
        const int sides = (cur.base_mesh_id == 0 || cur.base_mesh_id == 4) ? 4 : 24;
        render::VisualPresetDef pdef{ true, cur.base_mesh_id, sides, 0.5f, 0.5f, 1.0f, cur.spec_intensity, 1.0f - cur.spec_sharpness, cur.emissive, cur.pattern_type, (cur.color[3] < 0.99f) ? 1 : 0, cur.color, cur.rim_intensity };
        vp.renderer->SetTransientPreviewPreset(pdef);
        core::WorldSnapshot pv{}; core::ServerSceneObject obj{}; obj.entity_id = 1U; obj.rotation = { 0.0f, rot_y, 0.0f }; obj.color = cur.color; obj.visual_preset_ids[0] = 11U; obj.visual_active_mask = 0x01U; pv.objects.push_back(obj);
        vp.renderer->EnsureOffscreenTarget(vp.visual_preview_target, std::max(64u, (uint32_t)pw), std::max(64u, (uint32_t)ph));
        vp.renderer->RenderToOffscreenTarget(vp.visual_preview_target, pv, { 0.0, 1.35, -2.9 }, 0.0f, -24.0f, 45.0f, 0U, static_cast<float>(ImGui::GetTime()));
        if (db.IsOpen()) vp.renderer->ReloadPresetsFromDb(db, ++g_vis_asset_ver);
    }
    if (vp.visual_preview_target.color_texture) {
        ImGui::InvisibleButton("##VisPrev", ImVec2(pw, ph));
        if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left)) rot_y = std::fmod(rot_y + ImGui::GetIO().MouseDelta.x * 0.65f, 360.0f);
        ImGui::GetWindowDrawList()->AddImage(reinterpret_cast<ImTextureID>(vp.visual_preview_target.color_texture), ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
    }
    ImGui::EndChild(); KeepSubPanelInsideAndTop(p_pos, p_sz, is_active); ImGui::End();
}
} // namespace ui