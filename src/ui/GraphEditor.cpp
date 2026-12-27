#include "ui/GraphEditor.h"
#include "ui/ClientContext.h"
namespace ui {
void GraphEditor::RefreshCache(core::Database& db) { if (db.IsOpen()) cached_quads_ = db.QueryAllQuads("全部"); dirty_ = false; }
void DrawGraphNodePanelImpl(void*, bool*, bool&, bool&, std::vector<core::QuadRecord>&, core::Database&, core::ICommandSink&, WorldViewportInstance&, bool);
void DrawEntityArchetypePanelImpl(bool*, core::Database&, core::ICommandSink&, const core::WorldSnapshot&, InputRouterState&, bool, uint32_t);
void GraphEditor::DrawGraphWindow(bool* p_open, core::Database& db, core::ICommandSink& sink, WorldViewportInstance& vp, bool is_active) { if (dirty_) RefreshCache(db); DrawGraphNodePanelImpl(nullptr, p_open, dirty_, initialized_layout_, cached_quads_, db, sink, vp, is_active); }
void GraphEditor::DrawWindow(bool* p_open, core::Database& db, core::ICommandSink& sink, const core::WorldSnapshot& snapshot, InputRouterState& input_state, bool is_active, uint32_t viewport_id) { DrawEntityArchetypePanelImpl(p_open, db, sink, snapshot, input_state, is_active, viewport_id); }
} // namespace ui