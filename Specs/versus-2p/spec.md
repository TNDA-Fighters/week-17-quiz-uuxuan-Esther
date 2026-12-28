# SPEC｜雙人對戰（versus-2p）
依據：plan.md

## 1. 目標與範圍

- 目前：雙人模式只有 Log 標記，實際仍是 1P 對 CPU AI。
- 完成後：雙人模式下 CPU 角色由 2P 鍵盤操作（← → ↑ ↓、小鍵盤 1／2），1P 只用 WASD；結果文字顯示 1P／2P。
- 不包含：2P 推擠 1P、手把 2P、HUD 版面變更、挑戰規則。

## 2. 現況

- `IMC_Combat`：IA_Move 綁 W／A／S／D、↑／↓／←／→、手把左搖桿與十字鍵；IA_Attack1 綁 U、手把左鍵；IA_Attack2 綁 I、手把上鍵。由 `AFightingPlayerController::SetupInputComponent()` 把 `DefaultMappingContexts` 加入 Enhanced Input Subsystem。
- 1P 移動：`AFightingPlayerCharacter::DoMove(Right, Forward)` 以格鬥攝影機 Yaw 換算世界方向，`ClassifyRelativeDirection` 判 6／4；攻擊時 `SampleAttackDirections()` 產生 6／4／8／2 集合交給 `SubmitCommand`；防禦意圖 `EvaluateDefenseIntentAs` 在地面、可防禦狀態、方向為 Backward4 時回傳 `PlayerBackward`。
- CPU：`AFightingCpuController` 以 `GetAIControlBlockReason()`（NotReady／ManualOff／TestMovement）決定 StateTree 是否執行；`AFightingCpuCharacter::EvaluateDefenseIntentAs` 依防禦覆寫或 AI 防禦週期決定防禦。
- HUD：`UFightingBattleHUD` 依 `EFightingHUDPrompt` 顯示 PLAYER WINS／CPU WINS／YOU WIN／YOU LOSE。結果 Log 的勝方字串在 `AFightingGameMode::SubmitResolvedRound`。

## 3. 實作設計

### 3.1 介面

| 檔案 | 內容 |
|---|---|
| `FightingCpuCharacter.h/.cpp` | 新增 2P 輸入快照 `FFightingVersusInput { float MoveX; float MoveY; bool bAttackX; bool bAttackY; }`（按鍵事件為「本幀剛按下」）；`SetVersusInput()` 由 1P Controller 每幀寫入；`IsVersusControlled()`；Tick 在雙人模式依快照移動／出招；`EvaluateDefenseIntentAs` 雙人模式改走 1P 相同的後退防禦規則 |
| `FightingCpuController.h/.cpp` | `GetAIControlBlockReason()` 新增 `Versus`：GameMode 為雙人時 StateTree 不執行，任何 CPUAI 指令都無法接管 |
| `FightingPlayerController.h/.cpp` | 雙人模式時：加入執行期複製的 IMC（移除方向鍵），取代原 IMC；`PlayerTick` 讀 ← → ↑ ↓ 與小鍵盤 1／2（`IsInputKeyDown`／`WasInputKeyJustPressed`），寫入對手 CPU 角色 |
| `FightingBattleHUD.cpp` | 雙人模式時 PLAYER／CPU WINS 改為 1P／2P WINS，YOU WIN／LOSE 改為 1P／2P WIN |
| `FightingGameMode.cpp` | 雙人模式時結果 Log 勝方字串 CPU → 2P |
| `Fighting/Docs/Match.md`、`Fighting/README.md` | 雙人模式說明 |

### 3.2 2P 行為細節

1. 移動：只在 `IsRoundFight()` 且戰鬥狀態可行動時，以 1P 格鬥攝影機的 Yaw 換算「畫面右」方向，`AddMovementInput(Right, MoveX)`；Y 軸不移動（與 1P 的 W／S 相同只影響出招方向）。
2. 方向語意：以畫面右 × MoveX 與對手方向分類 6／4；MoveY 正為 8、負為 2。
3. 出招：本幀剛按下小鍵盤 1／2 時 `SubmitCommand("X"/"Y", 方向集合)`，與 1P 相同經共用入口驗證（預約、Link、取消規則一致）。
4. 防禦：雙人模式下 `EvaluateDefenseIntentAs` 回傳 `PlayerBackward` 的條件＝地面、狀態非 Attacking／Hitstun／終態、方向為 Backward4；不使用 CPU 防禦覆寫與 AI 防禦週期。
5. 非雙人模式：快照不寫入、Tick 不使用，行為與現況相同。
6. 暫停或非 Fight：快照清零，不保留按下事件到下一回合。

## 4. 手動驗證清單（從 entry 啟動，Standalone 或 Play）

| 編號 | 確認目標 | 操作 | 預期 |
|---|---|---|---|
| V01 | 建置 | 關 Editor → VS 建置 → 開 Editor | 成功 |
| V02 | AI 停用 | 雙人進場 FIGHT 後不按 2P 鍵 | CPU 角色不動不出招；輸入 `tnda.Debug.CPUAI on` 仍不動 |
| V03 | 2P 移動 | ← → | 依畫面左右移動，換邊後方向仍依畫面 |
| V04 | 2P 出招 | 小鍵盤 1、2、→＋1、朝對手方向＋2 | 分別出 X、Y、6X、越頂，命中扣 1P 血 |
| V05 | 2P 防禦 | 1P 出招時 2P 按住遠離方向 | 格擋（防禦聲光、不扣血） |
| V06 | 1P 鍵位 | 雙人中 1P 按方向鍵 | 1P 不動；WASD／U／I 正常 |
| V07 | 結果文字 | 打出回合勝負與兩勝 | 1P／2P WINS、1P／2P WIN；Log `winner=2P` |
| V08 | 再來一局 | 終局〈再來一局〉 | 仍為雙人，CPU 不動 |
| V09 | 不殘留 | 回主選單 → 單人 | CPU AI 正常；1P 方向鍵可移動；文字 PLAYER／CPU |
| V10 | 挑戰模式 | 任一挑戰進場 | 與單人相同（CPU AI、1P 方向鍵） |

## 5. 工單

| 編號 | 範圍 | 驗證 |
|---|---|---|
| T01 | 全部 | V01～V10 |

## 6. 未決事項

無
