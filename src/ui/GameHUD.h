#pragma once

#include "core/Database.h"
#include "core/ICommandSink.h"
#include "ui/ClientContext.h"
#include "ui/GraphEditor.h"

namespace ui {

    void DrawViewportEmbeddedHud(
        core::ICommandSink& sink,
        core::Database& db,
        GraphEditor& graph_editor,
        WorldViewportInstance& vp,
        bool is_active
    );

    void DrawViewportBottomFiveZones(
        core::ICommandSink& sink,
        WorldViewportInstance& vp,
        bool is_active
    );

    void RenderAllWorldViewports(
        core::ICommandSink& default_sink,
        core::Database& db,
        GraphEditor& graph_editor,
        ClientContext& ctx,
        float delta_time,
        float elapsed_sec
    );

} // namespace ui