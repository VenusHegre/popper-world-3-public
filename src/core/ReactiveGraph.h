#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include "core/Database.h"

namespace core {

    struct ReactiveEdge {
        int64_t quad_id = 0;
        std::string predicate{};
        std::string target_node{};
        std::string graph_name{};
    };

    // 反應式依賴流圖 (Dirty Propagation DAG)：將四元組圖論編譯為記憶體拓撲依賴網，執行水波逐層重算
    class ReactiveDependencyGraph {
    public:
        using RecomputeCallback = std::function<void(const std::string& source_node, const ReactiveEdge& edge, int wave_depth)>;

        void BuildFromQuads(const std::vector<QuadRecord>& quads);
        void AddEdge(int64_t quad_id, const std::string& subject, const std::string& predicate, const std::string& object, const std::string& graph_name);
        void RemoveEdge(int64_t quad_id);
        void Clear() noexcept;

        // 標記起點節點為 Dirty，加入水波重算佇列
        void MarkDirty(const std::string& node_name);
        bool HasDirtyNodes() const noexcept { return !dirty_frontier_.empty(); }

        // 水波式逐層廣度擴散重算，直到依賴網趨於平衡或達到單幀步數上限
        size_t PropagateWave(size_t max_steps, const RecomputeCallback& on_recompute);

        size_t NodeCount() const noexcept { return nodes_.size(); }
        uint64_t EquilibriumGeneration() const noexcept { return equilibrium_gen_; }

    private:
        std::unordered_set<std::string> nodes_{};
        std::unordered_map<std::string, std::vector<ReactiveEdge>> adjacency_{};
        std::vector<std::string> dirty_frontier_{};
        std::unordered_set<std::string> dirty_set_{};
        uint64_t equilibrium_gen_ = 0ULL;
    };

} // namespace core