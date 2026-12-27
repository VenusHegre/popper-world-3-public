#include "ui/ClientContext.h"
#include "ui/PanelClamp.h"
#include "core/Database.h"
#include <algorithm>
#include <cstdio>
#include <imgui.h>
#include <sqlite3.h>
#include <vector>

namespace ui {
    void DrawWorldListWindow(core::ICommandSink& sink, core::Database& db, WorldViewportInstance& vp, bool is_active) {
        if (!vp.show_world_panel) return;
        const ImVec2 p_pos = ImGui::GetWindowPos(), p_sz = ImGui::GetWindowSize();
        ClampSubPanelInParent(p_pos, p_sz, 440.0f, 300.0f);
        if (!ImGui::Begin(("世界 (W)##WorldPanel_" + std::to_string(vp.viewport_id)).c_str(), &vp.show_world_panel)) {
            KeepSubPanelInsideAndTop(p_pos, p_sz, is_active);
            ImGui::End();
            return;
        }

        ImGui::TextColored(ImVec4(0.45f, 0.85f, 1.0f, 1.0f), "當前視口：世界 T#%u ｜ %s (B%u)",
            vp.timeline_id, (vp.branch_id == 0U ? "主分支" : "分支・推演"), vp.branch_id);
        ImGui::Separator();

        if (ImGui::Button("從當前正史派生分支 (Fork)", ImVec2(-1.0f, 26.0f))) {
            core::WorldCommand fk{};
            fk.type = core::CommandType::ForkTimeline;
            fk.timeline_id = vp.timeline_id;
            fk.branch_id = vp.branch_id;
            fk.target_tick = vp.cached_snapshot.tick;
            sink.SubmitCommand(fk);
            if (db.IsOpen()) {
                db.WithConnection([&](sqlite3* conn) {
                    if (!conn) return;
                    sqlite3_exec(conn, "ALTER TABLE quads ADD COLUMN timeline_id INTEGER NOT NULL DEFAULT 0;", nullptr, nullptr, nullptr);
                    sqlite3_exec(conn, "ALTER TABLE quads ADD COLUMN branch_id INTEGER NOT NULL DEFAULT 0;", nullptr, nullptr, nullptr);
                    sqlite3_exec(conn, "CREATE TABLE IF NOT EXISTS graph_node_layout_v2 (tid INTEGER NOT NULL, bid INTEGER NOT NULL, idx INTEGER NOT NULL, eid INTEGER, name TEXT, tick INTEGER, y REAL, w REAL, h REAL, PRIMARY KEY(tid, bid, idx));", nullptr, nullptr, nullptr);
                    core::BranchID max_b = vp.branch_id;
                    sqlite3_stmt* qm = nullptr;
                    if (sqlite3_prepare_v2(conn, "SELECT COALESCE(MAX(bid), 0) FROM local_worlds WHERE tid = ?;", -1, &qm, nullptr) == SQLITE_OK) {
                        sqlite3_bind_int64(qm, 1, static_cast< sqlite3_int64>(vp.timeline_id));
                        if (sqlite3_step(qm) == SQLITE_ROW) max_b = std::max(max_b, static_cast< core::BranchID>(sqlite3_column_int64(qm, 0)));
                        sqlite3_finalize(qm);
                    }
                    const core::BranchID next_b = max_b + 1U;
                    sqlite3_stmt* ins_w = nullptr;
                    if (sqlite3_prepare_v2(conn, "INSERT OR REPLACE INTO local_worlds (tid, bid, name) VALUES (?, ?, ?);", -1, &ins_w, nullptr) == SQLITE_OK) {
                        const std::string bname = vp.title_label + "・分支B" + std::to_string(next_b);
                        sqlite3_bind_int64(ins_w, 1, static_cast< sqlite3_int64>(vp.timeline_id));
                        sqlite3_bind_int64(ins_w, 2, static_cast< sqlite3_int64>(next_b));
                        sqlite3_bind_text(ins_w, 3, bname.c_str(), -1, SQLITE_TRANSIENT);
                        sqlite3_step(ins_w); sqlite3_finalize(ins_w);
                    }
                    sqlite3_stmt* cp_q = nullptr;
                    if (sqlite3_prepare_v2(conn, "INSERT INTO quads (subject,predicate,object,graph_name,timestamp_tick,source_ref,ccl_code,when_jd,where_s2,source_quad_id,timeline_id,branch_id) SELECT subject,predicate,object,graph_name,timestamp_tick,source_ref,ccl_code,when_jd,where_s2,source_quad_id,?,? FROM quads WHERE timeline_id=? AND branch_id=?;", -1, &cp_q, nullptr) == SQLITE_OK) {
                        sqlite3_bind_int64(cp_q, 1, vp.timeline_id); sqlite3_bind_int64(cp_q, 2, next_b);
                        sqlite3_bind_int64(cp_q, 3, vp.timeline_id); sqlite3_bind_int64(cp_q, 4, vp.branch_id);
                        sqlite3_step(cp_q); sqlite3_finalize(cp_q);
                    }
                    sqlite3_stmt* cp_n = nullptr;
                    if (sqlite3_prepare_v2(conn, "INSERT OR REPLACE INTO graph_node_layout_v2 (tid,bid,idx,eid,name,tick,y,w,h) SELECT ?,?,idx,eid,name,tick,y,w,h FROM graph_node_layout_v2 WHERE tid=? AND bid=?;", -1, &cp_n, nullptr) == SQLITE_OK) {
                        sqlite3_bind_int64(cp_n, 1, vp.timeline_id); sqlite3_bind_int64(cp_n, 2, next_b);
                        sqlite3_bind_int64(cp_n, 3, vp.timeline_id); sqlite3_bind_int64(cp_n, 4, vp.branch_id);
                        sqlite3_step(cp_n); sqlite3_finalize(cp_n);
                    }
                    vp.branch_id = next_b;
                    vp.branch_label = "分支B" + std::to_string(next_b);
                });
            }
        }
        ImGui::Separator();

        struct WorldRow { core::TimelineID tid; core::BranchID bid; std::string name; };
        std::vector< WorldRow> rows;
        rows.push_back({ 0U, 0U, "初始世界" });

        if (db.IsOpen()) {
            db.WithConnection([&](sqlite3* conn) {
                if (!conn) return;
                sqlite3_stmt* st = nullptr;
                if (sqlite3_prepare_v2(conn, "SELECT tid, bid, name FROM local_worlds ORDER BY tid ASC, bid ASC;", -1, &st, nullptr) == SQLITE_OK) {
                    while (sqlite3_step(st) == SQLITE_ROW) {
                        const auto t = static_cast< core::TimelineID>(sqlite3_column_int64(st, 0));
                        const auto b = static_cast< core::BranchID>(sqlite3_column_int64(st, 1));
                        const char* nm = reinterpret_cast< const char*>(sqlite3_column_text(st, 2));
                        if (!core::IsForesightBranch(b)) rows.push_back({ t, b, nm ? nm : "世界" });
                    }
                    sqlite3_finalize(st);
                }
            });
        }

        if (ImGui::BeginTable("WorldBranchTable", 4, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY)) {
            ImGui::TableSetupColumn("世界編號", ImGuiTableColumnFlags_WidthFixed, 68.0f);
            ImGui::TableSetupColumn("分支編號", ImGuiTableColumnFlags_WidthFixed, 68.0f);
            ImGui::TableSetupColumn("定位與狀態");
            ImGui::TableSetupColumn("操作", ImGuiTableColumnFlags_WidthFixed, 64.0f);
            ImGui::TableHeadersRow();

            for (const auto& r : rows) {
                const bool is_cur = (r.tid == vp.timeline_id && r.bid == vp.branch_id);
                const bool is_main = (r.bid == core::kMainBranchId);
                ImGui::TableNextRow();
                ImGui::PushID(static_cast< int>((r.tid << 16) ^ r.bid));
                ImGui::TableSetColumnIndex(0); ImGui::Text("T#%u", r.tid);
                ImGui::TableSetColumnIndex(1); ImGui::Text("B%u", r.bid);
                ImGui::TableSetColumnIndex(2);
                if (is_cur) ImGui::TextColored(ImVec4(0.35f, 0.95f, 0.55f, 1.0f), "[當前] %s", r.name.c_str());
                else ImGui::Text("%s", r.name.c_str());
                ImGui::TableSetColumnIndex(3);
                if (!is_cur && ImGui::SmallButton("切換")) {
                    vp.timeline_id = r.tid;
                    vp.branch_id = r.bid;
                    vp.title_label = r.name;
                    vp.branch_label = is_main ? "主分支" : ("分支B" + std::to_string(r.bid));
                    core::WorldCommand sw{}; sw.type = core::CommandType::SwitchTimeline;
                    sw.timeline_id = r.tid; sw.aux_id = r.bid;
                    sink.SubmitCommand(sw);
                }
                ImGui::PopID();
            }
            ImGui::EndTable();
        }
        KeepSubPanelInsideAndTop(p_pos, p_sz, is_active);
        ImGui::End();
    }
} // namespace ui