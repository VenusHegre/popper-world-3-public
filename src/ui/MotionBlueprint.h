#pragma once
#include "ui/FieldDesc.h"
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace ui {

struct MotionBlueprintDef {
    int64_t id = 0;
    std::string name = "新動態藍圖";
    // 共通控制
    float period_or_freq = 1.0f;
    float phase_offset = 0.0f;
    int ease_curve = 0;      // 0=Linear, 1=SmoothStep, 2=EaseInOut, 3=Spring
    int motion_category = 0; // 0=程序化骨架, 1=程序化網格變形, 2=群集與動力
    // 模式 A：程序化骨架
    int rig_action = 0;      // 0=步態, 1=揮砍弧線, 2=雙骨 IK, 3=運弓拉弦
    float angle_start_deg = -35.0f;
    float angle_end_deg = 45.0f;
    float stride_or_ik_weight = 1.0f;
    // 模式 B：程序化網格變形 (對齊 world.vert)
    int deform_mode = 1;     // 0=無, 1=頂點波浪, 2=呼吸膨脹, 3=擠壓, 4=彗尾拉伸
    float deform_amp = 0.15f;
    float cloth_stiffness = 0.5f;
    // 模式 C：群集與動力 (黃金精度邊界 0.001 m ~ 60.21 AU)
    int dynamics_mode = 0;   // 0=開普勒軌道, 1=Boids群集, 2=彈簧跟隨, 3=自訂力場
    double semi_major_axis_m = 1.495978707e11;
    float eccentricity = 0.0167f;
    double inclination_deg = 0.0;
};

inline const std::vector<FieldDesc>& GetMotionFieldDescs(int category) {
    static const char* kCurves[4] = { "線性 (Linear)", "平滑階梯 (SmoothStep)", "緩入緩出 (EaseInOut)", "阻尼彈簧 (Spring)" };
    static const char* kCats[3] = { "程序化骨架 (Procedural Rig)", "程序化網格變形 (world.vert)", "群集與動力 (Kepler/Boids)" };
    static const char* kRigActs[4] = { "雙足/四足步態", "武器揮砍弧線", "雙骨逆向運動 (Two-Bone IK)", "弦樂運弓拉弦" };
    static const char* kDeformModes[5] = { "無變形 (None)", "頂點波浪 (Wave)", "呼吸膨脹 (Breathe)", "體積守恆擠壓 (Squash)", "彗尾拉伸 (Comet Tail)" };
    static const char* kDynModes[4] = { "開普勒解析軌道", "Boids 群集避障", "彈簧阻尼跟隨", "自訂向量力場" };

    static const std::vector<FieldDesc> kRigFields = {
        { "基準週期/頻率 (Hz)", "共通控制", FieldWidget::DragFloat, offsetof(MotionBlueprintDef, period_or_freq), 0.01f, 60.0f, 0.05f, "%.2f" },
        { "初始相位偏移 (0~1)", "共通控制", FieldWidget::SliderFloat, offsetof(MotionBlueprintDef, phase_offset), 0.0f, 1.0f, 0.01f, "%.2f" },
        { "波形預覽", "共通控制", FieldWidget::CurvePreview, offsetof(MotionBlueprintDef, phase_offset) },
        { "插值曲線", "共通控制", FieldWidget::Combo, offsetof(MotionBlueprintDef, ease_curve), 0, 0, 0, "", kCurves, 4 },
        { "動態模式大類", "共通控制", FieldWidget::Combo, offsetof(MotionBlueprintDef, motion_category), 0, 0, 0, "", kCats, 3 },
        { "骨架動作類型", "程序化骨架", FieldWidget::Combo, offsetof(MotionBlueprintDef, rig_action), 0, 0, 0, "", kRigActs, 4 },
        { "起始角度 (deg)", "程序化骨架", FieldWidget::DragFloat, offsetof(MotionBlueprintDef, angle_start_deg), -180.0f, 180.0f, 1.0f, "%.1f" },
        { "結束角度 (deg)", "程序化骨架", FieldWidget::DragFloat, offsetof(MotionBlueprintDef, angle_end_deg), -180.0f, 180.0f, 1.0f, "%.1f" },
        { "步幅 / IK 權重", "程序化骨架", FieldWidget::SliderFloat, offsetof(MotionBlueprintDef, stride_or_ik_weight), 0.0f, 2.0f, 0.02f, "%.2f" }
    };
    static const std::vector<FieldDesc> kDeformFields = {
        { "基準週期/頻率 (Hz)", "共通控制", FieldWidget::DragFloat, offsetof(MotionBlueprintDef, period_or_freq), 0.01f, 60.0f, 0.05f, "%.2f" },
        { "初始相位偏移 (0~1)", "共通控制", FieldWidget::SliderFloat, offsetof(MotionBlueprintDef, phase_offset), 0.0f, 1.0f, 0.01f, "%.2f" },
        { "波形預覽", "共通控制", FieldWidget::CurvePreview, offsetof(MotionBlueprintDef, phase_offset) },
        { "插值曲線", "共通控制", FieldWidget::Combo, offsetof(MotionBlueprintDef, ease_curve), 0, 0, 0, "", kCurves, 4 },
        { "動態模式大類", "共通控制", FieldWidget::Combo, offsetof(MotionBlueprintDef, motion_category), 0, 0, 0, "", kCats, 3 },
        { "網格變形模式", "程序化網格變形", FieldWidget::Combo, offsetof(MotionBlueprintDef, deform_mode), 0, 0, 0, "", kDeformModes, 5 },
        { "變形振幅 (m)", "程序化網格變形", FieldWidget::DragFloat, offsetof(MotionBlueprintDef, deform_amp), -5.0f, 5.0f, 0.01f, "%.3f" },
        { "布料/形體軟硬剛度", "程序化網格變形", FieldWidget::SliderFloat, offsetof(MotionBlueprintDef, cloth_stiffness), 0.0f, 1.0f, 0.01f, "%.2f" }
    };
    static const std::vector<FieldDesc> kDynFields = {
        { "基準週期/頻率 (Hz)", "共通控制", FieldWidget::DragFloat, offsetof(MotionBlueprintDef, period_or_freq), 0.01f, 60.0f, 0.05f, "%.2f" },
        { "初始相位偏移 (0~1)", "共通控制", FieldWidget::SliderFloat, offsetof(MotionBlueprintDef, phase_offset), 0.0f, 1.0f, 0.01f, "%.2f" },
        { "插值曲線", "共通控制", FieldWidget::Combo, offsetof(MotionBlueprintDef, ease_curve), 0, 0, 0, "", kCurves, 4 },
        { "動態模式大類", "共通控制", FieldWidget::Combo, offsetof(MotionBlueprintDef, motion_category), 0, 0, 0, "", kCats, 3 },
        { "動力模型", "群集與動力", FieldWidget::Combo, offsetof(MotionBlueprintDef, dynamics_mode), 0, 0, 0, "", kDynModes, 4 },
        { "半長軸 (m, 1mm~60.21AU)", "群集與動力", FieldWidget::DragDouble, offsetof(MotionBlueprintDef, semi_major_axis_m), 0.001f, 9.007e12f, 100.0f, "%.3f" },
        { "軌道離心率 (0~0.95)", "群集與動力", FieldWidget::SliderFloat, offsetof(MotionBlueprintDef, eccentricity), 0.0f, 0.95f, 0.005f, "%.4f" },
        { "軌道傾角 (deg)", "群集與動力", FieldWidget::DragDouble, offsetof(MotionBlueprintDef, inclination_deg), -180.0f, 180.0f, 0.1f, "%.3f" }
    };
    if (category == 1) return kDeformFields;
    if (category == 2) return kDynFields;
    return kRigFields;
}

} // namespace ui