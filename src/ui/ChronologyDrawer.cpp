#include "core/CosmologicalTime.h"
#include "ui/ClientContext.h"
#include "ui/PanelClamp.h"
#include <algorithm>
#include <cstdio>
#include <imgui.h>

namespace ui {
    void DrawChronologyDrawerWindow(core::ICommandSink& sink, WorldViewportInstance& vp, bool is_active) {
        if (!vp.show_chronology_panel) return;
                const ImVec2 p_pos = ImGui::GetWindowPos(), p_sz = ImGui::GetWindowSize();
        const float cw = std::max(320.0f, p_sz.x - 24.0f), ch = 58.0f;
        ImGui::SetNextWindowPos(ImVec2(p_pos.x + 12.0f, p_pos.y + std::max(32.0f, p_sz.y - 248.0f)), ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowSize(ImVec2(cw, ch), ImGuiCond_FirstUseEver);
        ImGuiWindowFlags cflags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoScrollbar;
        if (!ImGui::Begin(("時間軸 (C)##Chrono_" + std::to_string(vp.viewport_id)).c_str(), nullptr, cflags)) { KeepSubPanelInsideAndTop(p_pos, p_sz, is_active); ImGui::End(); return; }
        static bool editing_exact = false;
        static double exact_years_input = 0.0;

        const double jd = vp.cached_snapshot.julian_day;
        const double years_ago = vp.cached_snapshot.cosmic_years_ago;
        ImGui::Text("刻度: %.3e 年  |  JD: %.2f  |  %s", years_ago, jd, core::CosmologicalTimeMapper::FormatEdtf(jd, 0).c_str());

        float slider_u = (float)core::CosmologicalTimeMapper::YearsAgoToSlider(years_ago);
        ImGui::SetNextItemWidth(-1.0f);
        if (ImGui::SliderFloat("##CosmicAxis", &slider_u, 0.0f, 1.0f, "")) {
            core::WorldCommand cmd{}; cmd.type = core::CommandType::SetCosmicTime;
            cmd.timeline_id = vp.timeline_id; cmd.branch_id = vp.branch_id;
            cmd.dvec4_a[0] = core::CosmologicalTimeMapper::YearsAgoToJulianDay(core::CosmologicalTimeMapper::SliderToYearsAgo(slider_u));
            sink.SubmitCommand(cmd);
        }
        if (ImGui::IsItemHovered()) {
            const float wheel = ImGui::GetIO().MouseWheel;
            if (wheel != 0.0f) {
                const double step_days = (years_ago < 10000.0) ? (double)wheel : (double)wheel * std::max(1.0, years_ago * 0.02) * 365.25;
                core::WorldCommand cmd{}; cmd.type = core::CommandType::SetCosmicTime;
                cmd.timeline_id = vp.timeline_id; cmd.branch_id = vp.branch_id;
                cmd.dvec4_a[0] = jd + step_days;
                sink.SubmitCommand(cmd);
            }
            if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) { editing_exact = true; exact_years_input = years_ago; }
        }
        if (editing_exact) {
            ImGui::SetNextItemWidth(200.0f);
            if (ImGui::InputDouble("##ExactScale", &exact_years_input, 0.0, 0.0, "%.3e", ImGuiInputTextFlags_EnterReturnsTrue)) {
                core::WorldCommand cmd{}; cmd.type = core::CommandType::SetCosmicTime;
                cmd.timeline_id = vp.timeline_id; cmd.branch_id = vp.branch_id;
                cmd.dvec4_a[0] = core::CosmologicalTimeMapper::YearsAgoToJulianDay(std::max(0.0, exact_years_input));
                sink.SubmitCommand(cmd);
                editing_exact = false;
            }
        }
        KeepSubPanelInsideAndTop(p_pos, p_sz, is_active); ImGui::End();
    }
} // namespace ui


