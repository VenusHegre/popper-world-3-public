#pragma once

#include <cstdint>
#include <string>
#include <vector>
#include "core/Database.h"
#include "core/ICommandSink.h"
#include "core/WorldTypes.h"
#include "ui/InputRouter.h"

namespace ui {
    struct WorldViewportInstance;

    class GraphEditor {
    public:
        GraphEditor() = default;
        ~GraphEditor() = default;

        GraphEditor(const GraphEditor&) = delete;
        GraphEditor& operator=(const GraphEditor&) = delete;

        void DrawGraphWindow(bool* p_open, core::Database& db, core::ICommandSink& sink, WorldViewportInstance& vp, bool is_active = true);
        void DrawWindow(
            bool* p_open,
            core::Database& db,
            core::ICommandSink& sink,
            const core::WorldSnapshot& snapshot,
            InputRouterState& input_state,
            bool is_active = true,
            uint32_t viewport_id = 1U
        );

    private:
        void RefreshCache(core::Database& db);
        bool initialized_layout_ = false;
        bool dirty_ = true;
        std::vector<core::QuadRecord> cached_quads_;
    };

} // namespace ui