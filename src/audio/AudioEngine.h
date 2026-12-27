#pragma once
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include "core/WorldTypes.h"

namespace core { class Database; }

namespace audio {

    struct AudioPresetDef {
        bool valid = false;
        uint8_t source_type = 0; // 0=Oscillator, 1=Modal, 2=Noise
        uint8_t waveform = 0;    // 0=Sine, 1=Tri, 2=Saw, 3=Square, 4=White, 5=Pink, 6=Brown
        uint8_t filter_type = 0; // 0=LowPass, 1=HighPass, 2=BandPass, 3=Formant
        float base_freq_hz = 440.0f;
        float harmonics_ratio = 1.0f;
        float pitch_tracking = 1.0f;
        float cutoff_hz = 1800.0f;
        float resonance_q = 1.2f;
        float damping_sec = 0.45f;
        float vel_to_gain = 0.70f;
        float vel_to_cutoff = 0.40f;
    };

    template <size_t Capacity = 512>
    class SpscAudioEventQueue {
        static_assert((Capacity & (Capacity - 1)) == 0, "Capacity must be power of two");
    public:
        bool Push(const core::AudioTriggerEvent& ev) noexcept {
            const size_t h = head_.load(std::memory_order_relaxed);
            const size_t nh = (h + 1) & kMask;
            if (nh == tail_.load(std::memory_order_acquire)) return false;
            buf_.at(h) = ev;
            head_.store(nh, std::memory_order_release);
            return true;
        }
        bool Pop(core::AudioTriggerEvent& out) noexcept {
            const size_t t = tail_.load(std::memory_order_relaxed);
            if (t == head_.load(std::memory_order_acquire)) return false;
            out = buf_.at(t);
            tail_.store((t + 1) & kMask, std::memory_order_release);
            return true;
        }
    private:
        static constexpr size_t kMask = Capacity - 1;
        alignas(64) std::array<core::AudioTriggerEvent, Capacity> buf_{};
        alignas(64) std::atomic<size_t> head_{ 0 };
        alignas(64) std::atomic<size_t> tail_{ 0 };
    };

    class ProceduralAudioEngine {
    public:
        ProceduralAudioEngine();
        ~ProceduralAudioEngine();
        ProceduralAudioEngine(const ProceduralAudioEngine&) = delete;
        ProceduralAudioEngine& operator=(const ProceduralAudioEngine&) = delete;

        bool Initialize();
        void Shutdown();
        void ReloadPresetsFromDb(core::Database& db);
        bool EnqueueEvent(const core::AudioTriggerEvent& ev) noexcept;
        void SetTimeDilation(float time_scale, bool paused, bool time_erased) noexcept;
        void PumpAudioStream();

    private:
        struct Impl;
        std::unique_ptr<Impl> impl_;
    };

} // namespace audio