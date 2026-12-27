#pragma once

#include "core/Database.h"
#include "core/ICommandSink.h"
#include "ui/ClientContext.h"
#include "ui/GraphEditor.h"

namespace ui {

    void DrawMasterShellBar(
        core::ICommandSink& default_sink,
        core::Database& db,
        GraphEditor& graph_editor,
        const core::WorldSnapshot& latest_snap,
        ClientContext& ctx
    );

    WorldViewportInstance& SpawnViewportInstance(
        ClientContext& ctx,
        const std::string& server_key,
        const std::string& title_label,
        core::TimelineID tid,
        core::BranchID bid
    );

} // namespace ui