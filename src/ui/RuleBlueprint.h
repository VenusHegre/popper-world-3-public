#pragma once
#include "ui/FieldDesc.h"
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace ui {

enum RuleTriggerFlags : uint32_t {
    RuleFlagEnableHitbox = 1U << 0, // 判定區間開啟 D 攻擊盒
    RuleFlagTriggerAudio = 1U << 1, // 判定錨點觸發 A 音效藍圖
    RuleFlagSpawnEvent   = 1U << 2  // 判定錨點生成 O 暫態事件原型
};

struct RuleBlueprintDef {
    int64_t id = 0;
    std::string name = "新規則藍圖";
    // 排程設定
    int duration_ticks = 16; // 預設 16 Ticks (1.0 秒)
    int play_mode = 0;       // 0=單次 OneShot, 1=循環 Loop
    // 正規化相位錨點 (0.0 ~ 1.0)
    float startup_norm = 0.15f;
    float active_start_norm = 0.25f;
    float active_end_norm = 0.60f;
    float recovery_norm = 1.00f;
    // 因果觸發
    uint32_t trigger_flags = RuleFlagEnableHitbox;
    int audio_preset_id = 0;
    int excitation_type = 0; // 0=脈衝, 1=鈍擊, 2=利刃, 3=摩擦, 4=氣流
    int spawn_arch_id = 0;
};

inline const std::vector<FieldDesc>& GetRuleFieldDescs() {
    static const char* kPlayModes[2] = { "單次 (OneShot)", "循環 (Loop)" };
    static const char* kExcTypes[5] = { "脈衝 (Impulse)", "鈍擊 (Blunt)", "利刃 (Slash)", "摩擦 (Friction)", "氣流 (Airflow)" };
    static const std::vector<FieldDesc> kFields = {
        { "總時長 (Ticks, 16Hz)", "排程設定", FieldWidget::InputInt, offsetof(RuleBlueprintDef, duration_ticks), 1, 9600, 1, "%d" },
        { "播放模式", "排程設定", FieldWidget::Combo, offsetof(RuleBlueprintDef, play_mode), 0, 0, 0, "", kPlayModes, 2 },
        { "起手完成 (Startup)", "正規化相位錨點 (0.0~1.0)", FieldWidget::SliderFloat, offsetof(RuleBlueprintDef, startup_norm), 0.0f, 1.0f, 0.01f, "%.2f" },
        { "判定開啟 (Active Start)", "正規化相位錨點 (0.0~1.0)", FieldWidget::SliderFloat, offsetof(RuleBlueprintDef, active_start_norm), 0.0f, 1.0f, 0.01f, "%.2f" },
        { "判定結束 (Active End)", "正規化相位錨點 (0.0~1.0)", FieldWidget::SliderFloat, offsetof(RuleBlueprintDef, active_end_norm), 0.0f, 1.0f, 0.01f, "%.2f" },
        { "收招結束 (Recovery)", "正規化相位錨點 (0.0~1.0)", FieldWidget::SliderFloat, offsetof(RuleBlueprintDef, recovery_norm), 0.0f, 1.0f, 0.01f, "%.2f" },
        { "判定區間開啟 D 攻擊盒", "因果觸發", FieldWidget::CheckboxBit, offsetof(RuleBlueprintDef, trigger_flags), 0, 0, 0, "", nullptr, 0, RuleFlagEnableHitbox },
        { "觸發 A 音效藍圖", "因果觸發", FieldWidget::CheckboxBit, offsetof(RuleBlueprintDef, trigger_flags), 0, 0, 0, "", nullptr, 0, RuleFlagTriggerAudio },
        { "激發類型 (Excitation)", "因果觸發", FieldWidget::Combo, offsetof(RuleBlueprintDef, excitation_type), 0, 0, 0, "", kExcTypes, 5 },
        { "生成 O 暫態事件原型", "因果觸發", FieldWidget::CheckboxBit, offsetof(RuleBlueprintDef, trigger_flags), 0, 0, 0, "", nullptr, 0, RuleFlagSpawnEvent }
    };
    return kFields;
}

} // namespace ui