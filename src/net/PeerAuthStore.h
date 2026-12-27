#pragma once
#include <cstdint>
#include <string>
#include "core/CommandQueue.h"
#include "core/Database.h"

namespace net {

    enum PeerPermissionMask : uint32_t {
        PermNone           = 0U,
        PermCameraObserve  = 1U << 0,
        PermUnitCommand    = 1U << 1,
        PermHistoryEdit    = 1U << 2,
        PermAdminAll       = 0xFFFFFFFFU
    };

    class PeerAuthStore {
    public:
        static bool EnsureSchema(core::Database& db);
        static uint32_t ResolvePeerMask(core::Database& db, const std::string& peer_key, bool is_loopback);
        static bool SetPeerMask(core::Database& db, const std::string& peer_key, uint32_t mask, const std::string& note = "");
        static bool IsCommandAuthorized(uint32_t perm_mask, core::CommandType cmd_type) noexcept;
    };

} // namespace net
