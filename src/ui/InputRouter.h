#pragma once

#include <SDL3/SDL.h>
#include <array>
#include <cstdint>
#include <string>
#include <vector>
#include "core/ICommandSink.h"
#include "core/WorldTypes.h"
#include "render/Renderer3D.h"

namespace ui {
    struct ViewportCameraState;

    enum class ControlMode : uint32_t {
        GrandStrategy = 0, RTS = 1, MMO = 2, ActFps = 3, GodMode = 4
    };

    struct HotkeySlot {
        std::string key_label{}, action_name{}, command_text{};
        bool bound = false;
    };

    enum class ExclusivePanelTab : uint32_t {
        AutoBySelection = 0, WorldControl = 1, NaturalScience = 2, SocialScience = 3, RtsCommandGrid = 4
    };

    struct InputRouterState {
        ControlMode mode = ControlMode::GrandStrategy;
        float mouse_sensitivity = 0.15f, edge_pan_margin = 18.0f;
        bool enable_edge_pan = false, is_right_dragging = false, act_crosshair_locked = false;
        float act_third_person_dist = 0.0f; double smooth_zoom_dist = -1.0;
        bool is_box_selecting = false, is_mmo_trail_casting = false;
        float mmo_trail_elapsed_sec = 0.0f;
        bool enable_mmo_trail_timeout = true;
        float mmo_trail_timeout_sec = 2.5f;
        SDL_FPoint box_start{ 0.0f, 0.0f }, box_current{ 0.0f, 0.0f };
        std::vector<SDL_FPoint> mmo_cast_trail{};

        uint32_t selected_entity_id = core::kInvalidEntityId;
        std::vector<uint32_t> multi_selected_ids{};

        bool show_bottom_hud = true, lock_bottom_hud = true, show_top_target_plate = true, show_time_drawer = false;
        int hotkey_rows = 2, hotkey_cols = 12;
        float chat_bg_alpha = 0.55f;
        bool show_region_party_panel = true, show_minimap_panel = true, show_quest_panel = true;
        bool show_chat_panel = true, show_self_info_panel = true, show_skill_bar_panel = true;
        bool show_target_info_panel = true, show_func_btn_panel = true, show_tef_panel = true;
        bool ui_edit_mode = false;
        SDL_FPoint region_offset{ 24.0f, 52.0f }, minimap_offset{ -199.0f, 52.0f }, quest_offset{ -199.0f, 182.0f };
        std::array<SDL_FPoint, 5> bottom_offsets{{
            { 12.0f, -178.0f }, { 255.0f, -158.0f }, { 500.0f, -52.0f }, { -276.0f, -158.0f }, { -34.0f, -34.0f }
        }};
        std::array<SDL_FPoint, 5> bottom_sizes{{
            { 235.0f, 150.0f }, { 235.0f, 130.0f }, { 345.0f, 24.0f }, { 235.0f, 130.0f }, { 26.0f, 24.0f }
        }};
        int bottom_drag_zone = -1, bottom_drag_mode = 0;
        core::LangCode local_lang_pref = core::LangCode::ZhTW;

        bool popup_system = false, popup_hotkey_table = false, popup_party_list = false, popup_quest_tracker = false;
        bool popup_mmo_panels = false, popup_data_table = false, popup_npc_interact = false;

        char remote_host_buf[64]{ "127.0.0.1" };
        int remote_port = 27015;
        bool request_connect_remote = false, request_reconnect_local = false;
        ExclusivePanelTab exclusive_tab = ExclusivePanelTab::AutoBySelection;

        bool focus_chat_input = false;
        char chat_input_buf[256]{};
        std::vector<std::string> chat_logs{
            "[系統] 獨立多視口引擎就緒。",
            "[提示] 按 Enter 開啟聊天與指令輸入。"
        };

        void PushLog(const std::string& msg) {
            chat_logs.push_back(msg);
            if (chat_logs.size() > 80) chat_logs.erase(chat_logs.begin());
        }

        bool CloseAnyOpenPopup() noexcept {
            bool closed = false;
            if (popup_npc_interact) { popup_npc_interact = false; closed = true; }
            if (popup_data_table) { popup_data_table = false; closed = true; }
            if (popup_mmo_panels) { popup_mmo_panels = false; closed = true; }
            if (popup_quest_tracker) { popup_quest_tracker = false; closed = true; }
            if (popup_party_list) { popup_party_list = false; closed = true; }
            if (popup_hotkey_table) { popup_hotkey_table = false; closed = true; }
            if (popup_system) { popup_system = false; closed = true; }
            return closed;
        }
    };

    class InputRouter {
    public:
        void HandleEvent(const SDL_Event& event, SDL_Window* window, const render::Renderer3D& renderer,
            core::ICommandSink& sink, const core::WorldSnapshot& snapshot, ViewportCameraState& camera, InputRouterState& state) const;
        void UpdateContinuous(SDL_Window* window, float delta_time, core::ICommandSink& sink,
            const core::WorldSnapshot& snapshot, ViewportCameraState& camera, InputRouterState& state) const;
        static const char* GetModeName(ControlMode mode) noexcept;
    };
} // namespace ui



