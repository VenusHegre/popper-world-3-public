#include "render/Renderer3D.h"
#include "render/ProceduralMeshGen.h"
#include "core/Database.h"
#include <sqlite3.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <imgui.h>
#include <imgui_impl_sdlgpu3.h>
namespace render {
namespace {
constexpr float kPi = 3.14159265358979323846f;
struct alignas(16) ScreenFrameUniforms { std::array<float, 16> view_proj{}; std::array<float, 4> camera_params{}; std::array<float, 4> screen_offset{}; };
std::vector<uint8_t> ReadBinaryFile(const std::string& path) {
    std::ifstream file(path, std::ios::binary | std::ios::ate); if (!file.is_open()) return {};
    const std::streamsize size = file.tellg(); if (size <= 0) return {}; file.seekg(0, std::ios::beg);
    std::vector<uint8_t> buffer(static_cast<size_t>(size));
    return file.read(reinterpret_cast<char*>(buffer.data()), size) ? buffer : std::vector<uint8_t>{};
}
} // namespace
Renderer3D::~Renderer3D() { Shutdown(); }
bool Renderer3D::Initialize(SDL_Window* window, const std::string& base_path) {
    if (!window) return false; device_ = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_SPIRV, false, nullptr);
    if (!device_ || !SDL_ClaimWindowForGPUDevice(device_, window)) { if (device_) { SDL_DestroyGPUDevice(device_); device_ = nullptr; } return false; }
    SDL_SetGPUSwapchainParameters(device_, window, SDL_GPU_SWAPCHAINCOMPOSITION_SDR, SDL_GPU_PRESENTMODE_VSYNC);
    if (!CreatePipelines(base_path)) { Shutdown(); return false; } planet_dirty_ = true; return true;
}
void Renderer3D::Shutdown() {
    if (!device_) return; SDL_WaitForGPUIdle(device_);
    if (planet_vbo_) { SDL_ReleaseGPUBuffer(device_, planet_vbo_); planet_vbo_ = nullptr; }
    if (dynamic_vbo_) { SDL_ReleaseGPUBuffer(device_, dynamic_vbo_); dynamic_vbo_ = nullptr; }
    if (wire_vbo_) { SDL_ReleaseGPUBuffer(device_, wire_vbo_); wire_vbo_ = nullptr; }
    if (screen_vbo_) { SDL_ReleaseGPUBuffer(device_, screen_vbo_); screen_vbo_ = nullptr; }
    if (depth_texture_) { SDL_ReleaseGPUTexture(device_, depth_texture_); depth_texture_ = nullptr; }
    if (screen_sampler_) { SDL_ReleaseGPUSampler(device_, screen_sampler_); screen_sampler_ = nullptr; }
    if (fill_pipeline_) { SDL_ReleaseGPUGraphicsPipeline(device_, fill_pipeline_); fill_pipeline_ = nullptr; }
    if (wire_pipeline_) { SDL_ReleaseGPUGraphicsPipeline(device_, wire_pipeline_); wire_pipeline_ = nullptr; }
    if (screen_pipeline_) { SDL_ReleaseGPUGraphicsPipeline(device_, screen_pipeline_); screen_pipeline_ = nullptr; }
    SDL_DestroyGPUDevice(device_); device_ = nullptr;
}
SDL_GPUShader* Renderer3D::LoadSpirvShader(const std::string& path, SDL_GPUShaderStage stage, uint32_t ubo, uint32_t samp) {
    std::vector<uint8_t> code = ReadBinaryFile(path); if (code.empty()) return nullptr;
    SDL_GPUShaderCreateInfo info{ code.size(), code.data(), "main", SDL_GPU_SHADERFORMAT_SPIRV, stage, samp, 0, 0, ubo, 0 };
    return SDL_CreateGPUShader(device_, &info);
}
bool Renderer3D::CreatePipelines(const std::string& base_path) {
    SDL_GPUShader* vs = LoadSpirvShader(base_path + "assets/shaders/world.vert.spv", SDL_GPU_SHADERSTAGE_VERTEX, 1, 0);
    SDL_GPUShader* fs = LoadSpirvShader(base_path + "assets/shaders/world.frag.spv", SDL_GPU_SHADERSTAGE_FRAGMENT, 1, 0);
    if (!vs || !fs) { if (vs) SDL_ReleaseGPUShader(device_, vs); if (fs) SDL_ReleaseGPUShader(device_, fs); return false; }
    SDL_GPUVertexBufferDescription vb{ 0, sizeof(Vertex3D), SDL_GPU_VERTEXINPUTRATE_VERTEX, 0 };
    std::array<SDL_GPUVertexAttribute, 4> attrs{ { {0,0,SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3,(uint32_t)offsetof(Vertex3D,pos)}, {1,0,SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3,(uint32_t)offsetof(Vertex3D,normal)}, {2,0,SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4,(uint32_t)offsetof(Vertex3D,color)}, {3,0,SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2,(uint32_t)offsetof(Vertex3D,geo_meta)} } };
    SDL_GPUColorTargetDescription ct{}; ct.format = SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM;
    ct.blend_state = { SDL_GPU_BLENDFACTOR_SRC_ALPHA, SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA, SDL_GPU_BLENDOP_ADD, SDL_GPU_BLENDFACTOR_ONE, SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA, SDL_GPU_BLENDOP_ADD, 0, true, false };
    SDL_GPUGraphicsPipelineCreateInfo pi{}; pi.vertex_shader = vs; pi.fragment_shader = fs; pi.vertex_input_state = { &vb, 1, attrs.data(), 4 };
    pi.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST; pi.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
    pi.depth_stencil_state = { SDL_GPU_COMPAREOP_LESS_OR_EQUAL, {}, {}, 0, 0, true, true, false }; pi.target_info = { &ct, 1, SDL_GPU_TEXTUREFORMAT_D32_FLOAT, true };
    fill_pipeline_ = SDL_CreateGPUGraphicsPipeline(device_, &pi); pi.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_LINE; wire_pipeline_ = SDL_CreateGPUGraphicsPipeline(device_, &pi);
    SDL_ReleaseGPUShader(device_, vs); SDL_ReleaseGPUShader(device_, fs);
    SDL_GPUShader* svs = LoadSpirvShader(base_path + "assets/shaders/screen.vert.spv", SDL_GPU_SHADERSTAGE_VERTEX, 1, 0);
    SDL_GPUShader* sfs = LoadSpirvShader(base_path + "assets/shaders/screen.frag.spv", SDL_GPU_SHADERSTAGE_FRAGMENT, 0, 1);
    if (svs && sfs) {
        SDL_GPUVertexBufferDescription svb{ 0, sizeof(ScreenVertex3D), SDL_GPU_VERTEXINPUTRATE_VERTEX, 0 };
        std::array<SDL_GPUVertexAttribute, 3> sattrs{ { {0,0,SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3,(uint32_t)offsetof(ScreenVertex3D,pos)}, {1,0,SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2,(uint32_t)offsetof(ScreenVertex3D,uv)}, {2,0,SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4,(uint32_t)offsetof(ScreenVertex3D,tint)} } };
        pi.vertex_shader = svs; pi.fragment_shader = sfs; pi.vertex_input_state = { &svb, 1, sattrs.data(), 3 }; pi.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL; screen_pipeline_ = SDL_CreateGPUGraphicsPipeline(device_, &pi);
    }
    if (svs) SDL_ReleaseGPUShader(device_, svs); if (sfs) SDL_ReleaseGPUShader(device_, sfs);
    SDL_GPUSamplerCreateInfo samp{}; samp.min_filter = samp.mag_filter = SDL_GPU_FILTER_LINEAR; samp.address_mode_u = samp.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    screen_sampler_ = SDL_CreateGPUSampler(device_, &samp); return fill_pipeline_ && wire_pipeline_;
}
void Renderer3D::EnsureDepthTexture(uint32_t w, uint32_t h) {
    if (!w || !h || (depth_texture_ && depth_width_ == w && depth_height_ == h)) return;
    if (depth_texture_) SDL_ReleaseGPUTexture(device_, depth_texture_);
    SDL_GPUTextureCreateInfo info{ SDL_GPU_TEXTURETYPE_2D, SDL_GPU_TEXTUREFORMAT_D32_FLOAT, SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET, w, h, 1, 1, SDL_GPU_SAMPLECOUNT_1, 0 };
    depth_texture_ = SDL_CreateGPUTexture(device_, &info); depth_width_ = w; depth_height_ = h;
}
void Renderer3D::RebuildPlanetMeshData() {
    planet_vertices_.clear(); const int res = std::clamp(config_.grid_resolution, 8, 64); const float base_r = std::max(1.0f, config_.planet_radius);
    const size_t stride = static_cast<size_t>(res + 1); std::vector<Vertex3D> grid(stride * stride);
    for (uint8_t f = 0; f < 6; ++f) {
        const auto face = static_cast<geo::CubeFace>(f);
        for (int iy = 0; iy <= res; ++iy) for (int ix = 0; ix <= res; ++ix) {
            const auto dir = geo::GeoProjection::CubeUVToUnitSphere(face, -1.0 + 2.0 * (double(ix) / res), -1.0 + 2.0 * (double(iy) / res));
            const auto smp = geo::GeoProjection::SampleTerrain(dir, config_.world_seed); const float r = base_r + ((smp.elevation_km > 0.0) ? float(smp.elevation_km) * 0.065f : 0.0f);
            grid[iy * stride + ix] = { { float(dir.x)*r, float(dir.y)*r, float(dir.z)*r }, { float(dir.x), float(dir.y), float(dir.z) }, geo::GeoProjection::EvaluateLayerColor(smp, dir, config_.layer), { float(smp.elevation_km), 1.0f } };
        }
        for (int iy = 0; iy < res; ++iy) for (int ix = 0; ix < res; ++ix) {
            const size_t i00 = iy * stride + ix, i10 = i00 + 1, i01 = i00 + stride, i11 = i01 + 1;
            planet_vertices_.insert(planet_vertices_.end(), { grid[i00], grid[i10], grid[i11], grid[i00], grid[i11], grid[i01] });
        }
    }
}
void Renderer3D::ReloadPresetsFromDb(core::Database& db, uint32_t version) {
    if (visual_presets_.empty()) {
        visual_presets_.resize(11);
        visual_presets_[0]  = { true, 0,  4, 0.50f, 0.50f, 1.00f, 0.00f, 0.60f, 0.0f, 0, 0, { 1.00f, 1.00f, 1.00f, 1.00f } };
        visual_presets_[1]  = { true, 0,  4, 0.50f, 0.50f, 1.00f, 0.00f, 0.60f, 0.0f, 0, 0, { 0.85f, 0.88f, 0.92f, 1.00f } };
        visual_presets_[2]  = { true, 0, 16, 0.45f, 0.85f, 1.00f, 0.00f, 0.80f, 0.0f, 2, 0, { 0.58f, 0.38f, 0.22f, 1.00f } };
        visual_presets_[3]  = { true, 0,  4, 0.50f, 0.50f, 1.00f, 0.95f, 0.15f, 0.0f, 0, 0, { 0.72f, 0.76f, 0.82f, 1.00f } };
        visual_presets_[4]  = { true, 3,  6, 0.75f, 0.70f, 0.25f, 0.00f, 0.90f, 0.0f, 1, 0, { 0.48f, 0.46f, 0.44f, 1.00f } };
        visual_presets_[5]  = { true, 1, 24, 0.55f, 0.55f, 1.00f, 0.00f, 0.50f, 0.0f, 0, 0, { 0.35f, 0.85f, 0.65f, 1.00f } };
        visual_presets_[6]  = { true, 1, 24, 0.80f, 0.80f, 1.00f, 0.00f, 0.20f, 3.5f, 0, 0, { 1.00f, 0.86f, 0.42f, 1.00f } };
        visual_presets_[7]  = { true, 1, 20, 0.85f, 0.85f, 1.00f, 0.00f, 0.30f, 0.0f, 0, 1, { 0.30f, 0.75f, 1.00f, 0.28f } };
        visual_presets_[8]  = { true, 1, 16, 0.90f, 0.90f, 1.00f, 0.00f, 0.40f, 1.5f, 3, 2, { 0.25f, 0.95f, 0.75f, 0.85f } };
        visual_presets_[9]  = { true, 2, 36, 1.35f, 0.04f, 0.94f, 0.00f, 0.40f, 0.8f, 0, 1, { 0.95f, 0.82f, 0.35f, 0.85f } };
        visual_presets_[10] = { true, 4,  4, 0.42f, 0.03f, 1.00f, 0.00f, 0.85f, 0.0f, 0, 0, { 0.96f, 0.93f, 0.84f, 1.00f } };
    }
    if (loaded_presets_version_ == version || !db.IsOpen()) return; loaded_presets_version_ = version;
    for (size_t i = 11; i < visual_presets_.size(); ++i) visual_presets_[i].valid = false;
    db.WithConnection([&](sqlite3* cx) {
        sqlite3_stmt* st = nullptr;
        if (cx && sqlite3_prepare_v2(cx, "SELECT id,shape_type,sides,radius,height,r,g,b,a,COALESCE(ratio,1.0),COALESCE(metallic,0.0),COALESCE(roughness,0.6),COALESCE(emissive,0.0),COALESCE(pattern_type,0),COALESCE(render_mode,0) FROM visual_presets ORDER BY id ASC;", -1, &st, nullptr) == SQLITE_OK) {
            while (sqlite3_step(st) == SQLITE_ROW) {
                const int64_t id = sqlite3_column_int64(st, 0); if (id <= 0 || id > 65535) continue;
                const size_t idx = static_cast<size_t>(id) + 10U; if (idx >= visual_presets_.size()) visual_presets_.resize(idx + 1U);
                visual_presets_[idx] = { true, sqlite3_column_int(st, 1), sqlite3_column_int(st, 2), (float)sqlite3_column_double(st, 3), (float)sqlite3_column_double(st, 4), (float)sqlite3_column_double(st, 9), (float)sqlite3_column_double(st, 10), (float)sqlite3_column_double(st, 11), (float)sqlite3_column_double(st, 12), sqlite3_column_int(st, 13), sqlite3_column_int(st, 14), { (float)sqlite3_column_double(st, 5), (float)sqlite3_column_double(st, 6), (float)sqlite3_column_double(st, 7), (float)sqlite3_column_double(st, 8) } };
            } sqlite3_finalize(st);
        }
    });
}
void Renderer3D::SetTransientPreviewPreset(const VisualPresetDef& def) {
    if (visual_presets_.size() < 12U) visual_presets_.resize(12U);
    visual_presets_[11] = def;
    visual_presets_[11].valid = true;
}
void Renderer3D::BuildDynamicObjectsMeshData(const core::WorldSnapshot& snap, const DoubleVec3& cam, uint32_t sel_id, const std::vector<uint32_t>& multi) {
    dynamic_vertices_.clear(); dynamic_batches_.clear(); wire_vertices_.clear();
    if (visual_presets_.empty()) { visual_presets_.resize(1); visual_presets_[0] = { true, 0, 4, 0.5f, 0.5f, 1.0f, 0.0f, 0.6f, 0.0f, 0, 0, {1,1,1,1} }; }
    for (const auto& o : snap.objects) {
        const auto rel = CameraMath::ToCameraRelativeFloat({ o.universe_pos[0], o.universe_pos[1], o.universe_pos[2] }, cam);
        const bool sel = (o.entity_id != core::kInvalidEntityId) && ((o.entity_id == sel_id) || (std::find(multi.begin(), multi.end(), o.entity_id) != multi.end()));
        const uint32_t start_v = static_cast<uint32_t>(dynamic_vertices_.size());
        bool drew = false;
        for (int k = 0; k < 4; ++k) {
            if ((o.visual_active_mask & (1U << k)) == 0U || o.visual_preset_ids[k] == 0U) continue;
            const uint16_t pid = o.visual_preset_ids[k];
            const size_t idx = (static_cast<size_t>(pid) < visual_presets_.size() && visual_presets_[pid].valid) ? static_cast<size_t>(pid) : 0U;
            const auto& vp = visual_presets_[idx];
            const std::array<float, 4> col = sel ? std::array<float, 4>{ 1.0f, 0.9f, 0.3f, vp.color[3] } : vp.color;
            AppendProceduralPresetMesh((vp.render_mode == 2) ? wire_vertices_ : dynamic_vertices_, vp, rel, { o.scale.x, o.scale.y, o.scale.z }, o.rotation.y, col, o.rotation.x);
            drew = true;
        }
        if (!drew) { VisualPresetDef fb = visual_presets_[0]; fb.color = sel ? std::array<float, 4>{ 1.0f, 0.9f, 0.3f, 1.0f } : o.color; AppendProceduralPresetMesh(dynamic_vertices_, fb, rel, { o.scale.x, o.scale.y, o.scale.z }, o.rotation.y, fb.color, o.rotation.x); }
        const uint32_t added = static_cast<uint32_t>(dynamic_vertices_.size()) - start_v;
        if (added > 0U) {
            if (!dynamic_batches_.empty() && dynamic_batches_.back().deform_params == o.deform_params) dynamic_batches_.back().vertex_count += added;
            else dynamic_batches_.push_back({ start_v, added, o.deform_params });
        }
    }
}
void Renderer3D::UploadRawBuffer(SDL_GPUBuffer*& buf, uint32_t& cap, const void* data, uint32_t bytes) {
    if (!data || !bytes) return;
    if (!buf || cap < bytes) { if (buf) SDL_ReleaseGPUBuffer(device_, buf); SDL_GPUBufferCreateInfo bi{ SDL_GPU_BUFFERUSAGE_VERTEX, bytes * 2, 0 }; buf = SDL_CreateGPUBuffer(device_, &bi); cap = bi.size; }
    if (!buf) return; SDL_GPUTransferBufferCreateInfo ti{ SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD, bytes, 0 }; SDL_GPUTransferBuffer* tb = SDL_CreateGPUTransferBuffer(device_, &ti); if (!tb) return;
    if (void* p = SDL_MapGPUTransferBuffer(device_, tb, false)) { std::memcpy(p, data, bytes); SDL_UnmapGPUTransferBuffer(device_, tb); }
    if (SDL_GPUCommandBuffer* cmd = SDL_AcquireGPUCommandBuffer(device_)) { SDL_GPUCopyPass* cp = SDL_BeginGPUCopyPass(cmd); SDL_GPUTransferBufferLocation loc{ tb, 0 }; SDL_GPUBufferRegion reg{ buf, 0, bytes }; SDL_UploadToGPUBuffer(cp, &loc, &reg, false); SDL_EndGPUCopyPass(cp); SDL_SubmitGPUCommandBuffer(cmd); }
    SDL_ReleaseGPUTransferBuffer(device_, tb);
}
void Renderer3D::EnsureOffscreenTarget(OffscreenViewportTarget& t, uint32_t w, uint32_t h) {
    if (!device_ || !w || !h || (t.color_texture && t.depth_texture && t.width == w && t.height == h)) return;
    if (t.color_texture || t.depth_texture) SDL_WaitForGPUIdle(device_);
    if (t.color_texture) SDL_ReleaseGPUTexture(device_, t.color_texture); if (t.depth_texture) SDL_ReleaseGPUTexture(device_, t.depth_texture);
    SDL_GPUTextureCreateInfo ci{ SDL_GPU_TEXTURETYPE_2D, SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM, SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER, w, h, 1, 1, SDL_GPU_SAMPLECOUNT_1, 0 }; t.color_texture = SDL_CreateGPUTexture(device_, &ci);
    SDL_GPUTextureCreateInfo di{ SDL_GPU_TEXTURETYPE_2D, SDL_GPU_TEXTUREFORMAT_D32_FLOAT, SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET, w, h, 1, 1, SDL_GPU_SAMPLECOUNT_1, 0 }; t.depth_texture = SDL_CreateGPUTexture(device_, &di); t.width = w; t.height = h;
}
void Renderer3D::DestroyOffscreenTarget(OffscreenViewportTarget& t) {
    if (device_) { if (t.color_texture) SDL_ReleaseGPUTexture(device_, t.color_texture); if (t.depth_texture) SDL_ReleaseGPUTexture(device_, t.depth_texture); if (t.dynamic_vbo) SDL_ReleaseGPUBuffer(device_, t.dynamic_vbo); if (t.wire_vbo) SDL_ReleaseGPUBuffer(device_, t.wire_vbo); }
    t = OffscreenViewportTarget{};
}
void Renderer3D::EnsurePlanetMeshUploaded() {
    if (planet_dirty_ || cached_layer_ != config_.layer || cached_seed_ != config_.world_seed || cached_res_ != config_.grid_resolution) {
        cached_layer_ = config_.layer; cached_seed_ = config_.world_seed; cached_res_ = config_.grid_resolution; RebuildPlanetMeshData();
        planet_vertex_count_ = static_cast<uint32_t>(planet_vertices_.size()); UploadRawBuffer(planet_vbo_, planet_vbo_capacity_, planet_vertices_.data(), planet_vertex_count_ * (uint32_t)sizeof(Vertex3D)); planet_dirty_ = false;
    }
}
void Renderer3D::RecordWorldPass(SDL_GPUCommandBuffer* cmd, SDL_GPUTexture* col_tex, SDL_GPUTexture* dep_tex, uint32_t w, uint32_t h, SDL_GPUBuffer* dyn_vbo, uint32_t dyn_cnt, const std::vector<DrawBatch>& batches, SDL_GPUBuffer* w_vbo, uint32_t w_cnt, const DoubleVec3& cam, float yaw, float pitch, float fov, float sec, const std::vector<WorldScreenQuad>& screens) {
    const float near_c = 0.05f, far_c = 100000.0f, sun_r = config_.sun_angle_deg * kPi / 180.0f;
    const auto vp = CameraMath::MultiplyMat4(CameraMath::BuildVulkanPerspectiveMatrix(fov, float(w)/float(h), near_c, far_c), CameraMath::BuildCameraRelativeViewMatrix(yaw, pitch));
    WorldFrameUniforms u{ vp, { CameraMath::ComputeLogZCoef(far_c), near_c, far_c, sec }, { std::cos(sun_r)*0.85f, 0.48f, std::sin(sun_r)*0.85f, float(config_.layer) }, {}, {} };
    if (screen_pipeline_ && screen_sampler_ && !screens.empty()) {
        for (const auto& s : screens) { if (!s.texture) continue; const float hw = s.size[0]*0.5f, hh = s.size[1]*0.5f, r = s.yaw_deg * kPi / 180.0f, cy = std::cos(r), sy = std::sin(r); const std::array<ScreenVertex3D, 6> q{ { {{-hw*cy,-hh,-hw*sy},{0,1},s.tint}, {{hw*cy,-hh,hw*sy},{1,1},s.tint}, {{hw*cy,hh,hw*sy},{1,0},s.tint}, {{-hw*cy,-hh,-hw*sy},{0,1},s.tint}, {{hw*cy,hh,hw*sy},{1,0},s.tint}, {{-hw*cy,hh,-hw*sy},{0,0},s.tint} } }; UploadRawBuffer(screen_vbo_, screen_vbo_capacity_, q.data(), sizeof(q)); }
    }
    SDL_GPUColorTargetInfo ct{ col_tex, 0, 0, SDL_FColor{ 0.04f, 0.05f, 0.08f, 1.0f }, SDL_GPU_LOADOP_CLEAR, SDL_GPU_STOREOP_STORE, nullptr, 0, 0, false, false };
    SDL_GPUDepthStencilTargetInfo dt{}; dt.texture = dep_tex; dt.clear_depth = 1.0f; dt.load_op = SDL_GPU_LOADOP_CLEAR; dt.store_op = SDL_GPU_STOREOP_DONT_CARE; dt.stencil_load_op = SDL_GPU_LOADOP_DONT_CARE; dt.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;
    SDL_GPURenderPass* pass = SDL_BeginGPURenderPass(cmd, &ct, 1, &dt); if (!pass) return; SDL_BindGPUGraphicsPipeline(pass, config_.wireframe ? wire_pipeline_ : fill_pipeline_);
    if (config_.show_planet && planet_vbo_ && planet_vertex_count_ > 0) { const auto p = CameraMath::ToCameraRelativeFloat(config_.planet_center_ssb, cam); u.model_offset = { p[0], p[1], p[2], 0.0f }; u.deform_params = {}; SDL_PushGPUVertexUniformData(cmd, 0, &u, sizeof(u)); SDL_PushGPUFragmentUniformData(cmd, 0, &u, sizeof(u)); SDL_GPUBufferBinding vb{ planet_vbo_, 0 }; SDL_BindGPUVertexBuffers(pass, 0, &vb, 1); SDL_DrawGPUPrimitives(pass, planet_vertex_count_, 1, 0, 0); }
    if (dyn_vbo && dyn_cnt > 0) {
        u.model_offset = {}; SDL_GPUBufferBinding vb{ dyn_vbo, 0 }; SDL_BindGPUVertexBuffers(pass, 0, &vb, 1);
        if (batches.empty()) { u.deform_params = {}; SDL_PushGPUVertexUniformData(cmd, 0, &u, sizeof(u)); SDL_PushGPUFragmentUniformData(cmd, 0, &u, sizeof(u)); SDL_DrawGPUPrimitives(pass, dyn_cnt, 1, 0, 0); }
        else { for (const auto& b : batches) { u.deform_params = b.deform_params; SDL_PushGPUVertexUniformData(cmd, 0, &u, sizeof(u)); SDL_PushGPUFragmentUniformData(cmd, 0, &u, sizeof(u)); SDL_DrawGPUPrimitives(pass, b.vertex_count, 1, b.first_vertex, 0); } }
    }
    if (w_vbo && w_cnt > 0) { SDL_BindGPUGraphicsPipeline(pass, wire_pipeline_); u.model_offset = {}; u.deform_params = {}; SDL_PushGPUVertexUniformData(cmd, 0, &u, sizeof(u)); SDL_PushGPUFragmentUniformData(cmd, 0, &u, sizeof(u)); SDL_GPUBufferBinding vb{ w_vbo, 0 }; SDL_BindGPUVertexBuffers(pass, 0, &vb, 1); SDL_DrawGPUPrimitives(pass, w_cnt, 1, 0, 0); }
    if (screen_pipeline_ && screen_sampler_ && screen_vbo_ && !screens.empty()) { SDL_BindGPUGraphicsPipeline(pass, screen_pipeline_); for (const auto& s : screens) { if (!s.texture) continue; const auto sr = CameraMath::ToCameraRelativeFloat(s.center_ssb, cam); ScreenFrameUniforms su{ vp, u.camera_params, { sr[0], sr[1], sr[2], 0.0f } }; SDL_PushGPUVertexUniformData(cmd, 0, &su, sizeof(su)); SDL_GPUTextureSamplerBinding tb{ s.texture, screen_sampler_ }; SDL_BindGPUFragmentSamplers(pass, 0, &tb, 1); SDL_GPUBufferBinding svb{ screen_vbo_, 0 }; SDL_BindGPUVertexBuffers(pass, 0, &svb, 1); SDL_DrawGPUPrimitives(pass, 6, 1, 0, 0); } }
    SDL_EndGPURenderPass(pass);
}
void Renderer3D::RenderToOffscreenTarget(OffscreenViewportTarget& t, const core::WorldSnapshot& snap, const DoubleVec3& cam, float yaw, float pitch, float fov, uint32_t sel, float sec) {
    if (!IsReady() || !t.color_texture || !t.depth_texture || !t.width || !t.height) return; EnsurePlanetMeshUploaded(); const std::vector<uint32_t> sl = (sel != core::kInvalidEntityId) ? std::vector<uint32_t>{ sel } : std::vector<uint32_t>{}; BuildDynamicObjectsMeshData(snap, cam, sel, sl);
    t.dynamic_batches = dynamic_batches_; const uint32_t dc = (uint32_t)dynamic_vertices_.size(), wc = (uint32_t)wire_vertices_.size(); if (dc > 0) UploadRawBuffer(t.dynamic_vbo, t.dynamic_vbo_capacity, dynamic_vertices_.data(), dc * (uint32_t)sizeof(Vertex3D)); if (wc > 0) UploadRawBuffer(t.wire_vbo, t.wire_vbo_capacity, wire_vertices_.data(), wc * (uint32_t)sizeof(Vertex3D));
    if (SDL_GPUCommandBuffer* cmd = SDL_AcquireGPUCommandBuffer(device_)) { RecordWorldPass(cmd, t.color_texture, t.depth_texture, t.width, t.height, t.dynamic_vbo, dc, t.dynamic_batches, t.wire_vbo, wc, cam, yaw, pitch, fov, sec, {}); SDL_SubmitGPUCommandBuffer(cmd); }
}
void Renderer3D::RenderFrame(SDL_Window* win, const core::WorldSnapshot& snap, const DoubleVec3& cam, float yaw, float pitch, float fov, uint32_t sel, const std::vector<uint32_t>& multi, float sec, const std::vector<WorldScreenQuad>& screens) {
    if (!IsReady() || !win) return; EnsurePlanetMeshUploaded(); BuildDynamicObjectsMeshData(snap, cam, sel, multi); dynamic_vertex_count_ = (uint32_t)dynamic_vertices_.size(); wire_vertex_count_ = (uint32_t)wire_vertices_.size();
    if (dynamic_vertex_count_ > 0) UploadRawBuffer(dynamic_vbo_, dynamic_vbo_capacity_, dynamic_vertices_.data(), dynamic_vertex_count_ * (uint32_t)sizeof(Vertex3D)); if (wire_vertex_count_ > 0) UploadRawBuffer(wire_vbo_, wire_vbo_capacity_, wire_vertices_.data(), wire_vertex_count_ * (uint32_t)sizeof(Vertex3D));
    SDL_GPUCommandBuffer* cmd = SDL_AcquireGPUCommandBuffer(device_); if (!cmd) return; SDL_GPUTexture* swap = nullptr; uint32_t w = 0, h = 0;
    if (!SDL_WaitAndAcquireGPUSwapchainTexture(cmd, win, &swap, &w, &h) || !swap || !w || !h) { SDL_SubmitGPUCommandBuffer(cmd); return; } EnsureDepthTexture(w, h); ImDrawData* dd = ImGui::GetDrawData(); if (dd) ImGui_ImplSDLGPU3_PrepareDrawData(dd, cmd);
    RecordWorldPass(cmd, swap, depth_texture_, w, h, dynamic_vbo_, dynamic_vertex_count_, dynamic_batches_, wire_vbo_, wire_vertex_count_, cam, yaw, pitch, fov, sec, screens);
    if (dd) { SDL_GPUColorTargetInfo ut{ swap, 0, 0, {}, SDL_GPU_LOADOP_LOAD, SDL_GPU_STOREOP_STORE, nullptr, 0, 0, false, false }; if (SDL_GPURenderPass* up = SDL_BeginGPURenderPass(cmd, &ut, 1, nullptr)) { ImGui_ImplSDLGPU3_RenderDrawData(dd, cmd, up); SDL_EndGPURenderPass(up); } } SDL_SubmitGPUCommandBuffer(cmd);
}
bool Renderer3D::ProjectWorldToScreen(const DoubleVec3& wp, const DoubleVec3& cam, float yaw, float pitch, float fov, int w, int h, SDL_FPoint& out) const noexcept {
    if (w <= 0 || h <= 0) return false; const auto rel = CameraMath::ToCameraRelativeFloat(wp, cam); const auto vp = CameraMath::MultiplyMat4(CameraMath::BuildVulkanPerspectiveMatrix(fov, float(w)/float(h), 0.05f, 100000.0f), CameraMath::BuildCameraRelativeViewMatrix(yaw, pitch));
    const float cx = vp[0]*rel[0] + vp[4]*rel[1] + vp[8]*rel[2] + vp[12], cy = vp[1]*rel[0] + vp[5]*rel[1] + vp[9]*rel[2] + vp[13], cw = vp[3]*rel[0] + vp[7]*rel[1] + vp[11]*rel[2] + vp[15];
    if (cw <= 0.05f) return false; out.x = (cx / cw + 1.0f) * 0.5f * float(w); out.y = (1.0f - cy / cw) * 0.5f * float(h); return true;
}
} // namespace render
