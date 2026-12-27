#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>
#include "core/CommandQueue.h"
#include "core/WorldTypes.h"

namespace net {

    constexpr uint16_t kDefaultWorldPort = 27015;
    constexpr size_t kMaxPacketBytes = 4 * 1024 * 1024; // 4 MB 封包上限防記憶體溢位

    enum class PacketChannel : uint8_t {
        ReliableCommands = 0, // 上行可靠指令通道
        UnreliableState = 1  // 下行快照狀態通道
    };

    class NetProtocol {
    public:
        // 將 WorldCommand 打包為帶 FileIdentifier ("PW03") 的 FlatBuffers 二進位緩衝區
        static std::vector<uint8_t> SerializeCommand(const core::WorldCommand& cmd);

        // 先執行 flatbuffers::Verifier 結構與邊界檢查，通過後才解包為 WorldCommand
        static bool DeserializeCommand(const uint8_t* data, size_t size, core::WorldCommand& out_cmd) noexcept;

        // 將完整 WorldSnapshot（含天體 OrbitParams 與 RGBA 色碼）打包為 FlatBuffers 二進位緩衝區
        static std::vector<uint8_t> SerializeSnapshot(const core::WorldSnapshot& snapshot);

        // 先執行 flatbuffers::Verifier 結構與邊界檢查，通過後才解包為 WorldSnapshot
        static bool DeserializeSnapshot(const uint8_t* data, size_t size, core::WorldSnapshot& out_snapshot);
    };

} // namespace net

