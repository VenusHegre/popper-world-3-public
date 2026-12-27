#pragma once

#include "core/Database.h"
#include "core/ICommandSink.h"
#include "ui/ClientContext.h"
#include "ui/GraphEditor.h"

namespace ui {

    void RenderAllWorldViewports(
        core::ICommandSink& default_sink,
        core::Database& db,
        GraphEditor& graph_editor,
        ClientContext& ctx,
        float delta_time,
        float elapsed_sec
    );

} // namespace ui