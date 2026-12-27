#include "ui/ComponentSchemaPanel.h"
#include "ui/PanelClamp.h"
#include < algorithm >
#include < array >
#include < cstdio >
#include < cstdlib >
#include < fstream >
#include < set >
#include < sstream >
#include < imgui.h >
#include < sqlite3.h >

namespace ui {
namespace {
struct AudItem { int64_t id=0; std::string name; int src=0, wav=0, flt=0; float bf=440.0f, hm=1.0f, pt=1.0f, cut=1800.0f, rq=1.2f, dmp=0.45f, vg=0.70f, vc=0.40f; };
const std::vector< AudItem >& BuiltinPresets() {
    static const std::vector< AudItem > kList = {
        { -1,  "\u6728\u8cea",         1, 0, 0, 320.0f, 1.59f, 0.20f, 1400.0f, 2.2f, 0.18f, 0.85f, 0.50f },
        { -2,  "\u91d1\u5c6c",         1, 0, 2, 520.0f, 2.76f, 0.50f, 3600.0f, 6.5f, 2.50f, 0.90f, 0.65f },
        { -3,  "\u77f3\u6750",         1, 0, 0, 190.0f, 1.32f, 0.15f,  950.0f, 1.8f, 0.25f, 0.85f, 0.45f },
        { -4,  "\u73bb\u7483",         1, 0, 2, 980.0f, 3.14f, 0.40f, 5200.0f, 9.0f, 1.40f, 0.80f, 0.70f },
        { -5,  "\u76ae\u9769",         1, 0, 0, 140.0f, 1.15f, 0.10f,  650.0f, 1.1f, 0.10f, 0.80f, 0.35f },
        { -6,  "\u96f7\u96fb\u5288\u88c2", 2, 4, 2, 440.0f, 1.00f, 0.00f, 1200.0f, 1.5f, 0.35f, 0.95f, 0.80f },
        { -7,  "\u5927\u6c23\u96f7\u9cf4", 2, 6, 0,  65.0f, 1.00f, 0.00f,  160.0f, 1.4f, 4.20f, 0.95f, 0.75f },
        { -8,  "\u7a7a\u6c23\u6e4d\u6d41", 2, 5, 2, 180.0f, 1.00f, 0.00f,  420.0f, 3.2f, 2.50f, 0.60f, 0.55f },
        { -9,  "\u5f13\u5f26\u5171\u9cf4", 0, 2, 0, 440.0f, 1.00f, 1.00f, 2400.0f, 1.8f, 0.85f, 0.75f, 0.60f },
        { -10, "\u64a5\u5f26\u5171\u9cf4", 1, 0, 0, 440.0f, 1.00f, 1.00f, 3200.0f, 1.5f, 1.60f, 0.85f, 0.65f },
        { -11, "\u6728\u7ba1\u5171\u9cf4", 0, 1, 0, 440.0f, 1.00f, 1.00f, 1600.0f, 1.2f, 0.45f, 0.70f, 0.45f },
        { -12, "\u9285\u7ba1\u5171\u9cf4", 0, 2, 2, 440.0f, 1.00f, 1.00f, 1800.0f, 3.8f, 0.60f, 0.85f, 0.75f },
        { -13, "\u5b9a\u97f3\u9f13\u819c", 1, 0, 0, 110.0f, 1.59f, 1.00f,  380.0f, 2.0f, 1.20f, 0.90f, 0.60f },
        { -14, "\u7537\u8072\u8072\u9053", 0, 2, 3, 115.0f, 1.00f, 1.00f,  920.0f, 4.5f, 0.35f, 0.70f, 0.40f },
        { -15, "\u5973\u8072\u8072\u9053", 0, 2, 3, 225.0f, 1.00f, 1.00f, 1450.0f, 4.5f, 0.35f, 0.70f, 0.40f },
        { -16, "\u5152\u7ae5\u8072\u9053", 0, 2, 3, 330.0f, 1.00f, 1.00f, 1950.0f, 4.5f, 0.35f, 0.70f, 0.40f }
    };
    return kList;
}
void EnsureSchema(sqlite3* c) {
    if (!c) return;
    sqlite3_exec(c, "CREATE TABLE IF NOT EXISTS audio_presets (id INTEGER PRIMARY KEY AUTOINCREMENT, name TEXT NOT NULL DEFAULT 'New', tech INTEGER DEFAULT 0, freq REAL DEFAULT 440.0, bright REAL DEFAULT 0.65, press REAL DEFAULT 0.55, vel_sens REAL DEFAULT 0.25, imp_sens REAL DEFAULT 0.70, source_type INTEGER DEFAULT 0, waveform INTEGER DEFAULT 0, harmonics_ratio REAL DEFAULT 1.0, pitch_tracking REAL DEFAULT 1.0, filter_type INTEGER DEFAULT 0, cutoff_hz REAL DEFAULT 1800.0, resonance_q REAL DEFAULT 1.2, damping_sec REAL DEFAULT 0.45);", nullptr, nullptr, nullptr);
    const char* a[] = { "ALTER TABLE audio_presets ADD COLUMN source_type INTEGER DEFAULT 0;", "ALTER TABLE audio_presets ADD COLUMN waveform INTEGER DEFAULT 0;", "ALTER TABLE audio_presets ADD COLUMN harmonics_ratio REAL DEFAULT 1.0;", "ALTER TABLE audio_presets ADD COLUMN pitch_tracking REAL DEFAULT 1.0;", "ALTER TABLE audio_presets ADD COLUMN filter_type INTEGER DEFAULT 0;", "ALTER TABLE audio_presets ADD COLUMN cutoff_hz REAL DEFAULT 1800.0;", "ALTER TABLE audio_presets ADD COLUMN resonance_q REAL DEFAULT 1.2;", "ALTER TABLE audio_presets ADD COLUMN damping_sec REAL DEFAULT 0.45;" };
    for (const char* s : a) sqlite3_exec(c, s, nullptr, nullptr, nullptr);
}
void BindP(sqlite3_stmt* s, int i, const AudItem& v) {
    sqlite3_bind_text(s, i, v.name.c_str(), -1, SQLITE_TRANSIENT); sqlite3_bind_int(s, i+1, v.src); sqlite3_bind_int(s, i+2, v.wav);
    sqlite3_bind_double(s, i+3, v.bf); sqlite3_bind_double(s, i+4, v.hm); sqlite3_bind_double(s, i+5, v.pt);
    sqlite3_bind_int(s, i+6, v.flt); sqlite3_bind_double(s, i+7, v.cut); sqlite3_bind_double(s, i+8, v.rq);
    sqlite3_bind_double(s, i+9, v.dmp); sqlite3_bind_double(s, i+10, v.vg); sqlite3_bind_double(s, i+11, v.vc);
}
void InsertPreset(sqlite3* cx, const AudItem& v, std::set< int64_t >* out_ids = nullptr) {
    sqlite3_stmt* s = nullptr;
    if (cx && sqlite3_prepare_v2(cx, "INSERT INTO audio_presets (name,tech,bright,press,source_type,waveform,freq,harmonics_ratio,pitch_tracking,filter_type,cutoff_hz,resonance_q,damping_sec,imp_sens,vel_sens) VALUES (?,0,0.65,0.55,?,?,?,?,?,?,?,?,?,?,?);", -1, &s, nullptr) == SQLITE_OK) {
        BindP(s, 1, v); sqlite3_step(s); sqlite3_finalize(s);
        if (out_ids) *out_ids = { sqlite3_last_insert_rowid(cx) };
    }
}
void ExportCsv(const std::vector< AudItem >& list) {
    std::ofstream f("audio_presets.csv", std::ios::binary | std::ios::trunc); if (!f.is_open()) return;
    f << "\xEF\xBB\xBFpreset_id,name,source_type,waveform,base_freq_hz,harmonics_ratio,pitch_tracking,filter_type,cutoff_hz,resonance_q,damping_sec,vel_to_gain,vel_to_cutoff\n";
    for (const auto& v : list) f << v.id << "," << v.name << "," << v.src << "," << v.wav << "," << v.bf << "," << v.hm << "," << v.pt << "," << v.flt << "," << v.cut << "," << v.rq << "," << v.dmp << "," << v.vg << "," << v.vc << "\n";
}
void ImportCsv(sqlite3* c) {
    std::ifstream f("audio_presets.csv", std::ios::binary); if (!c || !f.is_open()) return;
    std::string ln; bool hd = true;
    while (std::getline(f, ln)) {
        if (!ln.empty() && ln.back() == '\r') ln.pop_back();
        if (hd) { hd = false; if (ln.find("preset_id") != std::string::npos) continue; }
        std::stringstream ss(ln); std::string t; std::vector< std::string > k; while (std::getline(ss, t, ',')) k.push_back(t);
        if (k.size() < 13) continue;
        AudItem v{ std::atoll(k[0].c_str()), k[1], std::atoi(k[2].c_str()), std::atoi(k[3].c_str()), std::atoi(k[7].c_str()), (float)std::atof(k[4].c_str()), (float)std::atof(k[5].c_str()), (float)std::atof(k[6].c_str()), (float)std::atof(k[8].c_str()), (float)std::atof(k[9].c_str()), (float)std::atof(k[10].c_str()), (float)std::atof(k[11].c_str()), (float)std::atof(k[12].c_str()) };
        sqlite3_stmt* st = nullptr;
        if (sqlite3_prepare_v2(c, "INSERT INTO audio_presets (id,name,source_type,waveform,freq,harmonics_ratio,pitch_tracking,filter_type,cutoff_hz,resonance_q,damping_sec,imp_sens,vel_sens) VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?) ON CONFLICT(id) DO UPDATE SET name=excluded.name,source_type=excluded.source_type,waveform=excluded.waveform,freq=excluded.freq,harmonics_ratio=excluded.harmonics_ratio,pitch_tracking=excluded.pitch_tracking,filter_type=excluded.filter_type,cutoff_hz=excluded.cutoff_hz,resonance_q=excluded.resonance_q,damping_sec=excluded.damping_sec,imp_sens=excluded.imp_sens,vel_sens=excluded.vel_sens;", -1, &st, nullptr) == SQLITE_OK) { sqlite3_bind_int64(st, 1, v.id); BindP(st, 2, v); sqlite3_step(st); sqlite3_finalize(st); }
    }
}
} // namespace
uint32_t g_aud_asset_ver = 1U;
uint32_t GetAudioPresetsAssetVersion() noexcept { return g_aud_asset_ver; }
bool TryTriggerAudioCooldown(int64_t, double) noexcept { return true; }
void DrawAudioComponentPanelImpl(core::Database& db, WorldViewportInstance& vp, bool is_active) {
    const ImVec2 p_pos = ImGui::GetWindowPos(), p_sz = ImGui::GetWindowSize();
    ClampSubPanelInParent(p_pos, p_sz, 610.0f, 440.0f);
    if (!ImGui::Begin(("音訊組件 (A)##AudioM_" + std::to_string(vp.viewport_id)).c_str(), &vp.show_audio_comp_panel)) { KeepSubPanelInsideAndTop(p_pos, p_sz, is_active); ImGui::End(); return; }
    if (db.IsOpen()) db.WithConnection([](sqlite3* c) { EnsureSchema(c); });
    static std::vector< AudItem > items; static int tab = 0, sel = 0, anc = 0; static std::set< int64_t > sids;
    static AudItem cur{ 0, "新音訊" }; static char nbuf[64] = "新音訊";
    items.clear();
    if (db.IsOpen()) db.WithConnection([&](sqlite3* cx) {
        sqlite3_stmt* st = nullptr;
        if (cx && sqlite3_prepare_v2(cx, "SELECT id,name,source_type,waveform,filter_type,freq,harmonics_ratio,pitch_tracking,cutoff_hz,resonance_q,damping_sec,imp_sens,vel_sens FROM audio_presets ORDER BY id ASC;", -1, &st, nullptr) == SQLITE_OK) {
            while (sqlite3_step(st) == SQLITE_ROW) { const auto* nm = sqlite3_column_text(st, 1); items.push_back({ sqlite3_column_int64(st, 0), nm ? (const char*)nm : "", std::clamp(sqlite3_column_int(st, 2), 0, 4), std::clamp(sqlite3_column_int(st, 3), 0, 6), std::clamp(sqlite3_column_int(st, 4), 0, 3), (float)sqlite3_column_double(st, 5), (float)sqlite3_column_double(st, 6), (float)sqlite3_column_double(st, 7), (float)sqlite3_column_double(st, 8), (float)sqlite3_column_double(st, 9), (float)sqlite3_column_double(st, 10), (float)sqlite3_column_double(st, 11), (float)sqlite3_column_double(st, 12) }); }
            sqlite3_finalize(st);
        }
    });
    const auto& active_list = (tab == 0) ? items : BuiltinPresets();
    if (!active_list.empty() && sids.empty()) { sel = std::clamp(sel, 0, (int)active_list.size() - 1); cur = active_list[(size_t)sel]; sids.insert(cur.id); std::snprintf(nbuf, sizeof(nbuf), "%s", cur.name.c_str()); }

    ImGui::BeginChild("##AudL", ImVec2(180.0f, 0.0f), true);
    if (ImGui::BeginTabBar("##AudTabs")) {
        if (ImGui::BeginTabItem("音訊列表")) { if (tab != 0) { tab = 0; sids.clear(); sel = anc = 0; } ImGui::EndTabItem(); }
        if (ImGui::BeginTabItem("預設音訊")) { if (tab != 1) { tab = 1; sids.clear(); sel = anc = 0; } ImGui::EndTabItem(); }
        ImGui::EndTabBar();
    }
    ImGui::BeginChild("##AudLst", ImVec2(0.0f, std::max(50.0f, ImGui::GetContentRegionAvail().y - 62.0f)), false);
    for (int i = 0; i < (int)active_list.size(); ++i) {
        const int64_t iid = active_list[(size_t)i].id;
        if (ImGui::Selectable(("#" + std::to_string(i + 1) + " " + active_list[(size_t)i].name + "##ai_" + std::to_string(iid)).c_str(), sids.count(iid) > 0)) {
            const ImGuiIO& mio = ImGui::GetIO();
            if (mio.KeyShift) { if (!mio.KeyCtrl) sids.clear(); int a = std::clamp(anc, 0, (int)active_list.size() - 1); for (int k = std::min(a, i); k <= std::max(a, i); ++k) sids.insert(active_list[(size_t)k].id); }
            else if (mio.KeyCtrl) { if (sids.count(iid)) sids.erase(iid); else sids.insert(iid); anc = i; }
            else { sids = { iid }; anc = i; }
            sel = i; cur = active_list[(size_t)i]; std::snprintf(nbuf, sizeof(nbuf), "%s", cur.name.c_str());
        }
    }
    ImGui::EndChild(); cur.name = nbuf[0] ? nbuf : "新音訊";
    const float bw2 = (ImGui::GetContentRegionAvail().x - 4.0f) * 0.5f;
    if (ImGui::Button("\u8907\u88fd", ImVec2(bw2, 26.0f)) && !active_list.empty() && db.IsOpen()) {
        AudItem cp = active_list[(size_t)std::clamp(sel, 0, (int)active_list.size() - 1)]; cp.name += "_\u8907\u88fd"; tab = 0;
        db.WithConnection([&](sqlite3* cx) { InsertPreset(cx, cp, &sids); }); sel = (int)items.size(); anc = sel; cur = cp; std::snprintf(nbuf, sizeof(nbuf), "%s", cur.name.c_str()); ++g_aud_asset_ver;
    }
    ImGui::SameLine(0.0f, 4.0f);
    if (ImGui::Button("\u522a\u9664", ImVec2(bw2, 26.0f)) && tab == 0 && !sids.empty() && db.IsOpen()) { db.WithConnection([&](sqlite3* cx) { for (int64_t d : sids) { sqlite3_stmt* s = nullptr; if (cx && sqlite3_prepare_v2(cx, "DELETE FROM audio_presets WHERE id=?;", -1, &s, nullptr) == SQLITE_OK) { sqlite3_bind_int64(s, 1, d); sqlite3_step(s); sqlite3_finalize(s); } } }); sids.clear(); sel = anc = 0; ++g_aud_asset_ver; }

    if (ImGui::Button("\u532f\u51fa", ImVec2(bw2, 24.0f))) ExportCsv(active_list);
    ImGui::SameLine(0.0f, 4.0f);
    if (ImGui::Button("\u532f\u5165", ImVec2(bw2, 24.0f)) && db.IsOpen()) { tab = 0; db.WithConnection([](sqlite3* cx) { ImportCsv(cx); }); ++g_aud_asset_ver; }
    ImGui::EndChild(); ImGui::SameLine();

    ImGui::BeginChild("##AudR", ImVec2(0.0f, 0.0f), true);
    std::array< const char*, 5 > srcs{ "Oscillator (波形)", "Modal (剛體共鳴)", "Noise (氣流雜訊)", "Karplus-Strong 弦樂波導", "Trichord 三弦耦合" };
    std::array< const char*, 7 > waves{ "Sine", "Tri", "Saw", "Square", "White", "Pink", "Brown" };
    std::array< const char*, 4 > flts{ "LowPass", "HighPass", "BandPass", "Formant" };
    ImGui::InputText("\u540d\u7a31", nbuf, sizeof(nbuf)); ImGui::Combo("發聲源類型", &cur.src, srcs.data(), 5); ImGui::Combo("\u6ce2\u5f62/\u96dc\u8a0a\u8272\u5f69", &cur.wav, waves.data(), 7);
    ImGui::SliderFloat("\u56fa\u6709\u57fa\u983b (Hz)", &cur.bf, 20.0f, 4000.0f, "%.1f"); ImGui::SliderFloat("\u6cdb\u97f3/\u6750\u8cea\u4fc2\u6578", &cur.hm, 0.2f, 3.0f, "%.2f"); ImGui::SliderFloat("\u97f3\u9ad8\u8ddf\u96a8\u5ea6", &cur.pt, 0.0f, 1.0f, "%.2f");
    ImGui::Separator(); ImGui::Combo("\u6ffe\u6ce2\u5668\u985e\u578b", &cur.flt, flts.data(), 4); ImGui::SliderFloat("\u5171\u9cf4\u4e2d\u5fc3\u983b\u7387 (Hz)", &cur.cut, 40.0f, 12000.0f, "%.0f"); ImGui::SliderFloat("\u5171\u9cf4\u92b3\u5229\u5ea6 (Q)", &cur.rq, 0.5f, 16.0f, "%.2f");
    ImGui::Separator(); ImGui::SliderFloat("\u6750\u8cea\u963b\u5c3c\u8870\u6e1b (\u79d2)", &cur.dmp, 0.02f, 8.0f, "%.2f"); ImGui::SliderFloat("\u529b\u5ea6\u2192\u97f3\u91cf\u9748\u654f\u5ea6", &cur.vg, 0.0f, 1.0f, "%.2f"); ImGui::SliderFloat("\u529b\u5ea6\u2192\u4eae\u5ea6\u9748\u654f\u5ea6", &cur.vc, 0.0f, 1.0f, "%.2f");
    const float rw = (ImGui::GetContentRegionAvail().x - 6.0f) * 0.5f;
    if (ImGui::Button("\u5132\u5b58", ImVec2(rw, 28.0f)) && db.IsOpen()) {
        if (tab == 0 && !items.empty()) { const int64_t tid = items[(size_t)std::clamp(sel, 0, (int)items.size()-1)].id; db.WithConnection([&](sqlite3* cx) { sqlite3_stmt* s = nullptr; if (cx && sqlite3_prepare_v2(cx, "UPDATE audio_presets SET name=?,source_type=?,waveform=?,freq=?,harmonics_ratio=?,pitch_tracking=?,filter_type=?,cutoff_hz=?,resonance_q=?,damping_sec=?,imp_sens=?,vel_sens=? WHERE id=?;", -1, &s, nullptr) == SQLITE_OK) { BindP(s, 1, cur); sqlite3_bind_int64(s, 13, tid); sqlite3_step(s); sqlite3_finalize(s); } }); }
        else { tab = 0; db.WithConnection([&](sqlite3* cx) { InsertPreset(cx, cur, &sids); }); sel = (int)items.size(); anc = sel; }
        ++g_aud_asset_ver;
    }
    ImGui::SameLine(0.0f, 6.0f);
    if (ImGui::Button("\u8a66\u807d", ImVec2(rw, 28.0f))) {
        core::AudioTriggerEvent ev{}; ev.kind = (cur.src == 1) ? core::AudioEventKind::ModalImpact : core::AudioEventKind::ScoreNote;
        ev.preset_id = (cur.id < 0) ? static_cast<uint16_t>(-cur.id) : static_cast<uint16_t>(std::clamp<int64_t>(cur.id + 16, 17, 65535));
        ev.excitation_type = (cur.src == 2) ? 4U : ((cur.src == 1) ? 1U : 0U);
        ev.frequency_hz = cur.bf; ev.amplitude = 0.85f; ev.duration_sec = cur.dmp;
        vp.cached_snapshot.audio_events.push_back(ev);
    }
    ImGui::EndChild(); KeepSubPanelInsideAndTop(p_pos, p_sz, is_active); ImGui::End();
}
} // namespace ui
