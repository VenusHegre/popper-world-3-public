#pragma once

#include <SDL3/SDL.h>
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "core/WorldTypes.h"
#include "geo/GeoProjection.h"
#include "render/CameraMath.h"

namespace core { class Database; }

namespace render {

    struct VisualPresetDef {
        bool valid = false;
        int shape_type = 0;
        int sides = 16;
        float radius = 0.5f;
        float height = 0.5f;
        float ratio = 1.0f;
        float metallic = 0.0f;
        float roughness = 0.6f;
        float emissive = 0.0f;
        int pattern_type = 0;
        int render_mode = 0;
        std::array<float, 4> color{ 1.0f, 1.0f, 1.0f, 1.0f };
        float rim_intensity = 0.15f;
    };

    struct alignas(16) Vertex3D {
        std::array<float, 3> pos{};
        std::array<float, 3> normal{};
        std::array<float, 4> color{};
        std::array<float, 2> geo_meta{};
    };

    struct alignas(16) ScreenVertex3D {
        std::array<float, 3> pos{};
        std::array<float, 2> uv{};
        std::array<float, 4> tint{ 1.0f, 1.0f, 1.0f, 1.0f };
    };

    struct WorldScreenQuad {
        SDL_GPUTexture* texture = nullptr;
        DoubleVec3 center_ssb{ 0.0, 2.2, 6.0 };
        float yaw_deg = 0.0f;
        std::array<float, 2> size{ 3.6f, 2.025f };
        std::array<float, 4> tint{ 1.0f, 1.0f, 1.0f, 1.0f };
    };

    struct PlanetViewConfig {
        bool show_planet = false;
        bool wireframe = false;
        geo::GeoRenderLayer layer = geo::GeoRenderLayer::NaturalTerrain;
        uint32_t world_seed = 42;
        int grid_resolution = 28;
        float planet_radius = 12.0f;
        DoubleVec3 planet_center_ssb{ 0.0, -13.5, 0.0 };
        float sun_angle_deg = 35.0f;
    };

    struct DrawBatch { uint32_t first_vertex = 0; uint32_t vertex_count = 0; std::array<float, 4> deform_params{ 0.0f, 0.0f, 0.0f, 0.0f }; };
    struct OffscreenViewportTarget {
        SDL_GPUTexture* color_texture = nullptr;
        SDL_GPUTexture* depth_texture = nullptr;
        SDL_GPUBuffer* dynamic_vbo = nullptr;
        uint32_t dynamic_vbo_capacity = 0;
        SDL_GPUBuffer* wire_vbo = nullptr;
        uint32_t wire_vbo_capacity = 0;
        std::vector<DrawBatch> dynamic_batches{};
        uint32_t width = 0, height = 0;
    };

    class Renderer3D {
    public:
        Renderer3D() = default;
        ~Renderer3D();
        Renderer3D(const Renderer3D&) = delete;
        Renderer3D& operator=(const Renderer3D&) = delete;

        bool Initialize(SDL_Window* window, const std::string& base_path);
        void Shutdown();
        SDL_GPUDevice* GetDevice() const noexcept { return device_; }
        SDL_GPUSampler* GetScreenSampler() const noexcept { return screen_sampler_; }
        bool IsReady() const noexcept { return device_ != nullptr && fill_pipeline_ != nullptr; }

        PlanetViewConfig& Config() noexcept { return config_; }
        const PlanetViewConfig& Config() const noexcept { return config_; }
        void MarkPlanetDirty() noexcept { planet_dirty_ = true; }
        void ReloadPresetsFromDb(core::Database& db, uint32_t version);
        void SetTransientPreviewPreset(const VisualPresetDef& def);

        void EnsureOffscreenTarget(OffscreenViewportTarget& target, uint32_t width, uint32_t height);
        void DestroyOffscreenTarget(OffscreenViewportTarget& target);
        void RenderToOffscreenTarget(OffscreenViewportTarget& target, const core::WorldSnapshot& snapshot, const DoubleVec3& cam_pos_ssb, float cam_yaw_deg, float cam_pitch_deg, float cam_fov_deg, uint32_t selected_entity_id, float elapsed_sec);
        void RenderFrame(SDL_Window* window, const core::WorldSnapshot& snapshot, const DoubleVec3& cam_pos_ssb, float cam_yaw_deg, float cam_pitch_deg, float cam_fov_deg, uint32_t selected_entity_id, const std::vector<uint32_t>& multi_selected_ids, float elapsed_sec, const std::vector<WorldScreenQuad>& world_screens = {});
        bool ProjectWorldToScreen(const DoubleVec3& world_pos_ssb, const DoubleVec3& cam_pos_ssb, float cam_yaw_deg, float cam_pitch_deg, float fov_deg, int screen_w, int screen_h, SDL_FPoint& out_screen) const noexcept;

    private:
        bool CreatePipelines(const std::string& base_path);
        SDL_GPUShader* LoadSpirvShader(const std::string& file_path, SDL_GPUShaderStage stage, uint32_t num_uniform_buffers, uint32_t num_samplers = 0);
        void EnsureDepthTexture(uint32_t width, uint32_t height);
        void EnsurePlanetMeshUploaded();
        void RebuildPlanetMeshData();
        void BuildDynamicObjectsMeshData(const core::WorldSnapshot& snapshot, const DoubleVec3& cam_pos_ssb, uint32_t selected_entity_id, const std::vector<uint32_t>& multi_selected_ids);
        void UploadRawBuffer(SDL_GPUBuffer*& target_buf, uint32_t& target_capacity, const void* data, uint32_t byte_size);
        void RecordWorldPass(SDL_GPUCommandBuffer* cmd_buf, SDL_GPUTexture* color_tex, SDL_GPUTexture* depth_tex, uint32_t w, uint32_t h, SDL_GPUBuffer* dyn_vbo, uint32_t dyn_vert_count, const std::vector<DrawBatch>& batches, SDL_GPUBuffer* wire_vbo, uint32_t wire_vert_count, const DoubleVec3& cam_pos_ssb, float cam_yaw_deg, float cam_pitch_deg, float cam_fov_deg, float elapsed_sec, const std::vector<WorldScreenQuad>& world_screens);

        SDL_GPUDevice* device_ = nullptr;
        SDL_GPUGraphicsPipeline* fill_pipeline_ = nullptr;
        SDL_GPUGraphicsPipeline* wire_pipeline_ = nullptr;
        SDL_GPUGraphicsPipeline* screen_pipeline_ = nullptr;
        SDL_GPUSampler* screen_sampler_ = nullptr;
        SDL_GPUTexture* depth_texture_ = nullptr;
        uint32_t depth_width_ = 0, depth_height_ = 0;
        SDL_GPUBuffer* planet_vbo_ = nullptr;
        uint32_t planet_vbo_capacity_ = 0, planet_vertex_count_ = 0;
        SDL_GPUBuffer* dynamic_vbo_ = nullptr;
        uint32_t dynamic_vbo_capacity_ = 0, dynamic_vertex_count_ = 0;
        SDL_GPUBuffer* wire_vbo_ = nullptr;
        uint32_t wire_vbo_capacity_ = 0, wire_vertex_count_ = 0;
        SDL_GPUBuffer* screen_vbo_ = nullptr;
        uint32_t screen_vbo_capacity_ = 0;
        PlanetViewConfig config_{};
        bool planet_dirty_ = true;
        geo::GeoRenderLayer cached_layer_ = geo::GeoRenderLayer::NaturalTerrain;
        uint32_t cached_seed_ = 42;
        int cached_res_ = 28;
        std::vector<Vertex3D> planet_vertices_{};
        std::vector<Vertex3D> dynamic_vertices_{};
        std::vector<DrawBatch> dynamic_batches_{};
        std::vector<Vertex3D> wire_vertices_{};
        std::vector<VisualPresetDef> visual_presets_{};
        uint32_t loaded_presets_version_ = 0U;
    };
} // namespace render
