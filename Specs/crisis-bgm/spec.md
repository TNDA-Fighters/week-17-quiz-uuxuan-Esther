# SPEC｜殘血危機 BGM（crisis-bgm）
依據：plan.md

## 1. 目標與範圍

- 目前：BGM 時機只有 Stage（每回合 Ready）、Win、Lose；流程為 GameMode `PublishBgmCue` → Blueprint `ReceiveBgmCue` 由 `DA_FightingFeedback` 的 `ResolveBgmCue` 選素材 → `PlayBgmCue` → GameFlow `TransitionMusic` 淡入淡出。
- 完成後：新增 Crisis 時機；1P HP ≤ 20% 時切成危機曲，回到 20% 以上或下一回合切回場地曲。
- 不包含：CPU／2P 殘血、音量與淡化秒數調整、播報與音效。

## 2. 實作設計

| 檔案 | 內容 |
|---|---|
| `Fighting/FightingFeedbackSettings.h/.cpp` | `EFightingBgmCue` 末端新增 `Crisis`（不重編號既有值）；`UFightingFeedbackSettings::CrisisBgm`（USoundBase）；`ResolveBgmCue` 加 Crisis 分支，音量與淡化沿用 `BgmVolume`／`BgmFadeSeconds` |
| `Fighting/FightingGameMode.h/.cpp` | • `CrisisHealthRatio`（UPROPERTY EditDefaultsOnly，預設 0.2，Category Challenge→Feedback）。<br>• 純函式 `ShouldPlayCrisisBgm(int32 Current, int32 Max, float Ratio)`：`Max > 0 && Current <= Max × Ratio`。<br>• `bCrisisBgmActive`；`UpdateCrisisBgm()` 每幀在 Tick 呼叫，只在 `IsRoundFight()` 且整場未結束時判斷 1P：進入門檻且未啟用 → `PublishBgmCue(Crisis)`；已啟用且回到門檻以上 → `PublishBgmCue(Stage)`；RoundOver 期間不切換。<br>• `PublishBgmCue(Stage)` 與 Win／Lose 時把旗標清掉（下一回合 Ready 本來就會發 Stage）。<br>• `PlayBgmCue` 的角色名稱加 `CrisisBgm`；Log 沿用 `BGM transition: … role=CrisisBgm`，另記 `Crisis BGM: on|off player_hp=…/…`。 |
| `RawContent/bgm/bgm_crisis.ogg` | 由根目錄的 `DavidKBD-Reckless - 02 - Keep Away or Die.ogg` 複製（根目錄原檔由使用者自行刪除或不加入提交） |
| `Content/…/bgm_crisis`（unreal-mcp，建置後） | 匯入到與既有 BGM 相同的資料夾，`Looping = true`；`DA_FightingFeedback.CrisisBgm` 指向它；儲存並讀回 |
| `BP_FightingGameMode`（unreal-mcp 唯讀確認） | 確認 `ReceiveBgmCue` 是把 Cue 原樣交給 `ResolveBgmCue` 再 `PlayBgmCue`（不依 Cue 分支）；若有分支才補 Crisis，修改前後讀回 |
| `Fighting/Tests/FightingRoundTests.cpp` | `TndaFighter.Fighting.Round.CrisisBgm`：100/100 不觸發、21/100 不觸發、20/100 觸發、0/100 觸發、Max 0 不觸發、50/100 在 0.2 不觸發 |
| 文件 | `Fighting/Docs/Match.md`（BGM 時機表加 Crisis） |

## 3. 手動驗證清單

| 編號 | 確認目標 | 操作 | 預期 |
|---|---|---|---|
| V01 | 建置／測試 | VS 建置；Automation 跑 `TndaFighter.Fighting.Round` | 全綠 |
| V02 | 進入危機 | 單人，讓 CPU 把 1P 打到 ≤ 20 HP | 場地曲淡出、危機曲淡入；Log `Crisis BGM: on`、`role=CrisisBgm` |
| V03 | 下一回合 | 該回合結束進下一回合 | Ready 時切回場地曲 |
| V04 | 回血切回 | 挑戰 3 把 1P 打到 0 後等回血超過 20% | 危機曲 → 場地曲（`Crisis BGM: off`） |
| V05 | CPU 殘血 | 把 CPU 打到 ≤ 20% | 不切換 |
| V06 | 整場結束 | 1P 在危機曲中贏下或輸掉整場 | 照常播勝利／失敗曲 |
| V07 | 挑戰 1 | 1P 半血開局 | 開場不播危機曲；被打到 ≤ 20 才切換 |

## 4. 工單

| 編號 | 範圍 | 驗證 |
|---|---|---|
| T01 | 全部 | V01～V07 |

## 5. 未決事項

無
