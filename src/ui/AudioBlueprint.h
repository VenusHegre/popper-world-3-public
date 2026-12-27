#pragma once
#include "ui/FieldDesc.h"
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace ui {

struct AudioBlueprintDef {
    int64_t id = 0;
    std::string name = "新音訊藍圖";
    int source_type = 0;     // 0=Oscillator, 1=Modal, 2=Noise, 3=Karplus-Strong, 4=Trichord
    int waveform = 0;        // 0=Sine, 1=Tri, 2=Saw, 3=Square, 4=White, 5=Pink, 6=Brown
    float base_freq_hz = 440.0f;
    float harmonics_ratio = 1.0f;
    float pitch_tracking = 1.0f;
    int filter_type = 0;     // 0=LowPass, 1=HighPass, 2=BandPass, 3=Formant
    float cutoff_hz = 1800.0f;
    float resonance_q = 1.2f;
    float damping_sec = 0.45f;
    float vel_to_gain = 0.70f;
    float vel_to_cutoff = 0.40f;
};

inline const std::vector<FieldDesc>& GetAudioFieldDescs() {
    static const char* kSources[5] = {
        "Oscillator (波形振盪)",
        "Modal (剛體共鳴)",
        "Noise (氣流雜訊)",
        "Karplus-Strong 弦樂波導",
        "Trichord 三弦耦合"
    };
    static const char* kWaves[7] = { "Sine", "Tri", "Saw", "Square", "White", "Pink", "Brown" };
    static const char* kFilters[4] = { "LowPass", "HighPass", "BandPass", "Formant" };
    static const std::vector<FieldDesc> kFields = {
        { "發聲源類型", "聲源激發 (Source)", FieldWidget::Combo, offsetof(AudioBlueprintDef, source_type), 0, 0, 0, "", kSources, 5 },
        { "波形 / 雜訊色彩", "聲源激發 (Source)", FieldWidget::Combo, offsetof(AudioBlueprintDef, waveform), 0, 0, 0, "", kWaves, 7 },
        { "固有基頻 (Hz)", "聲源激發 (Source)", FieldWidget::DragFloat, offsetof(AudioBlueprintDef, base_freq_hz), 20.0f, 4000.0f, 1.0f, "%.1f" },
        { "泛音 / 失諧係數", "聲源激發 (Source)", FieldWidget::SliderFloat, offsetof(AudioBlueprintDef, harmonics_ratio), 0.2f, 3.0f, 0.01f, "%.2f" },
        { "音高跟隨度", "聲源激發 (Source)", FieldWidget::SliderFloat, offsetof(AudioBlueprintDef, pitch_tracking), 0.0f, 1.0f, 0.01f, "%.2f" },
        { "濾波器類型", "共鳴腔體 (Filter)", FieldWidget::Combo, offsetof(AudioBlueprintDef, filter_type), 0, 0, 0, "", kFilters, 4 },
        { "共振中心頻率 (Hz)", "共鳴腔體 (Filter)", FieldWidget::DragFloat, offsetof(AudioBlueprintDef, cutoff_hz), 40.0f, 12000.0f, 10.0f, "%.0f" },
        { "共振銳利度 (Q)", "共鳴腔體 (Filter)", FieldWidget::SliderFloat, offsetof(AudioBlueprintDef, resonance_q), 0.5f, 16.0f, 0.05f, "%.2f" },
        { "材質阻尼衰減 (秒)", "包絡與力度響應", FieldWidget::DragFloat, offsetof(AudioBlueprintDef, damping_sec), 0.02f, 8.0f, 0.02f, "%.2f" },
        { "力度→音量靈敏度", "包絡與力度響應", FieldWidget::SliderFloat, offsetof(AudioBlueprintDef, vel_to_gain), 0.0f, 1.0f, 0.01f, "%.2f" },
        { "力度→亮度靈敏度", "包絡與力度響應", FieldWidget::SliderFloat, offsetof(AudioBlueprintDef, vel_to_cutoff), 0.0f, 1.0f, 0.01f, "%.2f" }
    };
    return kFields;
}

} // namespace ui