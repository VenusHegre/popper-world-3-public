#include "ui/PanelClamp.h"
#include <SDL3/SDL.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <imgui_internal.h>
#include <sqlite3.h>
#include <string>
#include <unordered_map>

namespace ui {
namespace {
struct PanelRect { float rx = 0.0f, ry = 0.0f, w = 0.0f, h = 0.0f; bool valid = false; };
std::string GetDbPath() {
    static std::string cached = []() {
        char* pref = SDL_GetPrefPath("PopperWorld", "WorldSandbox");
        std::string path = pref ? (std::string(pref) + "client_knowledge_graph.db") : "client_knowledge_graph.db";
        if (pref) SDL_free(pref);
        return path;
    }();
    return cached;
}
std::unordered_map<std::string, PanelRect>& GetStore() {
    static std::unordered_map<std::string, PanelRect> store;
    static bool loaded = false;
    if (!loaded) {
        loaded = true;
        sqlite3* db = nullptr;
        if (sqlite3_open_v2(GetDbPath().c_str(), &db, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, nullptr) == SQLITE_OK) {
            sqlite3_exec(db, "CREATE TABLE IF NOT EXISTS subpanel_rects (key TEXT PRIMARY KEY, rx REAL, ry REAL, w REAL, h REAL);", nullptr, nullptr, nullptr);
            sqlite3_stmt* st = nullptr;
            if (sqlite3_prepare_v2(db, "SELECT key,rx,ry,w,h FROM subpanel_rects;", -1, &st, nullptr) == SQLITE_OK) {
                while (sqlite3_step(st) == SQLITE_ROW) {
                    const auto* k = sqlite3_column_text(st, 0);
                    if (k) store[(const char*)k] = { (float)sqlite3_column_double(st,1), (float)sqlite3_column_double(st,2), (float)sqlite3_column_double(st,3), (float)sqlite3_column_double(st,4), true };
                } sqlite3_finalize(st);
            } sqlite3_close(db);
        }
    }
    return store;
}
std::string CleanKey(const char* name) { std::string s = name ? name : ""; auto p = s.find("##"); return (p != std::string::npos) ? s.substr(0, p) : s; }
} // namespace

void ClampSubPanelInParent(const ImVec2& parent_pos, const ImVec2& parent_size, float default_w, float default_h) {
    const float max_w = std::max(180.0f, parent_size.x - 16.0f), max_h = std::max(120.0f, parent_size.y - 36.0f);
    ImGui::SetNextWindowSizeConstraints(ImVec2(160.0f, 90.0f), ImVec2(max_w, max_h));
    const float w = std::min(default_w, max_w), h = std::min(default_h, max_h);
    ImGui::SetNextWindowSize(ImVec2(w, h), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(ImVec2(parent_pos.x + std::max(8.0f, (parent_size.x - w) * 0.5f), parent_pos.y + std::max(28.0f, (parent_size.y - h) * 0.5f)), ImGuiCond_FirstUseEver);
}

void KeepSubPanelInsideAndTop(const ImVec2& parent_pos, const ImVec2& parent_size, bool) {
    static std::unordered_map<ImGuiID, ImVec2> last_parents;
    static std::unordered_map<ImGuiID, int> restore_frames;
    ImGuiContext& g = *GImGui; ImGuiWindow* cur_win = ImGui::GetCurrentWindow();
    if (!cur_win) return;
    const ImGuiID id = cur_win->ID; const std::string key = CleanKey(cur_win->Name);
    auto& store = GetStore();
    const bool ready_layout = (ImGui::GetFrameCount() >= 45 && parent_size.x > 400.0f && parent_size.y > 300.0f);
    if (!ready_layout) { last_parents[id] = parent_pos; return; }

    if (restore_frames[id] < 2) {
        ++restore_frames[id]; last_parents[id] = parent_pos;
        if (auto sit = store.find(key); sit != store.end() && sit->second.valid) {
            const float rw = std::clamp(sit->second.w, 160.0f, std::max(160.0f, parent_size.x - 12.0f));
            const float rh = std::clamp(sit->second.h, 90.0f, std::max(90.0f, parent_size.y - 32.0f));
            const float rx = std::clamp(parent_pos.x + sit->second.rx, parent_pos.x + 4.0f, std::max(parent_pos.x + 4.0f, parent_pos.x + parent_size.x - rw - 4.0f));
            const float ry = std::clamp(parent_pos.y + sit->second.ry, parent_pos.y + 24.0f, std::max(parent_pos.y + 24.0f, parent_pos.y + parent_size.y - rh - 4.0f));
            ImGui::SetWindowSize(ImVec2(rw, rh), ImGuiCond_Always);
            ImGui::SetWindowPos(ImVec2(rx, ry), ImGuiCond_Always);
            return;
        }
    }
    ImVec2 delta(0.0f, 0.0f);
    if (auto it = last_parents.find(id); it != last_parents.end()) { delta.x = parent_pos.x - it->second.x; delta.y = parent_pos.y - it->second.y; }
    last_parents[id] = parent_pos;
    ImVec2 p(cur_win->Pos.x + delta.x, cur_win->Pos.y + delta.y); const ImVec2 s = cur_win->Size;
    const float cx = std::clamp(p.x, parent_pos.x + 4.0f, std::max(parent_pos.x + 4.0f, parent_pos.x + parent_size.x - s.x - 4.0f));
    const float cy = std::clamp(p.y, parent_pos.y + 24.0f, std::max(parent_pos.y + 24.0f, parent_pos.y + parent_size.y - s.y - 4.0f));
    if (std::abs(cx - cur_win->Pos.x) > 0.1f || std::abs(cy - cur_win->Pos.y) > 0.1f) ImGui::SetWindowPos(ImVec2(cx, cy), ImGuiCond_Always);

    const float rel_x = cx - parent_pos.x, rel_y = cy - parent_pos.y;
    auto& rec = store[key];
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Left) && (!rec.valid || std::abs(rec.rx - rel_x) > 1.5f || std::abs(rec.ry - rel_y) > 1.5f || std::abs(rec.w - s.x) > 1.5f || std::abs(rec.h - s.y) > 1.5f)) {
        rec = { rel_x, rel_y, s.x, s.y, true };
        sqlite3* db = nullptr;
        if (sqlite3_open_v2(GetDbPath().c_str(), &db, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE, nullptr) == SQLITE_OK) {
            sqlite3_stmt* up = nullptr;
            if (sqlite3_prepare_v2(db, "INSERT OR REPLACE INTO subpanel_rects (key,rx,ry,w,h) VALUES (?,?,?,?,?);", -1, &up, nullptr) == SQLITE_OK) {
                sqlite3_bind_text(up, 1, key.c_str(), -1, SQLITE_TRANSIENT); sqlite3_bind_double(up, 2, rel_x); sqlite3_bind_double(up, 3, rel_y); sqlite3_bind_double(up, 4, s.x); sqlite3_bind_double(up, 5, s.y);
                sqlite3_step(up); sqlite3_finalize(up);
            } sqlite3_close(db);
        }
    }
    ImGuiWindow* parent_win = cur_win->ParentWindowInBeginStack;
    if (parent_win && parent_win != cur_win) {
        int idx_p = -1, idx_c = -1;
        for (int i = 0; i < g.Windows.Size; ++i) { if (g.Windows[i] == parent_win) idx_p = i; if (g.Windows[i] == cur_win) idx_c = i; }
        if (idx_p > idx_c && idx_c >= 0) ImGui::BringWindowToDisplayFront(cur_win);
    }
}
} // namespace ui