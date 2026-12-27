cmake_minimum_required(VERSION 3.28)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

project(WorldProject CXX C)

# ===================================================================
# 1. 編譯產物輸出目錄（若未外部指定，預設輸出至 build 目錄下的 bin/lib）
# ===================================================================
if(NOT DEFINED POPPER_OUTPUT_ROOT)
    if(WIN32 AND EXISTS "C:/CppBuildTemp")
        set(POPPER_OUTPUT_ROOT "C:/CppBuildTemp/${CMAKE_SYSTEM_NAME}")
    else()
        set(POPPER_OUTPUT_ROOT "${CMAKE_SOURCE_DIR}/out/bin/${CMAKE_SYSTEM_NAME}")
    endif()
endif()
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${POPPER_OUTPUT_ROOT}")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${POPPER_OUTPUT_ROOT}")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${POPPER_OUTPUT_ROOT}")

add_compile_options("$<$<CXX_COMPILER_ID:MSVC>:/utf-8>")

# ===================================================================
# 2. 強制關閉第三方庫官方自帶的範例與測試，維持全 OBJECT 庫避開防毒鎖定
# ===================================================================
set(SDL_TESTS OFF CACHE BOOL "Disable SDL tests" FORCE)
set(SDL_TEST_LIBRARY OFF CACHE BOOL "Disable SDL3_test" FORCE)
set(SDL_EXAMPLES OFF CACHE BOOL "Disable SDL examples" FORCE)
set(IMGUI_BUILD_EXAMPLES OFF CACHE BOOL "Disable ImGui examples" FORCE)
set(IMGUI_BUNDLE_EXAMPLES OFF CACHE BOOL "Disable ImGui bundle examples" FORCE)

set(SDL_SHARED OFF CACHE BOOL "Build shared library" FORCE)
set(SDL_STATIC ON CACHE BOOL "Build static library" FORCE)

if(NOT ANDROID)
    # 僅圖形用戶端需要 SDL3 與 ImGui，無頭伺服器嚴禁連結
    add_subdirectory(third_party/sdl3)

    file(GLOB IMGUI_SOURCES
        "third_party/imgui/*.cpp"
        "third_party/imgui/backends/imgui_impl_sdl3.cpp"
        "third_party/imgui/backends/imgui_impl_sdlgpu3.cpp"
    )
    add_library(imgui OBJECT ${IMGUI_SOURCES})
    target_include_directories(imgui PUBLIC
        third_party/imgui
        third_party/imgui/backends
    )
    target_link_libraries(imgui PRIVATE SDL3::SDL3)
else()
    add_subdirectory(third_party/sdl3)

    file(GLOB IMGUI_SOURCES
        "third_party/imgui/*.cpp"
        "third_party/imgui/backends/imgui_impl_sdl3.cpp"
        "third_party/imgui/backends/imgui_impl_sdlgpu3.cpp"
    )
    add_library(imgui OBJECT ${IMGUI_SOURCES})
    target_include_directories(imgui PUBLIC
        third_party/imgui
        third_party/imgui/backends
    )
    target_link_libraries(imgui PRIVATE SDL3::SDL3)
endif()

add_library(sqlite3 OBJECT
    third_party/sqlite/sqlite3.c
    third_party/sqlite/sqlite3.h
)
target_include_directories(sqlite3 PUBLIC third_party/sqlite)
if(NOT WIN32)
    target_link_libraries(sqlite3 PUBLIC dl)
endif()

add_library(flecs OBJECT
    third_party/flecs/distr/flecs.c
    third_party/flecs/distr/flecs.h
)
target_include_directories(flecs PUBLIC third_party/flecs/distr)
if(WIN32)
    target_link_libraries(flecs PUBLIC ws2_32)
endif()

add_library(flatbuffers INTERFACE)
target_include_directories(flatbuffers INTERFACE third_party/flatbuffers/include)

# Jolt Physics 設定（維持 OBJECT 庫與跨平台確定性模擬）
set(TARGET_UNIT_TESTS OFF CACHE BOOL "" FORCE)
set(TARGET_HELLO_WORLD OFF CACHE BOOL "" FORCE)
set(TARGET_PERFORMANCE_TEST OFF CACHE BOOL "" FORCE)
set(TARGET_SAMPLES OFF CACHE BOOL "" FORCE)
set(TARGET_VIEWER OFF CACHE BOOL "" FORCE)
set(JPH_COMPILE_HAIR_SHADERS OFF CACHE BOOL "" FORCE)
set(COMPILE_HAIR_SHADERS OFF CACHE BOOL "" FORCE)
set(ENABLE_ALL_WARNINGS OFF CACHE BOOL "" FORCE)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
set(USE_STATIC_MSVC_RUNTIME_LIBRARY OFF CACHE BOOL "" FORCE)
set(CROSS_PLATFORM_DETERMINISTIC ON CACHE BOOL "" FORCE)
set(JPH_PROFILE_ENABLED OFF CACHE BOOL "" FORCE)
set(JPH_DEBUG_RENDERER OFF CACHE BOOL "" FORCE)

file(GLOB_RECURSE JOLT_SOURCES CONFIGURE_DEPENDS
    "third_party/JoltPhysics/Jolt/*.cpp"
    "third_party/JoltPhysics/Jolt/*.h"
)
add_library(Jolt OBJECT ${JOLT_SOURCES})
target_include_directories(Jolt PUBLIC third_party/JoltPhysics)
target_compile_definitions(Jolt PUBLIC
    JPH_CROSS_PLATFORM_DETERMINISTIC
    JPH_OBJECT_STREAM
    $<$<CONFIG:Debug>:JPH_ENABLE_ASSERTS>
)
if(MSVC)
    target_compile_options(Jolt PRIVATE /W0)
endif()

# Monocypher 4.0.3 現代密碼學庫（OBJECT 庫，零動態記憶體配置）
add_library(monocypher_obj OBJECT
    third_party/monocypher/src/monocypher.c
)
target_include_directories(monocypher_obj PUBLIC
    third_party/monocypher/src
)

# Ozz-animation 程式化骨骼動畫庫（OBJECT 庫，純 Runtime + Base）
file(GLOB_RECURSE OZZ_SOURCES CONFIGURE_DEPENDS
    "third_party/ozz-animation/src/base/*.cc"
    "third_party/ozz-animation/src/animation/runtime/*.cc"
)
add_library(ozz_anim OBJECT ${OZZ_SOURCES})
target_include_directories(ozz_anim PUBLIC
    third_party/ozz-animation/include
    third_party/ozz-animation/src
)
if(MSVC)
    target_compile_options(ozz_anim PRIVATE /W0)
    target_compile_options(monocypher_obj PRIVATE /W0)
endif()

# ENet 原始碼與平台巨集
file(GLOB ENET_SOURCES "third_party/enet/*.c")
if(NOT WIN32)
    list(FILTER ENET_SOURCES EXCLUDE REGEX "win32\\.c")
endif()
# ===================================================================
# 3. 拆分核心原始碼群組（無頭伺服器 vs 圖形用戶端）
# ===================================================================
# 無頭伺服器與 Android 完整模擬核心
file(GLOB_RECURSE CORE_SIM_GEO_SOURCES CONFIGURE_DEPENDS
    "src/core/*.cpp"
    "src/core/*.h"
    "src/geo/*.cpp"
    "src/geo/*.h"
    "src/sim/*.cpp"
    "src/sim/*.h"
)

# 純圖形用戶端核心（僅含本地知識圖譜 DB 與地理數學，徹底隔離伺服器與 Jolt 物理）
set(CORE_CLIENT_SOURCES
    "src/core/CommandQueue.h"
    "src/core/Database.cpp"
    "src/core/Database.h"
    "src/core/KnowledgeGraphRepo.cpp"
    "src/core/KnowledgeGraphRepo.h"
    "src/core/CosmologicalTime.h" "src/core/ICommandSink.h" "src/core/Localization.h"
    "src/core/WorldTypes.h"
    "src/geo/GeoProjection.cpp"
    "src/geo/GeoProjection.h"
)

set(NET_COMMON_SOURCES
    "src/net/NetProtocol.cpp"
    "src/net/NetProtocol.h"
    "src/net/PacketCrypto.cpp"
    "src/net/PacketCrypto.h"
)

set(NET_SERVER_SOURCES
    "src/net/NetServer.cpp"
    "src/net/NetServer.h"
    "src/net/PeerAuthStore.cpp"
    "src/net/PeerAuthStore.h"
)

set(NET_CLIENT_SOURCES
    "src/net/NetClient.cpp"
    "src/net/NetClient.h"
    "src/net/NetClientPool.cpp"
    "src/net/NetClientPool.h"
)

file(GLOB_RECURSE CLIENT_AUDIO_SOURCES CONFIGURE_DEPENDS
    "src/audio/*.cpp"
    "src/audio/*.h"
)

file(GLOB_RECURSE CLIENT_UI_RENDER_SOURCES CONFIGURE_DEPENDS
    "src/render/*.cpp"
    "src/render/*.h"
    "src/ui/*.cpp"
    "src/ui/*.h"
)

if(ANDROID)
    # Android 平台保留單行程多執行緒 LocalThreadBackend 條件編譯
    add_library(MyGame SHARED
        src/client_main.cpp
        ${CORE_SIM_GEO_SOURCES}
        ${CLIENT_UI_RENDER_SOURCES}
        ${CLIENT_AUDIO_SOURCES}
    )
    target_include_directories(MyGame PRIVATE src third_party/eigen)
    target_link_libraries(MyGame PRIVATE
        monocypher_obj
        ozz_anim
        SDL3::SDL3-static
        imgui
        sqlite3
        flecs
        flatbuffers
        Jolt
        android
        log
    )
    set_target_properties(MyGame PROPERTIES LINK_FLAGS "-u ANativeActivity_onCreate")
else()
    # ---------------------------------------------------------------
    # 目標 A：WorldServer.exe（無頭權威伺服器，嚴禁連結 SDL3 與 ImGui）
    # ---------------------------------------------------------------
    add_executable(WorldServer
        src/server_main.cpp
        ${CORE_SIM_GEO_SOURCES}
        ${NET_COMMON_SOURCES}
        ${NET_SERVER_SOURCES}
        ${ENET_SOURCES}
    )
    target_include_directories(WorldServer PRIVATE
        src
        third_party/eigen
        third_party/enet/include
    )
    if(WIN32)
        target_compile_definitions(WorldServer PRIVATE HAS_WINSOCK2 _WIN32)
        target_link_libraries(WorldServer PRIVATE ws2_32 winmm)
    else()
        target_compile_definitions(WorldServer PRIVATE HAS_FCNTL HAS_POLL)
    endif()
    target_link_libraries(WorldServer PRIVATE
        monocypher_obj
        ozz_anim
        sqlite3
        flecs
        flatbuffers
        Jolt
    )

    # ---------------------------------------------------------------
    # 目標 B：WorldClient.exe（圖形用戶端，負責 SDL3 GPU 與 ImGui）
    # ---------------------------------------------------------------
    add_executable(WorldClient
        src/client_main.cpp
        ${CORE_CLIENT_SOURCES}
        ${NET_COMMON_SOURCES}
        ${NET_CLIENT_SOURCES}
        ${CLIENT_UI_RENDER_SOURCES}
        ${CLIENT_AUDIO_SOURCES}
        ${ENET_SOURCES}
    )
    target_include_directories(WorldClient PRIVATE
        src
        third_party/eigen
        third_party/enet/include
    )
    if(WIN32)
        target_compile_definitions(WorldClient PRIVATE HAS_WINSOCK2 _WIN32)
        target_link_libraries(WorldClient PRIVATE ws2_32 winmm)
    else()
        target_compile_definitions(WorldClient PRIVATE HAS_FCNTL HAS_POLL)
    endif()
    target_link_libraries(WorldClient PRIVATE
        monocypher_obj
        SDL3::SDL3-static
        imgui
        sqlite3
        flatbuffers
    )
endif()

# ===================================================================
# 4. 自動化：複製字型與使用 glslc 編譯 Vulkan SPIR-V 著色器 (.spv)
# ===================================================================
set(TARGET_ASSET_DIR "${POPPER_OUTPUT_ROOT}/assets")
set(TARGET_FONT_DIR "${TARGET_ASSET_DIR}/fonts")
set(TARGET_SHADER_DIR "${TARGET_ASSET_DIR}/shaders")

find_program(GLSLC_EXECUTABLE NAMES glslc HINTS "$ENV{VULKAN_SDK}/Bin" "C:/VulkanSDK/1.4.357.0/Bin" REQUIRED)

set(SHADER_VERT_SRC "${CMAKE_SOURCE_DIR}/assets/shaders/world.vert")
set(SHADER_FRAG_SRC "${CMAKE_SOURCE_DIR}/assets/shaders/world.frag")
set(SHADER_VERT_SPV "${TARGET_SHADER_DIR}/world.vert.spv")
set(SHADER_FRAG_SPV "${TARGET_SHADER_DIR}/world.frag.spv")
set(SCREEN_VERT_SRC "${CMAKE_SOURCE_DIR}/assets/shaders/screen.vert")
set(SCREEN_FRAG_SRC "${CMAKE_SOURCE_DIR}/assets/shaders/screen.frag")
set(SCREEN_VERT_SPV "${TARGET_SHADER_DIR}/screen.vert.spv")
set(SCREEN_FRAG_SPV "${TARGET_SHADER_DIR}/screen.frag.spv")

add_custom_command(
    OUTPUT "${SHADER_VERT_SPV}" "${SHADER_FRAG_SPV}" "${SCREEN_VERT_SPV}" "${SCREEN_FRAG_SPV}"
    COMMAND ${CMAKE_COMMAND} -E make_directory "${TARGET_SHADER_DIR}"
    COMMAND "${GLSLC_EXECUTABLE}" "${SHADER_VERT_SRC}" -o "${SHADER_VERT_SPV}"
    COMMAND "${GLSLC_EXECUTABLE}" "${SHADER_FRAG_SRC}" -o "${SHADER_FRAG_SPV}"
    COMMAND "${GLSLC_EXECUTABLE}" "${SCREEN_VERT_SRC}" -o "${SCREEN_VERT_SPV}"
    COMMAND "${GLSLC_EXECUTABLE}" "${SCREEN_FRAG_SRC}" -o "${SCREEN_FRAG_SPV}"
    DEPENDS "${SHADER_VERT_SRC}" "${SHADER_FRAG_SRC}" "${SCREEN_VERT_SRC}" "${SCREEN_FRAG_SRC}"
    COMMENT "正在使用 glslc 編譯 Vulkan SPIR-V 著色器 (.spv)..."
    VERBATIM
)

set(SRC_FONT_MAIN "${CMAKE_SOURCE_DIR}/assets/fonts/unifont_t.otf")
set(SRC_FONT_UPPER "${CMAKE_SOURCE_DIR}/assets/fonts/unifont_upper.otf")
set(SRC_FONT_OFL "${CMAKE_SOURCE_DIR}/assets/fonts/OFL-1.1.txt")

if(EXISTS "${SRC_FONT_MAIN}")
    add_custom_target(CopyAssets ALL
        DEPENDS "${SHADER_VERT_SPV}" "${SHADER_FRAG_SPV}" "${SCREEN_VERT_SPV}" "${SCREEN_FRAG_SPV}"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${TARGET_FONT_DIR}"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${SRC_FONT_MAIN}" "${TARGET_FONT_DIR}/unifont_t.otf"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${SRC_FONT_UPPER}" "${TARGET_FONT_DIR}/unifont_upper.otf"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${SRC_FONT_OFL}" "${TARGET_FONT_DIR}/OFL-1.1.txt"
        COMMENT "正在複製 GNU Unifont (OFL-1.1) 字型與編譯 Vulkan SPIR-V 著色器..."
    )
else()
    add_custom_target(CopyAssets ALL
        DEPENDS "${SHADER_VERT_SPV}" "${SHADER_FRAG_SPV}" "${SCREEN_VERT_SPV}" "${SCREEN_FRAG_SPV}"
        COMMENT "正在編譯著色器（未偵測到外部字型，將使用內建字型）..."
    )
endif()

if(NOT ANDROID)
    add_dependencies(WorldClient CopyAssets)
    add_dependencies(WorldClient WorldServer)
else()
    add_dependencies(MyGame CopyAssets)
endif()
