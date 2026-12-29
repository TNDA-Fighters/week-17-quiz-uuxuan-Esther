# SPEC｜越頂預判落點（landing-prediction）
依據：plan.md

## 1. 目標與範圍

- 目前：離地推進的水平位置＝起跳點＋面向 × 弧線水平距離（素材快照）；落地若與對手重疊，`LandAirborneArc()` 以 `ResolveAirborneLandingTargets` 瞬移分開。
- 完成後：推進時以縮放後的水平距離前進，落點本身不與對手重疊；瞬移只作保險。
- 不包含：弧線高度、時間、Montage 與 Notify 參數；牆的處理；CPU 選招。

## 2. 現況

- `UpdateAirborneArc()` 4a：`Desired = AirborneTakeoff + AirborneDirection * AttackTiming.AirborneArcAt(Alpha).X`，水平掃掠撞牆即停。
- `AttackTiming.AirborneArcAt(1).X` 為本招完整水平距離。
- 碰撞距離＝雙方 Capsule 半徑和；離地期間本角色 Pawn 回應為 Ignore。

## 3. 實作設計

| 檔案 | 內容 |
|---|---|
| `FightingCharacter.h/.cpp` | 靜態純函式 `ResolveAirborneLandingScale(FinalDistance, OpponentAlong, OpponentLateral, ContactDistance, MinScale, MaxScale)`：<br>• `FinalDistance ≤ 0` 或 `|OpponentLateral| ≥ ContactDistance` → 1<br>• `Clearance = sqrt(Contact² − Lateral²)`；`|FinalDistance − OpponentAlong| ≥ Clearance` → 1<br>• 預定落點 ≥ 對手投影 → 目標 `OpponentAlong + Clearance`；否則 `OpponentAlong − Clearance`（≤ 0 時改取越過側）<br>• 回傳 `clamp(目標 / FinalDistance, MinScale, MaxScale)`<br>`UpdateAirborneArc()` 4a 以對手目前位置換算 Along／Lateral，水平距離乘上縮放；縮放改變時記 Verbose Log，落地記 `AirborneArc landed … scale=…` |
| `Fighting/Tests/FightingAirborneLandingTests.cpp`（新增，首行版權） | `TndaFighter.Fighting.Airborne.LandingPrediction`：不重疊不調整、越過側延伸、未越過側縮短、橫向已錯開不調整、上下限、距離為 0 |
| `Fighting/Docs/Combat.md` | 預判落點說明 |

常數：`MinScale = 0.5`、`MaxScale = 1.6`（`FightingCharacter.cpp` 匿名命名空間）。

## 4. 手動驗證清單（單人，`tnda.Debug.CPUAI off`）

| 編號 | 確認目標 | 操作 | 預期 |
|---|---|---|---|
| V01 | 建置／測試 | VS 建置；Automation 執行 `Airborne.LandingPrediction` 與 `CommandLink.*`（stage1） | 綠燈 |
| V02 | 越過落地 | 貼近 CPU 出越頂 | 從頭上越過，落地緊貼 CPU 另一側，沒有卡頓與跳開 |
| V03 | 中距離 | 隔一小段距離出越頂 | 仍越過，落點不重疊 |
| V04 | 遠距離 | 距離很遠出越頂 | 照原本距離落地（不被拉向 CPU） |
| V05 | 越頂接招 | 越頂後接踢擊（Link 2） | 照常可接 |
| V06 | 牆邊 | CPU 背後貼牆時越頂 | 被牆擋住時照原規則處理，不穿牆 |
| V07 | 挑戰 2 | 拆牆後越頂到擂台外 | 照常判出界 |

## 5. 工單

| 編號 | 範圍 | 驗證 |
|---|---|---|
| T01 | 全部 | V01～V07 |

## 6. 未決事項

無
