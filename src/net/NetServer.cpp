#define NOMINMAX
#include "net/NetServer.h"
#include "net/PacketCrypto.h"
#include "net/PeerAuthStore.h"
#include <algorithm>
#include <chrono>
#include <cstring>
#include <unordered_map>
#include <vector>
#include <enet/enet.h>

namespace net {
    namespace {
        struct PeerSession { PacketCrypto crypto{}; uint64_t tx_seq = 1ULL; uint32_t perm_mask = PermNone; };
        std::string FormatPeerKey(const ENetPeer* p) { char ip[64]{}; enet_address_get_host_ip(&p->address, ip, sizeof(ip)); return ip; }
    }
    struct NetServer::Impl {
        ENetHost* host = nullptr; bool enet_initialized = false; bool auto_shutdown_triggered = false;
        std::unordered_map<ENetPeer*, PeerSession> sessions{};
        std::chrono::steady_clock::time_point last_active_time = std::chrono::steady_clock::now();
        std::unordered_map<core::TimelineKey, uint64_t, core::TimelineKeyHash> last_ticks{}; std::unordered_map<core::TimelineKey, bool, core::TimelineKeyHash> last_paused{};
    };
    NetServer::NetServer() : impl_(std::make_unique<Impl>()) {}
    NetServer::~NetServer() { Stop(); }
    size_t NetServer::ConnectedPeerCount() const noexcept { return impl_->sessions.size(); }
    bool NetServer::ShouldAutoShutdown() const noexcept { return impl_->auto_shutdown_triggered; }
    bool NetServer::Start(uint16_t port, size_t max_clients) {
        Stop(); if (enet_initialize() != 0) return false; impl_->enet_initialized = true;
        ENetAddress addr{}; addr.host = ENET_HOST_ANY; addr.port = port;
        impl_->host = enet_host_create(&addr, max_clients, 2, 0, 0);
        if (!impl_->host) { enet_deinitialize(); impl_->enet_initialized = false; return false; }
        impl_->sessions.clear(); impl_->auto_shutdown_triggered = false;
        impl_->last_active_time = std::chrono::steady_clock::now(); impl_->last_ticks.clear(); impl_->last_paused.clear(); return true;
    }
    void NetServer::Stop() {
        if (impl_->host) { enet_host_flush(impl_->host); enet_host_destroy(impl_->host); impl_->host = nullptr; }
        if (impl_->enet_initialized) { enet_deinitialize(); impl_->enet_initialized = false; } impl_->sessions.clear();
    }
    void NetServer::PollAndBroadcast(core::WorldServer& world_server, core::Database& db) {
        if (!impl_->host) return; const auto now = std::chrono::steady_clock::now(); ENetEvent ev{};
        while (enet_host_service(impl_->host, &ev, 0) > 0) {
            if (ev.type == ENET_EVENT_TYPE_CONNECT) {
                const std::string pkey = FormatPeerKey(ev.peer);
                const bool loopback = (pkey == "127.0.0.1" || pkey == "::1");
                auto [it, ins] = impl_->sessions.try_emplace(ev.peer); it->second.tx_seq = 1ULL; it->second.perm_mask = PeerAuthStore::ResolvePeerMask(db, pkey, loopback);
                impl_->last_active_time = now; impl_->last_ticks.clear(); impl_->last_paused.clear();
            } else if (ev.type == ENET_EVENT_TYPE_RECEIVE) {
                impl_->last_active_time = now; auto sit = impl_->sessions.find(ev.peer);
                if (sit != impl_->sessions.end() && ev.packet && ev.packet->data && ev.packet->dataLength <= kMaxPacketBytes) {
                    if (ev.packet->dataLength == 33 && ev.packet->data[0] == PacketCrypto::kHandshakeMagic) {
                        std::array<uint8_t, PacketCrypto::kKeyBytes> cli_pub{}, srv_pub{};
                        std::memcpy(cli_pub.data(), ev.packet->data + 1, 32);
                        sit->second.crypto.GenerateEphemeralKeyPair(srv_pub); sit->second.crypto.DeriveSessionKeyFromPeer(cli_pub); sit->second.tx_seq = 1ULL;
                        std::array<uint8_t, 33> reply{}; reply[0] = PacketCrypto::kHandshakeMagic; std::memcpy(reply.data() + 1, srv_pub.data(), 32);
                        if (ENetPacket* hp = enet_packet_create(reply.data(), 33, ENET_PACKET_FLAG_RELIABLE))
                            enet_peer_send(ev.peer, static_cast<enet_uint8>(PacketChannel::ReliableCommands), hp);
                        impl_->last_ticks.clear(); impl_->last_paused.clear();
                    } else if (sit->second.crypto.IsReady()) {
                        std::vector<uint8_t> plain; core::WorldCommand cmd{};
                        if (sit->second.crypto.DecryptAndVerifySequence(ev.packet->data, ev.packet->dataLength, plain) &&
                            NetProtocol::DeserializeCommand(plain.data(), plain.size(), cmd) &&
                            PeerAuthStore::IsCommandAuthorized(sit->second.perm_mask, cmd.type)) world_server.SubmitCommand(cmd);
                    }
                }
                if (ev.packet) enet_packet_destroy(ev.packet);
            } else if (ev.type == ENET_EVENT_TYPE_DISCONNECT) { impl_->sessions.erase(ev.peer); impl_->last_active_time = now; }
        }
        if (!impl_->sessions.empty()) {
            bool any_sent = false;
            for (const auto& tkey : world_server.ListActiveTimelines()) {
                const core::WorldSnapshot snap = world_server.GetSnapshotForTimeline(tkey.timeline_id, tkey.branch_id);
                auto& prev_tk = impl_->last_ticks[tkey];
                auto& prev_ps = impl_->last_paused[tkey];
                const bool state_changed = (impl_->last_paused.find(tkey) == impl_->last_paused.end()) || (snap.paused != prev_ps);
                if (snap.tick == prev_tk && !state_changed && prev_tk != UINT64_MAX) continue;
                prev_tk = snap.tick;
                prev_ps = snap.paused;
                const std::vector<uint8_t> raw = NetProtocol::SerializeSnapshot(snap);
                for (auto& kv : impl_->sessions) {
                    std::vector<uint8_t> enc;
                    if (kv.second.crypto.IsReady() && !raw.empty() && kv.second.crypto.EncryptPacket(kv.second.tx_seq++, raw.data(), raw.size(), enc) && enc.size() <= kMaxPacketBytes) {
                        if (ENetPacket* pkt = enet_packet_create(enc.data(), enc.size(), ENET_PACKET_FLAG_UNSEQUENCED)) {
                            enet_peer_send(kv.first, static_cast<enet_uint8>(PacketChannel::UnreliableState), pkt);
                            any_sent = true;
                        }
                    }
                }
            }
            if (any_sent) enet_host_flush(impl_->host);
        }
        (void)now; // 伺服器改為手動關閉，移除 30 秒無人自動退出
    }
} // namespace net

