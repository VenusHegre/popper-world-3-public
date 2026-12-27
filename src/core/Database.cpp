#define NOMINMAX
#include "core/Database.h"
#include "core/KnowledgeGraphRepo.h"
#include <algorithm>
#include <sqlite3.h>
#include "core/CommandQueue.h"
#include "core/ICommandSink.h"

namespace core {

    namespace {
        std::string SafeColumnText(sqlite3_stmt* stmt, int col) {
            const unsigned char* txt = sqlite3_column_text(stmt, col);
            return txt ? reinterpret_cast< const char*>(txt) : std::string();
        }
    } // namespace

    Database::~Database() { Close(); }

    bool Database::Open(const std::string& db_path) {
        std::lock_guard< std::mutex> lock(db_mutex_);
        if (db_) { sqlite3_close(db_); db_ = nullptr; }
        db_path_ = db_path;
        if (sqlite3_open_v2(db_path_.c_str(), &db_, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_FULLMUTEX, nullptr) != SQLITE_OK) {
            last_error_ = db_ ? sqlite3_errmsg(db_) : "sqlite3_open_v2 failed";
            if (db_) { sqlite3_close(db_); db_ = nullptr; }
            return false;
        }
        sqlite3_busy_timeout(db_, 3000);
        char* err_msg = nullptr;
        if (sqlite3_exec(db_, "PRAGMA journal_mode=WAL;PRAGMA synchronous=NORMAL;PRAGMA foreign_keys=ON;", nullptr, nullptr, &err_msg) != SQLITE_OK) {
            last_error_ = err_msg ? err_msg : "PRAGMA setup failed";
            if (err_msg) sqlite3_free(err_msg);
            return false;
        }
        if (!InitializeSchema()) return false;
        SeedInitialKnowledgeGraph();
        return true;
    }

    void Database::Close() {
        std::lock_guard< std::mutex> lock(db_mutex_);
        if (db_) { sqlite3_exec(db_, "PRAGMA wal_checkpoint(TRUNCATE);", nullptr, nullptr, nullptr); sqlite3_close(db_); db_ = nullptr; }
    }

    bool Database::IsOpen() const noexcept { std::lock_guard< std::mutex> lock(db_mutex_); return db_ != nullptr; }
    std::string Database::GetLastError() const { std::lock_guard< std::mutex> lock(db_mutex_); return last_error_; }

    bool Database::InitializeSchema() {
        const char* ddl =
            "CREATE TABLE IF NOT EXISTS quads (id INTEGER PRIMARY KEY AUTOINCREMENT, subject TEXT NOT NULL, predicate TEXT NOT NULL,"
            " object TEXT NOT NULL, graph_name TEXT NOT NULL DEFAULT '因果網', timestamp_tick INTEGER NOT NULL DEFAULT 0, source_ref TEXT NOT NULL DEFAULT '');"
            "CREATE INDEX IF NOT EXISTS idx_quads_subject ON quads(subject); CREATE INDEX IF NOT EXISTS idx_quads_object ON quads(object);"
            "CREATE TABLE IF NOT EXISTS world_snapshots_v2 (slot_name TEXT NOT NULL, entity_id INTEGER NOT NULL, name TEXT NOT NULL, body_kind INTEGER NOT NULL DEFAULT 0,"
            " pos_x REAL NOT NULL, pos_y REAL NOT NULL, pos_z REAL NOT NULL, rot_x REAL NOT NULL, rot_y REAL NOT NULL, rot_z REAL NOT NULL,"
            " scl_x REAL NOT NULL, scl_y REAL NOT NULL, scl_z REAL NOT NULL, col_r REAL NOT NULL, col_g REAL NOT NULL, col_b REAL NOT NULL, col_a REAL NOT NULL,"
            " orb_parent INTEGER NOT NULL DEFAULT 0, orb_a REAL NOT NULL DEFAULT 0.0, orb_e REAL NOT NULL DEFAULT 0.0, orb_i REAL NOT NULL DEFAULT 0.0,"
            " orb_raan REAL NOT NULL DEFAULT 0.0, orb_argp REAL NOT NULL DEFAULT 0.0, orb_m0 REAL NOT NULL DEFAULT 0.0, orb_period REAL NOT NULL DEFAULT 0.0,"
            " orb_radius REAL NOT NULL DEFAULT 0.5, orb_rot_period REAL NOT NULL DEFAULT 0.0, orb_tilt REAL NOT NULL DEFAULT 0.0, orb_init_rot REAL NOT NULL DEFAULT 0.0, anchor_body INTEGER NOT NULL DEFAULT 0, state_flags INTEGER NOT NULL DEFAULT 1, saved_tick INTEGER NOT NULL, saved_sim_time REAL NOT NULL DEFAULT 0.0, PRIMARY KEY (slot_name, entity_id));"
            "CREATE TABLE IF NOT EXISTS ephemeris_anchors (id INTEGER PRIMARY KEY AUTOINCREMENT, body_entity_id INTEGER NOT NULL,"
            " julian_day REAL NOT NULL, offset_x REAL NOT NULL DEFAULT 0.0, offset_y REAL NOT NULL DEFAULT 0.0, offset_z REAL NOT NULL DEFAULT 0.0,"
            " source_note TEXT NOT NULL DEFAULT '');"
            "CREATE INDEX IF NOT EXISTS idx_ephemeris_body_jd ON ephemeris_anchors(body_entity_id, julian_day);";
        char* err_msg = nullptr;
        if (sqlite3_exec(db_, ddl, nullptr, nullptr, &err_msg) != SQLITE_OK) { if (err_msg) sqlite3_free(err_msg); return false; }
        {
            sqlite3_stmt* chk = nullptr;
            if (sqlite3_prepare_v2(db_, "SELECT COUNT(*) FROM world_snapshots_v2;", -1, &chk, nullptr) == SQLITE_OK) {
                if (sqlite3_step(chk) == SQLITE_ROW && sqlite3_column_int(chk, 0) == 0) {
                    sqlite3_finalize(chk);
                    sqlite3_exec(db_, "DROP TABLE IF EXISTS world_snapshots_v2;", nullptr, nullptr, nullptr);
                    sqlite3_exec(db_, ddl, nullptr, nullptr, nullptr);
                } else {
                    sqlite3_finalize(chk);
                }
            }
        }
        const char* alters[] = {
            "ALTER TABLE quads ADD COLUMN ccl_code TEXT NOT NULL DEFAULT '000';",
            "ALTER TABLE quads ADD COLUMN when_jd REAL NOT NULL DEFAULT 0.0;",
            "ALTER TABLE quads ADD COLUMN where_s2 INTEGER NOT NULL DEFAULT 0;",
            "ALTER TABLE quads ADD COLUMN source_quad_id INTEGER NOT NULL DEFAULT 0;",
            "CREATE INDEX IF NOT EXISTS idx_quads_ccl ON quads(ccl_code);",
            "CREATE INDEX IF NOT EXISTS idx_quads_source ON quads(source_quad_id);",
            "ALTER TABLE world_snapshots_v2 ADD COLUMN orb_rot_period REAL NOT NULL DEFAULT 0.0;",
            "ALTER TABLE world_snapshots_v2 ADD COLUMN orb_tilt REAL NOT NULL DEFAULT 0.0;",
            "ALTER TABLE world_snapshots_v2 ADD COLUMN orb_init_rot REAL NOT NULL DEFAULT 0.0;",
            "ALTER TABLE world_snapshots_v2 ADD COLUMN anchor_body INTEGER NOT NULL DEFAULT 0;",
            "ALTER TABLE world_snapshots_v2 ADD COLUMN state_flags INTEGER NOT NULL DEFAULT 1;",
            "ALTER TABLE world_snapshots_v2 ADD COLUMN saved_sim_time REAL NOT NULL DEFAULT 0.0;",
            "CREATE TABLE IF NOT EXISTS component_schemas (id INTEGER PRIMARY KEY AUTOINCREMENT, category TEXT NOT NULL, name TEXT NOT NULL, mode_idx INTEGER NOT NULL DEFAULT 0, param_a REAL NOT NULL DEFAULT 1.0, param_b REAL NOT NULL DEFAULT 0.0);",
            "CREATE TABLE IF NOT EXISTS archetype_presets (id INTEGER PRIMARY KEY AUTOINCREMENT, name TEXT NOT NULL, v_id INTEGER DEFAULT 0, m_id INTEGER DEFAULT 0, p_id INTEGER DEFAULT 0);",
            "CREATE TABLE IF NOT EXISTS archetype_slots (arch_id INTEGER NOT NULL, slot_idx INTEGER NOT NULL, cat TEXT NOT NULL, comp_id INTEGER NOT NULL, PRIMARY KEY(arch_id, slot_idx));",
            "UPDATE component_schemas SET category='R' WHERE category='P';",
            "UPDATE archetype_slots SET cat='A' WHERE cat='M';",
            "UPDATE archetype_slots SET cat='R' WHERE cat='P';",
            "INSERT OR IGNORE INTO archetype_slots (arch_id, slot_idx, cat, comp_id) SELECT id, 0, 'V', v_id FROM archetype_presets WHERE v_id != 0;",
            "INSERT OR IGNORE INTO archetype_slots (arch_id, slot_idx, cat, comp_id) SELECT id, 1, 'A', m_id FROM archetype_presets WHERE m_id != 0;",
            "INSERT OR IGNORE INTO archetype_slots (arch_id, slot_idx, cat, comp_id) SELECT id, 2, 'R', p_id FROM archetype_presets WHERE p_id != 0;",
            "ALTER TABLE archetype_presets ADD COLUMN category_idx INTEGER NOT NULL DEFAULT 2;",
            "ALTER TABLE archetype_presets ADD COLUMN lifecycle_mode INTEGER NOT NULL DEFAULT 0;",
            "ALTER TABLE archetype_presets ADD COLUMN lifetime_ticks INTEGER NOT NULL DEFAULT 16;",
            "ALTER TABLE archetype_slots ADD COLUMN semantic_tag TEXT NOT NULL DEFAULT '';",
            "ALTER TABLE archetype_slots ADD COLUMN default_enabled INTEGER NOT NULL DEFAULT 1;"
        };
        for (const char* sql : alters) {
            char* alt_err = nullptr;
            if (sqlite3_exec(db_, sql, nullptr, nullptr, &alt_err) != SQLITE_OK && alt_err) {
                std::string msg(alt_err);
                sqlite3_free(alt_err);
                if (msg.find("duplicate column") == std::string::npos) {
                    std::fprintf(stderr, "[Database] Schema migration warning: %s\n", msg.c_str());
                }
            }
        }
        return true;
    }

    void Database::SeedInitialKnowledgeGraph() {
        sqlite3_stmt* stmt = nullptr;
        if (sqlite3_prepare_v2(db_, "SELECT COUNT(*) FROM quads;", -1, &stmt, nullptr) != SQLITE_OK) return;
        int count = (sqlite3_step(stmt) == SQLITE_ROW) ? sqlite3_column_int(stmt, 0) : 0;
        sqlite3_finalize(stmt);
        if (count > 0) return;
        sqlite3_exec(db_, "INSERT INTO quads (subject, predicate, object, graph_name, timestamp_tick, source_ref) VALUES "
            "('太陽輻射與地球自轉','驅動','大氣環流與洋流邊界','因果網',0,'自然科學：地球物理模型'),"
            "('大氣環流與洋流邊界','塑造','麥卡托水文與可耕地分布','因果網',16,'自然科學：水文地貌層'),"
            "('麥卡托水文與可耕地分布','影響','早期聚落與資源節點','因果網',32,'社會科學：人口與聚落演化'),"
            "('早期聚落與資源節點','產生','邊界爭端與外交條約','已知鏈',48,'5W1H：歷史事件溯源'),"
            "('邊界爭端與外交條約','觸發','RTS 戰術部署與後勤補給','因果網',64,'軍事與戰略推演層'),"
            "('觀察者角色','記錄於','世界原點 (0, 0, 0) 勘查日誌','筆記本',80,'時空座標：Tick 80');", nullptr, nullptr, nullptr);
    }

    bool Database::InsertEphemerisAnchor(uint32_t body_entity_id, double julian_day, const std::array< double, 3>& offset_ssb, const std::string& source_note) {
        std::lock_guard< std::mutex> lock(db_mutex_);
        if (!db_ || body_entity_id == kInvalidEntityId) return false;
        sqlite3_stmt* stmt = nullptr;
        if (sqlite3_prepare_v2(db_, "INSERT INTO ephemeris_anchors (body_entity_id, julian_day, offset_x, offset_y, offset_z, source_note) VALUES (?, ?, ?, ?, ?, ?);", -1, &stmt, nullptr) != SQLITE_OK) return false;
        sqlite3_bind_int64(stmt, 1, static_cast< sqlite3_int64>(body_entity_id));
        sqlite3_bind_double(stmt, 2, julian_day);
        sqlite3_bind_double(stmt, 3, offset_ssb.at(0)); sqlite3_bind_double(stmt, 4, offset_ssb.at(1)); sqlite3_bind_double(stmt, 5, offset_ssb.at(2));
        sqlite3_bind_text(stmt, 6, source_note.c_str(), -1, SQLITE_TRANSIENT);
        const bool ok = (sqlite3_step(stmt) == SQLITE_DONE); sqlite3_finalize(stmt); return ok;
    }

    bool Database::DeleteEphemerisAnchor(int64_t id) {
        std::lock_guard< std::mutex> lock(db_mutex_);
        if (!db_) return false;
        sqlite3_stmt* stmt = nullptr;
        if (sqlite3_prepare_v2(db_, "DELETE FROM ephemeris_anchors WHERE id = ?;", -1, &stmt, nullptr) != SQLITE_OK) return false;
        sqlite3_bind_int64(stmt, 1, static_cast< sqlite3_int64>(id));
        const bool ok = (sqlite3_step(stmt) == SQLITE_DONE); sqlite3_finalize(stmt); return ok;
    }
    std::vector< EphemerisAnchor> Database::QueryEphemerisAnchors(uint32_t body_entity_id) const {
        std::lock_guard< std::mutex> lock(db_mutex_);
        std::vector< EphemerisAnchor> out;
        if (!db_) return out;
        const bool filter_body = (body_entity_id != kInvalidEntityId);
        const char* sql = filter_body
            ? "SELECT id, body_entity_id, julian_day, offset_x, offset_y, offset_z, source_note FROM ephemeris_anchors WHERE body_entity_id = ? ORDER BY julian_day ASC;"
            : "SELECT id, body_entity_id, julian_day, offset_x, offset_y, offset_z, source_note FROM ephemeris_anchors ORDER BY body_entity_id ASC, julian_day ASC;";
        sqlite3_stmt* stmt = nullptr;
        if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK) return out;
        if (filter_body) sqlite3_bind_int64(stmt, 1, static_cast< sqlite3_int64>(body_entity_id));
        while (sqlite3_step(stmt) == SQLITE_ROW) {
            EphemerisAnchor a{};
            a.id = sqlite3_column_int64(stmt, 0); a.body_entity_id = static_cast< uint32_t>(sqlite3_column_int64(stmt, 1));
            a.julian_day = sqlite3_column_double(stmt, 2);
            a.offset_ssb = { sqlite3_column_double(stmt, 3), sqlite3_column_double(stmt, 4), sqlite3_column_double(stmt, 5) };
            a.source_note = SafeColumnText(stmt, 6); out.push_back(std::move(a));
        }
        sqlite3_finalize(stmt); return out;
    }

    bool Database::SaveWorldSnapshot(const WorldSnapshot& snapshot, const std::string& slot_name) {
        std::lock_guard< std::mutex> lock(db_mutex_);
        if (!db_) return false;
        if (snapshot.objects.empty()) return true;
        sqlite3_exec(db_, "BEGIN IMMEDIATE TRANSACTION;", nullptr, nullptr, nullptr);
        sqlite3_stmt* del_stmt = nullptr;
        if (sqlite3_prepare_v2(db_, "DELETE FROM world_snapshots_v2 WHERE slot_name = ?;", -1, &del_stmt, nullptr) == SQLITE_OK) {
            sqlite3_bind_text(del_stmt, 1, slot_name.c_str(), -1, SQLITE_TRANSIENT); sqlite3_step(del_stmt); sqlite3_finalize(del_stmt);
        }
        const char* ins_sql =
            "INSERT INTO world_snapshots_v2 (slot_name, entity_id, name, body_kind, pos_x, pos_y, pos_z, rot_x, rot_y, rot_z, scl_x, scl_y, scl_z,"
            " col_r, col_g, col_b, col_a, orb_parent, orb_a, orb_e, orb_i, orb_raan, orb_argp, orb_m0, orb_period, orb_radius,"
            " orb_rot_period, orb_tilt, orb_init_rot, anchor_body, state_flags, saved_tick, saved_sim_time)"
            " VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?);";
        sqlite3_stmt* ins_stmt = nullptr;
        if (sqlite3_prepare_v2(db_, ins_sql, -1, &ins_stmt, nullptr) != SQLITE_OK) { last_error_ = sqlite3_errmsg(db_); std::fprintf(stderr, "[Database] SaveWorldSnapshot prepare failed: %s\n", last_error_.c_str()); sqlite3_exec(db_, "ROLLBACK;", nullptr, nullptr, nullptr); return false; }
        for (const auto& obj : snapshot.objects) {
            sqlite3_reset(ins_stmt); sqlite3_clear_bindings(ins_stmt);
            sqlite3_bind_text(ins_stmt, 1, slot_name.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_int64(ins_stmt, 2, static_cast< sqlite3_int64>(obj.entity_id));
            sqlite3_bind_text(ins_stmt, 3, obj.name.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_int(ins_stmt, 4, static_cast< int>(obj.body_kind));
            sqlite3_bind_double(ins_stmt, 5, obj.position.x); sqlite3_bind_double(ins_stmt, 6, obj.position.y); sqlite3_bind_double(ins_stmt, 7, obj.position.z);
            sqlite3_bind_double(ins_stmt, 8, obj.rotation.x); sqlite3_bind_double(ins_stmt, 9, obj.rotation.y); sqlite3_bind_double(ins_stmt, 10, obj.rotation.z);
            sqlite3_bind_double(ins_stmt, 11, obj.scale.x); sqlite3_bind_double(ins_stmt, 12, obj.scale.y); sqlite3_bind_double(ins_stmt, 13, obj.scale.z);
            sqlite3_bind_double(ins_stmt, 14, obj.color.at(0)); sqlite3_bind_double(ins_stmt, 15, obj.color.at(1)); sqlite3_bind_double(ins_stmt, 16, obj.color.at(2)); sqlite3_bind_double(ins_stmt, 17, obj.color.at(3));
            sqlite3_bind_int64(ins_stmt, 18, static_cast< sqlite3_int64>(obj.orbit.parent_entity_id));
            sqlite3_bind_double(ins_stmt, 19, obj.orbit.semi_major_axis); sqlite3_bind_double(ins_stmt, 20, obj.orbit.eccentricity);
            sqlite3_bind_double(ins_stmt, 21, obj.orbit.inclination_deg); sqlite3_bind_double(ins_stmt, 22, obj.orbit.raan_deg);
            sqlite3_bind_double(ins_stmt, 23, obj.orbit.arg_periapsis_deg); sqlite3_bind_double(ins_stmt, 24, obj.orbit.mean_anomaly_epoch_deg);
            sqlite3_bind_double(ins_stmt, 25, obj.orbit.orbital_period_sec); sqlite3_bind_double(ins_stmt, 26, obj.orbit.body_radius);
            sqlite3_bind_double(ins_stmt, 27, obj.orbit.rotation_period_sec); sqlite3_bind_double(ins_stmt, 28, obj.orbit.axial_tilt_deg);
            sqlite3_bind_double(ins_stmt, 29, obj.orbit.initial_rotation_deg);
            sqlite3_bind_int64(ins_stmt, 30, static_cast< sqlite3_int64>(obj.anchor_body_id));
            sqlite3_bind_int(ins_stmt, 31, static_cast< int>(obj.state_flags));
            sqlite3_bind_int64(ins_stmt, 32, static_cast< sqlite3_int64>(snapshot.tick));
            sqlite3_bind_double(ins_stmt, 33, snapshot.sim_time_sec);
            if (sqlite3_step(ins_stmt) != SQLITE_DONE) { last_error_ = sqlite3_errmsg(db_); std::fprintf(stderr, "[Database] SaveWorldSnapshot step failed: %s\n", last_error_.c_str()); sqlite3_finalize(ins_stmt); sqlite3_exec(db_, "ROLLBACK;", nullptr, nullptr, nullptr); return false; }
        }
        sqlite3_finalize(ins_stmt); sqlite3_exec(db_, "COMMIT; PRAGMA wal_checkpoint(TRUNCATE);", nullptr, nullptr, nullptr); std::printf("[Database] Saved slot=%s objects=%zu\n", slot_name.c_str(), snapshot.objects.size()); return true;
    }
    bool Database::LoadWorldSnapshot(ICommandSink& sink, uint64_t client_tick, const std::string& slot_name) {
        std::lock_guard< std::mutex> lock(db_mutex_);
        if (!db_) return false;
        const char* sql =
            "SELECT entity_id, name, body_kind, pos_x, pos_y, pos_z, rot_x, rot_y, rot_z, scl_x, scl_y, scl_z,"
            " col_r, col_g, col_b, col_a, orb_parent, orb_a, orb_e, orb_i, orb_raan, orb_argp, orb_m0, orb_period, orb_radius,"
            " orb_rot_period, orb_tilt, orb_init_rot, anchor_body, state_flags FROM world_snapshots_v2 WHERE slot_name = ? ORDER BY entity_id ASC;";
        sqlite3_stmt* stmt = nullptr;
        if (sqlite3_prepare_v2(db_, sql, -1, &stmt, nullptr) != SQLITE_OK) return false;
        sqlite3_bind_text(stmt, 1, slot_name.c_str(), -1, SQLITE_TRANSIENT);
        struct LoadedItem {
            uint32_t entity_id = 0; uint32_t anchor_body_id = 0; uint8_t state_flags = 1;
            std::string name; CelestialBodyKind kind = CelestialBodyKind::None;
            std::array< float, 3> pos{}; std::array< float, 3> rot{}; std::array< float, 3> scl{}; std::array< float, 4> col{}; OrbitParams orb{};
        };
        std::vector< LoadedItem> items;
        while (sqlite3_step(stmt) == SQLITE_ROW) {
            LoadedItem it{}; it.entity_id = static_cast< uint32_t>(sqlite3_column_int64(stmt, 0)); it.name = SafeColumnText(stmt, 1);
            it.kind = static_cast< CelestialBodyKind>(sqlite3_column_int(stmt, 2));
            it.pos = { static_cast< float>(sqlite3_column_double(stmt, 3)), static_cast< float>(sqlite3_column_double(stmt, 4)), static_cast< float>(sqlite3_column_double(stmt, 5)) };
            it.rot = { static_cast< float>(sqlite3_column_double(stmt, 6)), static_cast< float>(sqlite3_column_double(stmt, 7)), static_cast< float>(sqlite3_column_double(stmt, 8)) };
            it.scl = { static_cast< float>(sqlite3_column_double(stmt, 9)), static_cast< float>(sqlite3_column_double(stmt, 10)), static_cast< float>(sqlite3_column_double(stmt, 11)) };
            it.col = { static_cast< float>(sqlite3_column_double(stmt, 12)), static_cast< float>(sqlite3_column_double(stmt, 13)), static_cast< float>(sqlite3_column_double(stmt, 14)), static_cast< float>(sqlite3_column_double(stmt, 15)) };
            it.orb.parent_entity_id = static_cast< uint32_t>(sqlite3_column_int64(stmt, 16));
            it.orb.semi_major_axis = sqlite3_column_double(stmt, 17); it.orb.eccentricity = sqlite3_column_double(stmt, 18);
            it.orb.inclination_deg = sqlite3_column_double(stmt, 19); it.orb.raan_deg = sqlite3_column_double(stmt, 20);
            it.orb.arg_periapsis_deg = sqlite3_column_double(stmt, 21); it.orb.mean_anomaly_epoch_deg = sqlite3_column_double(stmt, 22);
            it.orb.orbital_period_sec = sqlite3_column_double(stmt, 23); it.orb.body_radius = sqlite3_column_double(stmt, 24);
            it.orb.rotation_period_sec = sqlite3_column_double(stmt, 25); it.orb.axial_tilt_deg = sqlite3_column_double(stmt, 26); it.orb.initial_rotation_deg = sqlite3_column_double(stmt, 27);
            it.anchor_body_id = static_cast< uint32_t>(sqlite3_column_int64(stmt, 28)); it.state_flags = static_cast< uint8_t>(sqlite3_column_int(stmt, 29));
            items.push_back(std::move(it));
        }
        sqlite3_finalize(stmt);
        if (items.empty()) return false;
        WorldCommand clear_cmd{}; clear_cmd.type = CommandType::ClearScene; clear_cmd.client_tick = client_tick; sink.SubmitCommand(clear_cmd);
        for (const auto& it : items) {
            WorldCommand spawn{}; spawn.client_tick = client_tick; spawn.target_entity_id = it.entity_id; spawn.color = it.col; spawn.state_flags = it.state_flags; spawn.SetText(it.name.c_str());
            if (it.kind == CelestialBodyKind::None) { spawn.type = CommandType::SpawnCube; spawn.vec3_a = it.pos; spawn.vec3_b = it.rot; spawn.vec3_c = it.scl; }
            else {
                spawn.type = CommandType::SpawnCelestialBody; spawn.aux_id = it.orb.parent_entity_id; spawn.enum_val = static_cast< uint8_t>(it.kind);
                spawn.dvec4_a = { it.orb.semi_major_axis, it.orb.eccentricity, it.orb.inclination_deg, it.orb.raan_deg };
                spawn.dvec4_b = { it.orb.arg_periapsis_deg, it.orb.mean_anomaly_epoch_deg, it.orb.orbital_period_sec, it.orb.body_radius };
                spawn.dvec4_c = { it.orb.rotation_period_sec, it.orb.axial_tilt_deg, it.orb.initial_rotation_deg, 0.0 };
            }
            sink.SubmitCommand(spawn);
            if (it.anchor_body_id != kInvalidEntityId) {
                WorldCommand anch{}; anch.type = CommandType::SetEntityAnchor; anch.client_tick = client_tick; anch.target_entity_id = it.entity_id; anch.aux_id = it.anchor_body_id;
                sink.SubmitCommand(anch);
            }
        }
        return true;
    }

    bool Database::InsertQuad(const std::string& s, const std::string& p, const std::string& o, const std::string& g, uint64_t t, const std::string& ref, const std::string& ccl, double jd, uint64_t s2, int64_t src_id) {
        return KnowledgeGraphRepo::InsertQuad(*this, s, p, o, g, t, ref, ccl, jd, s2, src_id);
    }
    bool Database::UpdateQuad(int64_t id, const std::string& s, const std::string& p, const std::string& o, const std::string& g, const std::string& ref, const std::string& ccl, double jd, uint64_t s2, int64_t src_id) {
        return KnowledgeGraphRepo::UpdateQuad(*this, id, s, p, o, g, ref, ccl, jd, s2, src_id);
    }
    bool Database::SaveViewportUiSettings(const std::string& skey, uint32_t tid, uint32_t bid,
                                          float rx, float ry, float mx, float my, float qx, float qy,
                                          bool sr, bool sm, bool sq, bool sb, const std::string& b_blob) {
        std::lock_guard<std::mutex> lock(db_mutex_);
        if (!db_) return false;
        sqlite3_exec(db_, "CREATE TABLE IF NOT EXISTS world_ui_settings (skey TEXT, tid INTEGER, bid INTEGER, rx REAL, ry REAL, mx REAL, my REAL, qx REAL, qy REAL, sr INTEGER, sm INTEGER, sq INTEGER, sb INTEGER, rw REAL, rh REAL, mw REAL, mh REAL, qw REAL, qh REAL, PRIMARY KEY(skey, tid, bid));", nullptr, nullptr, nullptr);
        sqlite3_exec(db_, "ALTER TABLE world_ui_settings ADD COLUMN b_blob TEXT DEFAULT '';", nullptr, nullptr, nullptr);
        sqlite3_stmt* st = nullptr;
        if (sqlite3_prepare_v2(db_, "INSERT OR REPLACE INTO world_ui_settings (skey,tid,bid,rx,ry,mx,my,qx,qy,sr,sm,sq,sb,b_blob) VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?,?);", -1, &st, nullptr) != SQLITE_OK) return false;
        sqlite3_bind_text(st, 1, skey.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_int64(st, 2, static_cast<sqlite3_int64>(tid));
        sqlite3_bind_int64(st, 3, static_cast<sqlite3_int64>(bid));
        sqlite3_bind_double(st, 4, rx); sqlite3_bind_double(st, 5, ry);
        sqlite3_bind_double(st, 6, mx); sqlite3_bind_double(st, 7, my);
        sqlite3_bind_double(st, 8, qx); sqlite3_bind_double(st, 9, qy);
        sqlite3_bind_int(st, 10, sr ? 1 : 0); sqlite3_bind_int(st, 11, sm ? 1 : 0);
        sqlite3_bind_int(st, 12, sq ? 1 : 0); sqlite3_bind_int(st, 13, sb ? 1 : 0);
        sqlite3_bind_text(st, 14, b_blob.c_str(), -1, SQLITE_TRANSIENT);
        const bool ok = (sqlite3_step(st) == SQLITE_DONE);
        sqlite3_finalize(st);
        return ok;
    }

    bool Database::DeleteQuad(int64_t id) { return KnowledgeGraphRepo::DeleteQuad(*this, id); }
    std::vector< QuadRecord> Database::QueryAllQuads(const std::string& g) const { return KnowledgeGraphRepo::QueryAllQuads(*this, g); }
    std::vector< CausalChainNode> Database::QueryCausalCTE(const std::string& r, int d, bool rev) const { return KnowledgeGraphRepo::QueryCausalCTE(*this, r, d, rev); }
    std::string Database::ExportQuadsToCsvText(const std::string& g, bool bom) const { return KnowledgeGraphRepo::ExportQuadsToCsvText(*this, g, bom); }
    bool Database::ExportQuadsToCsvFile(const std::string& fp, const std::string& g) const { return KnowledgeGraphRepo::ExportQuadsToCsvFile(*this, fp, g); }
    CsvImportResult Database::ImportQuadsFromCsvText(const std::string& txt, uint64_t tk, const std::vector< ServerSceneObject>& ent, bool rep) { return KnowledgeGraphRepo::ImportQuadsFromCsvText(*this, txt, tk, ent, rep); }
    CsvImportResult Database::ImportQuadsFromCsvFile(const std::string& fp, uint64_t tk, const std::vector< ServerSceneObject>& ent, bool rep) { return KnowledgeGraphRepo::ImportQuadsFromCsvFile(*this, fp, tk, ent, rep); }

} // namespace core