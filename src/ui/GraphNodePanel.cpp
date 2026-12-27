#include "ui/GraphEditor.h"
#include "ui/ClientContext.h"
#include "ui/PanelClamp.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <imgui.h>
#include <imgui_internal.h>
#include <sqlite3.h>

namespace ui {
    namespace {
        struct GNode { uint32_t entity_id = core::kInvalidEntityId; std::string name; int64_t tick = 0; float y = 40.0f, w = 148.0f, h = 64.0f; };
        struct GEdge { int64_t quad_id = 0; int from = -1, to = -1; std::string pred = "導致"; ImVec2 p0{ 120.0f, 140.0f }, p1{ 260.0f, 140.0f }; };

        float TimeToAxisX(int64_t tk, int64_t base_tk, float pan_x, float zoom) noexcept {
            const double diff = static_cast<double>(tk - base_tk);
            const double s = (diff >= 0.0) ? std::log2(1.0 + diff * 0.05) : -std::log2(1.0 - diff * 0.05);
            return 260.0f + pan_x + static_cast<float>(s * 65.0 * zoom);
        }

        constexpr int64_t kTimeAxisLimit = 1000000000000LL;
        int64_t AxisXToTime(float rel_x, int64_t base_tk, float pan_x, float zoom) noexcept {
            const double s = static_cast<double>(rel_x - 260.0f - pan_x) / (65.0 * static_cast<double>(zoom));
            const double diff = (s >= 0.0) ? ((std::exp2(std::min(s, 36.0)) - 1.0) / 0.05) : -((std::exp2(std::min(-s, 36.0)) - 1.0) / 0.05);
            return std::clamp(base_tk + static_cast<int64_t>(std::llround(diff)), -kTimeAxisLimit, kTimeAxisLimit);
        }

        std::string FormatNodeTarget(const GNode& n) {
            return (n.entity_id != core::kInvalidEntityId) ? ("#" + std::to_string(n.entity_id)) : n.name;
        }

        float DistToSegmentSq(ImVec2 p, ImVec2 a, ImVec2 b) noexcept {
            const float vx = b.x - a.x, vy = b.y - a.y, wx = p.x - a.x, wy = p.y - a.y;
            const float c1 = vx * wx + vy * wy;
            if (c1 <= 0.0f) return wx * wx + wy * wy;
            const float c2 = vx * vx + vy * vy;
            if (c2 <= c1) { const float dx = p.x - b.x, dy = p.y - b.y; return dx * dx + dy * dy; }
            const float t = c1 / c2, px = a.x + t * vx, py = a.y + t * vy;
            return (p.x - px) * (p.x - px) + (p.y - py) * (p.y - py);
        }

        ImVec2 ClipToRectEdge(const ImRect& r, ImVec2 towards) noexcept {
            const ImVec2 c = r.GetCenter();
            const float dx = towards.x - c.x, dy = towards.y - c.y;
            if (std::abs(dx) < 1e-3f && std::abs(dy) < 1e-3f) return c;
            const float hw = r.GetWidth() * 0.5f, hh = r.GetHeight() * 0.5f;
            const float tx = (std::abs(dx) > 1e-4f) ? (hw / std::abs(dx)) : 1e9f;
            const float ty = (std::abs(dy) > 1e-4f) ? (hh / std::abs(dy)) : 1e9f;
            const float t = std::min(tx, ty);
            return ImVec2(c.x + dx * t, c.y + dy * t);
        }
    } // namespace

    void DrawGraphNodePanelImpl(
        void*, bool* p_open, bool& dirty, bool&,
        std::vector<core::QuadRecord>& quads, core::Database& db,
        core::ICommandSink& sink, WorldViewportInstance& vp, bool is_active
    ) {
        const core::WorldSnapshot& snapshot = vp.cached_snapshot;
        InputRouterState& input_state = vp.input_state;
        if (p_open && !(*p_open)) return;
        const ImVec2 p_pos = ImGui::GetWindowPos(), p_sz = ImGui::GetWindowSize();
        ImGui::SetNextWindowSizeConstraints(ImVec2(480.0f, 300.0f), ImVec2(std::max(500.0f, p_sz.x - 40.0f), std::max(320.0f, p_sz.y - 40.0f))); ClampSubPanelInParent(p_pos, p_sz, 960.0f, 580.0f);
        if (!ImGui::Begin(("圖論##GraphNodeWindow_" + std::to_string(vp.viewport_id)).c_str(), p_open, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) { ImGui::End(); return; }

        static std::vector< GNode> nodes;
        static std::vector< GEdge> edges;
        static int sel_node = -1, sel_edge = -1, drag_mode = 0, drag_idx = -1, edit_node = -1, edit_edge = -1;
        float& axis_pan_x = vp.graph_pan_x; float& canvas_pan_y = vp.graph_pan_y; float& axis_zoom = vp.graph_zoom;
        static float drag_grab_dx = 0.0f, drag_grab_dy = 0.0f;
        static int64_t base_tick = 0LL; static uint64_t loaded_wkey = UINT64_MAX;
        static bool layout_dirty = false, drag_moved = false; static char ren_buf[64]{};
        const uint64_t cur_wkey = (static_cast< uint64_t>(vp.timeline_id) << 32) | static_cast< uint64_t>(vp.branch_id);
        auto find_node = [&](const std::string& nm) -> int {
            for (int i = 0; i < static_cast< int>(nodes.size()); ++i) if (nodes[static_cast< size_t>(i)].name == nm) return i;
            return -1;
        };
        if (loaded_wkey != cur_wkey && db.IsOpen()) {
            loaded_wkey = cur_wkey; base_tick = static_cast< int64_t>(snapshot.tick);
            nodes.clear(); edges.clear(); sel_node = -1; sel_edge = -1;
            db.WithConnection([&](sqlite3* conn) {
                if (!conn) return;
                sqlite3_exec(conn, "ALTER TABLE quads ADD COLUMN timeline_id INTEGER NOT NULL DEFAULT 0;", nullptr, nullptr, nullptr);
                sqlite3_exec(conn, "ALTER TABLE quads ADD COLUMN branch_id INTEGER NOT NULL DEFAULT 0;", nullptr, nullptr, nullptr);
                sqlite3_exec(conn, "CREATE TABLE IF NOT EXISTS graph_view_state_v2 (tid INTEGER NOT NULL, bid INTEGER NOT NULL, pan_x REAL, pan_y REAL, zoom REAL, PRIMARY KEY(tid, bid));", nullptr, nullptr, nullptr);
                sqlite3_exec(conn, "CREATE TABLE IF NOT EXISTS graph_node_layout_v2 (tid INTEGER NOT NULL, bid INTEGER NOT NULL, idx INTEGER NOT NULL, eid INTEGER, name TEXT, tick INTEGER, y REAL, w REAL, h REAL, PRIMARY KEY(tid, bid, idx));", nullptr, nullptr, nullptr);
                sqlite3_stmt* vst = nullptr;
                if (sqlite3_prepare_v2(conn, "SELECT pan_x, pan_y, zoom FROM graph_view_state_v2 WHERE tid=? AND bid=?;", -1, &vst, nullptr) == SQLITE_OK) {
                    sqlite3_bind_int64(vst, 1, vp.timeline_id); sqlite3_bind_int64(vst, 2, vp.branch_id);
                    if (sqlite3_step(vst) == SQLITE_ROW) { axis_pan_x = (float)sqlite3_column_double(vst, 0); canvas_pan_y = (float)sqlite3_column_double(vst, 1); axis_zoom = std::clamp((float)sqlite3_column_double(vst, 2), 0.25f, 4.0f); }
                    sqlite3_finalize(vst);
                }
                sqlite3_stmt* st = nullptr;
                if (sqlite3_prepare_v2(conn, "SELECT eid, name, tick, y, w, h FROM graph_node_layout_v2 WHERE tid=? AND bid=? ORDER BY idx ASC;", -1, &st, nullptr) == SQLITE_OK) {
                    sqlite3_bind_int64(st, 1, vp.timeline_id); sqlite3_bind_int64(st, 2, vp.branch_id);
                    while (sqlite3_step(st) == SQLITE_ROW) {
                        const char* nm = reinterpret_cast< const char*>(sqlite3_column_text(st, 1));
                        nodes.push_back({ (uint32_t)sqlite3_column_int64(st, 0), nm ? nm : "節點", sqlite3_column_int64(st, 2), (float)sqlite3_column_double(st, 3), (float)sqlite3_column_double(st, 4), (float)sqlite3_column_double(st, 5) });
                    }
                    sqlite3_finalize(st);
                }
                sqlite3_stmt* qst = nullptr;
                if (sqlite3_prepare_v2(conn, "SELECT id, subject, predicate, object, timestamp_tick FROM quads WHERE timeline_id=? AND branch_id=? ORDER BY id ASC;", -1, &qst, nullptr) == SQLITE_OK) {
                    sqlite3_bind_int64(qst, 1, vp.timeline_id); sqlite3_bind_int64(qst, 2, vp.branch_id);
                    while (sqlite3_step(qst) == SQLITE_ROW) {
                        const int64_t qid = sqlite3_column_int64(qst, 0);
                        const char* s = reinterpret_cast< const char*>(sqlite3_column_text(qst, 1));
                        const char* p_str = reinterpret_cast< const char*>(sqlite3_column_text(qst, 2));
                        const char* o = reinterpret_cast< const char*>(sqlite3_column_text(qst, 3));
                        const int64_t tk = sqlite3_column_int64(qst, 4);
                        const std::string sub = s ? s : "", pred = p_str ? p_str : "導致", obj = o ? o : "";
                        if (find_node(sub) < 0) nodes.push_back({ core::kInvalidEntityId, sub, tk, 28.0f + float(nodes.size() % 3) * 76.0f, 148.0f, 64.0f });
                        if (find_node(obj) < 0) nodes.push_back({ core::kInvalidEntityId, obj, tk + 32LL, 28.0f + float(nodes.size() % 3) * 76.0f, 148.0f, 64.0f });
                        edges.push_back({ qid, find_node(sub), find_node(obj), pred, { 0, 0 }, { 0, 0 } });
                    }
                    sqlite3_finalize(qst);
                }
            });
        }
        (void)quads;
        for (const auto& obj : snapshot.objects) {
            bool exists = false;
            for (auto& n : nodes) { if (n.entity_id == obj.entity_id) { n.name = "#" + std::to_string(obj.entity_id) + " " + obj.name; exists = true; break; } }
            if (!exists) nodes.push_back({ obj.entity_id, "#" + std::to_string(obj.entity_id) + " " + obj.name, base_tick, 28.0f + float(nodes.size() % 3) * 76.0f, 148.0f, 64.0f });
        }

        ImGui::BeginChild("##GraphLeftTools", ImVec2(104.0f, 0.0f), true);
        const float bw = ImGui::GetContentRegionAvail().x;
        ImDrawList* ldl = ImGui::GetWindowDrawList();
        const ImVec2 pn = ImGui::GetCursorScreenPos();
        static float last_canvas_w = 560.0f, last_canvas_h = 300.0f;
        if (ImGui::InvisibleButton("##BtnAddNode", ImVec2(bw, 66.0f))) {
            const std::string nm = "節點" + std::to_string(nodes.size() + 1);
            const int64_t center_tk = AxisXToTime(last_canvas_w * 0.5f, base_tick, axis_pan_x, axis_zoom);
            const uint32_t def_eid = snapshot.objects.empty() ? core::kInvalidEntityId : snapshot.objects.front().entity_id; const std::string def_nm = snapshot.objects.empty() ? nm : ("#" + std::to_string(def_eid) + " " + snapshot.objects.front().name); nodes.push_back({ def_eid, def_nm, center_tk, (last_canvas_h * 0.45f - canvas_pan_y) / axis_zoom + float(nodes.size() % 3) * 24.0f, 148.0f, 64.0f });
            sel_node = static_cast<int>(nodes.size()) - 1; sel_edge = -1;
            layout_dirty = true; input_state.PushLog("[圖論] 新增節點於畫面中央: " + nm);
        }
        ldl->AddRectFilled(pn, ImVec2(pn.x + bw, pn.y + 66.0f), ImGui::IsItemHovered() ? IM_COL32(60, 95, 140, 120) : IM_COL32(30, 38, 50, 90), 6.0f);
        ldl->AddRect(ImVec2(pn.x + bw * 0.5f - 18.0f, pn.y + 8.0f), ImVec2(pn.x + bw * 0.5f + 18.0f, pn.y + 36.0f), IM_COL32(235, 242, 255, 240), 7.0f, 0, 2.0f);
        ldl->AddText(ImVec2(pn.x + (bw - ImGui::CalcTextSize("新增節點").x) * 0.5f, pn.y + 42.0f), IM_COL32(235, 242, 255, 255), "新增節點");

        ImGui::Dummy(ImVec2(0.0f, 6.0f));
        const ImVec2 pe = ImGui::GetCursorScreenPos();
        if (ImGui::InvisibleButton("##BtnAddEdge", ImVec2(bw, 64.0f))) {
            edges.push_back({ 0, -1, -1, "導致", ImVec2((160.0f - axis_pan_x) / axis_zoom, (140.0f - canvas_pan_y) / axis_zoom), ImVec2((310.0f - axis_pan_x) / axis_zoom, (140.0f - canvas_pan_y) / axis_zoom) });
            sel_edge = static_cast<int>(edges.size()) - 1; sel_node = -1;
        }
        ldl->AddRectFilled(pe, ImVec2(pe.x + bw, pe.y + 64.0f), ImGui::IsItemHovered() ? IM_COL32(60, 95, 140, 120) : IM_COL32(30, 38, 50, 90), 6.0f);
        const float ay = pe.y + 20.0f, ax0 = pe.x + 16.0f, ax1 = pe.x + bw - 16.0f;
        ldl->AddLine(ImVec2(ax0, ay), ImVec2(ax1, ay), IM_COL32(235, 242, 255, 240), 2.0f);
        ldl->AddLine(ImVec2(ax1 - 7.0f, ay - 5.0f), ImVec2(ax1, ay), IM_COL32(235, 242, 255, 240), 2.0f);
        ldl->AddLine(ImVec2(ax1 - 7.0f, ay + 5.0f), ImVec2(ax1, ay), IM_COL32(235, 242, 255, 240), 2.0f);
        ldl->AddText(ImVec2(pe.x + (bw - ImGui::CalcTextSize("新增邊").x) * 0.5f, pe.y + 38.0f), IM_COL32(235, 242, 255, 255), "新增邊");

        const float rem_h = ImGui::GetContentRegionAvail().y - 34.0f;
        if (rem_h > 0.0f) ImGui::Dummy(ImVec2(0.0f, rem_h));
        if (ImGui::Button("刪除選中", ImVec2(-1.0f, 28.0f))) {
            if (sel_edge >= 0 && sel_edge < static_cast<int>(edges.size())) {
                const int64_t qid = edges[static_cast<size_t>(sel_edge)].quad_id;
                if (qid > 0 && db.DeleteQuad(qid)) dirty = true;
                edges.erase(edges.begin() + sel_edge); sel_edge = -1;
            } else if (sel_node >= 0 && sel_node < static_cast<int>(nodes.size())) {
                const std::string nm = nodes[static_cast<size_t>(sel_node)].name;
                for (const auto& q : quads) if (q.subject == nm || q.object == nm) db.DeleteQuad(q.id);
                edges.erase(std::remove_if(edges.begin(), edges.end(), [&](const GEdge& e) { return e.from == sel_node || e.to == sel_node; }), edges.end());
                for (auto& e : edges) { if (e.from > sel_node) --e.from; if (e.to > sel_node) --e.to; }
                nodes.erase(nodes.begin() + sel_node); sel_node = -1; dirty = true; layout_dirty = true;
            }
        }
        ImGui::EndChild();
        ImGui::SameLine();
        ImGui::BeginChild("##GraphRightArea", ImVec2(0.0f, 0.0f), false, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
        const ImVec2 c0 = ImGui::GetCursorScreenPos(), csz = ImGui::GetContentRegionAvail();
                const float axis_h = 44.0f, canvas_h = std::max(120.0f, csz.y - axis_h); last_canvas_w = csz.x; last_canvas_h = canvas_h;
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddRectFilled(c0, ImVec2(c0.x + csz.x, c0.y + canvas_h), IM_COL32(16, 20, 28, 220), 4.0f);
        dl->PushClipRect(c0, ImVec2(c0.x + csz.x, c0.y + canvas_h), true);
        ImGui::SetCursorScreenPos(c0); ImGui::SetNextItemAllowOverlap(); ImGui::InvisibleButton("##CanvasBgCatch", ImVec2(csz.x, canvas_h)); if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) { axis_zoom = 1.0f; axis_pan_x = 0.0f; canvas_pan_y = 0.0f; }
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) { if (drag_idx >= 0 || drag_moved) layout_dirty = true; drag_moved = false; drag_mode = 0; drag_idx = -1; }

        const ImVec2 mp = ImGui::GetMousePos();
        const bool in_canvas = (mp.x >= c0.x && mp.x <= c0.x + csz.x && mp.y >= c0.y && mp.y <= c0.y + canvas_h);
        if (in_canvas && ImGui::GetIO().MouseWheel != 0.0f && !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId)) {
            const float old_z = axis_zoom;
            axis_zoom = std::clamp(axis_zoom * (ImGui::GetIO().MouseWheel > 0.0f ? 1.15f : 0.87f), 0.25f, 4.0f);
            const float mx_rel = mp.x - c0.x;
            axis_pan_x = mx_rel - (mx_rel - axis_pan_x) * (axis_zoom / old_z);
            const float my_rel = mp.y - c0.y;
            canvas_pan_y = my_rel - (my_rel - canvas_pan_y) * (axis_zoom / old_z);
        }
        const float kEdgeMargin = 85.0f;
        const float lim_left_w = TimeToAxisX(-kTimeAxisLimit, base_tick, 0.0f, axis_zoom);
        const float lim_right_w = TimeToAxisX(kTimeAxisLimit, base_tick, 0.0f, axis_zoom);
        const float pan_min = std::min(0.0f, (csz.x - kEdgeMargin) - lim_right_w);
        const float pan_max = std::max(0.0f, kEdgeMargin - lim_left_w);
        if (in_canvas && (ImGui::IsMouseDragging(ImGuiMouseButton_Middle) || ImGui::IsMouseDragging(ImGuiMouseButton_Right))) { drag_moved = true;
            axis_pan_x += ImGui::GetIO().MouseDelta.x;
            canvas_pan_y += ImGui::GetIO().MouseDelta.y;
        }
        axis_pan_x = std::clamp(axis_pan_x, pan_min, pan_max);

        auto node_rect = [&](int i) -> ImRect {
            const auto& n = nodes[static_cast<size_t>(i)];
            const float w = n.w * axis_zoom, h = n.h * axis_zoom;
            const float x = c0.x + TimeToAxisX(n.tick, base_tick, axis_pan_x, axis_zoom) - w * 0.5f;
            const float y = c0.y + canvas_pan_y + n.y * axis_zoom;
            return ImRect(x, y, x + w, y + h);
        };
        auto find_node_at = [&](ImVec2 pt) -> int {
            for (int i = static_cast<int>(nodes.size()) - 1; i >= 0; --i) if (node_rect(i).Contains(pt)) return i;
            return -1;
        };
        auto get_edge_pts = [&](const GEdge& e, ImVec2& out_a, ImVec2& out_b) {
            const bool hf = (e.from >= 0 && e.from < static_cast<int>(nodes.size()));
            const bool ht = (e.to >= 0 && e.to < static_cast<int>(nodes.size()));
            ImVec2 ca = hf ? node_rect(e.from).GetCenter() : ImVec2(c0.x + axis_pan_x + e.p0.x * axis_zoom, c0.y + canvas_pan_y + e.p0.y * axis_zoom);
            ImVec2 cb = ht ? node_rect(e.to).GetCenter() : ImVec2(c0.x + axis_pan_x + e.p1.x * axis_zoom, c0.y + canvas_pan_y + e.p1.y * axis_zoom);
            out_a = hf ? ClipToRectEdge(node_rect(e.from), cb) : ca;
            out_b = ht ? ClipToRectEdge(node_rect(e.to), ca) : cb;
        };

        if (in_canvas && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId)) {
            bool hit_edge = false;
            for (int i = static_cast<int>(edges.size()) - 1; i >= 0; --i) {
                ImVec2 a, b; get_edge_pts(edges[static_cast<size_t>(i)], a, b);
                if ((mp.x - a.x)*(mp.x - a.x) + (mp.y - a.y)*(mp.y - a.y) <= 100.0f) { drag_mode = 3; drag_idx = i; sel_edge = i; sel_node = -1; hit_edge = true; break; }
                if ((mp.x - b.x)*(mp.x - b.x) + (mp.y - b.y)*(mp.y - b.y) <= 100.0f) { drag_mode = 4; drag_idx = i; sel_edge = i; sel_node = -1; hit_edge = true; break; }
                if (DistToSegmentSq(mp, a, b) <= 64.0f) { sel_edge = i; sel_node = -1; hit_edge = true; break; }
            }
            if (!hit_edge) { const int hn = find_node_at(mp); if (hn >= 0) { sel_node = hn; sel_edge = -1; } }
        }

        for (int i = 0; i < static_cast<int>(nodes.size()); ++i) {
            auto& n = nodes[static_cast<size_t>(i)];
            ImRect r = node_rect(i);
            ImGui::SetCursorScreenPos(ImVec2(r.Max.x - 14.0f, r.Max.y - 14.0f));
            ImGui::InvisibleButton(("##NRes_" + std::to_string(i)).c_str(), ImVec2(14.0f, 14.0f));
            if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNWSE);
            if (ImGui::IsItemActivated() && drag_mode == 0) { drag_mode = 2; drag_idx = i; sel_node = i; sel_edge = -1; }

            ImGui::SetCursorScreenPos(r.Min);
            ImGui::InvisibleButton(("##NBox_" + std::to_string(i)).c_str(), ImVec2(n.w, n.h));
            if (ImGui::IsItemActivated() && drag_mode == 0) {
                drag_mode = 1; drag_idx = i; sel_node = i; sel_edge = -1;
                drag_grab_dx = mp.x - r.GetCenter().x; drag_grab_dy = mp.y - r.Min.y;
            }
            if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) { edit_node = i; std::snprintf(ren_buf, sizeof(ren_buf), "%s", n.name.c_str()); }

            if (drag_idx == i) {
                if (drag_mode == 2) {
                    const ImVec2 d = ImGui::GetIO().MouseDelta;
                    n.w = std::clamp(n.w + d.x, 96.0f, 360.0f); n.h = std::clamp(n.h + d.y, 48.0f, 220.0f);
                } else if (drag_mode == 1) {
                    n.y = ((mp.y - drag_grab_dy) - c0.y - canvas_pan_y) / axis_zoom;
                    const float hw = n.w * axis_zoom * 0.5f;
                    const float clamped_cx = std::clamp((mp.x - drag_grab_dx) - c0.x, hw + 6.0f, std::max(hw + 6.0f, csz.x - hw - 6.0f));
                    n.tick = AxisXToTime(clamped_cx, base_tick, axis_pan_x, axis_zoom);
                }
            }
            r = node_rect(i);
            dl->AddRectFilled(r.Min, r.Max, (sel_node == i) ? IM_COL32(45, 85, 135, 235) : IM_COL32(28, 36, 48, 230), 6.0f);
            dl->AddRect(r.Min, r.Max, (sel_node == i) ? IM_COL32(110, 210, 255, 255) : IM_COL32(120, 145, 180, 210), 6.0f, 0, (sel_node == i) ? 2.0f : 1.2f);
            dl->AddTriangleFilled(r.Max, ImVec2(r.Max.x - 10.0f, r.Max.y), ImVec2(r.Max.x, r.Max.y - 10.0f), IM_COL32(150, 210, 255, 220));
            ImGui::SetCursorScreenPos(ImVec2(r.Min.x + 6.0f, r.Min.y + 4.0f));
            if (edit_node == i) { ImGui::SetNextItemWidth(std::max(24.0f, r.GetWidth() - 12.0f)); if (ImGui::InputText(("##NRen_" + std::to_string(i)).c_str(), ren_buf, sizeof(ren_buf), ImGuiInputTextFlags_EnterReturnsTrue)) { if (ren_buf[0] != '\0') { n.name = ren_buf; layout_dirty = true; } edit_node = -1; } }
            else { ImGui::TextUnformatted(n.name.c_str()); }
            ImGui::SetCursorScreenPos(ImVec2(r.Min.x + 6.0f, r.Min.y + 26.0f)); ImGui::SetNextItemWidth(std::max(24.0f, r.GetWidth() - 12.0f));
            int tk_i = static_cast<int>(n.tick);
            if (ImGui::InputInt(("##NTk_" + std::to_string(i)).c_str(), &tk_i, 0, 0, ImGuiInputTextFlags_EnterReturnsTrue)) {
                n.tick = static_cast<int64_t>(tk_i); layout_dirty = true;
                const float raw_x = TimeToAxisX(n.tick, base_tick, 0.0f, axis_zoom);
                axis_pan_x = std::clamp(csz.x * 0.5f - raw_x, -1200.0f, 1200.0f);
            }
        }
        const char* rel_opts[] = { "導致", "觸發", "ORBITS", "ALLY_OF", "ANCHORED_TO", "SET_COLOR", "SET_SCALE" };
        for (int i = 0; i < static_cast<int>(edges.size()); ++i) {
            auto& e = edges[static_cast<size_t>(i)];
            ImVec2 pre_a, pre_b; get_edge_pts(e, pre_a, pre_b);
            ImGui::SetCursorScreenPos(ImVec2(pre_a.x - 9.0f, pre_a.y - 9.0f));
            ImGui::InvisibleButton(("##EFrom_" + std::to_string(i)).c_str(), ImVec2(18.0f, 18.0f));
            if (ImGui::IsItemActivated()) { drag_mode = 3; drag_idx = i; sel_edge = i; sel_node = -1; }
            ImGui::SetCursorScreenPos(ImVec2(pre_b.x - 9.0f, pre_b.y - 9.0f));
            ImGui::InvisibleButton(("##ETo_" + std::to_string(i)).c_str(), ImVec2(18.0f, 18.0f));
            if (ImGui::IsItemActivated()) { drag_mode = 4; drag_idx = i; sel_edge = i; sel_node = -1; }
            if (drag_idx == i && (drag_mode == 3 || drag_mode == 4)) {
                const int hit = find_node_at(mp);
                if (drag_mode == 3) { e.from = hit; e.p0 = ImVec2((mp.x - c0.x - axis_pan_x) / axis_zoom, (mp.y - c0.y - canvas_pan_y) / axis_zoom); }
                else { e.to = hit; e.p1 = ImVec2((mp.x - c0.x - axis_pan_x) / axis_zoom, (mp.y - c0.y - canvas_pan_y) / axis_zoom); }
                if (e.from >= 0 && e.to >= 0 && e.from != e.to && e.quad_id == 0) {
                    const std::string snm = FormatNodeTarget(nodes[static_cast<size_t>(e.from)]);
                    const std::string onm = FormatNodeTarget(nodes[static_cast<size_t>(e.to)]);
                    if (db.InsertQuad(snm, e.pred, onm, "因果網", snapshot.tick, "圖論吸附邊")) {
                        dirty = true; e.quad_id = 1;
                        core::WorldCommand wc{}; wc.type = core::CommandType::ApplyQuadRule; wc.timeline_id = snapshot.timeline_id; wc.branch_id = snapshot.branch_id;
                        wc.SetText((snm + "|" + e.pred + "|" + onm).c_str()); sink.SubmitCommand(wc);
                    }
                }
            }
            ImVec2 a, b; get_edge_pts(e, a, b);
            const ImU32 ecol = (sel_edge == i) ? IM_COL32(255, 215, 85, 255) : IM_COL32(105, 220, 170, 240);
            dl->AddLine(a, b, ecol, (sel_edge == i) ? 3.2f : 2.2f);
            const float ang = std::atan2(b.y - a.y, b.x - a.x);
            dl->AddTriangleFilled(b, ImVec2(b.x - std::cos(ang - 0.4f) * 11.0f, b.y - std::sin(ang - 0.4f) * 11.0f), ImVec2(b.x - std::cos(ang + 0.4f) * 11.0f, b.y - std::sin(ang + 0.4f) * 11.0f), ecol);
            dl->AddCircleFilled(a, 6.0f, IM_COL32(255, 130, 100, 250));
            dl->AddCircleFilled(b, 6.0f, IM_COL32(100, 200, 255, 250));

            const ImVec2 mid((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f);
            if (edit_edge == i) {
                ImGui::SetCursorScreenPos(ImVec2(mid.x - 45.0f, mid.y - 11.0f)); ImGui::SetNextItemWidth(90.0f);
                if (ImGui::InputText(("##ERen_" + std::to_string(i)).c_str(), ren_buf, sizeof(ren_buf), ImGuiInputTextFlags_EnterReturnsTrue)) { if (ren_buf[0] != '\0') e.pred = ren_buf; edit_edge = -1; }
            } else if (sel_edge == i) {
                ImGui::SetCursorScreenPos(ImVec2(mid.x - 48.0f, mid.y - 11.0f)); ImGui::SetNextItemWidth(96.0f);
                if (ImGui::BeginCombo(("##ERel_" + std::to_string(i)).c_str(), e.pred.c_str(), ImGuiComboFlags_NoArrowButton)) {
                    for (const char* opt : rel_opts) if (ImGui::Selectable(opt, e.pred == opt)) e.pred = opt;
                    ImGui::EndCombo();
                }
                if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) { edit_edge = i; std::snprintf(ren_buf, sizeof(ren_buf), "%s", e.pred.c_str()); }
            } else {
                const ImVec2 ts = ImGui::CalcTextSize(e.pred.c_str());
                dl->AddRectFilled(ImVec2(mid.x - ts.x * 0.5f - 4.0f, mid.y - ts.y * 0.5f - 2.0f), ImVec2(mid.x + ts.x * 0.5f + 4.0f, mid.y + ts.y * 0.5f + 2.0f), IM_COL32(20, 26, 36, 210), 3.0f);
                dl->AddText(ImVec2(mid.x - ts.x * 0.5f, mid.y - ts.y * 0.5f), ecol, e.pred.c_str());
            }
        }
        dl->PopClipRect();

        ImGui::SetCursorScreenPos(ImVec2(c0.x, c0.y + canvas_h + 2.0f));
        ImGui::SetNextItemWidth(-1.0f);
        float slider_val = -axis_pan_x;
        if (ImGui::SliderFloat("##AxisThumbSlider", &slider_val, -pan_max, -pan_min, "時間軸滑桿 (滑桿、畫布右鍵平移、節點左右貼邊極限 100% 一致)")) {
            axis_pan_x = std::clamp(-slider_val, pan_min, pan_max);
        }
        const float ly = c0.y + canvas_h + 32.0f;
        dl->AddLine(ImVec2(c0.x + 8.0f, ly), ImVec2(c0.x + csz.x - 8.0f, ly), IM_COL32(150, 200, 245, 230), 2.0f);
        dl->AddLine(ImVec2(c0.x + csz.x - 16.0f, ly - 5.0f), ImVec2(c0.x + csz.x - 8.0f, ly), IM_COL32(150, 200, 245, 230), 2.0f);
        dl->AddLine(ImVec2(c0.x + csz.x - 16.0f, ly + 5.0f), ImVec2(c0.x + csz.x - 8.0f, ly), IM_COL32(150, 200, 245, 230), 2.0f);
        ImGui::EndChild();

        if (db.IsOpen() && (layout_dirty || ImGui::IsMouseReleased(ImGuiMouseButton_Left) || ImGui::IsMouseReleased(ImGuiMouseButton_Right))) {
            layout_dirty = false;
            db.WithConnection([&](sqlite3* conn) {
                if (!conn) return;
                sqlite3_stmt* vst = nullptr;
                if (sqlite3_prepare_v2(conn, "INSERT OR REPLACE INTO graph_view_state_v2 (tid, bid, pan_x, pan_y, zoom) VALUES (?, ?, ?, ?, ?);", -1, &vst, nullptr) == SQLITE_OK) {
                    sqlite3_bind_int64(vst, 1, vp.timeline_id); sqlite3_bind_int64(vst, 2, vp.branch_id);
                    sqlite3_bind_double(vst, 3, axis_pan_x); sqlite3_bind_double(vst, 4, canvas_pan_y); sqlite3_bind_double(vst, 5, axis_zoom);
                    sqlite3_step(vst); sqlite3_finalize(vst);
                }
                sqlite3_stmt* del_n = nullptr;
                if (sqlite3_prepare_v2(conn, "DELETE FROM graph_node_layout_v2 WHERE tid=? AND bid=?;", -1, &del_n, nullptr) == SQLITE_OK) {
                    sqlite3_bind_int64(del_n, 1, vp.timeline_id); sqlite3_bind_int64(del_n, 2, vp.branch_id);
                    sqlite3_step(del_n); sqlite3_finalize(del_n);
                }
                sqlite3_stmt* st = nullptr;
                if (sqlite3_prepare_v2(conn, "INSERT INTO graph_node_layout_v2 (tid, bid, idx, eid, name, tick, y, w, h) VALUES (?,?,?,?,?,?,?,?,?);", -1, &st, nullptr) == SQLITE_OK) {
                    for (int k = 0; k < (int)nodes.size(); ++k) {
                        sqlite3_reset(st); sqlite3_bind_int64(st, 1, vp.timeline_id); sqlite3_bind_int64(st, 2, vp.branch_id);
                        sqlite3_bind_int(st, 3, k); sqlite3_bind_int64(st, 4, nodes[(size_t)k].entity_id);
                        sqlite3_bind_text(st, 5, nodes[(size_t)k].name.c_str(), -1, SQLITE_TRANSIENT); sqlite3_bind_int64(st, 6, nodes[(size_t)k].tick);
                        sqlite3_bind_double(st, 7, nodes[(size_t)k].y); sqlite3_bind_double(st, 8, nodes[(size_t)k].w); sqlite3_bind_double(st, 9, nodes[(size_t)k].h);
                        sqlite3_step(st);
                    }
                    sqlite3_finalize(st);
                }
            });
        }

        KeepSubPanelInsideAndTop(p_pos, p_sz, is_active && !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId));
        ImGui::End();
    }
} // namespace ui



























