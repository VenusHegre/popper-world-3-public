#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include "core/ICommandSink.h"
#include "net/NetProtocol.h"

namespace net {

    class NetClient final : public core::ICommandSink {
    public:
        static constexpr int kMaxReconnectAttempts = 5;

        NetClient();
        ~NetClient() override;

        NetClient(const NetClient&) = delete;
        NetClient& operator=(const NetClient&) = delete;

        // 鐵律 7：對指定位址進行 300ms 埠號探測（Connect-Before-Spawn），不建立長期狀態
        static bool ProbeServerAlive(const std::string& host_ip = "127.0.0.1", uint16_t port = kDefaultWorldPort, uint32_t timeout_ms = 300);

        // 連線至指定伺服器（若先前連著本機伺服器，可選擇先發送安全存檔並關閉指令）
        bool Connect(const std::string& host_ip = "127.0.0.1", uint16_t port = kDefaultWorldPort, uint32_t timeout_ms = 1000);

        // 主動斷線（若 shutdown_remote 為 true，會先送出 RequestServerShutdown 讓本機無頭伺服器存檔退出）
        void Disconnect(bool shutdown_remote = false);

        // 每幀由用戶端主迴圈呼叫：處理 ENet 封包接收、更新本地快照與執行指數退避重連
        void Poll();

        // ---------------------------------------------------------------------
        // core::ICommandSink 介面實作
        // ---------------------------------------------------------------------
        bool SubmitCommand(const core::WorldCommand& cmd) noexcept override;
        core::WorldSnapshot GetLatestSnapshot() const override;
        core::WorldSnapshot GetSnapshotForTimeline(core::TimelineID tid, core::BranchID bid) const override;
        core::WorldSnapshot GetSnapshotAtTick(core::TimelineID tid, core::BranchID bid, uint64_t target_tick) const override; bool IsConnected() const noexcept override;
        const char* GetBackendStatusText() const noexcept override;

        const std::string& GetTargetHost() const noexcept;
        uint16_t GetTargetPort() const noexcept;

    private:
        struct Impl;
        std::unique_ptr<Impl> impl_;
    };

} // namespace net
