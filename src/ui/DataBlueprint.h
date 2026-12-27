#pragma once
#include "ui/FieldDesc.h"
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace ui {

enum DataFlagBits : uint32_t {
    DataFlagSuperArmor   = 1U << 0, // TagSuperArmor 金霸體
    DataFlagGravityField = 1U << 1, // 可登陸地固重力場
    DataFlagNoClip       = 1U << 2, // 無碰撞穿透
    DataFlagSustainLoop  = 1U << 3  // 持續演奏/狀態維持旗標
};

struct DataBlueprintDef {
    int64_t id = 0;
    std::string name = "新資料藍圖";
    // 基礎數值
    float hp = 100.0f;
    float attack = 18.0f;
    float move_speed = 4.5f;
    float mass = 70.0f;
    // 狀態與物理旗標位元遮罩
    uint32_t flags = DataFlagGravityField;
    // 空間與判定盒
    int collider_type = 0; // 0=Pushbox, 1=Hurtbox, 2=Hitbox, 3=領域偵測圈
    float offset_x = 0.0f;
    float offset_y = 0.0f;
    float offset_z = 0.0f;
    float extent_x = 0.5f;
    float extent_y = 0.9f;
    float extent_z = 0.5f;
    int max_targets = 1;
};

inline const std::vector<FieldDesc>& GetDataFieldDescs() {
    static const char* kColliderTypes[4] = {
        "Pushbox (腳底垂直推擠膠囊)",
        "Hurtbox (骨骼受擊膠囊)",
        "Hitbox (暫態攻擊掃掠盒)",
        "領域偵測圈 (AOI / 感知球)"
    };
    static const std::vector<FieldDesc> kFields = {
        { "生命值 (HP)", "基礎數值", FieldWidget::DragFloat, offsetof(DataBlueprintDef, hp), 1.0f, 100000.0f, 1.0f, "%.1f" },
        { "攻擊力", "基礎數值", FieldWidget::DragFloat, offsetof(DataBlueprintDef, attack), 0.0f, 10000.0f, 0.5f, "%.1f" },
        { "移動速度 (m/s)", "基礎數值", FieldWidget::DragFloat, offsetof(DataBlueprintDef, move_speed), 0.0f, 500.0f, 0.1f, "%.2f" },
        { "質量 (kg)", "基礎數值", FieldWidget::DragFloat, offsetof(DataBlueprintDef, mass), 0.001f, 1e9f, 0.5f, "%.3f" },
        { "金霸體 (TagSuperArmor)", "狀態與物理旗標", FieldWidget::CheckboxBit, offsetof(DataBlueprintDef, flags), 0, 0, 0, "", nullptr, 0, DataFlagSuperArmor },
        { "可登陸地固重力場", "狀態與物理旗標", FieldWidget::CheckboxBit, offsetof(DataBlueprintDef, flags), 0, 0, 0, "", nullptr, 0, DataFlagGravityField },
        { "無碰撞穿透 (NoClip)", "狀態與物理旗標", FieldWidget::CheckboxBit, offsetof(DataBlueprintDef, flags), 0, 0, 0, "", nullptr, 0, DataFlagNoClip },
        { "持續演奏/狀態維持", "狀態與物理旗標", FieldWidget::CheckboxBit, offsetof(DataBlueprintDef, flags), 0, 0, 0, "", nullptr, 0, DataFlagSustainLoop },
        { "判定盒類型", "空間與判定盒", FieldWidget::Combo, offsetof(DataBlueprintDef, collider_type), 0, 0, 0, "", kColliderTypes, 4 },
        { "局部偏移 X (m)", "空間與判定盒", FieldWidget::DragFloat, offsetof(DataBlueprintDef, offset_x), -50.0f, 50.0f, 0.02f, "%.3f" },
        { "局部偏移 Y (m)", "空間與判定盒", FieldWidget::DragFloat, offsetof(DataBlueprintDef, offset_y), -50.0f, 50.0f, 0.02f, "%.3f" },
        { "局部偏移 Z (m)", "空間與判定盒", FieldWidget::DragFloat, offsetof(DataBlueprintDef, offset_z), -50.0f, 50.0f, 0.02f, "%.3f" },
        { "半徑 / 半寬 X (m)", "空間與判定盒", FieldWidget::DragFloat, offsetof(DataBlueprintDef, extent_x), 0.001f, 100.0f, 0.02f, "%.3f" },
        { "半高 Y (m)", "空間與判定盒", FieldWidget::DragFloat, offsetof(DataBlueprintDef, extent_y), 0.001f, 100.0f, 0.02f, "%.3f" },
        { "半深 Z (m)", "空間與判定盒", FieldWidget::DragFloat, offsetof(DataBlueprintDef, extent_z), 0.001f, 100.0f, 0.02f, "%.3f" },
        { "最大命中目標數", "空間與判定盒", FieldWidget::InputInt, offsetof(DataBlueprintDef, max_targets), 1, 64, 1, "%d" }
    };
    return kFields;
}

} // namespace ui