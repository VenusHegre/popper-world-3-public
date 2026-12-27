#pragma once
#include "ui/FieldDesc.h"
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace ui {

struct VisualBlueprintDef {
    int64_t id = 0;
    std::string name = "新圖形藍圖";
    int base_mesh_id = 0;
    int diffuse_tex_id = 0;
    std::array<float, 4> color{ 0.85f, 0.88f, 0.92f, 1.0f };
    float spec_intensity = 0.45f;
    float spec_sharpness = 0.40f;
    float rim_intensity = 0.15f;
    float emissive = 0.0f;
    int pattern_type = 0;
};

inline const std::vector<FieldDesc>& GetVisualFieldDescs() {
    static const char* kMeshes[5] = { "0: 標準稜柱/方塊", "1: 球體/天體球", "2: 環體/軌道環", "3: 錐體/山體", "4: 雙面書頁" };
    static const char* kTextures[2] = { "0: 無外部貼圖 (純程序化)", "1: 外部資產貼圖槽 #1 (預留)" };
    static const char* kPatterns[4] = { "純色平滑", "岩石／礦物雜訊", "木紋／地層年輪", "經緯／科技網格線" };
    static const std::vector<FieldDesc> kFields = {
        { "基礎網格 ID", "幾何與貼圖資產", FieldWidget::Combo, offsetof(VisualBlueprintDef, base_mesh_id), 0, 0, 0, "", kMeshes, 5 },
        { "漫反射貼圖 ID", "幾何與貼圖資產", FieldWidget::Combo, offsetof(VisualBlueprintDef, diffuse_tex_id), 0, 0, 0, "", kTextures, 2 },
        { "基礎色調", "經驗派著色器參數", FieldWidget::ColorEdit4, offsetof(VisualBlueprintDef, color) },
        { "高光強度", "經驗派著色器參數", FieldWidget::SliderFloat, offsetof(VisualBlueprintDef, spec_intensity), 0.0f, 2.0f, 0.02f, "%.2f" },
        { "高光銳利度", "經驗派著色器參數", FieldWidget::SliderFloat, offsetof(VisualBlueprintDef, spec_sharpness), 0.0f, 1.0f, 0.01f, "%.2f" },
        { "邊緣光強度 (Rim)", "經驗派著色器參數", FieldWidget::SliderFloat, offsetof(VisualBlueprintDef, rim_intensity), 0.0f, 2.0f, 0.02f, "%.2f" },
        { "自發光強度", "經驗派著色器參數", FieldWidget::SliderFloat, offsetof(VisualBlueprintDef, emissive), 0.0f, 5.0f, 0.05f, "%.2f" },
        { "程序化紋理", "經驗派著色器參數", FieldWidget::Combo, offsetof(VisualBlueprintDef, pattern_type), 0, 0, 0, "", kPatterns, 4 }
    };
    return kFields;
}

} // namespace ui