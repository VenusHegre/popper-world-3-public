#include "net/PacketCrypto.h"
#include <cstring>
#include <random>
#include <monocypher.h>

namespace net {

    struct PacketCrypto::Impl {
        bool ready = false;
        bool has_ephemeral = false;
        uint64_t max_recv_seq = 0;
        uint64_t replay_bitmap = 0;
        std::array<uint8_t, kKeyBytes> secret_key{};
        std::array<uint8_t, kKeyBytes> public_key{};
        std::array<uint8_t, kKeyBytes> key{};
        ~Impl() { WipeAll(); }
        void WipeAll() noexcept {
            crypto_wipe(secret_key.data(), secret_key.size());
            crypto_wipe(public_key.data(), public_key.size());
            crypto_wipe(key.data(), key.size());
            ready = false; has_ephemeral = false; max_recv_seq = 0; replay_bitmap = 0;
        }
    };

    PacketCrypto::PacketCrypto() : impl_(std::make_unique<Impl>()) {}
    PacketCrypto::~PacketCrypto() = default;
    void PacketCrypto::Reset() noexcept { impl_->WipeAll(); }
    bool PacketCrypto::IsReady() const noexcept { return impl_->ready; }

    void PacketCrypto::GenerateEphemeralKeyPair(std::array<uint8_t, kKeyBytes>& out_public_key) {
        impl_->WipeAll();
        std::random_device rd;
        for (size_t i = 0; i < kKeyBytes; i += 4) {
            const uint32_t v = rd();
            std::memcpy(impl_->secret_key.data() + i, &v, 4);
        }
        crypto_x25519_public_key(impl_->public_key.data(), impl_->secret_key.data());
        impl_->has_ephemeral = true;
        out_public_key = impl_->public_key;
    }

    bool PacketCrypto::DeriveSessionKeyFromPeer(const std::array<uint8_t, kKeyBytes>& peer_public_key) {
        if (!impl_->has_ephemeral) return false;
        std::array<uint8_t, kKeyBytes> raw_shared{};
        crypto_x25519(raw_shared.data(), impl_->secret_key.data(), peer_public_key.data());
        crypto_blake2b(impl_->key.data(), kKeyBytes, raw_shared.data(), raw_shared.size());
        crypto_wipe(raw_shared.data(), raw_shared.size());
        crypto_wipe(impl_->secret_key.data(), impl_->secret_key.size());
        impl_->has_ephemeral = false; impl_->max_recv_seq = 0; impl_->replay_bitmap = 0; impl_->ready = true;
        return true;
    }

    bool PacketCrypto::Initialize(const std::array<uint8_t, kKeyBytes>& session_key) {
        impl_->WipeAll(); impl_->key = session_key; impl_->ready = true; return true;
    }

    bool PacketCrypto::EncryptPacket(uint64_t sequence_id, const uint8_t* plaintext, size_t plain_size, std::vector<uint8_t>& out_packet) const {
        if (!impl_->ready || (!plaintext && plain_size > 0)) return false;
        std::array<uint8_t, 24> full_nonce{};
        std::memcpy(full_nonce.data(), &sequence_id, sizeof(uint64_t));
        out_packet.resize(kNonceBytes + plain_size + kTagBytes);
        std::memcpy(out_packet.data(), full_nonce.data(), kNonceBytes);
        crypto_aead_lock(out_packet.data() + kNonceBytes, out_packet.data() + kNonceBytes + plain_size, impl_->key.data(), full_nonce.data(), nullptr, 0, plaintext, plain_size);
        return true;
    }

    bool PacketCrypto::DecryptPacket(const uint8_t* packet_data, size_t packet_size, std::vector<uint8_t>& out_plaintext) const {
        if (!impl_->ready || !packet_data || packet_size < kNonceBytes + kTagBytes) return false;
        const size_t cipher_size = packet_size - kNonceBytes - kTagBytes;
        out_plaintext.resize(cipher_size);
        std::array<uint8_t, 24> full_nonce{};
        std::memcpy(full_nonce.data(), packet_data, kNonceBytes);
        return crypto_aead_unlock(out_plaintext.data(), packet_data + kNonceBytes + cipher_size, impl_->key.data(), full_nonce.data(), nullptr, 0, packet_data + kNonceBytes, cipher_size) == 0;
    }

    bool PacketCrypto::DecryptAndVerifySequence(const uint8_t* packet_data, size_t packet_size, std::vector<uint8_t>& out_plaintext) {
        if (!DecryptPacket(packet_data, packet_size, out_plaintext)) return false;
        uint64_t seq = 0;
        std::memcpy(&seq, packet_data, sizeof(uint64_t));
        if (seq == 0ULL) return false;
        if (seq > impl_->max_recv_seq) {
            const uint64_t shift = seq - impl_->max_recv_seq;
            impl_->replay_bitmap = (shift >= 64ULL) ? 1ULL : ((impl_->replay_bitmap << shift) | 1ULL);
            impl_->max_recv_seq = seq;
            return true;
        }
        const uint64_t diff = impl_->max_recv_seq - seq;
        if (diff >= 64ULL || ((impl_->replay_bitmap >> diff) & 1ULL) != 0ULL) return false;
        impl_->replay_bitmap |= (1ULL << diff);
        return true;
    }

} // namespace net
