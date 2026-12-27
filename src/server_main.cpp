#define NOMINMAX
#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>
#endif

#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>
#include <thread>

#include "core/Database.h"
#include "core/WorldServer.h"
#include "net/NetProtocol.h"
#include "net/NetServer.h"

namespace {
    std::atomic<bool> g_server_signal_stop{ false };
    std::atomic<bool> g_server_cleanup_done{ false };

#if defined(_WIN32)
    BOOL WINAPI ConsoleCtrlHandler(DWORD ctrl_type) noexcept {
        if (ctrl_type == CTRL_CLOSE_EVENT || ctrl_type == CTRL_C_EVENT ||
            ctrl_type == CTRL_BREAK_EVENT || ctrl_type == CTRL_SHUTDOWN_EVENT) {
            g_server_signal_stop.store(true, std::memory_order_release);
            for (int i = 0; i < 45 && !g_server_cleanup_done.load(std::memory_order_acquire); ++i) {
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
            }
            return TRUE;
        }
        return FALSE;
    }
#endif

    void SignalHandler(int) noexcept {
        g_server_signal_stop.store(true, std::memory_order_release);
    }

    void ConfigureConsoleUTF8() {
#if defined(_WIN32)
        SetConsoleOutputCP(CP_UTF8);
        SetConsoleCP(CP_UTF8);
#endif
    }

    std::string ResolveServerDbPath() {
        namespace fs = std::filesystem;
        fs::path base_dir = fs::current_path();
#if defined(_WIN32)
        if (const wchar_t* appdata = _wgetenv(L"APPDATA")) {
            base_dir = fs::path(appdata) / L"PopperWorld" / L"WorldSandbox";
        }
#endif
        std::error_code ec;
        fs::create_directories(base_dir, ec);
        const auto u8_str = (base_dir / L"world_server_auth.db").u8string();
        return std::string(reinterpret_cast<const char*>(u8_str.data()), u8_str.size());
    }

} // namespace

int main(int argc, char* argv[]) {
    ConfigureConsoleUTF8();
    std::signal(SIGINT, SignalHandler);
    std::signal(SIGTERM, SignalHandler);
#if defined(_WIN32)
    SetConsoleCtrlHandler(ConsoleCtrlHandler, TRUE);
#endif

    uint16_t port = net::kDefaultWorldPort;
    std::string db_path = ResolveServerDbPath();

    for (int i = 1; i < argc; ++i) {
        const std::string arg = *(argv + i);
        if (arg == "--port" && i + 1 < argc) {
            port = static_cast<uint16_t>(std::atoi(*(argv + (++i))));
        }
        else if (arg == "--db" && i + 1 < argc) {
            db_path = *(argv + (++i));
        }
    }

    std::cout << "==================================================" << std::endl;
    std::cout << "[WorldServer.exe] 權威伺服器啟動中 (16 Hz Logic Frame ｜ 請手動關閉此視窗結束)" << std::endl;
    std::cout << "  資料庫路徑: " << db_path << std::endl;
    std::cout << "  監聽 UDP 埠: " << port << std::endl;
    std::cout << "==================================================" << std::endl;

    core::Database auth_db;
    if (!auth_db.Open(db_path)) {
        std::cerr << "[Fatal] 無法開啟權威 SQLite 資料庫: " << auth_db.GetLastError() << std::endl;
        return -1;
    }

    core::WorldServer world_server;
    world_server.AttachDatabase(&auth_db);
    world_server.Start();

    // 若資料庫已有存檔，啟動時自動載入恢復世界狀態
    world_server.LoadAllSavedWorlds();
    
    net::NetServer net_server;
    if (!net_server.Start(port, 32)) {
        world_server.Stop();
        auth_db.Close();
        return -1;
    }

    while (!g_server_signal_stop.load(std::memory_order_acquire) &&
        !world_server.IsShutdownRequested() &&
        !net_server.ShouldAutoShutdown()) {
        net_server.PollAndBroadcast(world_server, auth_db);
        std::this_thread::sleep_for(std::chrono::milliseconds(4));
    }

    std::cout << "[WorldServer.exe] 正在執行最終快照保存並安全關閉..." << std::endl;
    world_server.SaveAllDirtyWorlds(true);

    net_server.Stop();
    world_server.Stop();
    auth_db.Close();

    std::cout << "[WorldServer.exe] 已安全結束。" << std::endl;
    g_server_cleanup_done.store(true, std::memory_order_release);
    return 0;
}
