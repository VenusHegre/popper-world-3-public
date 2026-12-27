# popper-world-3 世界沙盒編輯器

![License: MIT](https://shields.io/badge/License-MIT-yellow.svg)
![License: Apache 2.0](https://shields.io/badge/License-Apache--2.0-yellow.svg)
![C++](https://shields.io/badge/C%2B%2B-23-blue.svg)
![Platform](https://shields.io/badge/Platform-Windows-lightgrey.svg)

**popper-world-3** 是一款基於 **C++23** 與 **SDL3 GPU** 打造的 3D 世界沙盒編輯器與離散事件模擬引擎。支援從 **1 毫米到可觀測宇宙** 的無縫縮放，結合 **SQLite 知識圖譜** 與 **EDItEUR Thema 1.7 圖書分類法** 雙軌資料驅動，即時演化 3D 場景與多時空平行分支。

## 技術與特點

### 技術
* **跨尺度雙精度座標**：以太陽系質心（SSB, 64）與 Google S2 球面網格搭配對數深度緩衝（Logarithmic Z），從微觀書頁翻動到巨觀星系軌道皆無畫面抖動。
* **雙執行檔與端對端加密連線**：無頭權威伺服器（WorldServer.exe，16 Hz 固定邏輯時鐘）與圖形用戶端（WorldClient.exe）徹底隔離；內建 X25519 金鑰交換與 XChaCha20-Poly1305 封包加密，支援單一畫面多視窗同步監控不同平行宇宙與時間點。
* **純事件驅動與億級休眠庫**：世界閒置時零空轉耗能；未受擾動的龐大實體群平時休眠於資料庫，僅在事件波及或視角靠近時動態喚醒。

### 特點
* **知識圖譜與圖書分類法雙軌驅動**：以 SQLite 四元組（Subject, Predicate, Object, Graph）建立橫向因果依賴網，搭配 EDItEUR Thema 1.7 國際圖書分類法進行縱向學科與圖層切片（支援大戰略分層推演與 CSV 表格熱重載）。
* **少量外部美術與音效資產**：3D 幾何模型、材質紋理、物理碰撞聲、樂器與語音由演算法與 48kHz DSP 即時生成（內嵌開源字型與少量外部資產作為種子）。
* **138 億年時間軸與平行宇宙**：支援對數時間軸滑動（儒略日 / 格里曆 / 干支 / EDTF）、關鍵幀歷史重演、派生平行世界線（Fork），以及提前運算 10 秒後的預知視窗。
* **操作模式無縫切換**：可在 **上帝／大戰略／AVG ⇄ RTS 即時戰略 ⇄ MMORPG ⇄ ACT/FPS 準星模式** 之間一鍵切換，釋放控制後由 AI 自動接手。

## 系統架構與技術棧

| 模組層級 | 核心技術 | 職責說明 |
| :--- | :--- | :--- |
| **渲染與介面** | SDL3 GPU (Vulkan SPIR-V), Dear ImGui | 相機相對雙精度減法、Log-Z 著色器、多離屏視口與無狀態 HUD |
| **ECS 與模擬** | Flecs, Jolt Physics, Ozz-animation | 純 POD 組件資料導向架構、確定性剛體碰撞、時空 OBB 判定與雙骨 IK |
| **網路與安全** | ENet, FlatBuffers (PW03), Monocypher | UDP 雙通道傳輸、零拷貝結構驗證器、防重放滑動視窗與分層權限 |
| **資料與圖論** | SQLite (WAL), Google S2 Math | 四元組因果 CTE 遞迴溯源、依史料插值修正天體軌道運行錨點、UTF-8 BOM CSV 雙軌匯出入 |

## 操作模式與快捷鍵

* **通用控制**：
  * WASD / Q E：攝影機或角色移動（滾輪攝影機縮放）
  * Space：播放／暫停邏輯時鐘（非即時模式）或跳躍（MMO 模式）
  * Enter：開啟聊天與指令輸入框
  * ESC：關閉彈出面板或開啟系統設定
  * Alt + Enter：切換視窗全螢幕

## 建置方式 (Windows)

### 環境需求
* Windows 10/11 (64-bit)
* Visual Studio 2026（v18，安裝「使用 C++ 的桌面開發」工作負載，支援 C++23）
* Vulkan SDK 1.4.357.0（以 glslc 編譯 .spv 著色器）

### 編譯與執行步驟
1. 將 `third_party/third_party-001.zip` 解壓縮至 `third_party/` 目錄下（確保 `third_party/sdl3`、`third_party/imgui` 等子目錄直接位於 `third_party/` 內）。
2. 使用 Visual Studio 2026 開啟專案根目錄資料夾（自動載入 CMakeLists.txt 與 CMakePresets.json）。
3. 在上方工具列的組態下拉選單中，確認已選取 **Windows Native Build**。
4. 將啟動項目設為 **WorldClient.exe**，直接點擊綠色執行按鈕（或按 F5）進行編譯並啟動（亦可使用 **建置 > 全部建置** 僅編譯不啟動）。
5. 建置產物預設位於 out/bin/Windows/（若本機存在 C:/CppBuildTemp 則輸出至該目錄下的 Windows/），啟動 WorldClient.exe 後將自動探測並喚起背景的 WorldServer.exe。

## 授權條款 (License)

本專案採用雙重授權，使用者可依需求任選其一：
* LICENSE-MIT
* Apache License 2.0

第三方開源套件與字型之授權聲明請參閱 THIRD_PARTY_LICENSES.txt。
