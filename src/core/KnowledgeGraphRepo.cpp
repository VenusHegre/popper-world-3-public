#define NOMINMAX
#include <algorithm>
#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>
#endif
#include "core/KnowledgeGraphRepo.h"
#include <cctype>
#include <fstream>
#include <sstream>
#include <unordered_map>
#include <sqlite3.h>

namespace core {
    namespace {
        std::string SafeCol(sqlite3_stmt* s, int c) {
            const unsigned char* t = sqlite3_column_text(s, c);
            return t ? reinterpret_cast< const char*>(t) : std::string();
        }
        std::string TrimWs(const std::string& s) {
            size_t b = 0, e = s.size();
            while (b < e && std::isspace(static_cast< unsigned char>(s[b]))) ++b;
            while (e > b && std::isspace(static_cast< unsigned char>(s[e - 1]))) --e;
            return s.substr(b, e - b);
        }
        std::string EscapeCsv(const std::string& f) {
            bool q = false;
            for (char c : f) if (c == ',' || c == '"' || c == '\n' || c == '\r') { q = true; break; }
            if (!q) return f;
            std::string out = "\"";
            for (char c : f) { if (c == '"') out += "\"\""; else out.push_back(c); }
            out.push_back('"'); return out;
        }
        std::vector< std::vector< std::string>> ParseCsv(const std::string& raw, size_t& err_line, std::string& err_msg) {
            std::vector< std::vector< std::string>> rows;
            std::string txt = raw;
            if (txt.size() >= 3 && static_cast< uint8_t>(txt[0]) == 0xEF && static_cast< uint8_t>(txt[1]) == 0xBB && static_cast< uint8_t>(txt[2]) == 0xBF) txt.erase(0, 3);
            std::vector< std::string> row; std::string fld; bool in_q = false; size_t line = 1;
            for (size_t i = 0; i < txt.size(); ++i) {
                char c = txt[i];
                if (in_q) {
                    if (c == '"') { if (i + 1 < txt.size() && txt[i + 1] == '"') { fld.push_back('"'); ++i; } else in_q = false; }
                    else { if (c == '\n') ++line; fld.push_back(c); }
                } else {
                    if (c == '"') { if (!fld.empty()) { err_line = line; err_msg = "雙引號位置不合法"; return {}; } in_q = true; }
                    else if (c == ',') { row.push_back(std::move(fld)); fld.clear(); }
                    else if (c == '\r') continue;
                    else if (c == '\n') { row.push_back(std::move(fld)); fld.clear(); if (!(row.size() == 1 && TrimWs(row[0]).empty())) rows.push_back(std::move(row)); row.clear(); ++line; }
                    else fld.push_back(c);
                }
            }
            if (in_q) { err_line = line; err_msg = "CSV 結尾存在未閉合雙引號"; return {}; }
            if (!fld.empty() || !row.empty()) { row.push_back(std::move(fld)); if (!(row.size() == 1 && TrimWs(row[0]).empty())) rows.push_back(std::move(row)); }
            return rows;
        }
        bool IsReservedPred(const std::string& p) noexcept {
            return p == "ORBITS" || p == "ALLY_OF" || p == "SET_COLOR" || p == "SET_SCALE" || p == "ANCHORED_TO" || p == "SPAWN_AT_TIME";
        }
        bool ParseEntId(const std::string& tok, const std::vector< ServerSceneObject>& ents, uint32_t& out_id) {
            const std::string t = TrimWs(tok); if (t.empty()) return false;
            size_t pos = (t[0] == '#') ? 1 : 0;
            if (pos < t.size() && std::isdigit(static_cast< unsigned char>(t[pos]))) {
                try { uint32_t v = static_cast< uint32_t>(std::stoul(t.substr(pos))); for (const auto& o : ents) if (o.entity_id == v) { out_id = v; return true; } } catch (...) {}
            }
            for (const auto& o : ents) if (o.name == t) { out_id = o.entity_id; return true; }
            return false;
        }
    } // namespace

    bool KnowledgeGraphRepo::InsertQuad(Database& db, const std::string& s, const std::string& p, const std::string& o, const std::string& g, uint64_t tick, const std::string& ref, const std::string& ccl, double jd, uint64_t s2, int64_t src_id) {
        return db.WithConnection([&](sqlite3* conn) -> bool {
            if (!conn) return false;
            sqlite3_stmt* stmt = nullptr;
            const char* sql = "INSERT INTO quads (subject, predicate, object, graph_name, timestamp_tick, source_ref, ccl_code, when_jd, where_s2, source_quad_id) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?);";
            if (sqlite3_prepare_v2(conn, sql, -1, &stmt, nullptr) != SQLITE_OK) return false;
            sqlite3_bind_text(stmt, 1, s.c_str(), -1, SQLITE_TRANSIENT); sqlite3_bind_text(stmt, 2, p.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(stmt, 3, o.c_str(), -1, SQLITE_TRANSIENT); sqlite3_bind_text(stmt, 4, g.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_int64(stmt, 5, static_cast<sqlite3_int64>(tick)); sqlite3_bind_text(stmt, 6, ref.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(stmt, 7, ccl.empty() ? "000" : ccl.c_str(), -1, SQLITE_TRANSIENT); sqlite3_bind_double(stmt, 8, jd);
            sqlite3_bind_int64(stmt, 9, static_cast<sqlite3_int64>(s2)); sqlite3_bind_int64(stmt, 10, static_cast<sqlite3_int64>(src_id));
            const bool ok = (sqlite3_step(stmt) == SQLITE_DONE); sqlite3_finalize(stmt); return ok;
        });
    }

    bool KnowledgeGraphRepo::UpdateQuad(Database& db, int64_t id, const std::string& s, const std::string& p, const std::string& o, const std::string& g, const std::string& ref, const std::string& ccl, double jd, uint64_t s2, int64_t src_id) {
        return db.WithConnection([&](sqlite3* conn) -> bool {
            if (!conn) return false;
            sqlite3_stmt* stmt = nullptr;
            const char* sql = "UPDATE quads SET subject = ?, predicate = ?, object = ?, graph_name = ?, source_ref = ?, ccl_code = ?, when_jd = ?, where_s2 = ?, source_quad_id = ? WHERE id = ?;";
            if (sqlite3_prepare_v2(conn, sql, -1, &stmt, nullptr) != SQLITE_OK) return false;
            sqlite3_bind_text(stmt, 1, s.c_str(), -1, SQLITE_TRANSIENT); sqlite3_bind_text(stmt, 2, p.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(stmt, 3, o.c_str(), -1, SQLITE_TRANSIENT); sqlite3_bind_text(stmt, 4, g.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(stmt, 5, ref.c_str(), -1, SQLITE_TRANSIENT); sqlite3_bind_text(stmt, 6, ccl.empty() ? "000" : ccl.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_double(stmt, 7, jd); sqlite3_bind_int64(stmt, 8, static_cast<sqlite3_int64>(s2));
            sqlite3_bind_int64(stmt, 9, static_cast<sqlite3_int64>(src_id)); sqlite3_bind_int64(stmt, 10, static_cast<sqlite3_int64>(id));
            const bool ok = (sqlite3_step(stmt) == SQLITE_DONE); sqlite3_finalize(stmt); return ok;
        });
    }

    bool KnowledgeGraphRepo::DeleteQuad(Database& db, int64_t id) {
        return db.WithConnection([&](sqlite3* conn) -> bool {
            if (!conn) return false;
            sqlite3_stmt* stmt = nullptr;
            if (sqlite3_prepare_v2(conn, "DELETE FROM quads WHERE id = ?;", -1, &stmt, nullptr) != SQLITE_OK) return false;
            sqlite3_bind_int64(stmt, 1, static_cast<sqlite3_int64>(id));
            const bool ok = (sqlite3_step(stmt) == SQLITE_DONE); sqlite3_finalize(stmt); return ok;
        });
    }

    std::vector<QuadRecord> KnowledgeGraphRepo::QueryAllQuads(const Database& db, const std::string& filter) {
        return db.WithConnection([&](sqlite3* conn) -> std::vector<QuadRecord> {
            std::vector<QuadRecord> res; if (!conn) return res;
            const bool hf = !filter.empty() && filter != "全部";
            const char* sql = hf ? "SELECT id, subject, predicate, object, graph_name, timestamp_tick, source_ref, ccl_code, when_jd, where_s2, source_quad_id FROM quads WHERE graph_name = ? ORDER BY id ASC;"
                                 : "SELECT id, subject, predicate, object, graph_name, timestamp_tick, source_ref, ccl_code, when_jd, where_s2, source_quad_id FROM quads ORDER BY id ASC;";
            sqlite3_stmt* stmt = nullptr; if (sqlite3_prepare_v2(conn, sql, -1, &stmt, nullptr) != SQLITE_OK) return res;
            if (hf) sqlite3_bind_text(stmt, 1, filter.c_str(), -1, SQLITE_TRANSIENT);
            while (sqlite3_step(stmt) == SQLITE_ROW) {
                QuadRecord r{}; r.id = sqlite3_column_int64(stmt, 0); r.subject = SafeCol(stmt, 1); r.predicate = SafeCol(stmt, 2);
                r.object = SafeCol(stmt, 3); r.graph_name = SafeCol(stmt, 4); r.timestamp_tick = static_cast<uint64_t>(sqlite3_column_int64(stmt, 5));
                r.source_ref = SafeCol(stmt, 6); r.ccl_code = SafeCol(stmt, 7); r.when_jd = sqlite3_column_double(stmt, 8);
                r.where_s2 = static_cast<uint64_t>(sqlite3_column_int64(stmt, 9)); r.source_quad_id = sqlite3_column_int64(stmt, 10);
                res.push_back(std::move(r));
            }
            sqlite3_finalize(stmt); return res;
        });
    }

    std::vector<CausalChainNode> KnowledgeGraphRepo::QueryCausalCTE(const Database& db, const std::string& root, int max_depth, bool rev) {
        return db.WithConnection([&](sqlite3* conn) -> std::vector<CausalChainNode> {
            std::vector<CausalChainNode> chain; if (!conn || root.empty()) return chain;
            const char* sql = rev
                ? "WITH RECURSIVE ct(d, id, s, p, o, g, tk, ref, ccl, jd, s2, sid, path) AS (SELECT 1, id, subject, predicate, object, graph_name, timestamp_tick, source_ref, ccl_code, when_jd, where_s2, source_quad_id, '|' || id || '|' FROM quads WHERE object LIKE '%' || ? || '%' UNION ALL SELECT ct.d + 1, q.id, q.subject, q.predicate, q.object, q.graph_name, q.timestamp_tick, q.source_ref, q.ccl_code, q.when_jd, q.where_s2, q.source_quad_id, ct.path || q.id || '|' FROM quads q JOIN ct ON q.object = ct.s WHERE ? > ct.d AND instr(ct.path, '|' || q.id || '|') = 0) SELECT d, id, s, p, o, g, tk, ref, ccl, jd, s2, sid FROM ct ORDER BY d ASC, id ASC;"
                : "WITH RECURSIVE ct(d, id, s, p, o, g, tk, ref, ccl, jd, s2, sid, path) AS (SELECT 1, id, subject, predicate, object, graph_name, timestamp_tick, source_ref, ccl_code, when_jd, where_s2, source_quad_id, '|' || id || '|' FROM quads WHERE subject LIKE '%' || ? || '%' UNION ALL SELECT ct.d + 1, q.id, q.subject, q.predicate, q.object, q.graph_name, q.timestamp_tick, q.source_ref, q.ccl_code, q.when_jd, q.where_s2, q.source_quad_id, ct.path || q.id || '|' FROM quads q JOIN ct ON q.subject = ct.o WHERE ? > ct.d AND instr(ct.path, '|' || q.id || '|') = 0) SELECT d, id, s, p, o, g, tk, ref, ccl, jd, s2, sid FROM ct ORDER BY d ASC, id ASC;";
            sqlite3_stmt* stmt = nullptr; if (sqlite3_prepare_v2(conn, sql, -1, &stmt, nullptr) != SQLITE_OK) return chain;
            sqlite3_bind_text(stmt, 1, root.c_str(), -1, SQLITE_TRANSIENT); sqlite3_bind_int(stmt, 2, max_depth);
            while (sqlite3_step(stmt) == SQLITE_ROW) {
                CausalChainNode n{}; n.depth = sqlite3_column_int(stmt, 0); n.quad_id = sqlite3_column_int64(stmt, 1);
                n.subject = SafeCol(stmt, 2); n.predicate = SafeCol(stmt, 3); n.object = SafeCol(stmt, 4);
                n.graph_name = SafeCol(stmt, 5); n.timestamp_tick = static_cast<uint64_t>(sqlite3_column_int64(stmt, 6));
                n.source_ref = SafeCol(stmt, 7); n.ccl_code = SafeCol(stmt, 8); n.when_jd = sqlite3_column_double(stmt, 9);
                n.where_s2 = static_cast<uint64_t>(sqlite3_column_int64(stmt, 10)); n.source_quad_id = sqlite3_column_int64(stmt, 11);
                chain.push_back(std::move(n));
            }
            sqlite3_finalize(stmt); return chain;
        });
    }

    std::string KnowledgeGraphRepo::ExportQuadsToCsvText(const Database& db, const std::string& filter, bool include_bom) {
        const auto rows = QueryAllQuads(db, filter);
        std::ostringstream oss;
        if (include_bom) oss << "\xEF\xBB\xBF";
        oss << "subject,predicate,object,graph_name,source_ref,ccl_code,when_jd,where_s2,source_quad_id\n";
        for (const auto& q : rows) {
            oss << EscapeCsv(q.subject) << "," << EscapeCsv(q.predicate) << "," << EscapeCsv(q.object) << ","
                << EscapeCsv(q.graph_name) << "," << EscapeCsv(q.source_ref) << "," << EscapeCsv(q.ccl_code) << ","
                << q.when_jd << "," << q.where_s2 << "," << q.source_quad_id << "\n";
        }
        return oss.str();
    }
    bool KnowledgeGraphRepo::ExportQuadsToCsvFile(const Database& db, const std::string& file_path, const std::string& filter) {
        std::ofstream ofs(file_path, std::ios::binary | std::ios::trunc);
        if (!ofs.is_open()) return false;
        const std::string csv = ExportQuadsToCsvText(db, filter, true);
        ofs.write(csv.data(), static_cast< std::streamsize>(csv.size())); return ofs.good();
    }
    CsvImportResult KnowledgeGraphRepo::ImportQuadsFromCsvText(Database& db, const std::string& csv_text, uint64_t tick, const std::vector< ServerSceneObject>& ents, bool replace) {
        CsvImportResult res{}; size_t err_line = 0; std::string err_msg;
        const auto rows = ParseCsv(csv_text, err_line, err_msg);
        if (!err_msg.empty()) { res.error_line = err_line; res.error_message = err_msg; return res; }
        if (rows.empty()) { res.error_line = 1; res.error_message = "CSV 內容為空"; return res; }
        std::vector< QuadRecord> val; std::unordered_map< uint32_t, uint32_t> edges;
        for (size_t i = 0; i < rows.size(); ++i) {
            const auto& r = rows[i]; const size_t ln = i + 1;
            if (i == 0 && !r.empty() && TrimWs(r[0]) == "subject") continue;
            if (r.size() < 3) { res.error_line = ln; res.error_message = "欄位不足"; return res; }
            QuadRecord q{}; q.subject = TrimWs(r[0]); q.predicate = TrimWs(r[1]); q.object = TrimWs(r[2]);
            q.graph_name = (r.size() >= 4 && !TrimWs(r[3]).empty()) ? TrimWs(r[3]) : "因果網";
            q.source_ref = (r.size() >= 5) ? TrimWs(r[4]) : "CSV 批次匯入"; q.timestamp_tick = tick;
            q.ccl_code = (r.size() >= 6 && !TrimWs(r[5]).empty()) ? TrimWs(r[5]) : "000";
            if (r.size() >= 7 && !TrimWs(r[6]).empty()) { try { q.when_jd = std::stod(TrimWs(r[6])); } catch (...) {} }
            if (r.size() >= 8 && !TrimWs(r[7]).empty()) { try { q.where_s2 = std::stoull(TrimWs(r[7])); } catch (...) {} }
            if (r.size() >= 9 && !TrimWs(r[8]).empty()) { try { q.source_quad_id = std::stoll(TrimWs(r[8])); } catch (...) {} }
            if (q.subject.empty() || q.predicate.empty() || q.object.empty()) { res.error_line = ln; res.error_message = "主詞、謂詞或受詞不可為空"; return res; }
            if (IsReservedPred(q.predicate) && q.predicate != "SPAWN_AT_TIME") {
                uint32_t sid = kInvalidEntityId;
                if (!ParseEntId(q.subject, ents, sid)) { res.error_line = ln; res.error_message = "保留字謂詞主詞找不到實體: " + q.subject; return res; }
                if (q.predicate == "ORBITS" || q.predicate == "ALLY_OF" || q.predicate == "ANCHORED_TO") {
                    uint32_t oid = kInvalidEntityId;
                    if (!ParseEntId(q.object, ents, oid)) { res.error_line = ln; res.error_message = "保留字謂詞受詞找不到實體: " + q.object; return res; }
                    if (sid == oid) { res.error_line = ln; res.error_message = "實體不可對自身建立關聯"; return res; }
                    if (q.predicate == "ORBITS" || q.predicate == "ANCHORED_TO") {
                        edges[sid] = oid; uint32_t cur = oid; int g = 0;
                        while (cur != kInvalidEntityId && g < 32) { if (cur == sid) { res.error_line = ln; res.error_message = "偵測到循環依賴"; return res; } auto it = edges.find(cur); if (it == edges.end()) break; cur = it-> second; ++g; }
                    }
                }
            }
            val.push_back(std::move(q));
        }
        return db.WithConnection([&](sqlite3* conn) -> CsvImportResult {
            if (!conn) { res.error_message = "資料庫未開啟"; return res; }
            sqlite3_exec(conn, "BEGIN IMMEDIATE TRANSACTION;", nullptr, nullptr, nullptr);
            if (replace) sqlite3_exec(conn, "DELETE FROM quads;", nullptr, nullptr, nullptr);
            sqlite3_stmt* stmt = nullptr;
            if (sqlite3_prepare_v2(conn, "INSERT INTO quads (subject, predicate, object, graph_name, timestamp_tick, source_ref, ccl_code, when_jd, where_s2, source_quad_id) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?);", -1, &stmt, nullptr) != SQLITE_OK) { sqlite3_exec(conn, "ROLLBACK;", nullptr, nullptr, nullptr); res.error_message = "SQL 預編譯失敗"; return res; }
            for (auto& q : val) {
                sqlite3_reset(stmt); sqlite3_clear_bindings(stmt);
                sqlite3_bind_text(stmt, 1, q.subject.c_str(), -1, SQLITE_TRANSIENT); sqlite3_bind_text(stmt, 2, q.predicate.c_str(), -1, SQLITE_TRANSIENT);
                sqlite3_bind_text(stmt, 3, q.object.c_str(), -1, SQLITE_TRANSIENT); sqlite3_bind_text(stmt, 4, q.graph_name.c_str(), -1, SQLITE_TRANSIENT);
                sqlite3_bind_int64(stmt, 5, static_cast< sqlite3_int64>(q.timestamp_tick)); sqlite3_bind_text(stmt, 6, q.source_ref.c_str(), -1, SQLITE_TRANSIENT); sqlite3_bind_text(stmt, 7, q.ccl_code.c_str(), -1, SQLITE_TRANSIENT); sqlite3_bind_double(stmt, 8, q.when_jd); sqlite3_bind_int64(stmt, 9, static_cast< sqlite3_int64>(q.where_s2)); sqlite3_bind_int64(stmt, 10, static_cast< sqlite3_int64>(q.source_quad_id));
                if (sqlite3_step(stmt) != SQLITE_DONE) { sqlite3_finalize(stmt); sqlite3_exec(conn, "ROLLBACK;", nullptr, nullptr, nullptr); res.error_message = "寫入失敗已回滾"; return res; }
                q.id = sqlite3_last_insert_rowid(conn);
            }
            sqlite3_finalize(stmt); sqlite3_exec(conn, "COMMIT;", nullptr, nullptr, nullptr);
            res.success = true; res.imported_count = val.size(); res.applied_quads = std::move(val); return res;
        });
    }

    CsvImportResult KnowledgeGraphRepo::ImportQuadsFromCsvFile(Database& db, const std::string& file_path, uint64_t tick, const std::vector< ServerSceneObject>& ents, bool replace) {
#if defined(_WIN32)
        int wl = MultiByteToWideChar(CP_UTF8, 0, file_path.c_str(), -1, nullptr, 0);
        std::wstring wp(static_cast< size_t>(std::max(0, wl)), L'\0');
        if (wl > 0) MultiByteToWideChar(CP_UTF8, 0, file_path.c_str(), -1, wp.data(), wl);
        HANDLE hf = CreateFileW(wp.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (hf == INVALID_HANDLE_VALUE) { CsvImportResult r{}; r.error_message = "無法開啟 CSV: " + file_path; return r; }
        LARGE_INTEGER fs{};
        if (!GetFileSizeEx(hf, &fs) || fs.QuadPart < 0 || fs.QuadPart > (64LL * 1024LL * 1024LL)) { CloseHandle(hf); CsvImportResult r{}; r.error_message = "CSV 大小異常: " + file_path; return r; }
        std::string txt(static_cast< size_t>(fs.QuadPart), '\0'); DWORD br = 0;
        if (fs.QuadPart > 0) ReadFile(hf, txt.data(), static_cast< DWORD>(fs.QuadPart), &br, nullptr);
        CloseHandle(hf); return ImportQuadsFromCsvText(db, txt, tick, ents, replace);
#else
        std::ifstream ifs(file_path, std::ios::binary);
        if (!ifs.is_open()) { CsvImportResult r{}; r.error_message = "無法開啟 CSV: " + file_path; return r; }
        std::ostringstream oss; oss << ifs.rdbuf(); return ImportQuadsFromCsvText(db, oss.str(), tick, ents, replace);
#endif
    }
} // namespace core