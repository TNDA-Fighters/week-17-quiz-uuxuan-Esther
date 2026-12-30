# SPEC｜HealthBar 受擊震動與低血量警示（healthbar-feedback）
依據：plan.md

## 1. 目標與範圍

- 目前：`UFightingBattleHUD::ShowHealth(bPlayer, Current, Max, bImmediate)` 更新即時層 Percent；下降時延遲層等待後追上；`bImmediate`（開場、回合重設、挑戰 1 半血同步）與上升直接同步。即時層填色是 `FillColorAndOpacity`（青綠 0.08, 0.7, 0.5），`FillImage` 沒有指定材質。
- 完成後：非立即的下降且結果 > 15% → 該方兩層血條震動；結果 ≤ 15% → 即時層改用 `M_HealthBarCritical`；回到 15% 以上恢復。
- 不包含：延遲層的顏色與追趕規則、HUD 其他元件、BGM。

## 2. 實作設計

| 檔案 | 內容 |
|---|---|
| `Fighting/FightingBattleHUD.h/.cpp` | • Class Defaults（`EditDefaultsOnly`，Category "Fighting UI\|Health Feedback"）：`HealthShakeSeconds` 0.25、`HealthShakeAmplitude` 8 px、`HealthShakeFrequency` 30 Hz、`LowHealthRatio` 0.15、`LowHealthFillMaterial`（UMaterialInterface）。<br>• 純函式：`ShouldShakeHealthBar(bDecrease, Percent, Ratio)` = 下降且 Percent > Ratio；`IsLowHealth(Percent, Ratio)` = Percent ≤ Ratio；`EvaluateHealthShakeOffset(Elapsed, Duration, Amplitude, Frequency)` = A × (1 − t/T) × sin(2πft)，t ≥ T 為 0。<br>• `FHealthBarAnimationState` 加 `ShakeElapsed`（< 0 表示未震動）與 `bLowHealth`。<br>• `ShowHealth`：先記錄是否為「已初始化、非立即、Percent 低於上次目標」的下降；符合 `ShouldShakeHealthBar` 就 `ShakeElapsed = 0`；每次都以 `IsLowHealth` 更新警示（含立即同步），進入警示時停止震動。<br>• `ApplyLowHealthStyle(Bar, bLow)`：第一次進入時保存原 `WidgetStyle` 與 `FillColorAndOpacity`；警示時 `FillImage` 資源換成材質、填色改白色（不再染色）；解除時還原保存值。材質未指定時只把填色改成紅色作為備援。<br>• `NativeTick`：以 World 時間（暫停時為 0）推進震動，兩層血條同時 `SetRenderTranslation(X 偏移, 0)`，到時長歸零並停止。 |
| `/Game/Fighting/UI/M_HealthBarCritical`（unreal-mcp） | Material Domain = User Interface、Blend Mode = Opaque；Final Color = Lerp(暗紅 (0.35, 0.02, 0.02), 亮紅 (1, 0.1, 0.05), 0.5 + 0.5 × sin(Time × 2π × 1.5))；建立後編譯、儲存、讀回節點與連線 |
| `WBP_BattleHUD`（unreal-mcp） | Class Defaults 的 `LowHealthFillMaterial` 指向上述材質；編譯、儲存、讀回（須在 C++ 建置後執行） |
| `Fighting/Tests/FightingHUDTests.cpp` | `TndaFighter.Fighting.HUD.HealthFeedback`：50%／16% 下降會震、15%／5% 下降不震、上升或非下降不震；15% 與 0% 為警示、16% 不是；震動偏移在 t=0 與 t≥T 為 0、四分之一週期接近振幅、絕對值不超過振幅 |
| `Fighting/Docs/HUD.md` | 血條回饋說明 |

## 3. 手動驗證清單（stage1，單人 `tnda.Debug.CPUAI off`）

| 編號 | 確認目標 | 操作 | 預期 |
|---|---|---|---|
| V01 | 建置／測試 | VS 建置；Automation 跑 `TndaFighter.Fighting.HUD` | 全綠 |
| V02 | CPU 血條震動 | 打中 CPU 一次 | CPU 兩層血條左右晃約 0.25 秒回原位 |
| V03 | 1P 血條震動 | `tnda.Debug.CPUAI on` 讓 CPU 打中 1P | 1P 血條震動 |
| V04 | 低血量警示 | 把 CPU 打到 ≤ 15 HP | CPU 即時層變紅色脈動閃爍；之後再被打不震動 |
| V05 | 恢復 | 進下一回合；挑戰 3 讓 HP 歸零後回血超過 15% | 恢復青綠色 |
| V06 | 不誤觸 | 回合開始、挑戰 1 半血開局 | 不震動、不警示（50% 不到門檻） |
| V07 | 回歸 | 雙人模式、挑戰 2 | 2P 血條照常；挑戰 2 CPU 不扣血所以不震動 |

還原：最後 `tnda.Debug.CPUAI on`。

## 4. 工單

| 編號 | 範圍 | 驗證 |
|---|---|---|
| T01 | 全部（C++、材質、WBP、測試、文件） | V01～V07 |

## 5. 未決事項

無
