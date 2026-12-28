# SPEC｜收招轉向與出招面對對手（face-opponent）
依據：plan.md

## 1. 目標與範圍

- 目前：攻擊期間面向凍結；只有越頂交接下一招時瞬轉朝向對手；收招後在一般地面狀態依插值慢慢轉向。
- 完成後：每次起招瞬轉面向對手；`FaceOpponentOnEnd=TRUE` 的招式自然收招時瞬轉面向對手。
- 不包含：轉向插值速度調整、CPU AI 行為、Montage 修改。

## 2. 現況

- `CommandTable.csv` 12 欄，由 `TndaCommandValidation::ValidateSource` 嚴格檢查欄名與欄數；`FTndaCommandRow`（匯入列）→ `TndaCommandReader` 轉為 `FTndaCommand`（執行期資料）；`Opener` 以字串保存原文再嚴格解析。
- 7 個自動測試檔內建 12 欄 CSV 範例（DataTable／Fighting Tests）。
- 角色：`StartAttack` 開始播放；`ConsumeCommandBuffer` 在越頂交接時以 `TryGetCurrentOpponentDirection` 瞬轉；`FinishAttack` 先 `ReleaseAttackPlayback`（清除 `CurrentAttack`）再回待機。
- DataTable 資產以 unreal-mcp 依 CSV 重新匯入（`.uasset`）。

## 3. 實作設計

| 檔案 | 內容 |
|---|---|
| `DataTable/TndaCommandData.h/.cpp` | `FTndaCommandRow::FaceOpponentOnEnd`（FString 原文）、`FTndaCommand::bFaceOpponentOnEnd`；`ParseFaceOpponentOnEnd()`：空白／FALSE→false、TRUE→true、其他失敗 |
| `DataTable/TndaCommandReader.cpp` | 解析新欄，失敗時整表拒絕並回報 `Field=FaceOpponentOnEnd` |
| `DataTable/TndaCommandValidation.cpp` | 欄位清單加入第 13 欄 |
| `_DataTable/CommandTable.csv` | 加欄；ID 2、6 為 TRUE |
| CommandTable DataTable 資產 | 建置後以 unreal-mcp 重新匯入並存檔，讀回確認 |
| `Fighting/FightingCharacter.h/.cpp` | 起招成功時保存 `bFaceOpponentOnEndThisAttack` 並瞬轉面向對手；`FinishAttack` 自然收招（非強制、非取消、未被受擊打斷）時，在清除前依保存值瞬轉；移除越頂交接特例（併入起招瞬轉） |
| 7 個測試檔 | CSV 範例表頭與各列補第 13 欄（空白），維持原測試意圖 |
| `DataTable/README.md`、`Fighting/Docs/Character.md` 或 `Combat.md` | 欄位與轉向規則 |

## 4. 手動驗證清單

| 編號 | 確認目標 | 操作 | 預期 |
|---|---|---|---|
| V01 | 建置與匯入 | VS 建置 → 開 Editor → 重新匯入 CommandTable | 成功，無驗證錯誤 |
| V02 | 自動測試 | Automation 執行 `TndaFighter` 全部 | 綠燈 |
| V03 | 收招轉向（開） | `tnda.Debug.CPUAI off`；與 CPU 錯位後出右腳踢頭（6＋X）、越頂（6＋Y）跳到 CPU 背後 | 收招當下瞬間面向 CPU |
| V04 | 收招轉向（關） | 同樣錯位後出基本攻擊（X） | 收招時不瞬轉，之後慢慢轉向 |
| V05 | 不觸發 | 出踢擊時被 CPU 打斷 | 不瞬轉 |
| V06 | 出招面對 | 越頂落地背對 CPU 時立刻按 X；或兩人錯位時出招 | 起招第一幀即面向 CPU |
| V07 | 欄位錯誤 | （由自動測試涵蓋）填入 `yes` | 整表拒絕並指出 `FaceOpponentOnEnd` |
| V08 | 回歸 | 單人、雙人、挑戰各打一場 | 連段、越頂、命中正常 |

## 5. 工單

| 編號 | 範圍 | 驗證 |
|---|---|---|
| T01 | 全部（先 C++＋CSV＋測試，建置後再匯入資產） | V01～V08 |

## 6. 未決事項

無
