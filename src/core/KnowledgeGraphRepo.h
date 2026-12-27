#pragma once

#include <cstdint>
#include <string>
#include <vector>
#include "core/Database.h"

namespace core {

    // 專責知識圖譜四元組 CRUD、CTE 因果溯源與 UTF-8 BOM CSV 雙軌匯出入
    class KnowledgeGraphRepo {
    public:
        static bool InsertQuad(Database& db, const std::string& subject, const std::string& predicate,
                               const std::string& object, const std::string& graph_name,
                               uint64_t timestamp_tick, const std::string& source_ref = "",
                               const std::string& ccl_code = "000", double when_jd = 0.0,
                               uint64_t where_s2 = 0ULL, int64_t source_quad_id = 0);

        static bool UpdateQuad(Database& db, int64_t id, const std::string& subject, const std::string& predicate,
                               const std::string& object, const std::string& graph_name, const std::string& source_ref,
                               const std::string& ccl_code = "000", double when_jd = 0.0,
                               uint64_t where_s2 = 0ULL, int64_t source_quad_id = 0);

        static bool DeleteQuad(Database& db, int64_t id);

        static std::vector< QuadRecord> QueryAllQuads(const Database& db, const std::string& graph_filter = "");

        static std::vector< CausalChainNode> QueryCausalCTE(const Database& db, const std::string& root_entity,
                                                               int max_depth = 6, bool reverse_trace = false);

        static std::string ExportQuadsToCsvText(const Database& db, const std::string& graph_filter = "", bool include_bom = true);
        static bool ExportQuadsToCsvFile(const Database& db, const std::string& file_path, const std::string& graph_filter = "");

        static CsvImportResult ImportQuadsFromCsvText(Database& db, const std::string& csv_text, uint64_t current_tick,
                                                      const std::vector< ServerSceneObject>& live_entities,
                                                      bool replace_existing = false);

        static CsvImportResult ImportQuadsFromCsvFile(Database& db, const std::string& file_path, uint64_t current_tick,
                                                      const std::vector< ServerSceneObject>& live_entities,
                                                      bool replace_existing = false);
    };

} // namespace core