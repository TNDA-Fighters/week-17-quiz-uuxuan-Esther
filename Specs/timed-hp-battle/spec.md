# SPEC｜挑戰 3「限時血量戰」（timed-hp-battle）
依據：plan.md

## 1. 目標與範圍

- 目前：挑戰 3 進場只有 Log `challenge=TimedHpBattle`，規則與一般對戰相同。
- 完成後：HP 歸零回滿續戰、出界平手；時間到、兩勝、再來一局沿用原流程。
- 不包含：HUD 新元件、挑戰說明畫面、其他挑戰規則。

## 2. 現況

- `AFightingCharacter` 命中結算：`ApplyDamage` 後以剩餘 HP 評估命中結果，HP ≤ 0 時排入 KnockedOut(Depleted)。
- 出界：`QueueRingOutIfOutsideArena` → KnockedOut(RingOut)。
- 回合結果：`AFightingGameMode::SubmitResolvedRound` 呼叫純函式 `ResolveRoundResult` 後計分；單方出界為出界方輸、雙方出界為平手。
- 勝利姿勢：角色在 `ResolveMatchOutcome()` 與攻擊收尾時，若對手 KnockedOut 即進 Victory。
- `AFightingGameMode::GetActiveChallenge()`（`match-modes`）在 InitGame 決定、整個 World 不變。

## 3. 實作設計

| 檔案 | 內容 |
|---|---|
| `FightingGameMode.h/.cpp` | `IsTimedHpBattle()`；靜態純函式 `ApplyChallengeToRoundResult(Result, Challenge)`：限時血量戰把 RingOut／DoubleRingOut 改為 Winner=None、bDraw=true，原因與成因保留；`SubmitResolvedRound` 先算一般結果再套用 |
| `FightingHealthComponent.h/.cpp` | `BeginChallengeRefill()` 標記待回滿（HP 先留在 0）；`TickChallengeRefill()` 以固定速率補滿並發布 `OnHealthChanged`；回合重設清除。Log `Challenge refill pending`／`Challenge refill` |
| `FightingCharacter.cpp` | 1. `ApplyDamage` 後 HP ≤ 0 且 `IsTimedHpBattle()` → 標記待回滿、以「存活」評估命中結果（照 Hitstun 硬直）；`UpdateChallengeRefill()` 只在回合進行中且可行動時推進回血（修訂：使用者驗收時回報「硬直中血已回滿」，改為參考格鬥遊戲訓練模式「連段結束才回血」，`ChallengeRefillSeconds` 預設 1 秒）<br>2. 本回合已定案平手時，`ResolveMatchOutcome()` 與攻擊收尾都不進 Victory（一般模式的平手雙方已倒地，行為不變） |
| `Tests/FightingRoundTests.cpp` | 新增 `TndaFighter.Fighting.Round.ChallengeRules` |
| `Docs/Match.md`、`Docs/Combat.md` | 規則表與回滿說明 |

## 4. 手動驗證清單（從 entry → 挑戰關卡 → 挑戰3）

| 編號 | 確認目標 | 操作 | 預期 |
|---|---|---|---|
| V01 | 建置 | VS 建置 | 成功 |
| V02 | 自動測試 | Session Frontend → Automation 執行 `ChallengeRules` | 綠燈 |
| V03 | HP 歸零回滿 | `tnda.Debug.CPUAI off` 後把 CPU 打到 HP 0 | 血條停在 0、無 KO；受擊動作結束站穩後約 1 秒補滿，倒數繼續；連段中持續被打時維持 0；Log `Challenge refill pending` → `Challenge refill` |
| V04 | 時間到 | 打到時間到 | HP 多者勝一回合；Log `reason=…TimeOver` |
| V05 | 出界平手 | 把 CPU 推出場 | DRAW、比分不變、無勝利姿勢、回合重打；Log `draw=1 reason=…RingOut` |
| V06 | 兩勝 | 同一方拿兩勝 | 整場結束出現終局選單 |
| V07 | 再來一局 | 終局〈再來一局〉 | 仍是挑戰規則（HP 歸零回滿） |
| V08 | 不殘留 | 回主選單 → 單人、雙人 | HP 歸零 KO、出界方輸 |
| 還原 | — | 測完 | `tnda.Debug.CPUAI on` |

## 5. 工單

| 編號 | 範圍 | 驗證 |
|---|---|---|
| T01 | 全部 | V01～V08 |

## 6. 未決事項

無
