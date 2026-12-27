#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>
#include "core/ICommandSink.h"
#include "net/NetClient.h"

namespace net {

    struct RemoteServerEndpoint {
        std::string server_key{};
        std::string label{};
        std::string host_ip = "127.0.0.1";
        uint16_t port = kDefaultWorldPort;
        bool connected = false;
        std::string status_text{};
    };

    class NetClientPool final : public core::ICommandSink {
    public:
        NetClientPool() = default;
        ~NetClientPool() override;

        NetClientPool(const NetClientPool&) = delete;
        NetClientPool& operator=(const NetClientPool&) = delete;

        bool ConnectServer(const std::string& server_key, const std::string& label, const std::string& host_ip, uint16_t port, uint32_t timeout_ms = 1000);
        void DisconnectServer(const std::string& server_key, bool shutdown_remote = false);
        void DisconnectAll(bool shutdown_local = false);
        void PollAll();

        void SetActiveServer(const std::string& server_key);
        const std::string& GetActiveServerKey() const noexcept { return active_server_key_; }

        bool SubmitCommandTo(const std::string& server_key, const core::WorldCommand& cmd) noexcept;
        core::WorldSnapshot GetSnapshotFrom(const std::string& server_key, core::TimelineID tid, core::BranchID bid, uint64_t target_tick = 0ULL) const;
        std::vector<RemoteServerEndpoint> ListServers() const;

        bool SubmitCommand(const core::WorldCommand& cmd) noexcept override;
        core::WorldSnapshot GetLatestSnapshot() const override;
        core::WorldSnapshot GetSnapshotForTimeline(core::TimelineID tid, core::BranchID bid) const override;
        core::WorldSnapshot GetSnapshotAtTick(core::TimelineID tid, core::BranchID bid, uint64_t target_tick) const override;
        bool IsConnected() const noexcept override;
        const char* GetBackendStatusText() const noexcept override;

    private:
        struct Entry {
            std::string label{};
            std::unique_ptr<NetClient> client{};
        };
        std::unordered_map<std::string, Entry> servers_{};
        std::string active_server_key_ = "local";
        mutable char status_cache_[160]{ "NetClientPool: 尚未連線" };
    };

} // namespace net