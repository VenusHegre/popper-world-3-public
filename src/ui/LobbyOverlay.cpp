#include <unordered_map>
#include "ui/LobbyOverlay.h"
#include "net/NetClientPool.h"
#include <sqlite3.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <imgui.h>
#include <vector>

namespace ui {
    WorldViewportInstance& SpawnViewportInstance(
        ClientContext& ctx,
        const std::string& server_key,
        const std::string& title_label,
        core::TimelineID tid,
        core::BranchID bid
    ) {
        WorldViewportInstance vp{};
        vp.viewport_id = ctx.next_viewport_id++;
        vp.server_key = server_key.empty() ? "local" : server_key;
        vp.title_label = title_label.empty() ? "初始世界" : title_label;
        vp.timeline_id = tid;
        vp.branch_id = bid;
        vp.bring_to_front_pending = true;
        ctx.active_viewport_id = vp.viewport_id;
        ctx.viewports.push_back(std::move(vp));
        return ctx.viewports.back();
    }

    void DrawMasterShellBar(
        core::ICommandSink& default_sink,
        core::Database& db,
        GraphEditor& graph_editor,
        const core::WorldSnapshot& latest_snap,
        ClientContext& ctx
    ) {
        (void)graph_editor; (void)latest_snap;
        bool& show_new_world = ctx.show_new_world_popup;
        bool& show_old_world = ctx.show_old_world_popup;
        bool& show_license = ctx.show_license_popup;
        bool& show_settings = ctx.show_settings_popup;
        static char remote_ip[64] = "127.0.0.1", remote_key[64] = "World_B";
        static int remote_port = 27015;

        WorldViewportInstance* active_vp = ctx.FindActiveViewport();
        if (!active_vp && !ctx.viewports.empty()) active_vp = &ctx.viewports.front();
        const std::string target_skey = active_vp ? active_vp->server_key : "local";

        const ImGuiViewport* main_vp = ImGui::GetMainViewport();
        const ImVec2 mpos = ImGui::GetMousePos();
        const bool show_bar = !ctx.auto_hide_shell_bar || show_new_world || show_old_world || show_license || show_settings || (mpos.y <= main_vp->Pos.y + 44.0f);
        if (show_bar) {
        ImGui::SetNextWindowPos(main_vp->WorkPos, ImGuiCond_Always);
        ImGui::SetNextWindowSize(ImVec2(main_vp->WorkSize.x, 42.0f), ImGuiCond_Always);
        ImGuiWindowFlags bar_flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings;
        if (ImGui::Begin("##TopLobbyBar", nullptr, bar_flags)) {
            if (ImGui::Button("新世界", ImVec2(76.0f, 26.0f))) show_new_world = !show_new_world;
            ImGui::SameLine(); if (ImGui::Button("舊世界", ImVec2(76.0f, 26.0f))) show_old_world = !show_old_world;
            ImGui::SameLine();
            if (ImGui::Button("入口", ImVec2(76.0f, 26.0f))) {
                const std::string l_skey = ctx.lobby_server_key.empty() ? target_skey : ctx.lobby_server_key;
                const core::TimelineID l_tid = ctx.lobby_timeline_id;
                const core::BranchID l_bid = ctx.lobby_branch_id;
                core::WorldCommand sw{}; sw.type = core::CommandType::SwitchTimeline; sw.timeline_id = l_tid; sw.aux_id = l_bid;
                default_sink.SubmitCommand(sw);
                SpawnViewportInstance(ctx, l_skey, (l_tid == 0U ? "初始世界" : ("世界#" + std::to_string(l_tid))), l_tid, l_bid);
            }
            ImGui::SameLine(); if (ImGui::Button("授權資訊", ImVec2(84.0f, 26.0f))) show_license = !show_license;
            ImGui::SameLine(); if (ImGui::Button("設定", ImVec2(72.0f, 26.0f))) show_settings = !show_settings;
            ImGui::SameLine(0.0f, 18.0f);
            if (ImGui::Button("離開", ImVec2(64.0f, 26.0f))) {
                ctx.app_running = false;
            }
            ImGui::SameLine(0.0f, 18.0f);
            if (ImGui::Button("網格排列", ImVec2(84.0f, 26.0f)) && !ctx.viewports.empty()) ctx.request_grid_tile = true;
            ImGui::SameLine(); ImGui::Text("視口:%zu", ctx.viewports.size());
        }
            ImGui::End();
        }

        if (show_new_world) {
            ImGui::SetNextWindowSize(ImVec2(300.0f, 105.0f), ImGuiCond_FirstUseEver);
            if (ImGui::Begin("新世界##NewWorldModal", &show_new_world)) {
                static char new_world_name[64] = "新世界";
                ImGui::SetNextItemWidth(-1.0f);
                const bool enter = ImGui::InputTextWithHint("##NewWorldName", "輸入新世界名稱...", new_world_name, sizeof(new_world_name), ImGuiInputTextFlags_EnterReturnsTrue);
                if (enter || ImGui::Button("建立並開啟", ImVec2(-1.0f, 26.0f))) {
                    for (const auto& v : ctx.viewports) if (v.timeline_id >= ctx.next_world_tid) ctx.next_world_tid = v.timeline_id + 1U;
                    const std::string wname = (new_world_name[0] != '\0') ? new_world_name : "新世界";
                    const core::TimelineID next_tid = ctx.next_world_tid++;
                    if (db.IsOpen()) {
                        db.WithConnection([&](sqlite3* conn) {
                            if (!conn) return;
                            sqlite3_exec(conn, "CREATE TABLE IF NOT EXISTS local_worlds (tid INTEGER NOT NULL, bid INTEGER NOT NULL, name TEXT NOT NULL, PRIMARY KEY (tid, bid));", nullptr, nullptr, nullptr);
                            sqlite3_stmt* st = nullptr;
                            if (sqlite3_prepare_v2(conn, "INSERT OR REPLACE INTO local_worlds (tid, bid, name) VALUES (?, 0, ?);", -1, &st, nullptr) == SQLITE_OK) {
                                sqlite3_bind_int64(st, 1, (sqlite3_int64)next_tid); sqlite3_bind_text(st, 2, wname.c_str(), -1, SQLITE_TRANSIENT);
                                sqlite3_step(st); sqlite3_finalize(st);
                            }
                        });
                    }
                    core::WorldCommand c{}; c.type = core::CommandType::SwitchTimeline; c.timeline_id = next_tid; c.aux_id = 0U;
                    if (ctx.net_pool && !target_skey.empty()) ctx.net_pool->SubmitCommandTo(target_skey, c);
                    else default_sink.SubmitCommand(c);
                    SpawnViewportInstance(ctx, target_skey, wname, next_tid, 0U);
                    show_new_world = false;
                }
            }
            ImGui::End();
        }

        if (show_old_world) {
            if (!ctx.server_history_loaded && db.IsOpen()) {
                db.WithConnection([&](sqlite3* conn) {
                    if (!conn) return;
                    sqlite3_exec(conn, "CREATE TABLE IF NOT EXISTS server_history (server_key TEXT NOT NULL, host_ip TEXT NOT NULL, port INTEGER NOT NULL, PRIMARY KEY (host_ip, port));", nullptr, nullptr, nullptr);
                    sqlite3_stmt* st = nullptr;
                    if (sqlite3_prepare_v2(conn, "SELECT server_key, host_ip, port FROM server_history ORDER BY rowid DESC;", -1, &st, nullptr) == SQLITE_OK) {
                        ctx.server_history.clear();
                        while (sqlite3_step(st) == SQLITE_ROW) {
                            const char* k = reinterpret_cast<const char*>(sqlite3_column_text(st, 0));
                            const char* ip = reinterpret_cast<const char*>(sqlite3_column_text(st, 1));
                            ctx.server_history.push_back({ k ? k : "World", ip ? ip : "127.0.0.1", static_cast<uint16_t>(sqlite3_column_int(st, 2)) });
                        }
                        sqlite3_finalize(st);
                    }
                });
                ctx.server_history_loaded = true;
            }
            ImGui::SetNextWindowSize(ImVec2(340.0f, 415.0f), ImGuiCond_FirstUseEver);
            if (ImGui::Begin("舊世界##OldWorldModal", &show_old_world)) {
                ImGui::TextUnformatted("【本機舊世界】");
                struct WorldChoice { std::string label; std::string slot; core::TimelineID tid; core::BranchID bid; bool is_live; };
                static std::vector<WorldChoice> choices;
                static int sel_idx = 0, hist_sel_idx = 0, del_kind = 0;
                static std::string del_target_label{}, del_target_id{};
                static uint16_t del_target_port = 0;
                choices.clear();
                choices.push_back({ "初始世界 (T#0-B0)", "初始世界", 0U, 0U, true });
                if (db.IsOpen()) {
                    db.WithConnection([&](sqlite3* conn) {
                        if (!conn) return;
                        sqlite3_exec(conn, "CREATE TABLE IF NOT EXISTS local_worlds (tid INTEGER NOT NULL, bid INTEGER NOT NULL, name TEXT NOT NULL, PRIMARY KEY (tid, bid));", nullptr, nullptr, nullptr);
                        sqlite3_stmt* st = nullptr;
                        if (sqlite3_prepare_v2(conn, "SELECT tid, bid, name FROM local_worlds ORDER BY tid ASC, bid ASC;", -1, &st, nullptr) == SQLITE_OK) {
                            while (sqlite3_step(st) == SQLITE_ROW) {
                                const core::TimelineID ltid = (core::TimelineID)sqlite3_column_int64(st, 0);
                                const core::BranchID lbid = (core::BranchID)sqlite3_column_int64(st, 1);
                                const char* nm = reinterpret_cast<const char*>(sqlite3_column_text(st, 2));
                                std::string wnm = nm ? nm : "新世界";
                                choices.push_back({ wnm + " (T#" + std::to_string(ltid) + "-B" + std::to_string(lbid) + ")", wnm, ltid, lbid, true });
                            }
                            sqlite3_finalize(st);
                        }
                    });
                }
                for (const auto& v : ctx.viewports) {
                    if (v.timeline_id != 0U || v.branch_id != 0U) {
                        bool exists = false;
                        for (const auto& ch : choices) { if (ch.is_live && ch.tid == v.timeline_id && ch.bid == v.branch_id) { exists = true; break; } }
                        if (!exists) choices.push_back({ v.title_label + " (T#" + std::to_string(v.timeline_id) + "-B" + std::to_string(v.branch_id) + ")", v.title_label, v.timeline_id, v.branch_id, true });
                    }
                }
                std::error_code ec;
                for (const auto& entry : std::filesystem::directory_iterator(".", ec)) {
                    if (!ec && entry.is_regular_file() && entry.path().extension() == ".db") {
                        const auto u8s = entry.path().stem().u8string();
                        const std::string stem(reinterpret_cast<const char*>(u8s.data()), u8s.size());
                        choices.push_back({ "[存檔] " + stem, stem, 0U, 0U, false });
                    }
                }
                if (sel_idx >= (int)choices.size()) sel_idx = 0;
                ImGui::BeginChild("##LocalWorldList", ImVec2(-1.0f, 88.0f), true);
                for (int i = 0; i < (int)choices.size(); ++i) { std::string u_lbl = choices[(size_t)i].label + "##LocalChoice_" + std::to_string(i); if (ImGui::Selectable(u_lbl.c_str(), i == sel_idx)) sel_idx = i; }
                ImGui::EndChild();
                const float half_w = (ImGui::GetContentRegionAvail().x - 6.0f) * 0.5f;
                if (ImGui::Button("載入##LoadLocal", ImVec2(half_w, 26.0f))) {
                    const auto& ch = choices[(size_t)sel_idx];
                    if (ch.is_live) { SpawnViewportInstance(ctx, target_skey, ch.slot, ch.tid, ch.bid); }
                    else {
                        const core::TimelineID load_tid = static_cast<core::TimelineID>(ctx.viewports.size() + 1U);
                        core::WorldCommand sw{}; sw.type = core::CommandType::SwitchTimeline; sw.timeline_id = load_tid; default_sink.SubmitCommand(sw);
                        core::WorldCommand c{}; c.type = core::CommandType::RequestLoadSnapshot; c.timeline_id = load_tid; c.SetText(ch.slot.c_str()); default_sink.SubmitCommand(c);
                        SpawnViewportInstance(ctx, target_skey, ch.slot, load_tid, 0U);
                    }
                    show_old_world = false;
                }
                ImGui::SameLine();
                const bool can_del_local = (sel_idx > 0 && sel_idx < (int)choices.size());
                if (!can_del_local) ImGui::BeginDisabled();
                if (ImGui::Button("刪除##DelLocal", ImVec2(half_w, 26.0f)) && can_del_local) {
                    del_kind = 1; del_target_label = choices[(size_t)sel_idx].label; del_target_id = choices[(size_t)sel_idx].slot; ImGui::OpenPopup("確認刪除##ConfirmDelPopup");
                }
                if (!can_del_local) ImGui::EndDisabled();
                ImGui::Separator(); ImGui::TextUnformatted("【連入遠端伺服器】");
                ImGui::SetNextItemWidth(90.0f); ImGui::InputText("##RKey", remote_key, sizeof(remote_key));
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("伺服器自訂標籤（使用者可隨意取名，用於本機辨識連線與視窗標題）");
                ImGui::SameLine(); ImGui::SetNextItemWidth(110.0f); ImGui::InputText("##RIp", remote_ip, sizeof(remote_ip));
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("目標伺服器 IP 位址（必須填寫正確 IP，本機為 127.0.0.1）");
                ImGui::SameLine(); ImGui::SetNextItemWidth(65.0f); ImGui::InputInt("##RPort", &remote_port, 0);
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("目標伺服器 UDP 埠號（必須與伺服器監聽埠號一致，預設 27015）");
                if (ImGui::Button("連線", ImVec2(-1.0f, 26.0f))) {
                    const std::string rkey = (remote_key[0] != '\0') ? remote_key : "World_B", rip = (remote_ip[0] != '\0') ? remote_ip : "127.0.0.1";
                    const uint16_t rport = static_cast<uint16_t>(std::clamp(remote_port, 1, 65535));
                    if (ctx.net_pool) ctx.net_pool->ConnectServer(rkey, rkey, rip, rport, 1000);
                    if (db.IsOpen()) {
                        db.WithConnection([&](sqlite3* conn) {
                            sqlite3_stmt* st = nullptr;
                            if (conn && sqlite3_prepare_v2(conn, "INSERT INTO server_history (server_key, host_ip, port) VALUES (?, ?, ?) ON CONFLICT(host_ip, port) DO UPDATE SET server_key=excluded.server_key;", -1, &st, nullptr) == SQLITE_OK) {
                                sqlite3_bind_text(st, 1, rkey.c_str(), -1, SQLITE_TRANSIENT); sqlite3_bind_text(st, 2, rip.c_str(), -1, SQLITE_TRANSIENT); sqlite3_bind_int(st, 3, (int)rport);
                                sqlite3_step(st); sqlite3_finalize(st);
                            }
                        });
                        ctx.server_history_loaded = false;
                    }
                    SpawnViewportInstance(ctx, rkey, rkey + "@" + rip, 0U, 0U); show_old_world = false;
                }
                ImGui::Separator(); ImGui::TextUnformatted("【歷史伺服器】");
                if (hist_sel_idx >= (int)ctx.server_history.size()) hist_sel_idx = 0;
                ImGui::BeginChild("##ServerHistoryList", ImVec2(-1.0f, 84.0f), true);
                if (ctx.server_history.empty()) { ImGui::TextDisabled("尚無歷史伺服器紀錄"); }
                else {
                    for (int hi = 0; hi < (int)ctx.server_history.size(); ++hi) {
                        const auto& bm = ctx.server_history[(size_t)hi]; char item_lbl[160];
                        std::snprintf(item_lbl, sizeof(item_lbl), "%s (%s:%u)##HistSrv_%d", bm.key.c_str(), bm.ip.c_str(), (unsigned int)bm.port, hi);
                        if (ImGui::Selectable(item_lbl, hi == hist_sel_idx)) {
                            hist_sel_idx = hi; std::snprintf(remote_key, sizeof(remote_key), "%s", bm.key.c_str()); std::snprintf(remote_ip, sizeof(remote_ip), "%s", bm.ip.c_str()); remote_port = (int)bm.port;
                        }
                    }
                }
                ImGui::EndChild();
                const bool has_hist = !ctx.server_history.empty() && hist_sel_idx >= 0 && hist_sel_idx < (int)ctx.server_history.size();
                if (!has_hist) ImGui::BeginDisabled();
                if (ImGui::Button("載入##LoadHist", ImVec2(half_w, 26.0f)) && has_hist) {
                    const auto& bm = ctx.server_history[(size_t)hist_sel_idx];
                    if (ctx.net_pool) ctx.net_pool->ConnectServer(bm.key, bm.key, bm.ip, bm.port, 1000);
                    SpawnViewportInstance(ctx, bm.key, bm.key + "@" + bm.ip, 0U, 0U); show_old_world = false;
                }
                ImGui::SameLine();
                if (ImGui::Button("刪除##DelHist", ImVec2(half_w, 26.0f)) && has_hist) {
                    const auto& bm = ctx.server_history[(size_t)hist_sel_idx];
                    del_kind = 2; del_target_label = bm.key + " (" + bm.ip + ":" + std::to_string(bm.port) + ")"; del_target_id = bm.ip; del_target_port = bm.port; ImGui::OpenPopup("確認刪除##ConfirmDelPopup");
                }
                if (!has_hist) ImGui::EndDisabled();
                if (ImGui::BeginPopupModal("確認刪除##ConfirmDelPopup", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
                    ImGui::Text("確定要刪除「%s」嗎？此操作無法復原。", del_target_label.c_str()); ImGui::Separator();
                    if (ImGui::Button("確認刪除", ImVec2(120.0f, 26.0f))) {
                        if (del_kind == 1) {
                            std::error_code dec; const std::filesystem::path base_p(reinterpret_cast<const char8_t*>(del_target_id.data()), reinterpret_cast<const char8_t*>(del_target_id.data() + del_target_id.size())); auto p_db = base_p; p_db += ".db"; auto p_wal = base_p; p_wal += ".db-wal"; auto p_shm = base_p; p_shm += ".db-shm"; std::filesystem::remove(p_db, dec); std::filesystem::remove(p_wal, dec); std::filesystem::remove(p_shm, dec);
                            if (db.IsOpen()) {
                                db.WithConnection([&](sqlite3* conn) {
                                    sqlite3_stmt* st = nullptr;
                                    if (conn && sqlite3_prepare_v2(conn, "DELETE FROM local_worlds WHERE name = ?;", -1, &st, nullptr) == SQLITE_OK) {
                                        sqlite3_bind_text(st, 1, del_target_id.c_str(), -1, SQLITE_TRANSIENT); sqlite3_step(st); sqlite3_finalize(st);
                                    }
                                });
                            }
                            for (auto& v : ctx.viewports) if (v.title_label == del_target_id && (v.timeline_id != 0U || v.branch_id != 0U)) v.open = false;
                        } else if (del_kind == 2 && db.IsOpen()) {
                            db.WithConnection([&](sqlite3* conn) {
                                sqlite3_stmt* st = nullptr;
                                if (conn && sqlite3_prepare_v2(conn, "DELETE FROM server_history WHERE host_ip = ? AND port = ?;", -1, &st, nullptr) == SQLITE_OK) {
                                    sqlite3_bind_text(st, 1, del_target_id.c_str(), -1, SQLITE_TRANSIENT); sqlite3_bind_int(st, 2, (int)del_target_port); sqlite3_step(st); sqlite3_finalize(st);
                                }
                            });
                            ctx.server_history_loaded = false;
                        }
                        del_kind = 0; ImGui::CloseCurrentPopup();
                    }
                    ImGui::SameLine(); if (ImGui::Button("取消", ImVec2(120.0f, 26.0f))) { del_kind = 0; ImGui::CloseCurrentPopup(); }
                    ImGui::EndPopup();
                }
            }
            ImGui::End();
        }
        if (show_license) {
            ImGui::SetNextWindowSize(ImVec2(480.0f, 300.0f), ImGuiCond_FirstUseEver);
            if (ImGui::Begin("授權資訊##LicenseModal", &show_license)) {
                ImGui::TextUnformatted("popper-world-3 (Apache-2.0 OR MIT Dual License)");
                ImGui::Separator();
                ImGui::TextWrapped("Third-Party: SDL3 (Zlib), Dear ImGui (MIT), JoltPhysics (MIT), Flecs (MIT), Ozz-animation (MIT), ENet (MIT), FlatBuffers (Apache-2.0), Monocypher (CC0-1.0/BSD-2-Clause), SQLite (Public Domain), Eigen (MPL-2.0), mimalloc (MIT), GNU Unifont (OFL-1.1), EDItEUR Thema 1.7 (CC-BY-4.0).\n\nFull license texts: see LICENSE-APACHE, LICENSE-MIT, and THIRD_PARTY_LICENSES.txt.");
            }
            ImGui::End();
        }

        for (auto& v : ctx.viewports) {
            if (v.last_rendered_tick == UINT64_MAX && db.IsOpen()) {
                db.WithConnection([&](sqlite3* conn) {
                    sqlite3_stmt* st = nullptr;
                    sqlite3_exec(conn, "ALTER TABLE world_ui_settings ADD COLUMN b_blob TEXT DEFAULT '';", nullptr, nullptr, nullptr); if (conn && sqlite3_prepare_v2(conn, "SELECT rx,ry,mx,my,qx,qy,sr,sm,sq,sb,b_blob FROM world_ui_settings WHERE skey=? AND tid=? AND bid=?;", -1, &st, nullptr) == SQLITE_OK) {
                        sqlite3_bind_text(st, 1, v.server_key.c_str(), -1, SQLITE_TRANSIENT);
                        sqlite3_bind_int64(st, 2, (sqlite3_int64)v.timeline_id); sqlite3_bind_int64(st, 3, (sqlite3_int64)v.branch_id);
                        if (sqlite3_step(st) == SQLITE_ROW) {
                            v.input_state.region_offset = { (float)sqlite3_column_double(st, 0), (float)sqlite3_column_double(st, 1) };
                            v.input_state.minimap_offset = { (float)sqlite3_column_double(st, 2), (float)sqlite3_column_double(st, 3) };
                            v.input_state.quest_offset = { (float)sqlite3_column_double(st, 4), (float)sqlite3_column_double(st, 5) };
                            v.input_state.show_region_party_panel = sqlite3_column_int(st, 6) != 0;
                            v.input_state.show_minimap_panel = sqlite3_column_int(st, 7) != 0;
                            v.input_state.show_quest_panel = sqlite3_column_int(st, 8) != 0;
                            v.input_state.show_bottom_hud = sqlite3_column_int(st, 9) != 0;
                            const char* bb = reinterpret_cast<const char*>(sqlite3_column_text(st, 10));
                            if (bb && bb[0] != '\0') {
                                int f[5]{1,1,1,1,1}; auto& o = v.input_state.bottom_offsets; auto& s = v.input_state.bottom_sizes;
                                if (std::sscanf(bb, "%d,%d,%d,%d,%d|%f,%f,%f,%f|%f,%f,%f,%f|%f,%f,%f,%f|%f,%f,%f,%f|%f,%f,%f,%f",
                                    &f[0],&f[1],&f[2],&f[3],&f[4], &o[0].x,&o[0].y,&s[0].x,&s[0].y, &o[1].x,&o[1].y,&s[1].x,&s[1].y,
                                    &o[2].x,&o[2].y,&s[2].x,&s[2].y, &o[3].x,&o[3].y,&s[3].x,&s[3].y, &o[4].x,&o[4].y,&s[4].x,&s[4].y) == 25) {
                                    v.input_state.show_chat_panel = f[0]!=0; v.input_state.show_self_info_panel = f[1]!=0;
                                    v.input_state.show_skill_bar_panel = f[2]!=0; v.input_state.show_target_info_panel = f[3]!=0; v.input_state.show_func_btn_panel = f[4]!=0;
                                }
                            }
                        }
                        sqlite3_finalize(st);
                    }
                });
            }
        }
        if (show_settings) {
            ImGui::SetNextWindowSize(ImVec2(320.0f, 220.0f), ImGuiCond_FirstUseEver);
            if (ImGui::Begin("設定##SettingsModal", &show_settings)) {
                struct SavedUiFlags { bool r, m, q, b; };
                bool& global_edge_pan = ctx.global_edge_pan;
                bool& ui_hidden_all = ctx.ui_hidden_all;
                static std::unordered_map<uint32_t, SavedUiFlags> prev_ui_states;

                ImGui::Checkbox("自動隱藏母視窗功能列", &ctx.auto_hide_shell_bar);
                ImGui::Checkbox("自動隱藏子視窗標題列", &ctx.auto_hide_vp_title);
                ImGui::Checkbox("滑鼠懸停自動切換焦點視口", &ctx.hover_activate_viewport);
                if (ImGui::Checkbox("全域：子視窗邊緣觸發畫面平移", &global_edge_pan)) {
                    for (auto& v : ctx.viewports) v.input_state.enable_edge_pan = global_edge_pan;
                }
                ImGui::Separator();
                if (ImGui::Button("關閉/顯示UI", ImVec2(-1.0f, 26.0f))) {
                    if (!ui_hidden_all) {
                        for (auto& v : ctx.viewports) {
                            auto& s = v.input_state;
                            v.saved_hud_mask = (s.show_region_party_panel ? 1U : 0U) | (s.show_minimap_panel ? 2U : 0U) |
                                (s.show_quest_panel ? 4U : 0U) | (s.show_bottom_hud ? 8U : 0U) |
                                (s.show_chat_panel ? 16U : 0U) | (s.show_self_info_panel ? 32U : 0U) |
                                (s.show_skill_bar_panel ? 64U : 0U) | (s.show_target_info_panel ? 128U : 0U) |
                                (s.show_func_btn_panel ? 256U : 0U) | (s.show_tef_panel ? 512U : 0U);
                            s.show_region_party_panel = s.show_minimap_panel = s.show_quest_panel = false;
                            s.show_bottom_hud = s.show_chat_panel = s.show_self_info_panel = false;
                            s.show_skill_bar_panel = s.show_target_info_panel = s.show_func_btn_panel = false;
                            s.show_tef_panel = false;
                        }
                        ui_hidden_all = true;
                    } else {
                        for (auto& v : ctx.viewports) {
                            auto& s = v.input_state;
                            const uint16_t m = v.saved_hud_mask;
                            s.show_region_party_panel = (m & 1U) != 0U; s.show_minimap_panel = (m & 2U) != 0U;
                            s.show_quest_panel = (m & 4U) != 0U; s.show_bottom_hud = (m & 8U) != 0U;
                            s.show_chat_panel = (m & 16U) != 0U; s.show_self_info_panel = (m & 32U) != 0U;
                            s.show_skill_bar_panel = (m & 64U) != 0U; s.show_target_info_panel = (m & 128U) != 0U;
                            s.show_func_btn_panel = (m & 256U) != 0U; s.show_tef_panel = (m & 512U) != 0U;
                        }
                        ui_hidden_all = false;
                    }
                }
                if (active_vp) {
                    ImGui::Separator();
                    if (ImGui::Button("將當前世界設為入口", ImVec2(-1.0f, 26.0f))) {
                        ctx.lobby_server_key = active_vp->server_key;
                        ctx.lobby_timeline_id = active_vp->timeline_id;
                        ctx.lobby_branch_id = active_vp->branch_id;
                    }
                }
            }
            ImGui::End();
        }
    }
} // namespace ui