#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

namespace ui {

enum class FieldWidget : uint8_t {
    SliderFloat = 0,
    SliderInt,
    DragFloat,
    DragDouble,
    InputInt,
    InputFloat,
    Combo,
    CheckboxBit,
    ColorEdit4,
    CurvePreview
};

struct FieldDesc {
    const char* label = "";
    const char* group = "基礎";
    FieldWidget widget = FieldWidget::DragFloat;
    size_t offset = 0;
    float min_val = 0.0f;
    float max_val = 1.0f;
    float step = 0.05f;
    const char* format = "%.2f";
    const char* const* combo_items = nullptr;
    int combo_count = 0;
    uint32_t bit_mask = 0U;
};

// 通用 POD 反射屬性編輯器（供 D/R/M/V/A 獨立面板與 TimelineInspector 右側欄共用）
bool DrawReflectedFields(void* target_struct, const std::vector<FieldDesc>& fields, const char* id_salt = "");

} // namespace ui