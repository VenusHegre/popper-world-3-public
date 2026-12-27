#include "core/ReactiveGraph.h"

#include <algorithm>

namespace core {

    void ReactiveDependencyGraph::BuildFromQuads(const std::vector<QuadRecord>& quads) {
        Clear();
        for (const auto& q : quads) {
            AddEdge(q.id, q.subject, q.predicate, q.object, q.graph_name);
        }
    }

    void ReactiveDependencyGraph::AddEdge(
        int64_t quad_id,
        const std::string& subject,
        const std::string& predicate,
        const std::string& object,
        const std::string& graph_name
    ) {
        if (subject.empty() || object.empty() || subject == object) return;
        nodes_.insert(subject);
        nodes_.insert(object);
        auto& edges = adjacency_[subject];
        for (auto& e : edges) {
            if (e.quad_id == quad_id && quad_id != 0) {
                e.predicate = predicate; e.target_node = object; e.graph_name = graph_name;
                return;
            }
        }
        edges.push_back({ quad_id, predicate, object, graph_name });
    }

    void ReactiveDependencyGraph::RemoveEdge(int64_t quad_id) {
        for (auto& kv : adjacency_) {
            auto& vec = kv.second;
            vec.erase(std::remove_if(vec.begin(), vec.end(), [&](const ReactiveEdge& e) { return e.quad_id == quad_id; }), vec.end());
        }
    }

    void ReactiveDependencyGraph::Clear() noexcept {
        nodes_.clear(); adjacency_.clear(); dirty_frontier_.clear(); dirty_set_.clear();
    }

    void ReactiveDependencyGraph::MarkDirty(const std::string& node_name) {
        if (node_name.empty() || nodes_.find(node_name) == nodes_.end()) return;
        if (dirty_set_.insert(node_name).second) {
            dirty_frontier_.push_back(node_name);
        }
    }

    size_t ReactiveDependencyGraph::PropagateWave(size_t max_steps, const RecomputeCallback& on_recompute) {
        if (dirty_frontier_.empty()) return 0;
        size_t processed_edges = 0;
        int wave_depth = 1;
        std::unordered_set<std::string> visited_in_wave{};

        while (!dirty_frontier_.empty() && processed_edges < max_steps) {
            std::vector<std::string> current_wave = std::move(dirty_frontier_);
            dirty_frontier_.clear();
            for (const auto& n : current_wave) dirty_set_.erase(n);

            for (const auto& src : current_wave) {
                visited_in_wave.insert(src);
                auto it = adjacency_.find(src);
                if (it == adjacency_.end()) continue;
                for (const auto& edge : it->second) {
                    if (processed_edges >= max_steps) break;
                    if (on_recompute) on_recompute(src, edge, wave_depth);
                    ++processed_edges;
                    if (visited_in_wave.find(edge.target_node) == visited_in_wave.end()) {
                        if (dirty_set_.insert(edge.target_node).second) {
                            dirty_frontier_.push_back(edge.target_node);
                        }
                    }
                }
            }
            ++wave_depth;
        }
        if (dirty_frontier_.empty()) ++equilibrium_gen_;
        return processed_edges;
    }

} // namespace core