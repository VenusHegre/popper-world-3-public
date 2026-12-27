#define NOMINMAX
#include "net/PeerAuthStore.h"
#include <algorithm>
#include <sqlite3.h>

namespace net {

    bool PeerAuthStore::EnsureSchema(core::Database& db) {
        return db.WithConnection([](sqlite3* conn) -> bool {
            if (!conn) return false;
            const char* ddl =
                "CREATE TABLE IF NOT EXISTS peer_permissions ("
                " peer_key TEXT PRIMARY KEY,"
                " perm_mask INTEGER NOT NULL DEFAULT 0,"
                " note TEXT NOT NULL DEFAULT '');";
            return sqlite3_exec(conn, ddl, nullptr, nullptr, nullptr) == SQLITE_OK;
        });
    }

    uint32_t PeerAuthStore::ResolvePeerMask(core::Database& db, const std::string& peer_key, bool is_loopback) {
        if (is_loopback) return PermAdminAll;
        EnsureSchema(db);
        return db.WithConnection([&](sqlite3* conn) -> uint32_t {
            if (!conn || peer_key.empty()) return PermNone;
            sqlite3_stmt* stmt = nullptr;
            if (sqlite3_prepare_v2(conn, "SELECT perm_mask FROM peer_permissions WHERE peer_key = ?;", -1, &stmt, nullptr) != SQLITE_OK) return PermNone;
            sqlite3_bind_text(stmt, 1, peer_key.c_str(), -1, SQLITE_TRANSIENT);
            uint32_t mask = PermNone;
            if (sqlite3_step(stmt) == SQLITE_ROW) {
                mask = static_cast<uint32_t>(sqlite3_column_int64(stmt, 0));
                sqlite3_finalize(stmt);
                return mask;
            }
            sqlite3_finalize(stmt);
            sqlite3_stmt* ins = nullptr;
            if (sqlite3_prepare_v2(conn, "INSERT OR IGNORE INTO peer_permissions (peer_key, perm_mask, note) VALUES (?, 0, '預設拒絕訪客');", -1, &ins, nullptr) == SQLITE_OK) {
                sqlite3_bind_text(ins, 1, peer_key.c_str(), -1, SQLITE_TRANSIENT);
                sqlite3_step(ins);
                sqlite3_finalize(ins);
            }
            return PermNone;
        });
    }

    bool PeerAuthStore::SetPeerMask(core::Database& db, const std::string& peer_key, uint32_t mask, const std::string& note) {
        if (peer_key.empty()) return false;
        EnsureSchema(db);
        return db.WithConnection([&](sqlite3* conn) -> bool {
            if (!conn) return false;
            sqlite3_stmt* stmt = nullptr;
            const char* sql = "INSERT INTO peer_permissions (peer_key, perm_mask, note) VALUES (?, ?, ?) ON CONFLICT(peer_key) DO UPDATE SET perm_mask=excluded.perm_mask, note=excluded.note;";
            if (sqlite3_prepare_v2(conn, sql, -1, &stmt, nullptr) != SQLITE_OK) return false;
            sqlite3_bind_text(stmt, 1, peer_key.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_int64(stmt, 2, static_cast<sqlite3_int64>(mask));
            sqlite3_bind_text(stmt, 3, note.c_str(), -1, SQLITE_TRANSIENT);
            const bool ok = (sqlite3_step(stmt) == SQLITE_DONE);
            sqlite3_finalize(stmt);
            return ok;
        });
    }

    bool PeerAuthStore::IsCommandAuthorized(uint32_t perm_mask, core::CommandType cmd) noexcept {
        if (perm_mask == PermAdminAll) return true;
        if (perm_mask == PermNone) return false;
        switch (cmd) {
        case core::CommandType::SetViewportWatch:
        case core::CommandType::SwitchTimeline:
            return (perm_mask & PermCameraObserve) != 0U;
        case core::CommandType::SetUnitIntent:
        case core::CommandType::SetPlayerPossessed:
        case core::CommandType::TriggerAttackHitbox:
        case core::CommandType::FireProjectile:
            return (perm_mask & PermUnitCommand) != 0U;
        case core::CommandType::ApplyQuadRule:
        case core::CommandType::RemoveQuadRule:
        case core::CommandType::AddEphemerisAnchor:
        case core::CommandType::SetCosmicTime:
        case core::CommandType::AdvanceStrategyTurn:
            return (perm_mask & PermHistoryEdit) != 0U;
        default:
            return false;
        }
    }

} // namespace net
