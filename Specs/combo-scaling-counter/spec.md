# SPEC｜連段傷害遞減與破招獎勵（combo-scaling-counter）
依據：plan.md

## 1. 目標與範圍

- 目前：每擊照 Damage 表全額扣血、照表硬直；命中分類只有 Debug 面板的標籤，沒有加成。
- 完成後：連段遞減、破招傷害與硬直加成、`ComboDamage` Log；一般遊玩時破招、截擊、確反都在受擊角色頭頂顯示分類標籤約 1 秒（文字與顏色同 Debug 標籤：破招橘、截擊青、確反紅）。
- 不包含：命中分類規則本身（Week 11 原樣）、FrameScenario 情境、截擊／確反的加成。

## 2. 移植來源

使用者 Week 12 作業（TndaFighterProject-week-12）已驗收的實作：`UFightingComboSettings`、`ReceivedComboHitCount`、純函式 `ResolveComboHitCount`／`ShouldEndCombo`／`ResolveComboScale`／`ResolveScaledDamage`／`ResolveCounterHitDamageMultiplier`／`ResolveHitstunFrames`、`ComboRule` 測試、`DefaultGame.ini` 設計值。

## 3. 實作設計

| 檔案 | 內容 |
|---|---|
| `Fighting/FightingComboSettings.h/.cpp`（新增） | Week 12 原樣：`UDeveloperSettings`，Project Settings > Game > Tnda Combo Tuning；C++ 中性值，`Get()` 每次讀 CDO |
| `Config/DefaultGame.ini` | `[/Script/TndaFighter.FightingComboSettings]` Step 0.1、Floor 0.3、Round、CounterHit ×1.2、+4 幀 |
| `Fighting/FightingCharacter.h/.cpp` | • `ReceivedComboHitCount` 與六個純函式（Week 12 原樣）。<br>• `RecordExchangeHit` 改為回傳本次分類（原本 void），供破招加成使用；既有寫入頭頂資料與 Log 不變。<br>• `SetCombatState` 離開 Hitstun 時歸零並記 `Combo end`；`ResetRoundCombat` 歸零。<br>• `TryApplyHit` 一般命中：先算連段擊數 → 倍率 × 破招倍率 → 一次小數處理得 `ScaledDamage` 與 `HitstunFrames` → 交給既有挑戰規則 `ResolveChallengeDamage(Target, ScaledDamage)` → 扣血；推拉照 HitPushX；挑戰 3 計分用挑戰規則後的值（等於 ScaledDamage）；硬直用 `HitstunFrames`。<br>• 記 `ComboDamage` Log（Week 12 格式）；Hit Log 的 hitstun 改記實際排入值。 |
| `Fighting/FightingBattleHUD.h/.cpp` | `BindWidgetOptional` 的 `PlayerHitClassText`／`CpuHitClassText`；`NativeTick` 依擁有者 Pawn 與其對手讀 `LastReceivedHitClassification`，分類不為 None 且 1 秒內時，依分類設定文字與顏色（「破招 COUNTER HIT」橘、「截擊 INTERRUPT」青、「確反 PUNISH COUNTER」紅，與 Debug 標籤相同），投影到受擊者頭頂上方（比 Debug 標籤再高 30 cm，兩者同時開也不重疊）並顯示，否則 Collapsed；投影失敗（在鏡頭後方）也收起。 |
| `WBP_BattleHUD`（unreal-mcp） | 新增兩個 TextBlock（Root CanvasPanel 子元件，錨點左上、對齊 (0.5, 1)、自動尺寸，字級 22、黑色陰影、預設 Collapsed；文字與顏色由 C++ 依分類設定）；編譯、儲存、讀回 |
| `Fighting/Tests/FightingComboRuleTests.cpp`（新增） | Week 12 的 `ComboRule` 純規則測試移植（計數、結束條件、倍率與下限、小數處理與至少扣 1、破招倍率與硬直、設定可讀） |
| 文件 | `Fighting/Docs/Combat.md`（連段遞減與破招獎勵、命中分類頭頂標籤）、`Fighting/README.md`（設定位置） |

## 4. 手動驗證清單（單人，`tnda.Debug.CPUAI off`）

| 編號 | 確認目標 | 操作 | 預期 |
|---|---|---|---|
| V01 | 建置／測試 | VS 建置；Automation 跑 `TndaFighter.Fighting.Combat`（含 ComboRule）與 `CommandLink`（stage1） | 全綠 |
| V02 | 遞減 | 對不防禦的 CPU 打 X 三段 | `ComboDamage` 倍率 1.00／0.90／0.80、扣 10／18／8（20×0.9=18、10×0.8=8） |
| V03 | 重設 | 連段結束後再打一下；被擋、揮空 | `Combo end … hits=3`，下一擊 `combo_hit=1`；被擋、揮空無 `ComboDamage` |
| V04 | 破招 | `tnda.Debug.CPUAI on`，在 CPU 出招途中用 X 打斷 | `class=CounterHit`、扣 12、硬直 33；**CPU 頭頂出現「破招 COUNTER HIT」約 1 秒**（不開 Debug 面板也看得到） |
| V05 | 參數外調 | PIE 中改 Project Settings > Tnda Combo Tuning 的 Step 為 0.3 再打三段，之後改回 | 第 2、3 擊扣 14、4；改回後 GitHub Desktop 看 `DefaultGame.ini` 無變更 |
| V04b | 截擊／確反標籤 | 擋下 CPU 的攻擊後立刻反打（確反），或 CPU 打完你後在它下一招出招時打中（截擊） | 頭頂分別出現「確反 PUNISH COUNTER」（紅）、「截擊 INTERRUPT」（青）；`counter_bonus=1.00`、扣血與硬直不加成 |
| V06 | 挑戰 | 挑戰 2 打 CPU；挑戰 3 打三段 | 挑戰 2 CPU 不扣血；挑戰 3 DAMAGE 依序 +10、+18、+8 |
| V07 | 回歸 | 雙人模式 2P 被破招、推拉、越頂接踢擊 | 頭頂標籤顯示在被打中的一方；推拉與連段照常 |

還原：V05 改回原值；最後 `tnda.Debug.CPUAI on`。

## 5. 工單

| 編號 | 範圍 | 驗證 |
|---|---|---|
| T01 | 全部（C++、ini、WBP_BattleHUD、測試、文件） | V01～V07 |

## 6. 未決事項

無
