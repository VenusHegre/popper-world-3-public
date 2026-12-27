#pragma once

#include <cstdint>
#include <memory>
#include "core/Database.h"
#include "core/WorldServer.h"
#include "net/NetProtocol.h"

namespace net {

    class NetServer {
    public:
        static constexpr double kIdleGracePeriodSec = 30.0; // 無人連線寬限期：30 秒後自動存檔並退出

        NetServer();
        ~NetServer();

        NetServer(const NetServer&) = delete;
        NetServer& operator=(const NetServer&) = delete;

        // 啟動 ENet UDP 伺服器監聽指定連接埠
        bool Start(uint16_t port = kDefaultWorldPort, size_t max_clients = 32);
        void Stop();

        // 執行一次網路輪詢、派發已驗證的 FlatBuffers 指令至 WorldServer，並以 16 Hz 廣播快照
        void PollAndBroadcast(core::WorldServer& world_server, core::Database& db);

        size_t ConnectedPeerCount() const noexcept;
        bool ShouldAutoShutdown() const noexcept;

    private:
        struct Impl;
        std::unique_ptr<Impl> impl_;
    };

} // namespace net
