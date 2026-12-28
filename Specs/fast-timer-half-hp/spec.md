# SPEC｜挑戰 1「倒數加倍・半血開局」（fast-timer-half-hp）
依據：plan.md

## 1. 目標與範圍

- 目前：挑戰 1 進場只有 Log `challenge=FastTimerHalfHp`，時限 60 秒、雙方滿血。
- 完成後：時限 30 秒、1P 每回合以 CPU 上限一半的 HP 開始。
- 不包含：TimeDilation、HUD 版面、資產修改。

## 2. 現況

- 時限：`AFightingGameMode` 在 `GetHUDState()`（開場顯示）與開戰設定 `FightDeadline` 兩處直接讀 Class Defaults 的 `RoundDurationSeconds`（60）。
- 生命值：`AFightingCharacter::ResetRoundCombat()` 呼叫 `Health->ResetToMaxHealth()`；第一回合在 GameMode 開場（`bRoundInitialized = true`）時雙方已由 BeginPlay 補滿；之後每回合由 `ResetRound()` 依序重設雙方。
- 血條顯示以 `OnHealthChanged(Current, Max)` 計算比例。

## 3. 實作設計

| 檔案 | 內容 |
|---|---|
| `FightingGameMode.h/.cpp` | `GetEffectiveRoundDuration()`：挑戰 1 回傳 Class Defaults × 0.5，其他回傳原值；兩處取值改用它。`ApplyChallengeStartingHealth()`：挑戰 1 時把 1P HP 設為 `max(1, CPU MaxHealth / 2)`（不超過 1P 上限）並記 Log；在第一回合初始化完成後與 `ResetRound()` 重設雙方之後呼叫 |
| `FightingHealthComponent.h/.cpp` | `SetStartingHealth(int32)`：把目前 HP 設為指定值（夾在 1～MaxHealth），發布 `OnHealthChanged`；不清預約、不改上限 |
| `Docs/Match.md` | 挑戰 1 規則 |

## 4. 手動驗證清單（從 entry → 挑戰關卡 → 挑戰1）

| 編號 | 確認目標 | 操作 | 預期 |
|---|---|---|---|
| V01 | 建置 | VS 建置 | 成功 |
| V02 | 開場 | 進場到 READY | HUD 顯示 30″00；1P 血條一半、CPU 滿；Log `Challenge applied: mode=FastTimerHalfHp duration=30 playerHp=50/100 cpuMax=100` |
| V03 | 倒數與速度 | 開打後觀察 | 30 秒內歸零；角色動作速度與單人相同 |
| V04 | 下一回合 | 打完一回合 | 新回合仍為 30 秒、1P 一半 |
| V05 | 結算 | 時間到／KO／出界 | 照一般規則判定 |
| V06 | 再來一局 | 終局〈再來一局〉 | 仍為 30 秒、1P 一半 |
| V07 | 不殘留 | 回主選單 → 單人 | 60 秒、雙方滿血；Log 無 `Challenge applied` |

## 5. 工單

| 編號 | 範圍 | 驗證 |
|---|---|---|
| T01 | 全部 | V01～V07 |

## 6. 未決事項

無
