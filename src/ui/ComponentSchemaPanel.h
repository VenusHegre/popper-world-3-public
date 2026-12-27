#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include "core/Database.h"
#include "ui/ClientContext.h"
namespace ui {
    struct SchemaFieldDef { std::string name{}; std::string type_name = "float"; std::string default_val = "1.0"; bool is_shared = true; };
    struct ComponentSchemaDef { int64_t id = 0; char category = 'D'; std::string name{}; std::vector<SchemaFieldDef> fields{}; };
    bool ClassifyFieldShared(const std::string& field_name, const std::string& type_name) noexcept;
    std::vector<ComponentSchemaDef> LoadComponentSchemas(core::Database& db, char category = 'D');
    void DrawDataComponentPanel(core::Database& db, WorldViewportInstance& vp, bool is_active);
    void DrawRuleComponentPanel(core::Database& db, WorldViewportInstance& vp, bool is_active);
    void DrawMotionComponentPanel(core::Database& db, WorldViewportInstance& vp, bool is_active);
    void DrawVisualComponentPanel(core::Database& db, WorldViewportInstance& vp, bool is_active);
    bool TryTriggerAudioCooldown(int64_t schema_id, double now_sec) noexcept;
    void DrawAudioComponentPanel(core::Database& db, WorldViewportInstance& vp, bool is_active);
} // namespace ui