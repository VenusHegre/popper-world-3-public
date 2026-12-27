## AI 開發規範
1. **增量修改**：嚴守「能穩定運作的程式碼絕不隨意改動」，優先採增量擴充（Additive）與局部接線（Wiring）。
2. **API 準據**：所有第三方庫皆以 `third_party/` 內的實際標頭檔與新版 API 為唯一準據，嚴禁憑記憶套用舊版或已廢棄語法。
3. **職責邊界**：除非開發者明確要求，否則不額外規劃下一步，不擅自設計玩法、介面或增加未指定的 UI 文字。
4. **溝通與建置**：禁用「找到正確的錯誤、100%找到問題、零編譯錯誤」等誇大字眼；若重新建置會鎖檔，須提醒先關閉 `WorldServer.exe`。
5. **架構保護**：若需求與本規範或資料驅動架構衝突，須先主動提醒並提出符合架構的替代方案，嚴禁強行破壞架構。
---
## 一、 系統總覽與單向資料流
* **WorldClient.exe（圖形用戶端）**：僅能「唯讀」`WorldSnapshot`，透過 `ICommandSink` 發送 `WorldCommand`。嚴禁在 Client 端建立邏輯模擬狀態或自行修改快照數值。
* **WorldServer.exe（無頭權威伺服器，16 Hz）**：依 `(TimelineID, BranchID)` 隔離多時空實例（含 10 秒超前預知分身 `kForesightBranchMask`），內含 `EventScheduler`（最小堆積 DES）、`EcsWorld`（Flecs）、`PhysicsSim`（Jolt）、`DormantEntityPool` 與 `ReactiveDependencyGraph`；持久化由 `Database`（SQLite WAL）負責。

## 二、 開發鐵律（不可逾越紅線）
1. **編譯與雙目標隔離**：CMake >= 3.28 (C++23)，內部第三方庫一律編譯為 `OBJECT` 庫（嚴禁 `STATIC` 避開防毒軟體鎖定 `lib.exe`）。`WorldServer` 嚴禁連結 SDL3/ImGui；非 Android 之 `WorldClient` 嚴禁編譯連結 `WorldServer`/`PhysicsSim`/`Jolt`。
2. **標頭檔衛生與 Pimpl**：凡引入 `<Windows.h>` 或 `<enet/enet.h>` 的 `.cpp`，檔案最頂端必須寫 `#define NOMINMAX` 與 `#include <algorithm>`。重型引擎（`EcsWorld`、`PhysicsSim`、`NetServer`、`NetClient`、`ProceduralRig`、`PacketCrypto`）的 `.h` 嚴禁 `#include` 第三方庫，一律採 `Pimpl` 隔離。
3. **職責單一與 Zero Globals**：`server_main.cpp` 與 `client_main.cpp` 僅管生命週期；用戶端狀態一律收攏於 `ui::ClientContext`，嚴禁全域變數與 `extern`。
4. **純 POD 與因果憑證**：所有 Flecs 組件必須通過 `static_assert(std::is_trivially_copyable_v<T>)`，名稱存於 `entity_name_table`；統一用 `uint32_t entity_id`（`0` 無效）與 `generation` 防止幽靈事件。新增同步狀態須同時映射至 `ServerSceneObject` 與 `NetProtocol`。
5. **雙執行檔連線容錯**：用戶端先 `ProbeServerAlive(300ms)` 再決定喚起 `WorldServer.exe`（顯示獨立主控台視窗，由開發者或房主手動關閉）。
6. **三層嚴格解耦與純事件驅動（DES）**：
   * **邏輯時鐘（`local_tick`，16 Hz）**：閒置時休眠不空轉，喚醒時依真實時間差補齊進度（通訊/DB 舊欄位 `tick`、`target_tick`、`timestamp_tick`、`saved_tick` 維持原名向後相容）。
   * **事件排程（`EventScheduler`）**：所有延遲判定與狀態變化一律排入最小堆積並綁定 `(entity_id, generation)`。
   * **渲染迴圈（`delta_time`）**：隨螢幕更新率自由推進並透過 `SnapshotInterpolator` 內插，嚴禁推進邏輯或物理積分。
   * **時空分支與確定性判定**：每 600 Ticks 存關鍵幀（上限 60 份），`ForkTimeline` 必須用 `CloneFrom` 深拷貝。攻擊與彈道嚴禁生成連續模擬剛體，須於輸入瞬間預計算軌跡並排入 `EventScheduler`，採時空 OBB 隨時間收縮判定（防穿牆）與比例衰減。
7. **RTS ↔ MMO 無縫附身**：附身掛上 `TagPlayerPossessed`，釋放時移除標籤但**保留 `UnitIntent`** 讓 AI 接續行動。
8. **天文與黃金尺度邊界**：
   * **核心舞台（1 mm ～ 60.21 AU）**：`1.0 WorldUnit = 1.0 m`，以 SSB 為原點半徑 `60.21 AU`（`~9.007e12 m`）內為核心物理模擬區（對齊 IEEE 754 `double` 毫米無損上限）；超過 `60.21 AU` 至 `465 億光年` 僅作遠景純演示 Pass，不參與剛體碰撞。
   * **雙尺度切換與錨點**：高空以 `UniversePos (f64)` 為真相，低空（`<= surface_switch_altitude`）轉母星地固系扣 S2 Cell 中心存入 `PlanetPos (f32)`；天體軌道以 `EvaluateKeplerOffset` 為底並以 `ephemeris_anchors` 做 SmoothStep 插值修正。
9. **渲染與安全底線**：著色器統一使用 Vulkan 對數深度；ENet 封包上限 `4 MB`，解包前必驗 `PW03` 與 `flatbuffers::Verifier`；SQLite 強制使用 `sqlite3_bind_*`。
10. **SQLite 舊庫相容性**：既有的資料表新增欄位時，**必須**於 `Database::InitializeSchema()` 的 `alters[]` 補上帶 `DEFAULT` 值的 `ALTER TABLE ADD COLUMN`；`sqlite3_prepare_v2` / `sqlite3_step` 失敗時必須輸出 `sqlite3_errmsg(db)` 至 `stderr`，嚴禁靜默吞錯；避免以空陣列覆寫存檔槽位。
11. **程式碼交付規範**（防網頁版渲染中斷）：
    * 使用 PowerShell 腳本搭配 `(Resolve-Path ...).Path` 寫入（新檔案先確保目錄存在），**不附帶建置或執行指令**，結尾用 `Write-Host` 輸出完成提示。
    * 單一程式碼區塊嚴格限制 **120 行以內**，單次回覆最多交付 **2 個檔案**；含 C++ `<` / `>` 符號時須用 PowerShell `[char]60` 與 `[char]62` 動態組字防吞字。
    * 字串比對須相容 `CRLF` / `LF`（優先用 `[regex]::Replace` 搭配 `\r?\n`）；局部修改嚴禁重寫整個檔案。

---
## 三、 已實作並鎖定之子系統（階段 1 – 7.6 完成，嚴禁重複造輪子）
* **基礎與多時空**：SDL3 GPU (Vulkan Log-Z)、離屏多視口 (`SnapshotInterpolator`)、S2 Hilbert 與 `S2VolumeKey` 空間索引、環形指令日誌重演、10 秒預知分身 (`kForesightBranchMask`)、138 億年對數時間軸與 `ephemeris_anchors` 錨點插值、四語系 (`Localization`)。
* **知識圖譜與資料**：SQLite WAL 四元組 (`ccl_code` / `when_jd` / `where_s2` / `source_quad_id`)、CTE 溯源、UTF-8 BOM CSV 熱重載、`DormantEntityPool` 休眠庫、`ReactiveDependencyGraph` 水波依賴圖。
* **模式、戰鬥與音訊**：上帝／大戰略 (`SimLayerMask` 雙軌圖層、回合推進) ⇄ RTS ⇄ MMO ⇄ ACT/FPS (`FireProjectile`、準心鎖定) 無縫切換、`CombatStats`（霸體/脫力）與 `UnitIntent` AI 接管、`ProceduralAudioEngine` 48kHz 無鎖 DSP 音訊。
* **安全與連線**：`NetClientPool` 多服連線、X25519 + XChaCha20-Poly1305 (`PacketCrypto`) 加密與 64-bit 防重放、`PeerAuthStore` 最小權限分層。

## 四、 第八階段：實體組件系統（O / D / R / M / V / A 架構規範）

### 1. 六大模組職責與雙端邊界
* **編輯器純資料化**：所有 `O / D / R / M / V / A` UI 面板僅編輯 SQLite 藍圖與 POD 參數，嚴禁在 UI 寫入邏輯運算；宏觀世界生滅與陣營拓撲仍由圖論（`quads` / `ReactiveDependencyGraph`）透過語意標籤對 `O` 派發指令。
* **O（實體／原型）**：容器與裝配藍圖，透過語意插槽（優先採 Flecs Relationship Pair）將 `D/R/M/V/A` 組裝為常駐「單位原型（Unit）」或限時「事件原型（TransientEvent）」，並以 `(entity_id, generation)` 管理生命週期。
* **D（資料 — Server 16 Hz）**：純 POD 數值、座標（Transform）、三類解析碰撞盒、享元槽位（`SkillSlotsComp`）及外部輸入/感知緩衝標籤（`Tag_Input_*`、`Tag_Sense_*`）。
* **R（規則 — Server 16 Hz / DES）**：微觀時間軸與因果排程器。定義總時長（`duration_ticks`）與正規化相位錨點（`0.0 ~ 1.0`：起手、判定、收招、結束），驅動 `M` 進度、在錨點觸發 `A` 音效、開關 `D` 攻擊盒及生成暫態事件實體。
* **M（動態 — 雙端分工）**：定義 `0.0 ~ 1.0` 變化曲線與動力參數。Server 端運算 `PhysicsSim` / Boids 質點與極簡骨骼掛載點（Simplified Bone Proxy 供受擊盒對齊）；Client 端負責 `ProceduralRig` 完整雙骨 IK 與 `world.vert` 網格變形（波浪/呼吸/擠壓/彗尾），嚴禁回寫伺服器。
* **V（圖形 — Client 唯讀）**：純靜態 3D 幾何拓撲與 PBR 材質參數（`Renderer3D`）。
* **A（音訊 — Client 唯讀）**：單次發聲 DSP 波形與聲學材質參數（`ProceduralAudioEngine`）。

### 2. 享元技能與三類碰撞盒
* **享元技能槽位（`SkillSlotsComp`）**：完整藍圖全域僅存一份於 SQLite 與記憶體查詢表；實體僅掛載純 POD `SkillSlotsComp`（存 `uint16_t skill_ids[16]` 與冷卻進度），歸類為獨立「溫資料（Warm Data）」組件，不混入每幀物理熱資料。
* **雙軌動作執行**：週期動作（步態）直接掛載於單位本體；一次性動作（揮砍、施法）動態生成帶 `lifetime_ticks` 的「暫態事件實體」排入 `EventScheduler`，受擊時依 `generation` 截斷銷毀。
* **三類解析碰撞盒**：
  * **推擠盒（Pushbox）**：掛載於單位腳底的垂直膠囊體，處理角色間與牆壁的物理排斥防穿模。
  * **受擊盒（Hurtbox）**：跟隨單位頭、軀幹與四肢掛載點的多個膠囊體，無推擠力，專責接收攻擊判定。
  * **攻擊盒（Hitbox）**：掛載於限時「暫態事件實體」的球體或 OBB，僅在規則開啟的判定幀內掃描敵方受擊盒。

### 3. Flecs + DES 混合驅動與冷熱分層
* **記憶體佈局**：高頻熱資料（座標、速度、輸入/感知位元遮罩）集中於 32～64 Bytes 內的連續 POD 組件以契合 Cache Line；低頻冷資料（名稱、詳細屬性）拆分獨立組件。所有 POD 結構體**嚴禁內嵌 `std::vector`、`std::string` 或動態容器**，一律用固定陣列或外部全域 Buffer。
* **Flecs 與 DES 分工**：
  * **狀態時效（TTL）**：嚴禁每幀遞減倒數計時；所有限時狀態與暫態實體壽命一律以目標 `local_tick` 排入 `EventScheduler`。
  * **瞬發意圖**：單發動作寫入瞬發意圖組件並透過 Flecs `OnAdd` / `OnSet` Observer 派發因果後立即移除；持續性行為保留常駐 `UnitIntent`（維持附身釋放後的 AI 接管）。
* **三類標籤冷熱分層**：
  1. **語意標籤（Semantic，冷資料）**：出生時由 `O` 寫入且極少變動（如 `TagCelestialBody`），採 **0-Byte Flecs 空結構體**。
  2. **狀態標籤（State，中短時效）**：高頻變動狀態（如 `TagStunned`、`Tag_Sense_*`）收入熱資料組件之 **Bitmask（4~8 Bytes）** 或宣告為 **`flecs::Sparse`**。
  3. **指令標籤（Command/Intent，單幀/預輸入）**：玩家輸入與 AI 決策共用，無預設值，收攏於熱資料組件 **Bitmask（2~4 Bytes）** 或 `UnitIntent`。

## 五、 第九階段：v0.0.1 封版與驗收
* **合規與 SBOM**：使用 ScanCode Toolkit 產出 `sbom.spdx.json` 置於根目錄（GNU Unifont 須明確標註 `OFL-1.1` 分支避開 GPL 誤判）；開啟 GitHub CodeQL 並設定 `deny-licenses: GPL-2.0, GPL-3.0, AGPL-3.0`。
* **授權與入口文件**：維護 LICENSE-MIT、LICENSE-APACHE 與 THIRD_PARTY_LICENSES.txt（含 EDItEUR Thema 1.7 與字型授權，並同步於 UI 授權視窗顯示）；完善 `README.md` 建置與操作說明。
* **儲存庫衛生與總驗收**：確認 `.gitignore` 排除建置暫存與 SQLite `.db` / `.db-wal` / `.db-shm`，無硬編碼測試金鑰或本機絕對路徑；執行乾淨目錄（Clean Clone）跨平台建置與加密連線壓測後釋出 `v0.0.1`。

