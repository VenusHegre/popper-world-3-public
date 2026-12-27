#pragma once

#include <cstdint>
#include <string_view>
#include "core/WorldTypes.h"

namespace core {

    enum class UiTextKey : uint16_t {
        ModeGrandStrategy = 0,
        ModeRTS,
        ModeMMO,
        BtnPlay,
        BtnPause,
        BtnStep1T,
        TipTimeDrawerTitle,
        TipTimeDrawerDesc,
        TipMonitorTitle,
        TipMonitorDesc,
        TipGraphTitle,
        TipGraphDesc,
        TipAddCubeTitle,
        TipAddCubeDesc,
        TipHudTitle,
        TipHudDesc,
        TipSystemTitle,
        TipSystemDesc,
        TimeDrawerTitle,
        BtnBlankUniverse,
        BtnForkBranch,
        LblLockGlobalLang
    };

    class Localization {
    public:
        static LangCode ResolveEffectiveLang(const LanguagePolicy& policy, LangCode local_pref) noexcept {
            return policy.lock_global_lang ? policy.host_lang : local_pref;
        }

        static const char* Get(LangCode lang, UiTextKey key) noexcept {
            const uint8_t l = (static_cast<uint8_t>(lang) <= 3U) ? static_cast<uint8_t>(lang) : 0U;
            switch (key) {
            case UiTextKey::ModeGrandStrategy: {
                constexpr const char* t[4] = { "大戰略", "Grand Strategy", "大戦略", "မဟာဗျူဟာ" };
                return t[l];
            }
            case UiTextKey::ModeRTS: {
                constexpr const char* t[4] = { "RTS", "RTS", "RTS", "RTS" };
                return t[l];
            }
            case UiTextKey::ModeMMO: {
                constexpr const char* t[4] = { "MMO", "MMO", "MMO", "MMO" };
                return t[l];
            }
            case UiTextKey::BtnPlay: {
                constexpr const char* t[4] = { "播放", "Play", "再生", "ဖွင့်ရန်" };
                return t[l];
            }
            case UiTextKey::BtnPause: {
                constexpr const char* t[4] = { "暫停", "Pause", "一時停止", "ခေတ္တရပ်ရန်" };
                return t[l];
            }
            case UiTextKey::BtnStep1T: {
                constexpr const char* t[4] = { "+1T", "+1T", "+1T", "+1T" };
                return t[l];
            }
            case UiTextKey::TipTimeDrawerTitle: {
                constexpr const char* t[4] = { "[T] 宇宙時空與多曆法時間軸", "[T] Cosmic & Multi-Calendar Timeline", "[T] 宇宙時空・多暦法タイムライン", "[T] စကြဝဠာအချိန်မျဉ်း" };
                return t[l];
            }
            case UiTextKey::TipTimeDrawerDesc: {
                constexpr const char* t[4] = { "點擊展開/收起 138 億年對數滑桿、空白宇宙創世與時空分支面板", "Toggle 13.8B-year log slider, blank genesis & timeline forks", "138億年対数スライダー・空白宇宙創世・分岐パネルを開閉", "နှစ် ၁၃.၈ ဘီလီယံ အချိန်မျဉ်းနှင့် ကမ္ဘာသစ်ဖန်တီးမှု ဖွင့်/ပိတ်ရန်" };
                return t[l];
            }
            case UiTextKey::TipMonitorTitle: {
                constexpr const char* t[4] = { "[M] 多時空監視器", "[M] Multi-Timeline Monitor", "[M] マルチ時空モニター", "[M] အချိန်မျဉ်းစောင့်ကြည့်ကိရိယာ" };
                return t[l];
            }
            case UiTextKey::TipMonitorDesc: {
                constexpr const char* t[4] = { "新增獨立視角 / 平行世界線 / 10 秒未來視子畫面", "Add independent camera / parallel branch / 10s foresight viewport", "独立視点・平行世界線・10秒未来視サブ画面を追加", "သီးခြားမြင်ကွင်းနှင့် အနာဂတ် ၁၀ စက္ကန့် ကြိုတင်မြင်ကွင်း ထည့်ရန်" };
                return t[l];
            }
            case UiTextKey::TipGraphTitle: {
                constexpr const char* t[4] = { "[G] 知識圖譜與資料表", "[G] Knowledge Graph & Tables", "[G] 知識グラフとデータ表", "[G] အသိပညာဂရပ်နှင့် ဇယား" };
                return t[l];
            }
            case UiTextKey::TipGraphDesc: {
                constexpr const char* t[4] = { "開啟 SQLite 四元組真表、CSV 熱重載與 SPAWN_AT_TIME 創世規則", "Open SQLite quads, CSV hot-reload & SPAWN_AT_TIME rules", "SQLite四つ組表・CSVホットリロード・創世ルールを開く", "SQLite ဇယားနှင့် CSV အချက်အလက်များ ဖွင့်ရန်" };
                return t[l];
            }
            case UiTextKey::TipAddCubeTitle: {
                constexpr const char* t[4] = { "[+] 新增測試方塊", "[+] Spawn Test Cube", "[+] テスト立方体を追加", "[+] စမ်းသပ်တုံး ထည့်ရန်" };
                return t[l];
            }
            case UiTextKey::TipAddCubeDesc: {
                constexpr const char* t[4] = { "在世界原點上方生成一個動態剛體方塊", "Spawn a dynamic rigid-body cube above world origin", "世界原点の上方に動的剛体キューブを生成", "ကမ္ဘာ့ဗဟိုအပေါ်တွင် ရူပဗေဒတုံးတစ်ခု ဖန်တီးရန်" };
                return t[l];
            }
            case UiTextKey::TipHudTitle: {
                constexpr const char* t[4] = { "[H] 切換底部五區 HUD", "[H] Toggle Bottom 5-Zone HUD", "[H] 下部5区画HUD切替", "[H] အောက်ခြေ HUD ဖွင့်/ပိတ်" };
                return t[l];
            }
            case UiTextKey::TipHudDesc: {
                constexpr const char* t[4] = { "顯示或隱藏底部操作與狀態列", "Show or hide the bottom control & status bar", "下部操作・ステータスバーの表示切替", "အောက်ခြေထိန်းချုပ်ဘားကို ပြရန် သို့မဟုတ် ဖျောက်ရန်" };
                return t[l];
            }
            case UiTextKey::TipSystemTitle: {
                constexpr const char* t[4] = { "[S] 系統與伺服器連線 (ESC)", "[S] System & Server (ESC)", "[S] システム・サーバー接続 (ESC)", "[S] စနစ်နှင့် ဆာဗာချိတ်ဆက်မှု (ESC)" };
                return t[l];
            }
            case UiTextKey::TipSystemDesc: {
                constexpr const char* t[4] = { "開啟存讀檔、遠端伺服器連線與系統設定", "Open save/load, remote server connection & settings", "セーブ/ロード・リモート接続・システム設定を開く", "သိမ်းဆည်းခြင်းနှင့် ဆာဗာဆက်တင်များ ဖွင့်ရန်" };
                return t[l];
            }
            case UiTextKey::TimeDrawerTitle: {
                constexpr const char* t[4] = { "[T] 宇宙對數時間軸與創世控制台", "[T] Cosmic Log Timeline & Genesis", "[T] 宇宙対数タイムライン・創世盤", "[T] စကြဝဠာအချိန်နှင့် ဖန်တီးမှုထိန်းချုပ်ခန်း" };
                return t[l];
            }
            case UiTextKey::BtnBlankUniverse: {
                constexpr const char* t[4] = { "空白宇宙創世 (138億年前)", "Blank Universe (13.8B Ya)", "空白宇宙創世 (138億年前)", "ဗလာစကြဝဠာ ဖန်တီးရန်" };
                return t[l];
            }
            case UiTextKey::BtnForkBranch: {
                constexpr const char* t[4] = { "派生分支", "Fork Branch", "分岐を作成", "အချိန်မျဉ်းခွဲရန်" };
                return t[l];
            }
            case UiTextKey::LblLockGlobalLang: {
                constexpr const char* t[4] = { "房主鎖定全場語言", "Lock Global Lang", "全体言語を固定", "ဘာသာစကား ကန့်သတ်ရန်" };
                return t[l];
            }
            }
            return "";
        }
    };

} // namespace core