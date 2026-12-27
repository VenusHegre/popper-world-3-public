#include "net/NetClientPool.h"
#include <cstdio>

namespace net {

    NetClientPool::~NetClientPool() { DisconnectAll(false); }

    bool NetClientPool::ConnectServer(const std::string& server_key, const std::string& label, const std::string& host_ip, uint16_t port, uint32_t timeout_ms) {
        if (server_key.empty()) return false;
        DisconnectServer(server_key, false);
        auto client = std::make_unique<NetClient>();
        const bool ok = client->Connect(host_ip, port, timeout_ms);
        Entry entry{};
        entry.label = label.empty() ? server_key : label;
        entry.client = std::move(client);
        servers_[server_key] = std::move(entry);
        if (servers_.size() == 1U) active_server_key_ = server_key;
        return ok;
    }

    void NetClientPool::DisconnectServer(const std::string& server_key, bool shutdown_remote) {
        auto it = servers_.find(server_key);
        if (it == servers_.end()) return;
        if (it->second.client) it->second.client->Disconnect(shutdown_remote);
        servers_.erase(it);
    }

    void NetClientPool::DisconnectAll(bool shutdown_local) {
        for (auto& kv : servers_) {
            if (kv.second.client) kv.second.client->Disconnect(shutdown_local && kv.first == "local");
        }
        servers_.clear();
    }

    void NetClientPool::PollAll() {
        for (auto& kv : servers_) {
            if (kv.second.client) kv.second.client->Poll();
        }
    }

    void NetClientPool::SetActiveServer(const std::string& server_key) {
        if (servers_.find(server_key) != servers_.end()) active_server_key_ = server_key;
    }

    bool NetClientPool::SubmitCommandTo(const std::string& server_key, const core::WorldCommand& cmd) noexcept {
        auto it = servers_.find(server_key);
        if (it == servers_.end() || !it->second.client) return false;
        return it->second.client->SubmitCommand(cmd);
    }

    core::WorldSnapshot NetClientPool::GetSnapshotFrom(const std::string& server_key, core::TimelineID tid, core::BranchID bid, uint64_t target_tick) const {
        auto it = servers_.find(server_key);
        if (it == servers_.end() || !it->second.client) return core::WorldSnapshot{};
        return (target_tick == 0ULL) ? it->second.client->GetSnapshotForTimeline(tid, bid) : it->second.client->GetSnapshotAtTick(tid, bid, target_tick);
    }

    std::vector<RemoteServerEndpoint> NetClientPool::ListServers() const {
        std::vector<RemoteServerEndpoint> list;
        list.reserve(servers_.size());
        for (const auto& kv : servers_) {
            RemoteServerEndpoint ep{};
            ep.server_key = kv.first;
            ep.label = kv.second.label;
            if (kv.second.client) {
                ep.host_ip = kv.second.client->GetTargetHost();
                ep.port = kv.second.client->GetTargetPort();
                ep.connected = kv.second.client->IsConnected();
                ep.status_text = kv.second.client->GetBackendStatusText();
            }
            list.push_back(std::move(ep));
        }
        return list;
    }

    bool NetClientPool::SubmitCommand(const core::WorldCommand& cmd) noexcept { return SubmitCommandTo(active_server_key_, cmd); }

    core::WorldSnapshot NetClientPool::GetLatestSnapshot() const {
        auto it = servers_.find(active_server_key_);
        return (it != servers_.end() && it->second.client) ? it->second.client->GetLatestSnapshot() : core::WorldSnapshot{};
    }

    core::WorldSnapshot NetClientPool::GetSnapshotForTimeline(core::TimelineID tid, core::BranchID bid) const {
        return GetSnapshotFrom(active_server_key_, tid, bid, 0ULL);
    }

    core::WorldSnapshot NetClientPool::GetSnapshotAtTick(core::TimelineID tid, core::BranchID bid, uint64_t target_tick) const {
        return GetSnapshotFrom(active_server_key_, tid, bid, target_tick);
    }

    bool NetClientPool::IsConnected() const noexcept {
        auto it = servers_.find(active_server_key_);
        return (it != servers_.end() && it->second.client) ? it->second.client->IsConnected() : false;
    }

    const char* NetClientPool::GetBackendStatusText() const noexcept {
        auto it = servers_.find(active_server_key_);
        if (it != servers_.end() && it->second.client) {
            std::snprintf(status_cache_, sizeof(status_cache_), "[%s] %s (共 %zu 線)", it->second.label.c_str(), it->second.client->GetBackendStatusText(), servers_.size());
            return status_cache_;
        }
        return "NetClientPool: 無活躍連線";
    }

} // namespace net