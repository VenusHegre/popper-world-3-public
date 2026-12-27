#define NOMINMAX
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <imgui.h>
#include <imgui_impl_sdl3.h>
#include <imgui_impl_sdlgpu3.h>
#include <sqlite3.h>
#include <flatbuffers/flatbuffers.h>

#include "audio/AudioEngine.h"
#include "core/Database.h"
#include "core/ICommandSink.h"
#include "render/Renderer3D.h"
#include "ui/ClientContext.h"
#include "ui/GameHUD.h"
#include "ui/GraphEditor.h"
#include "ui/InputRouter.h"
#include "ui/LobbyOverlay.h"

#if defined(__ANDROID__)
#include "core/LocalThreadBackend.h"
#include "core/WorldServer.h"
#else
#include "net/NetClient.h"
#include "net/NetClientPool.h"
#include "net/NetProtocol.h"
#endif

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>
#endif

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <string>
#include <thread>

namespace ui { uint32_t GetAudioPresetsAssetVersion() noexcept; }
namespace {
    void ConfigureConsoleUTF8() {
#if defined(_WIN32)
        SetConsoleOutputCP(CP_UTF8);
        SetConsoleCP(CP_UTF8);
#endif
    }

#if defined(_WIN32)
    bool SpawnDetachedWorldServer(const std::string& base_path, uint16_t port) {
        const std::string exe_path = base_path + "WorldServer.exe";
        std::string cmd_line = "\"" + exe_path + "\" --port " + std::to_string(port);
        STARTUPINFOA si{}; si.cb = sizeof(si); si.dwFlags = STARTF_USESHOWWINDOW; si.wShowWindow = SW_SHOW;
        PROCESS_INFORMATION pi{};
        if (CreateProcessA(exe_path.c_str(), cmd_line.data(), nullptr, nullptr, FALSE, CREATE_NEW_CONSOLE, nullptr, base_path.c_str(), &si, &pi)) {
            CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
            return true;
        }
        return false;
    }
#endif

    void ShutdownClient(SDL_Window*& window, render::Renderer3D& renderer3d) {
        if (window) SDL_SetWindowRelativeMouseMode(window, false);
        if (ImGui::GetCurrentContext()) { ImGui_ImplSDLGPU3_Shutdown(); ImGui_ImplSDL3_Shutdown(); ImGui::DestroyContext(); }
        renderer3d.Shutdown();
        if (window) { SDL_DestroyWindow(window); window = nullptr; }
    }
} // namespace

int main(int argc, char* argv[]) {
    (void)argc; (void)argv;
    ConfigureConsoleUTF8();
    SDL_SetHint("SDL_IME_IMPLEMENTED_UI", "composition,candidates");
    if (!SDL_Init(SDL_INIT_VIDEO)) return -1;

    char* base_path_raw = const_cast<char*>(SDL_GetBasePath());
    std::string base_path_str = base_path_raw ? base_path_raw : "./";
    if (base_path_raw) SDL_free(base_path_raw);
    const std::string font_path_str = base_path_str + "assets/fonts/unifont_t.otf";

    SDL_Window* window = SDL_CreateWindow("popper-world-3 ｜ 世界沙盒編輯器", 1280, 720, SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIDDEN);
    render::Renderer3D renderer3d;
    if (!window || !renderer3d.Initialize(window, base_path_str)) { ShutdownClient(window, renderer3d); return -1; }

    ui::ClientContext client_ctx{};
    client_ctx.renderer = &renderer3d;

    core::Database local_graph_db;
    {
        char* pref_path = SDL_GetPrefPath("PopperWorld", "WorldSandbox");
        std::string db_file = pref_path ? (std::string(pref_path) + "client_knowledge_graph.db") : std::string("client_knowledge_graph.db");
        if (pref_path) SDL_free(pref_path);
        if (local_graph_db.Open(db_file)) client_ctx.sqlite_status = "SQLite WAL 就緒";
    }
    client_ctx.flatbuffers_status = "FlatBuffers PW03 驗證器啟用";
#if defined(__ANDROID__)
    core::WorldServer embedded_server;
    embedded_server.AttachDatabase(&local_graph_db);
    embedded_server.Start();
    core::LocalThreadBackend local_backend(embedded_server);
    core::ICommandSink& active_sink = local_backend;
#else
    net::NetClientPool net_pool;
    client_ctx.net_pool = &net_pool;
    if (!net::NetClient::ProbeServerAlive("127.0.0.1", net::kDefaultWorldPort, 300)) {
#if defined(_WIN32)
        SpawnDetachedWorldServer(base_path_str, net::kDefaultWorldPort);
        for (int attempt = 0; attempt < 10; ++attempt) {
            std::this_thread::sleep_for(std::chrono::milliseconds(250));
            if (net_pool.ConnectServer("local", "本機伺服器", "127.0.0.1", net::kDefaultWorldPort, 300)) break;
        }
#endif
    } else {
        net_pool.ConnectServer("local", "本機伺服器", "127.0.0.1", net::kDefaultWorldPort, 1500);
    }
    core::ICommandSink& active_sink = net_pool;
#endif

    audio::ProceduralAudioEngine audio_engine; audio_engine.Initialize(); audio_engine.ReloadPresetsFromDb(local_graph_db);
    ui::GraphEditor graph_editor;
    ui::InputRouter input_router;

    IMGUI_CHECKVERSION(); ImGui::CreateContext(); ImGui::StyleColorsDark();
    ImGui_ImplSDL3_InitForSDLGPU(window);
    ImGui_ImplSDLGPU3_InitInfo gpu_init_info{ renderer3d.GetDevice(), SDL_GetGPUSwapchainTextureFormat(renderer3d.GetDevice(), window), SDL_GPU_SAMPLECOUNT_1 };
    ImGui_ImplSDLGPU3_Init(&gpu_init_info);

    ImGuiIO& io_font = ImGui::GetIO();
    io_font.IniFilename = nullptr;
    if (FILE* f = std::fopen(font_path_str.c_str(), "rb")) {
        std::fclose(f);
        io_font.Fonts->AddFontFromFileTTF(font_path_str.c_str(), 18.0f);
        const std::string upper_f = base_path_str + "assets/fonts/unifont_upper.otf";
        if (FILE* uf = std::fopen(upper_f.c_str(), "rb")) {
            std::fclose(uf); ImFontConfig uc{}; uc.MergeMode = true;
            io_font.Fonts->AddFontFromFileTTF(upper_f.c_str(), 18.0f, &uc);
        }
    } else { io_font.Fonts->AddFontDefault(); }

    Uint64 last_counter = SDL_GetPerformanceCounter(), perf_freq = SDL_GetPerformanceFrequency();
    float elapsed_sec = 0.0f;
    client_ctx.app_running = true;
    {
        core::WorldCommand lobby_sw{}; lobby_sw.type = core::CommandType::SwitchTimeline; lobby_sw.timeline_id = 0U; lobby_sw.aux_id = 0U;
        active_sink.SubmitCommand(lobby_sw);
        ui::SpawnViewportInstance(client_ctx, "local", "初始世界", 0U, 0U);
    }

    if (window) {
        for (int warm_i = 0; warm_i < 40; ++warm_i) {
#if !defined(__ANDROID__)
            net_pool.PollAll();
#endif
            core::WorldSnapshot warm_root = active_sink.GetLatestSnapshot();
            ImGui_ImplSDLGPU3_NewFrame(); ImGui_ImplSDL3_NewFrame(); ImGui::NewFrame();
            ui::DrawMasterShellBar(active_sink, local_graph_db, graph_editor, warm_root, client_ctx);
            ui::RenderAllWorldViewports(active_sink, local_graph_db, graph_editor, client_ctx, 1.0f / 60.0f, 0.0f);
        ImGui::Render();
            static core::WorldSnapshot warmup_bg{};
            renderer3d.Config().show_planet = false;
            renderer3d.RenderFrame(window, warmup_bg, { 0.0, 5.0, -15.0 }, 0.0f, -15.0f, 60.0f, core::kInvalidEntityId, {}, 0.0f, {});
            renderer3d.Config().show_planet = false;
        }
        if (renderer3d.GetDevice()) SDL_WaitForGPUIdle(renderer3d.GetDevice());
        SDL_ShowWindow(window);
        SDL_MaximizeWindow(window);
        SDL_SetWindowFullscreenMode(window, nullptr);
    }

    std::string ime_comp_text;
    std::vector<std::string> ime_cands;
    int ime_cand_sel = -1;
    while (client_ctx.app_running) {
        Uint64 now_counter = SDL_GetPerformanceCounter();
        float delta_time = std::clamp((perf_freq > 0) ? float(now_counter - last_counter) / float(perf_freq) : (1.0f / 60.0f), 0.0001f, 0.1f);
        last_counter = now_counter; elapsed_sec += delta_time;
#if !defined(__ANDROID__)
        net_pool.PollAll();
#endif
        core::WorldSnapshot root_snap = active_sink.GetLatestSnapshot();
        ui::WorldViewportInstance* active_vp = client_ctx.FindActiveViewport();
        if (client_ctx.fullscreen_vp_id != 0U && (!active_vp || active_vp->viewport_id != client_ctx.fullscreen_vp_id)) {
            for (auto& v : client_ctx.viewports) { if (v.is_fullscreen) { v.is_fullscreen = false; v.restore_geometry_pending = true; } }
            client_ctx.fullscreen_vp_id = 0U;
        }
        if (window) {
            const bool want_os_fs = client_ctx.master_fullscreen || (client_ctx.fullscreen_vp_id != 0U);
            const bool cur_os_fs = (SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN) != 0;
            if (want_os_fs != cur_os_fs) { SDL_SetWindowBordered(window, !want_os_fs); SDL_SetWindowFullscreen(window, want_os_fs); }
        }
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            ImGui_ImplSDL3_ProcessEvent(&event);
            if (event.type == SDL_EVENT_TEXT_EDITING) {
                ime_comp_text = event.edit.text ? event.edit.text : "";
                if (ime_comp_text.empty()) { ime_cands.clear(); ime_cand_sel = -1; }
            } else if (event.type == SDL_EVENT_TEXT_EDITING_CANDIDATES) {
                ime_cands.clear();
                ime_cand_sel = event.edit_candidates.selected_candidate;
                if (event.edit_candidates.candidates && event.edit_candidates.num_candidates > 0) {
                    for (int ci = 0; ci < event.edit_candidates.num_candidates; ++ci) {
                        if (event.edit_candidates.candidates[ci]) ime_cands.push_back(event.edit_candidates.candidates[ci]);
                    }
                }
            } else if (event.type == SDL_EVENT_TEXT_INPUT) {
                ime_comp_text.clear(); ime_cands.clear(); ime_cand_sel = -1;
            }
            if (event.type == SDL_EVENT_QUIT) client_ctx.app_running = false;
            if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat &&
                (event.key.scancode == SDL_SCANCODE_RETURN || event.key.scancode == SDL_SCANCODE_KP_ENTER) &&
                ((SDL_GetModState() & SDL_KMOD_ALT) != 0 || (event.key.mod & SDL_KMOD_ALT) != 0)) {
                if (active_vp) {
                    if (client_ctx.fullscreen_vp_id == active_vp->viewport_id) { client_ctx.fullscreen_vp_id = 0U; active_vp->is_fullscreen = false; active_vp->restore_geometry_pending = true; }
                    else { client_ctx.fullscreen_vp_id = active_vp->viewport_id; active_vp->is_fullscreen = true; }
                } else { client_ctx.master_fullscreen = !client_ctx.master_fullscreen; }
            }
            if (active_vp) input_router.HandleEvent(event, window, renderer3d, active_sink, active_vp->cached_snapshot, active_vp->camera, active_vp->input_state);
        }
        if (active_vp) input_router.UpdateContinuous(window, delta_time, active_sink, active_vp->cached_snapshot, active_vp->camera, active_vp->input_state);
        ImGui_ImplSDLGPU3_NewFrame(); ImGui_ImplSDL3_NewFrame(); ImGui::NewFrame();
        ui::DrawMasterShellBar(active_sink, local_graph_db, graph_editor, root_snap, client_ctx);
        ui::RenderAllWorldViewports(active_sink, local_graph_db, graph_editor, client_ctx, delta_time, elapsed_sec);
        const uint32_t cur_aud_ver = ui::GetAudioPresetsAssetVersion();
        if (client_ctx.audio_presets_version != cur_aud_ver) { audio_engine.ReloadPresetsFromDb(local_graph_db); client_ctx.audio_presets_version = cur_aud_ver; }
        for (auto& vp : client_ctx.viewports) {
            for (const auto& ae : vp.cached_snapshot.audio_events) audio_engine.EnqueueEvent(ae);
            vp.cached_snapshot.audio_events.clear();
        }
        if (active_vp) audio_engine.SetTimeDilation(active_vp->cached_snapshot.time_scale, active_vp->cached_snapshot.paused, false);
        audio_engine.PumpAudioStream();
        ImGui::Render();
        static core::WorldSnapshot empty_bg_snap{};
        renderer3d.Config().show_planet = false;
        renderer3d.RenderFrame(window, empty_bg_snap, { 0.0, 5.0, -15.0 }, 0.0f, -15.0f, 60.0f, core::kInvalidEntityId, {}, elapsed_sec, {});
        renderer3d.Config().show_planet = false;
    }

    for (auto& vp : client_ctx.viewports) { renderer3d.DestroyOffscreenTarget(vp.render_target); renderer3d.DestroyOffscreenTarget(vp.preview_target); renderer3d.DestroyOffscreenTarget(vp.visual_preview_target); }
#if defined(__ANDROID__)
    embedded_server.Stop();
#else
    net_pool.DisconnectAll(false);
#endif
    audio_engine.Shutdown();
    local_graph_db.Close();
    ShutdownClient(window, renderer3d);
    return 0;
}

