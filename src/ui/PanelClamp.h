#pragma once
#include <imgui.h>

namespace ui {
    void ClampSubPanelInParent(const ImVec2& parent_pos, const ImVec2& parent_size, float default_w, float default_h);
    void KeepSubPanelInsideAndTop(const ImVec2& parent_pos, const ImVec2& parent_size, bool parent_focused);
} // namespace ui
