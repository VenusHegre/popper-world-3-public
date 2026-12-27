#include "ui/FieldDesc.h"
#include <algorithm>
#include <cmath>
#include <string>
#include <imgui.h>

namespace ui {

bool DrawReflectedFields(void* target_struct, const std::vector<FieldDesc>& fields, const char* id_salt) {
    if (!target_struct) return false;
    bool changed = false;
    auto* base = static_cast<uint8_t*>(target_struct);
    const char* last_group = nullptr;

    for (size_t i = 0; i < fields.size(); ++i) {
        const auto& f = fields[i];
        if (f.group && (!last_group || std::string(f.group) != last_group)) {
            if (last_group) ImGui::Separator();
            ImGui::TextDisabled("%s", f.group);
            last_group = f.group;
        }
        ImGui::PushID(static_cast<int>(i));
        ImGui::PushID(id_salt ? id_salt : "");
        void* ptr = base + f.offset;

        switch (f.widget) {
        case FieldWidget::SliderFloat:
            changed |= ImGui::SliderFloat(f.label, static_cast<float*>(ptr), f.min_val, f.max_val, f.format);
            break;
        case FieldWidget::SliderInt:
            changed |= ImGui::SliderInt(f.label, static_cast<int*>(ptr), static_cast<int>(f.min_val), static_cast<int>(f.max_val));
            break;
        case FieldWidget::DragFloat:
            changed |= ImGui::DragFloat(f.label, static_cast<float*>(ptr), f.step, f.min_val, f.max_val, f.format);
            break;
        case FieldWidget::DragDouble:
            changed |= ImGui::DragScalar(f.label, ImGuiDataType_Double, ptr, f.step, &f.min_val, &f.max_val, f.format);
            break;
        case FieldWidget::InputInt:
            changed |= ImGui::InputInt(f.label, static_cast<int*>(ptr));
            break;
        case FieldWidget::InputFloat:
            changed |= ImGui::InputFloat(f.label, static_cast<float*>(ptr), f.step, f.step * 10.0f, f.format);
            break;
        case FieldWidget::Combo:
            if (f.combo_items && f.combo_count > 0) {
                changed |= ImGui::Combo(f.label, static_cast<int*>(ptr), f.combo_items, f.combo_count);
            }
            break;
        case FieldWidget::CheckboxBit: {
            auto* mask_ptr = static_cast<uint32_t*>(ptr);
            bool on = ((*mask_ptr) & f.bit_mask) != 0U;
            if (ImGui::Checkbox(f.label, &on)) {
                if (on) *mask_ptr |= f.bit_mask;
                else *mask_ptr &= ~f.bit_mask;
                changed = true;
            }
            break;
        }
        case FieldWidget::ColorEdit4:
            changed |= ImGui::ColorEdit4(f.label, static_cast<float*>(ptr));
            break;
        case FieldWidget::CurvePreview: {
            const float phase = *static_cast<const float*>(ptr);
            ImVec2 p0 = ImGui::GetCursorScreenPos();
            float w = std::max(80.0f, ImGui::GetContentRegionAvail().x);
            ImDrawList* dl = ImGui::GetWindowDrawList();
            dl->AddRectFilled(p0, ImVec2(p0.x + w, p0.y + 36.0f), IM_COL32(18, 24, 34, 220), 3.0f);
            for (int k = 0; k < 32; ++k) {
                float u0 = float(k) / 32.0f, u1 = float(k + 1) / 32.0f;
                float y0 = std::sin((u0 + phase) * 6.2831853f) * 0.4f + 0.5f;
                float y1 = std::sin((u1 + phase) * 6.2831853f) * 0.4f + 0.5f;
                dl->AddLine(ImVec2(p0.x + u0 * w, p0.y + (1.0f - y0) * 32.0f + 2.0f),
                            ImVec2(p0.x + u1 * w, p0.y + (1.0f - y1) * 32.0f + 2.0f), IM_COL32(95, 205, 255, 255), 1.6f);
            }
            ImGui::Dummy(ImVec2(w, 38.0f));
            break;
        }
        }
        ImGui::PopID();
        ImGui::PopID();
    }
    return changed;
}

} // namespace ui