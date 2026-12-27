#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <vector>
#include "core/WorldTypes.h"

struct sqlite3;

namespace core {

    class ICommandSink;

    struct QuadRecord {
        int64_t id = 0;
        std::string subject;
        std::string predicate;
        std::string object;
        std::string graph_name;        // 例如: "已知鏈", "因果網", "筆記本", "世界狀態"
        uint64_t timestamp_tick = 0;
        std::string source_ref;        // 5W1H / 文獻溯源 / 時空座標
        std::string ccl_code = "000";  // 中文圖書分類法 (CCL) 分類碼
        double when_jd = 0.0;          // 5W1H 時間錨點 (儒略日, 0=不限)
        uint64_t where_s2 = 0ULL;      // 5W1H 空間錨點 (64-bit S2 Cell ID, 0=全域)
        int64_t source_quad_id = 0;    // 原著/母本四元組外鍵 (0=原著正史, >0=譯本或衍生)
    };

    struct CausalChainNode {
        int depth = 0;
        int64_t quad_id = 0;
        std::string subject;
        std::string predicate;
        std::string object;
        std::string graph_name;
        uint64_t timestamp_tick = 0;
        std::string source_ref;
        std::string ccl_code = "000";
        double when_jd = 0.0;
        uint64_t where_s2 = 0ULL;
        int64_t source_quad_id = 0;
    };

    struct CsvImportResult {
        bool success = false;
        size_t imported_count = 0;
        size_t error_line = 0;
        std::string error_message{};
        std::vector< QuadRecord> applied_quads{};
    };

    class Database {
    public:
        Database() = default;
        ~Database();

        Database(const Database&) = delete;
        Database& operator=(const Database&) = delete;

        bool Open(const std::string& db_path);
        void Close();

        bool IsOpen() const noexcept;
        const std::string& GetDbPath() const noexcept { return db_path_; }
        std::string GetLastError() const;

        // 供 KnowledgeGraphRepo 共用資料庫連線與執行緒安全鎖
        template < typename Fn>
        auto WithConnection(Fn&& fn) const -> decltype(fn(static_cast< sqlite3*>(nullptr))) {
            std::lock_guard< std::mutex> lock(db_mutex_);
            return fn(db_);
        }

        // 四元組知識圖譜介面（委派至 KnowledgeGraphRepo 實作）
        bool InsertQuad(const std::string& subject, const std::string& predicate, const std::string& object,
                        const std::string& graph_name, uint64_t timestamp_tick, const std::string& source_ref = "",
                        const std::string& ccl_code = "000", double when_jd = 0.0, uint64_t where_s2 = 0ULL, int64_t source_quad_id = 0);
        bool UpdateQuad(int64_t id, const std::string& subject, const std::string& predicate, const std::string& object,
                        const std::string& graph_name, const std::string& source_ref,
                        const std::string& ccl_code = "000", double when_jd = 0.0, uint64_t where_s2 = 0ULL, int64_t source_quad_id = 0);
        bool DeleteQuad(int64_t id);
        std::vector< QuadRecord> QueryAllQuads(const std::string& graph_filter = "") const;
        std::vector< CausalChainNode> QueryCausalCTE(const std::string& root_entity, int max_depth = 6, bool reverse_trace = false) const;

        std::string ExportQuadsToCsvText(const std::string& graph_filter = "", bool include_bom = true) const;
        bool ExportQuadsToCsvFile(const std::string& file_path, const std::string& graph_filter = "") const;
        CsvImportResult ImportQuadsFromCsvText(const std::string& csv_text, uint64_t current_tick,
                                               const std::vector< ServerSceneObject>& live_entities, bool replace_existing = false);
        CsvImportResult ImportQuadsFromCsvFile(const std::string& file_path, uint64_t current_tick,
                                               const std::vector< ServerSceneObject>& live_entities, bool replace_existing = false);

        // 史料天文錨點表（ephemeris_anchors）CRUD
        bool InsertEphemerisAnchor(uint32_t body_entity_id, double julian_day,
                                   const std::array< double, 3>& offset_ssb, const std::string& source_note = "");
        bool DeleteEphemerisAnchor(int64_t id);
        std::vector< EphemerisAnchor> QueryEphemerisAnchors(uint32_t body_entity_id = kInvalidEntityId) const;

        // 世界快照存讀檔（world_snapshots_v2）
        bool SaveWorldSnapshot(const WorldSnapshot& snapshot, const std::string& slot_name = "default");
        bool LoadWorldSnapshot(ICommandSink& sink, uint64_t client_tick, const std::string& slot_name = "default");

        // 視口版面設定持久化（world_ui_settings）
        bool SaveViewportUiSettings(const std::string& skey, uint32_t tid, uint32_t bid,
                                    float rx, float ry, float mx, float my, float qx, float qy,
                                    bool sr, bool sm, bool sq, bool sb, const std::string& b_blob);

    private:
        bool InitializeSchema();
        void SeedInitialKnowledgeGraph();

        mutable std::mutex db_mutex_;
        sqlite3* db_ = nullptr;
        std::string db_path_;
        std::string last_error_;
    };

} // namespace core