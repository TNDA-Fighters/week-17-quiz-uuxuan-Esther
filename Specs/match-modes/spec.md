# SPEC｜主選單四項與對戰模式架構（match-modes）
依據：plan.md

## 1. 目標與範圍

- 目前：主選單只有〈開始對戰〉〈離開〉；每一場都是 1P 對 CPU 的一般規則。
- 完成後：主頁〈單人對戰〉〈雙人對戰〉〈挑戰關卡〉〈離開遊戲〉；挑戰頁〈挑戰 1〉〈挑戰 2〉〈挑戰 3〉〈返回〉。選擇的模式以 `FTndaMatchRequest` 跨兩次切圖，stage1 的 GameMode 讀取並記 Log。
- 包含：模式型別、WBP 新按鈕、兩頁導覽、GameFlow 保管與清除、GameMode 讀取與 Log、文件。
- 不包含：2P 輸入與控制、任何挑戰規則、HUD 文字變化。

## 2. 現況（教材 week-17 基準，與預習專案相同）

- `WBP_EntryMenu`：RootWidget（Overlay）→ MenuWidth（SizeBox 420×350）→ MenuItems（VerticalBox）→ Title、Start、Exit；`Start`／`Exit` 為 C++ BindWidget，Is Focusable 必須關閉。
- `UTndaEntryMenuWidget`：兩個選項，以 `bStartSelected` 切換。
- `AEntryGameMode::HandleStartRequested()` → `UTndaGameFlowSubsystem::BeginMatchFromEntry(World)`；`bMatchRequestActive` 在請求成立時設為 true，由 `AbortPreparation()`、`ShowPreparationFailure()`、`Deinitialize()` 清除，切到 stage1 後仍為 true。
- `AFightingGameMode` 沒有覆寫 `InitGame`；玩家登入與 CPU 生成發生在 BeginPlay 之前，所以後續雙人工單需要更早取得模式。

## 3. 實作設計

### 3.1 資料與介面

| 檔案 | 內容 |
|---|---|
| `GameFlow/TndaMatchTypes.h`（新增，首行版權） | `UENUM ETndaChallengeMode { None, FastTimerHalfHp, IronWall, TimedHpBattle }`；`USTRUCT FTndaMatchRequest { bool bVersus=false; ETndaChallengeMode Challenge=None; }`；Log 用 `LexToString` |
| `TndaGameFlowSubsystem.h/.cpp` | `BeginMatchFromEntry(UWorld*, const FTndaMatchRequest& Request = FTndaMatchRequest())`；private `RequestedMatch`；`GetRequestedMatch()`（請求不成立時回傳預設值）；三個清除點同步清回預設 |
| `EntryGameMode.h/.cpp` | `HandleStartRequested()` 改為 `HandleMatchRequested(const FTndaMatchRequest&)`，沿用退出等待與防重入 |
| `TndaEntryMenuWidget.h/.cpp` | BindWidget：`Start`（單人）、`Versus`、`Challenge`、`Exit`、`ChallengeFastHalf`、`ChallengeIronWall`、`ChallengeTimedHp`、`Back`；兩頁按鈕清單、頁面索引取代 `bStartSelected` |
| `FightingGameMode.h/.cpp` | 覆寫 `InitGame` 讀取請求存入 `ActiveMatch`；`GetActiveMatch()`、`IsVersusMatch()`、`GetActiveChallenge()` 唯讀 |
| `WBP_EntryMenu`（資產，unreal-mcp） | `Start` 文字改「單人對戰」；新增 `Versus`「雙人對戰」、`Challenge`「挑戰關卡」、`ChallengeFastHalf`「挑戰1 倒數加倍・半血開局」、`ChallengeIronWall`「挑戰2 把鐵壁逼出場」、`ChallengeTimedHp`「挑戰3 限時血量戰」、`Back`「返回」；外觀複製 Start，Is Focusable 關、Is Variable 開；挑戰頁四顆預設 Collapsed；必要時加高 MenuWidth 讓四項不被裁切 |

### 3.2 流程

1. 主頁：單人 → `{false, None}`；雙人 → `{true, None}`；挑戰關卡 → 切挑戰頁（選第一項，播切換音）；離開 → 原退出流程。
2. 挑戰頁：挑戰 1～3 → `{false, 對應挑戰}`；返回 → 主頁並選取〈挑戰關卡〉。
3. GameFlow 請求成立時寫入 `RequestedMatch`，Log 帶 versus／challenge。
4. stage1 `InitGame`：`IsMatchRequestActive()` 成立 → `ActiveMatch = GetRequestedMatch()`，source=menu；否則預設值，source=direct。記 `Match mode applied`。
5. 再來一局：同一 World，`ActiveMatch` 不變。回主選單、取消、失敗：GameFlow 清除；新 World 重新讀取。

## 4. 手動驗證清單（Standalone Game 或從 entry 按 Play）

| 編號 | 確認目標 | 操作 | 預期 |
|---|---|---|---|
| M01 | 建置 | 關 Editor → VS 建置 → 開 Editor | 成功；WBP Compile 無錯 |
| M02 | 主選單 | 鍵盤與滑鼠操作兩頁 | 主頁四項；挑戰頁四項；返回停在挑戰關卡；只在目前頁循環 |
| M03 | 單人 | 選單人對戰 | `versus=0 challenge=None source=menu`，正常對戰 |
| M04 | 雙人 | 回主選單 → 雙人對戰 | `versus=1 challenge=None` |
| M05 | 挑戰 1～3 | 各自進場 | `challenge=FastTimerHalfHp`／`IronWall`／`TimedHpBattle` |
| M06 | 不殘留 | 挑戰 3 → 暫停〈回主選單〉→ 單人 | `versus=0 challenge=None` |
| M07 | 取消 | 挑戰 2 → 載入中 Esc 取消 → 單人 | 同 M06 |
| M08 | 再來一局 | 雙人進場打完兩勝 → 再來一局 | 不再出現新的 `Match mode applied`（同一 World），模式沿用 |
| M09 | 舊功能 | 離開遊戲、暫停、結算 | 正常，Log 無新錯誤 |

## 5. 工單

| 編號 | 範圍 | 檔案／資產 | 驗證 |
|---|---|---|---|
| T01 | 全部（本功能單張完成） | WBP_EntryMenu、TndaMatchTypes.h、TndaEntryMenuWidget.*、EntryGameMode.*、TndaGameFlowSubsystem.*、FightingGameMode.*、GameFlow/README.md | M01～M09 |

施工順序：先改 WBP 並存檔，再改 C++（BindWidget 依賴 WBP 名稱）。

## 6. 未決事項

無
