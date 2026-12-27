#include "audio/AudioEngine.h"
#include "core/Database.h"
#include <SDL3/SDL.h>
#include <sqlite3.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace audio {
namespace {
constexpr float kSampleRate = 48000.0f;
constexpr float kTwoPi = 6.28318530718f;

struct ModalVoice {
    bool active = false;
    uint8_t src_type = 0, waveform = 0, flt_type = 0, exc_type = 0;
    float p1 = 0.0f, p2 = 0.0f, freq = 440.0f, harm = 1.0f;
    float env = 0.0f, decay = 0.9995f, cutoff_norm = 0.35f, res_q = 1.2f;
    float lp1 = 0.0f, bp1 = 0.0f, lp2 = 0.0f, bp2 = 0.0f;
    float pink_b0 = 0.0f, pink_b1 = 0.0f, brown_z = 0.0f;
};
} // namespace

struct ProceduralAudioEngine::Impl {
    SDL_AudioStream* stream = nullptr;
    SpscAudioEventQueue<512> queue{};
    std::array<ModalVoice, 32> voices{};
    std::vector<AudioPresetDef> presets{};
    std::atomic<float> time_scale{ 1.0f };
    std::atomic<bool> paused{ false };
    std::atomic<bool> time_erased{ false };
    uint32_t rng = 0x12345678u;

    Impl() {
        presets.resize(17);
        presets[0]  = { true, 0, 0, 0, 440.0f, 1.00f, 0.00f, 2400.0f, 1.0f, 0.18f, 0.70f, 0.20f };
        presets[1]  = { true, 1, 0, 0, 320.0f, 1.59f, 0.20f, 1400.0f, 2.2f, 0.18f, 0.85f, 0.50f };
        presets[2]  = { true, 1, 0, 2, 520.0f, 2.76f, 0.50f, 3600.0f, 6.5f, 2.50f, 0.90f, 0.65f };
        presets[3]  = { true, 1, 0, 0, 190.0f, 1.32f, 0.15f,  950.0f, 1.8f, 0.25f, 0.85f, 0.45f };
        presets[4]  = { true, 1, 0, 2, 980.0f, 3.14f, 0.40f, 5200.0f, 9.0f, 1.40f, 0.80f, 0.70f };
        presets[5]  = { true, 1, 0, 0, 140.0f, 1.15f, 0.10f,  650.0f, 1.1f, 0.10f, 0.80f, 0.35f };
        presets[6]  = { true, 2, 4, 2, 440.0f, 1.00f, 0.00f, 1200.0f, 1.5f, 0.35f, 0.95f, 0.80f };
        presets[7]  = { true, 2, 6, 0,  65.0f, 1.00f, 0.00f,  160.0f, 1.4f, 4.20f, 0.95f, 0.75f };
        presets[8]  = { true, 2, 5, 2, 180.0f, 1.00f, 0.00f,  420.0f, 3.2f, 2.50f, 0.60f, 0.55f };
        presets[9]  = { true, 0, 2, 0, 440.0f, 1.00f, 1.00f, 2400.0f, 1.8f, 0.85f, 0.75f, 0.60f };
        presets[10] = { true, 1, 0, 0, 440.0f, 1.00f, 1.00f, 3200.0f, 1.5f, 1.60f, 0.85f, 0.65f };
        presets[11] = { true, 0, 1, 0, 440.0f, 1.00f, 1.00f, 1600.0f, 1.2f, 0.45f, 0.70f, 0.45f };
        presets[12] = { true, 0, 2, 2, 440.0f, 1.00f, 1.00f, 1800.0f, 3.8f, 0.60f, 0.85f, 0.75f };
        presets[13] = { true, 1, 0, 0, 110.0f, 1.59f, 1.00f,  380.0f, 2.0f, 1.20f, 0.90f, 0.60f };
        presets[14] = { true, 0, 2, 3, 115.0f, 1.00f, 1.00f,  920.0f, 4.5f, 0.35f, 0.70f, 0.40f };
        presets[15] = { true, 0, 2, 3, 225.0f, 1.00f, 1.00f, 1450.0f, 4.5f, 0.35f, 0.70f, 0.40f };
        presets[16] = { true, 0, 2, 3, 330.0f, 1.00f, 1.00f, 1950.0f, 4.5f, 0.35f, 0.70f, 0.40f };
    }

    float NextWhite() noexcept {
        rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
        return (static_cast<float>(rng & 0xFFFFu) / 32767.5f) - 1.0f;
    }

    void SpawnSingleVoice(uint16_t pid, const core::AudioTriggerEvent& ev, float gain_scale) noexcept {
        for (auto& v : voices) {
            if (v.active) continue;
            v = ModalVoice{}; v.active = true; v.exc_type = ev.excitation_type;
            const float imp = std::clamp(ev.amplitude, 0.02f, 1.0f);
            if (pid > 0U || presets[0].valid) {
                const size_t safe_pid = (static_cast<size_t>(pid) < presets.size() && presets[pid].valid) ? static_cast<size_t>(pid) : 0U;
                const auto& p = presets[safe_pid];
                v.src_type = p.source_type; v.waveform = p.waveform; v.flt_type = p.filter_type;
                v.freq = std::clamp(p.base_freq_hz * (1.0f - p.pitch_tracking) + ev.frequency_hz * p.pitch_tracking, 20.0f, 8000.0f);
                v.harm = std::clamp(p.harmonics_ratio, 0.2f, 6.0f);
                const float gain_mod = (1.0f - p.vel_to_gain) + p.vel_to_gain * imp;
                v.env = std::clamp(imp * gain_mod * gain_scale, 0.02f, 1.0f);
                const float cut_hz = p.cutoff_hz * (1.0f + p.vel_to_cutoff * imp * 1.5f);
                v.cutoff_norm = std::clamp(cut_hz / 12000.0f, 0.02f, 0.95f);
                v.res_q = std::clamp(p.resonance_q, 0.5f, 16.0f);
                const float dur = std::max(0.02f, (ev.duration_sec > 0.02f) ? ev.duration_sec : p.damping_sec);
                v.decay = std::pow(0.001f, 1.0f / (dur * kSampleRate));
            } else {
                v.src_type = ev.material_or_timbre; v.flt_type = ev.filter_mode;
                v.freq = std::clamp(ev.frequency_hz, 20.0f, 8000.0f);
                v.env = std::clamp(imp * gain_scale, 0.02f, 1.0f);
                v.cutoff_norm = std::clamp(ev.world_pos[0] > 0.001f ? ev.world_pos[0] : 0.35f, 0.02f, 0.95f);
                v.res_q = std::clamp(ev.world_pos[1] > 0.01f ? ev.world_pos[1] * 10.0f : 1.2f, 0.5f, 16.0f);
                v.harm = std::clamp(ev.world_pos[2] > 0.05f ? ev.world_pos[2] : 1.59f, 0.2f, 6.0f);
                v.decay = std::pow(0.001f, 1.0f / (std::max(0.02f, ev.duration_sec) * kSampleRate));
            }
            if (ev.excitation_type == 1U) { v.freq *= 0.85f; v.cutoff_norm *= 0.72f; }
            else if (ev.excitation_type == 2U) { v.cutoff_norm = std::min(0.95f, v.cutoff_norm * 1.35f); }
            return;
        }
    }
};
ProceduralAudioEngine::ProceduralAudioEngine() : impl_(std::make_unique<Impl>()) {}
ProceduralAudioEngine::~ProceduralAudioEngine() { Shutdown(); }

bool ProceduralAudioEngine::Initialize() {
    if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) return false;
    SDL_AudioSpec spec{ SDL_AUDIO_F32, 1, static_cast<int>(kSampleRate) };
    impl_->stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
    if (!impl_->stream) return false;
    SDL_ResumeAudioStreamDevice(impl_->stream);
    return true;
}

void ProceduralAudioEngine::Shutdown() {
    if (impl_->stream) { SDL_DestroyAudioStream(impl_->stream); impl_->stream = nullptr; }
}

void ProceduralAudioEngine::ReloadPresetsFromDb(core::Database& db) {
    if (!db.IsOpen()) return;
    db.WithConnection([&](sqlite3* cx) {
        sqlite3_stmt* st = nullptr;
        const char* sql = "SELECT id,source_type,waveform,filter_type,freq,harmonics_ratio,pitch_tracking,cutoff_hz,resonance_q,damping_sec,imp_sens,vel_sens FROM audio_presets ORDER BY id ASC;";
        if (cx && sqlite3_prepare_v2(cx, sql, -1, &st, nullptr) == SQLITE_OK) {
            for (size_t i = 17; i < impl_->presets.size(); ++i) impl_->presets[i].valid = false;
            while (sqlite3_step(st) == SQLITE_ROW) {
                const int64_t id = sqlite3_column_int64(st, 0);
                if (id <= 0 || id > 65535) continue;
                const size_t idx = static_cast<size_t>(id) + 16U;
                if (idx >= impl_->presets.size()) impl_->presets.resize(idx + 1U);
                impl_->presets[idx] = { true, static_cast<uint8_t>(sqlite3_column_int(st, 1)), static_cast<uint8_t>(sqlite3_column_int(st, 2)), static_cast<uint8_t>(sqlite3_column_int(st, 3)),
                    static_cast<float>(sqlite3_column_double(st, 4)), static_cast<float>(sqlite3_column_double(st, 5)), static_cast<float>(sqlite3_column_double(st, 6)),
                    static_cast<float>(sqlite3_column_double(st, 7)), static_cast<float>(sqlite3_column_double(st, 8)), static_cast<float>(sqlite3_column_double(st, 9)),
                    static_cast<float>(sqlite3_column_double(st, 10)), static_cast<float>(sqlite3_column_double(st, 11)) };
            }
            sqlite3_finalize(st);
        }
    });
}

bool ProceduralAudioEngine::EnqueueEvent(const core::AudioTriggerEvent& ev) noexcept { return impl_->queue.Push(ev); }
void ProceduralAudioEngine::SetTimeDilation(float ts, bool p, bool te) noexcept {
    impl_->time_scale.store(std::clamp(ts, 0.1f, 50.0f), std::memory_order_relaxed);
    impl_->paused.store(p, std::memory_order_relaxed);
    impl_->time_erased.store(te, std::memory_order_relaxed);
}

void ProceduralAudioEngine::PumpAudioStream() {
    if (!impl_->stream) return;
    core::AudioTriggerEvent ev{};
    while (impl_->queue.Pop(ev)) {
        const bool dual = (ev.target_preset_id > 0U);
        impl_->SpawnSingleVoice(ev.preset_id, ev, dual ? 0.72f : 1.0f);
        if (dual) impl_->SpawnSingleVoice(ev.target_preset_id, ev, 0.72f);
    }
    if (SDL_GetAudioStreamQueued(impl_->stream) > static_cast<int>(kSampleRate * sizeof(float) * 0.12f)) return;
    constexpr size_t kChunk = 1024;
    std::array<float, kChunk> out{};
    const float pmul = impl_->time_erased.load() ? 0.55f : std::clamp(impl_->time_scale.load(), 0.5f, 2.0f);
    const bool paused = impl_->paused.load();
    for (size_t i = 0; i < kChunk; ++i) {
        float mix = 0.0f;
        for (auto& v : impl_->voices) {
            if (!v.active) continue;
            float raw = 0.0f;
            if (v.src_type == 2) {
                const float w = impl_->NextWhite();
                if (v.waveform == 6 || v.cutoff_norm < 0.25f) { v.brown_z = std::clamp(v.brown_z + w * 0.045f, -1.0f, 1.0f); raw = v.brown_z * 1.4f; }
                else if (v.waveform == 5 || v.cutoff_norm < 0.65f) { v.pink_b0 = 0.997f * v.pink_b0 + w * 0.029f; v.pink_b1 = 0.985f * v.pink_b1 + w * 0.032f; raw = (v.pink_b0 + v.pink_b1 + w * 0.18f) * 0.8f; }
                else raw = w * 0.65f;
            } else {
                const float f = v.freq * pmul;
                v.p1 = std::fmod(v.p1 + kTwoPi * f / kSampleRate, kTwoPi);
                v.p2 = std::fmod(v.p2 + kTwoPi * (f * v.harm) / kSampleRate, kTwoPi);
                const float t = v.p1 / kTwoPi;
                if (v.src_type == 0) {
                    if (v.waveform == 1) raw = 4.0f * std::abs(t - 0.5f) - 1.0f;
                    else if (v.waveform == 2) raw = 2.0f * t - 1.0f;
                    else if (v.waveform == 3) raw = (t < 0.5f) ? 0.8f : -0.8f;
                    else raw = std::sin(v.p1);
                } else if (v.src_type == 3) { raw = (std::sin(v.p1) + 0.5f * std::sin(v.p1 * 2.0f) * v.env + 0.25f * std::sin(v.p1 * 3.0f) * v.env * v.env) * 0.72f; } else if (v.src_type == 4) { const float det = 1.0f + (v.harm - 1.0f) * 0.012f; raw = (std::sin(v.p1) + std::sin(v.p1 * det) + std::sin(v.p1 / det)) * 0.42f; } else { raw = std::sin(v.p1) + 0.45f * std::sin(v.p2); }
                if (v.exc_type == 2U && v.env > 0.45f) raw += impl_->NextWhite() * 0.35f * v.env;
            }
            const float f_svf = std::clamp(v.cutoff_norm * 0.75f, 0.02f, 0.85f);
            const float q_damp = std::clamp(1.0f / v.res_q, 0.08f, 1.0f);
            const float hp = raw - v.lp1 - q_damp * v.bp1;
            v.bp1 += f_svf * hp; v.lp1 += f_svf * v.bp1;
            float sig = (v.flt_type == 1) ? hp : ((v.flt_type == 2) ? v.bp1 : v.lp1);
            if (v.flt_type == 3) {
                const float f2 = std::clamp(v.cutoff_norm * 1.45f, 0.08f, 0.92f);
                const float hp2 = raw - v.lp2 - 0.18f * v.bp2;
                v.bp2 += f2 * hp2; v.lp2 += f2 * v.bp2;
                sig = v.bp1 * 0.75f + v.bp2 * 0.55f;
            }
            mix += sig * v.env * 0.32f;
            if (!paused) v.env *= v.decay;
            if (v.env < 0.0008f) v.active = false;
        }
        out[i] = std::clamp(mix, -0.95f, 0.95f);
    }
    SDL_PutAudioStreamData(impl_->stream, out.data(), static_cast<int>(out.size() * sizeof(float)));
}
} // namespace audio