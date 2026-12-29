# SPEC｜限時血量戰改為比累計傷害（timed-hp-damage-score）
依據：plan.md

## 1. 目標與範圍

- 目前：挑戰 3 時限沿用 Class Defaults（60 秒），時間到時比**剩餘 HP**；HP 歸零自動回滿；出界判平手。
- 完成後：挑戰 3 時限 30 秒；時間到時比**本回合累計傷害**，多者勝、相同平手；出界仍平手；HP 歸零仍自動回滿；雙方血條下方顯示累計傷害。
- 不包含：一般單人、雙人、挑戰 1、挑戰 2 的任何規則與畫面；HP 回滿速度；整場二勝制。

## 2. 現況

- `GetEffectiveRoundDuration()`：Class Defaults 的 `RoundDurationSeconds`，挑戰 1 減半。開場與倒數都讀它。
- `SubmitResolvedRound()`：`ResolveRoundResult()`（到期比 HP）→ `ApplyChallengeToRoundResult(Result, Challenge)`（挑戰 3 把出界改平手）。
- 命中結算 `AFightingCharacter::TryApplyHit()`：格擋走 Guard 分支、不扣血；一般命中以 `ResolveChallengeDamage()` 取得扣血量後扣血，HP 歸零時在挑戰 3 開始回滿。
- HUD：GameMode 每幀以 `GetHUDState()` 組快照，內容改變才廣播 `OnHUDStateChanged`；PlayerController 轉給 `UFightingBattleHUD::ShowState()`。

## 3. 實作設計

| 檔案 | 內容 |
|---|---|
| `FightingGameMode.h/.cpp` | • `TimedHpRoundSeconds`（UPROPERTY EditDefaultsOnly，預設 30，Category Challenge）；`GetEffectiveRoundDuration()` 在挑戰 3 回傳它。<br>• 計分 `PlayerDamageDealt`／`CpuDamageDealt`（int32）；`RecordChallengeDamage(Attacker, Damage)`：只在挑戰 3、Fight 期間、攻擊者是本局 1P 或 CPU 時累加，記 Log `Damage score: attacker=1P/CPU(2P) damage= total= opponent_total=`；`GetDamageScores()` 供 HUD。<br>• 回合開始（第一回合初始化與 `ResetRound()`）把兩者歸 0。<br>• `ApplyChallengeToRoundResult(Result, Challenge, PlayerDamage = 0, CpuDamage = 0)`：挑戰 3 且 `Reason == TimeOver` 時改以傷害比較，重設 Winner／bDraw／雙方 TimeOver 成因（敗方為 TimeOver，平手雙方 None）；出界改平手照舊；KO 不會發生（歸零不 KO）照原樣。<br>• `SubmitResolvedRound()` 傳入雙方傷害；Round result Log 追加 `player_damage= cpu_damage=`。 |
| `FightingCharacter.cpp` | 一般命中（非格擋）扣血後呼叫 `GameMode->RecordChallengeDamage(this, RuledDamage)`。計入的是這一擊的傷害值，對方 HP 已是 0 時照樣計入；格擋分支不呼叫（格擋不算）。 |
| `FightingHUDState.h` | 新增 `bShowDamageScore`、`PlayerDamageScore`、`CpuDamageScore`，納入 `operator==`。 |
| `FightingGameMode.cpp` `GetHUDState()` | 挑戰 3 時填入上述三欄（回合初始化完成後即顯示 0）。 |
| `FightingBattleHUD.h/.cpp` | `BindWidgetOptional` 的 `PlayerDamageScoreText`／`CpuDamageScoreText`；`ShowState()` 依 `bShowDamageScore` 顯示 `DAMAGE 35` 或 Collapsed。Optional：WBP 沒有這兩個元件也能編譯與執行。 |
| `WBP_BattleHUD`（unreal-mcp） | 施工前讀取元件樹與兩條血條的位置；在 1P／CPU 血條正下方各加一個 TextBlock（同上名稱，預設 Collapsed，字級比計時器小、白字黑描邊，1P 靠左對齊、CPU 靠右對齊）；編譯、儲存後讀回確認。 |
| `Tests/FightingRoundTests.cpp` | `ChallengeRules` 更新：挑戰 3 到期改比傷害（多者勝、敗方 TimeOver、相同平手、HP 高低不影響）；一般模式到期仍比 HP；出界平手不變。 |
| `Docs/Match.md`、`Docs/HUD.md` | 挑戰 3 規則表與 HUD 新元件說明。 |

## 4. 手動驗證清單

| 編號 | 確認目標 | 操作 | 預期 |
|---|---|---|---|
| V01 | 建置／測試 | VS 建置；Automation 跑 `TndaFighter.Fighting.Round.ChallengeRules` | 綠燈 |
| V02 | 時限 | 主選單 → 挑戰 3 | 計時器 30″00；一般對戰、挑戰 2 仍 60″00、挑戰 1 仍 30″00 |
| V03 | 計分顯示 | 打中 CPU 幾下 | 1P 血條下方數字增加，Log `Damage score: attacker=1P` |
| V04 | 歸零仍計分 | 把 CPU 打到 0、回血中再打 | 數字仍增加 |
| V05 | 格擋不算 | `tnda.Debug.CPUAI off` 後讓 CPU 防禦（或雙人模式 2P 按後退防禦）再打 | 數字不變 |
| V06 | 時間到勝負 | 1P 傷害較多時等時間到 | 1P WINS，Log `reason=TimeOver player_damage= cpu_damage=` |
| V07 | 出界平手 | 越頂把自己落到場外（或被推出） | DRAW |
| V08 | 每回合歸 0 | 下一回合開始 | 雙方數字 0 |
| V09 | 其他模式 | 一般單人、雙人 | 看不到傷害數字，時間到仍比 HP |

還原：V05 結束後 `tnda.Debug.CPUAI on`。

## 5. 工單

| 編號 | 範圍 | 驗證 |
|---|---|---|
| T01 | 全部（C++、WBP_BattleHUD、測試、文件） | V01～V09 |

## 6. 未決事項

無
