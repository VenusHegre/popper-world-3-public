#define NOMINMAX
#include "net/NetClient.h"
#include "net/PacketCrypto.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <mutex>
#include <unordered_map>
#include <vector>
#include <enet/enet.h>

namespace net {

    struct NetClient::Impl {
        ENetHost* client_host = nullptr;
        ENetPeer* server_peer = nullptr;
        bool enet_initialized = false;
        PacketCrypto crypto{};
        uint64_t tx_seq = 1ULL;
        void BeginHandshake() {
            if (!client_host || !server_peer || !connected) return;
            std::array<uint8_t, PacketCrypto::kKeyBytes> pub{};
            crypto.GenerateEphemeralKeyPair(pub); tx_seq = 1ULL;
            std::array<uint8_t, 33> hs{}; hs[0] = PacketCrypto::kHandshakeMagic;
            std::memcpy(hs.data() + 1, pub.data(), pub.size());
            if (ENetPacket* p = enet_packet_create(hs.data(), hs.size(), ENET_PACKET_FLAG_RELIABLE)) {
                enet_peer_send(server_peer, static_cast<enet_uint8>(PacketChannel::ReliableCommands), p);
                enet_host_flush(client_host);
            }
        }

        std::string target_host = "127.0.0.1";
        uint16_t target_port = kDefaultWorldPort;

        bool connected = false;
        bool intentional_disconnect = false;
        int reconnect_attempts = 0;
        std::chrono::steady_clock::time_point next_reconnect_time{};

        mutable std::mutex snapshot_mutex;
        core::WorldSnapshot latest_snapshot{};
        core::TimelineKey active_key{};
        struct TickKey {
            core::TimelineID tid = 0;
            core::BranchID bid = 0;
            uint64_t tick = 0;
            bool operator==(const TickKey& o) const noexcept { return tid == o.tid && bid == o.bid && tick == o.tick; }
        };
        struct TickKeyHash {
            size_t operator()(const TickKey& k) const noexcept {
                return (static_cast<size_t>(k.tid) << 32) ^ (static_cast<size_t>(k.bid) << 16) ^ static_cast<size_t>(k.tick);
            }
        };
        std::unordered_map<core::TimelineKey, core::WorldSnapshot, core::TimelineKeyHash> timeline_snapshots{};
        std::unordered_map<TickKey, core::WorldSnapshot, TickKeyHash> tick_snapshots{};
        char status_text[128]{ "ENet: 尚未連線" };

        void UpdateStatusText(const char* fmt, const char* arg = "", int num = 0) noexcept {
            std::snprintf(status_text, sizeof(status_text), fmt, arg, num);
        }

        bool SendRawCommand(const core::WorldCommand& cmd) noexcept {
            if (!client_host || !server_peer || !connected || !crypto.IsReady()) { return false; }
            const std::vector<uint8_t> payload = NetProtocol::SerializeCommand(cmd);
            std::vector<uint8_t> encrypted;
            if (payload.empty() || !crypto.EncryptPacket(tx_seq++, payload.data(), payload.size(), encrypted) || encrypted.size() > kMaxPacketBytes) { return false; }
            ENetPacket* pkt = enet_packet_create(encrypted.data(), encrypted.size(), ENET_PACKET_FLAG_RELIABLE);
            if (!pkt) {
                return false;
            }
            if (enet_peer_send(server_peer, static_cast<enet_uint8>(PacketChannel::ReliableCommands), pkt) < 0) {
                enet_packet_destroy(pkt);
                return false;
            }
            enet_host_flush(client_host);
            return true;
        }
    };

    NetClient::NetClient() : impl_(std::make_unique<Impl>()) {}

    NetClient::~NetClient() {
        Disconnect(false);
    }

    bool NetClient::ProbeServerAlive(const std::string& host_ip, uint16_t port, uint32_t timeout_ms) {
        if (enet_initialize() != 0) {
            return false;
        }

        ENetHost* probe_host = enet_host_create(nullptr, 1, 2, 0, 0);
        if (!probe_host) {
            enet_deinitialize();
            return false;
        }

        ENetAddress addr{};
        enet_address_set_host(&addr, host_ip.c_str());
        addr.port = port;

        ENetPeer* peer = enet_host_connect(probe_host, &addr, 2, 0);
        bool alive = false;
        if (peer) {
            ENetEvent ev{};
            if (enet_host_service(probe_host, &ev, timeout_ms) > 0 && ev.type == ENET_EVENT_TYPE_CONNECT) {
                alive = true;
                enet_peer_disconnect_now(peer, 0);
                enet_host_flush(probe_host);
            }
            else {
                enet_peer_reset(peer);
            }
        }

        enet_host_destroy(probe_host);
        enet_deinitialize();
        return alive;
    }
    bool NetClient::Connect(const std::string& host_ip, uint16_t port, uint32_t timeout_ms) {
        Disconnect(false);

        impl_->target_host = host_ip;
        impl_->target_port = port;
        impl_->intentional_disconnect = false;
        impl_->reconnect_attempts = 0;

        if (enet_initialize() != 0) {
            impl_->UpdateStatusText("ENet: 初始化失敗");
            return false;
        }
        impl_->enet_initialized = true;

        impl_->client_host = enet_host_create(nullptr, 1, 2, 0, 0);
        if (!impl_->client_host) {
            impl_->UpdateStatusText("ENet: 建立用戶端 Host 失敗");
            enet_deinitialize();
            impl_->enet_initialized = false;
            return false;
        }

        ENetAddress addr{};
        enet_address_set_host(&addr, host_ip.c_str());
        addr.port = port;

        impl_->server_peer = enet_host_connect(impl_->client_host, &addr, 2, 0);
        if (!impl_->server_peer) {
            impl_->UpdateStatusText("ENet: 無法建立連線目標");
            Disconnect(false);
            return false;
        }

        ENetEvent event{};
        if (enet_host_service(impl_->client_host, &event, timeout_ms) > 0 && event.type == ENET_EVENT_TYPE_CONNECT) {
            impl_->connected = true;
            impl_->BeginHandshake();
            if (impl_->server_peer) enet_peer_throttle_configure(impl_->server_peer, 500, 2, 2);
            impl_->UpdateStatusText("ENet 已連線 -> %s:%d", host_ip.c_str(), static_cast<int>(port));
            return true;
        }

        enet_peer_reset(impl_->server_peer);
        impl_->server_peer = nullptr;
        impl_->crypto.Reset();
        impl_->connected = false;
        impl_->UpdateStatusText("ENet 連線逾時 -> %s:%d", host_ip.c_str(), static_cast<int>(port));
        return false;
    }

    void NetClient::Disconnect(bool shutdown_remote) {
        impl_->intentional_disconnect = true;

        if (shutdown_remote && impl_->connected && impl_->server_peer) {
            core::WorldCommand stop_cmd{};
            stop_cmd.type = core::CommandType::RequestServerShutdown;
            impl_->SendRawCommand(stop_cmd);
        }

        if (impl_->server_peer && impl_->client_host) {
            enet_peer_disconnect_now(impl_->server_peer, 0);
            enet_host_flush(impl_->client_host);
            impl_->server_peer = nullptr;
        }
        if (impl_->client_host) {
            enet_host_destroy(impl_->client_host);
            impl_->client_host = nullptr;
        }
        if (impl_->enet_initialized) {
            enet_deinitialize();
            impl_->enet_initialized = false;
        }

        impl_->crypto.Reset();
        impl_->connected = false;
        impl_->UpdateStatusText("ENet: 已中斷連線");
    }
    void NetClient::Poll() {
        if (!impl_->client_host) {
            return;
        }

        ENetEvent event{};
        while (enet_host_service(impl_->client_host, &event, 0) > 0) {
            switch (event.type) {
            case ENET_EVENT_TYPE_CONNECT: {
                impl_->connected = true;
            impl_->BeginHandshake();
                impl_->reconnect_attempts = 0;
                impl_->UpdateStatusText("ENet 已連線 -> %s:%d", impl_->target_host.c_str(), static_cast<int>(impl_->target_port));
                break;
            }

            case ENET_EVENT_TYPE_RECEIVE: {
                if (event.packet && event.packet->data && event.packet->dataLength <= kMaxPacketBytes) {
                    if (event.packet->dataLength == 33 && event.packet->data[0] == PacketCrypto::kHandshakeMagic) {
                        std::array<uint8_t, PacketCrypto::kKeyBytes> srv_pub{};
                        std::memcpy(srv_pub.data(), event.packet->data + 1, srv_pub.size());
                        impl_->crypto.DeriveSessionKeyFromPeer(srv_pub);
                        core::WorldCommand init_lobby{};
                        init_lobby.type = core::CommandType::SwitchTimeline;
                        init_lobby.timeline_id = 0U; init_lobby.aux_id = 0U;
                        (void)impl_->SendRawCommand(init_lobby);
                    } else if (impl_->crypto.IsReady()) {
                        std::vector<uint8_t> plain;
                        core::WorldSnapshot incoming{};
                        if (impl_->crypto.DecryptAndVerifySequence(event.packet->data, event.packet->dataLength, plain) &&
                            NetProtocol::DeserializeSnapshot(plain.data(), plain.size(), incoming)) {
                            std::lock_guard<std::mutex> lock(impl_->snapshot_mutex);
                            const core::TimelineKey key{ incoming.timeline_id, incoming.branch_id };
                            const Impl::TickKey tkey{ incoming.timeline_id, incoming.branch_id, incoming.tick };
                            if (!core::IsForesightBranch(incoming.branch_id) && incoming.tick >= impl_->latest_snapshot.tick) {
                                impl_->active_key = key;
                                impl_->latest_snapshot = incoming;
                            }
                            if (impl_->tick_snapshots.size() > 256) impl_->tick_snapshots.clear();
                            impl_->tick_snapshots[tkey] = incoming;
                            impl_->timeline_snapshots[key] = std::move(incoming);
                        }
                    }
                }
                if (event.packet) enet_packet_destroy(event.packet);
                break;
            }
            case ENET_EVENT_TYPE_DISCONNECT: {
                impl_->crypto.Reset();
        impl_->connected = false;
                impl_->server_peer = nullptr;
                if (!impl_->intentional_disconnect) {
                    impl_->reconnect_attempts = 1;
                    impl_->next_reconnect_time = std::chrono::steady_clock::now() + std::chrono::seconds(1);
                    impl_->UpdateStatusText("ENet 瞬斷，準備重連 (%s 第 %d/5 次)", impl_->target_host.c_str(), 1);
                }
                break;
            }

            case ENET_EVENT_TYPE_NONE:
                break;
            }
        }

        // 鐵律 7：非主動斷線時自動執行最多 5 次指數退避重連 (1s / 2s / 4s / 8s / 16s)
        if (!impl_->connected && !impl_->intentional_disconnect &&
            impl_->reconnect_attempts > 0 && impl_->reconnect_attempts <= kMaxReconnectAttempts) {
            const auto now = std::chrono::steady_clock::now();
            if (now >= impl_->next_reconnect_time) {
                if (impl_->server_peer) {
                    enet_peer_reset(impl_->server_peer);
                    impl_->server_peer = nullptr;
                }

                ENetAddress addr{};
                enet_address_set_host(&addr, impl_->target_host.c_str());
                addr.port = impl_->target_port;
                impl_->server_peer = enet_host_connect(impl_->client_host, &addr, 2, 0);

                const int delay_sec = 1 << std::min(4, impl_->reconnect_attempts - 1);
                impl_->UpdateStatusText("ENet 重連中 -> %s (第 %d/5 次)", impl_->target_host.c_str(), impl_->reconnect_attempts);
                ++impl_->reconnect_attempts;
                impl_->next_reconnect_time = now + std::chrono::seconds(delay_sec);
            }
        }
    }

    bool NetClient::SubmitCommand(const core::WorldCommand& cmd) noexcept {
        return impl_->SendRawCommand(cmd);
    }

    core::WorldSnapshot NetClient::GetLatestSnapshot() const {
        std::lock_guard<std::mutex> lock(impl_->snapshot_mutex);
        return impl_->latest_snapshot;
    }


    core::WorldSnapshot NetClient::GetSnapshotForTimeline(core::TimelineID tid, core::BranchID bid) const {
        std::lock_guard<std::mutex> lock(impl_->snapshot_mutex);
        auto it = impl_->timeline_snapshots.find({ tid, bid });
        return (it != impl_->timeline_snapshots.end()) ? it->second : impl_->latest_snapshot;
    }
    core::WorldSnapshot NetClient::GetSnapshotAtTick(core::TimelineID tid, core::BranchID bid, uint64_t target_tick) const {
        if (target_tick == 0ULL) return GetSnapshotForTimeline(tid, bid);
        std::lock_guard<std::mutex> lock(impl_->snapshot_mutex);
        auto exact = impl_->tick_snapshots.find({ tid, bid, target_tick });
        if (exact != impl_->tick_snapshots.end()) return exact->second;
        const core::WorldSnapshot* best = nullptr;
        for (const auto& kv : impl_->tick_snapshots) {
            if (kv.first.tid == tid && kv.first.bid == bid && kv.first.tick <= target_tick) {
                if (!best || kv.first.tick > best->tick) best = &kv.second;
            }
        }
        if (best) return *best;
        auto it = impl_->timeline_snapshots.find({ tid, bid });
        return (it != impl_->timeline_snapshots.end()) ? it->second : impl_->latest_snapshot;
    }

    bool NetClient::IsConnected() const noexcept {
        return impl_->connected;
    }

    const char* NetClient::GetBackendStatusText() const noexcept {
        return impl_->status_text;
    }

    const std::string& NetClient::GetTargetHost() const noexcept {
        return impl_->target_host;
    }

    uint16_t NetClient::GetTargetPort() const noexcept {
        return impl_->target_port;
    }

} // namespace net
