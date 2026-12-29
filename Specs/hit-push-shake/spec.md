# SPEC｜命中推拉與鏡頭震動（hit-push-shake）
依據：plan.md（使用者決定：一般命中都推、命中與格擋都震、振幅 4 cm）

## 1. 目標與範圍

- 目前：命中只扣血與進硬直，受擊者位置不變（只有既有的攻擊位移接觸協調）；鏡頭沒有震動通道。
- 完成後：一般命中依 Damage 表 `HitPushX` 在 0.15 秒內平滑推遠／拉近受擊者；一般命中與格擋都讓鏡頭左右震動 0.15 秒。
- 不包含：Command 表、CameraShot 構圖、硬直時間、勝負規則、Niagara／音效回饋。

## 2. 移植來源

使用者 Week 08 作業（TndaFighterProject-week-08）已驗收的實作：`TryParseHitPushX`、`InitHitPush／TickHitPush／EndHitPush`、`FFightingCameraShake`、`CameraShakeEventSerial` 與 Director 的 `UpdateShake`。差異只在觸發條件與振幅（第 3 節）。

## 3. 實作設計

| 檔案 | 內容 |
|---|---|
| `_DataTable/DamageTable.csv` | 表頭改為 `ID,Title,Damage,Hitstun,Blockstun,HitPushX`；1 輕擊 -30、2 右腳踢頭 20、3 第二攻擊 -30 |
| `DataTable/TndaDamageData.h` | `FTndaDamageRow::HitPushX`、`FTndaDamage::HitPushX`（float，cm） |
| `DataTable/TndaDamageReader.cpp` | 六欄契約；`TryParseHitPushX` 嚴格解析（正負號、數字、最多一個小數點，擋科學記號／nan／inf／尾隨文字），錯誤 `Field=HitPushX`；非 Editor 也檢查有限數值 |
| `Content/DataTable/DT_Damage`（unreal-mcp） | 依 CSV 重新匯入、儲存，讀回確認 HitPushX = -30 / 20 / -30 |
| `Fighting/FightingCharacter.h/.cpp` | • `InitHitPush(Distance, AttackerLocation)`／`TickHitPush(dt)`／`EndHitPush()`（Week 08 原樣：沿水平連線、線性 0.15 秒、Sweep 受阻即停、新命中取代舊推拉）。<br>• `TryApplyHit` 一般命中分支（扣血之後）呼叫 `Target->InitHitPush(Damage.HitPushX, 攻擊者位置)`，扣 0 也推；受擊者正在離地軌跡（越頂）時不推。<br>• `CameraShakeEventSerial` 與 `GetCameraShakeEventSerial()`：一般命中與格擋分支各遞增一次（揮空、重複接觸不遞增）。<br>• Tick 推進推拉；`ResetRoundCombat()`、EndPlay 呼叫 `EndHitPush()`。<br>• Log：Hit 行追加 `push=`。 |
| `Fighting/Camera/FightingCameraShake.h/.cpp`（新增） | Week 08 原樣，振幅改 4 cm（`Duration 0.15`、`Frequency 20`）；公式 `A × (1 − t/T) × sin(2πft)`，只沿相機右方向 |
| `Fighting/Camera/FightingCameraTypes.h` | `FFightingCameraFrameInput` 加 `PlayerShakeSerial`／`CpuShakeSerial` |
| `Fighting/Camera/FightingCameraDirector.cpp` | 持有 `FFightingCameraShake`；Initialize 記錄初始序號並 End；Update 比對序號 Init 或 Tick；構圖混合後、SanitizePose 前把偏移加到 FocusLocation |
| `Fighting/FightingCameraActor.cpp` | 每幀填入雙方序號 |
| 測試 | `DataTable/Tests/TndaDamageTests.cpp`、`TndaReimportValidationTests.cpp` 的 Damage CSV 範例補第 6 欄，並加 HitPushX 合法值／非法值（`1e3`、`abc`、空白、`--5`）測試；新增 `Fighting/Tests/FightingCameraShakeTests.cpp`（未啟用為 0、Init 後首幀為 0、振幅不超過 4 cm、到時長自動結束、新 Init 從頭開始） |
| 文件 | `DataTable/README.md`（Damage 表第 6 欄）、`Fighting/Docs/Combat.md`（命中推拉）、`Fighting/Docs/Camera.md`（震動通道，取代「目前沒有 Shake 通道」的說明） |

## 4. 手動驗證清單（單人，`tnda.Debug.CPUAI off`）

| 編號 | 確認目標 | 操作 | 預期 |
|---|---|---|---|
| V01 | 建置／測試 | VS 建置；Automation 跑 `TndaFighter.DataTable`、`TndaFighter.Fighting.Camera`、`CommandLink`（stage1） | 全綠 |
| V02 | 推遠 | 輕擊（U）命中 CPU | CPU 平順後退約 30 cm，Log `Hit … push=-30` |
| V03 | 拉近 | 右腳踢頭（6+U）命中 | CPU 被拉近約 20 cm |
| V04 | 擋住即停 | CPU 貼牆時輕擊 | 不穿牆、停在牆邊 |
| V05 | 鏡頭震動 | 命中與讓 CPU 防禦（`tnda.Debug.CPUAI on` 後被擋） | 命中與格擋時鏡頭都短暫左右晃動後回到原構圖；揮空不晃 |
| V06 | 連段 | X 三段、越頂接踢擊 | 照常可接、可命中 |
| V07 | 挑戰 2 | 鐵壁中輕擊 CPU | CPU 不扣血但被推退 |
| V08 | 回歸 | 雙人、挑戰 1、挑戰 3 各打一場 | 無異常；挑戰 3 計分照常 |

還原：結束後 `tnda.Debug.CPUAI on`。

## 5. 工單

| 編號 | 範圍 | 驗證 |
|---|---|---|
| T01 | 全部 | V01～V08 |

## 6. 未決事項

無
