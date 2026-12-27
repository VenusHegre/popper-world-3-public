#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace net {

    class PacketCrypto {
    public:
        static constexpr size_t kKeyBytes = 32;
        static constexpr size_t kNonceBytes = 12;
        static constexpr size_t kTagBytes = 16;
        static constexpr uint8_t kHandshakeMagic = 0xE1;

        PacketCrypto();
        ~PacketCrypto();
        PacketCrypto(const PacketCrypto&) = delete;
        PacketCrypto& operator=(const PacketCrypto&) = delete;

        void GenerateEphemeralKeyPair(std::array<uint8_t, kKeyBytes>& out_public_key);
        bool DeriveSessionKeyFromPeer(const std::array<uint8_t, kKeyBytes>& peer_public_key);
        bool Initialize(const std::array<uint8_t, kKeyBytes>& session_key);
        void Reset() noexcept;
        bool IsReady() const noexcept;

        bool EncryptPacket(uint64_t sequence_id, const uint8_t* plaintext, size_t plain_size, std::vector<uint8_t>& out_packet) const;
        bool DecryptPacket(const uint8_t* packet_data, size_t packet_size, std::vector<uint8_t>& out_plaintext) const;
        bool DecryptAndVerifySequence(const uint8_t* packet_data, size_t packet_size, std::vector<uint8_t>& out_plaintext);

    private:
        struct Impl;
        std::unique_ptr<Impl> impl_;
    };

} // namespace net
