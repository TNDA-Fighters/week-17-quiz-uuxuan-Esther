# DataTable

Week 17 起，GameInstance 初始化只保存 `TableId → DataTable` 軟路徑，不同步載入 Command／Damage 或招式動畫。正式開始對戰時，`UTndaGameFlowSubsystem` 在 loading 先非同步載入兩表、stage1 與必要 Montage，再依序呼叫 `FindPreparedTable("Damage")`、`FindPreparedTable("Command")` 建立及驗證 Reader；直接 stage1 PIE 使用同一準備入口。返回選單或準備失敗時呼叫 `ReleasePreparedTables()` 解除原表通知並清空 Reader／表格快取，登記仍保留供下次請求。個別讀表入口仍可在首次呼叫時同步準備；不要在主選單主動呼叫戰鬥表格。Editor Reimport 即時驗證與失效後重建規則維持原樣。

Week 06 建立共用表格生命週期、Command 整理與 Editor 驗證、正式 CSV／DataTable、三份展示 Montage 及玩家／CPU 共用選招。完整設計與四批實作清單見 [Week 06 規格](../../../.scratch/week-06-command-data/spec.md)，集中管理的理由見 [ADR-0001](../../../docs/adr/0001-game-instance-datatable-management.md)。

Week 07 加入獨立的 Damage 表、Command 的 `Damage`／`Hitbox`／`Hurtboxes` 三欄，以及 Editor 的 Command→Damage 跨表檢查；扣血量在命中當下查表（[ADR-0002](../../../docs/adr/0002-damage-resolved-at-hit-time.md)），判定部位放在 Command 資料而非 Notify（[ADR-0003](../../../docs/adr/0003-hit-parts-in-command-data-not-notify.md)）。設計與驗收計畫見 [Week 07 規格](../../../.scratch/week-07-hitbox-damage/spec.md)。

## 現有 C++ 介面

- `UTndaDataTableSettings::Tables`：Project Settings > Game > Tnda Data Tables，以 `TableId` 登記 DataTable 軟參照，保存於 `DefaultGame.ini`；正式登記為 `Command → /Game/DataTable/DT_Command` 與 `Damage → /Game/DataTable/DT_Damage`。
- `UTndaDataTableSubsystem::FindPreparedTable(TableId)`：首次／失效後準備整表，回傳唯讀 Reader；未登記、準備失敗或 GameInstance 已結束時回傳 `nullptr`。失敗狀態持續到下一次表格變更通知，不回退舊資料。
- `UTndaDataTableReader::TryGetRowCopy()`：輸出獨立 `FInstancedStruct` 副本。Reader 本身及其 Row 內的 UObject 由 `UPROPERTY` 追蹤；呼叫者若長期保存含 UObject 的副本，也必須使用可追蹤欄位。
- 每個已載入 DataTable 資產只有一個原表委派；多個 TableId 指向同一資產時一起失效。通知只 `Reset()`；各 TableId 下一次查找才 `Prepare()`。專用 Reader 覆寫這兩個入口，將領域整理／Editor 驗證留在自身類別。
- `DataTables Prepare` Log 的 `GI`、`TableId`、`Pass` 可核對整表處理次數。`Deinitialize()` 解除原委派、清空所有快取並拒絕後續查找。

- `UTndaCommandReader::Prepare()`：複製所有 Row、整理 Keys 與數值 ID，解析 Montage 並以 `UPROPERTY` 保存 `FTndaCommand` 副本；Editor 另檢查正式來源與所有 Montage。任何錯誤都不發佈快取。
- `UTndaCommandReader::TrySelectCommand(GameInstance, Attack, Directions, OutCommand)`：角色只提供 X／Y 與方向集合，回傳已排序候選的獨立副本；找不到或表格失敗時清空結果並回傳 false。副本另含 `DamageId`、`Hitbox` 與 `Hurtboxes`，不含扣血量。
- `UTndaCommandReader::GetCommandCandidates(GameInstance, OutCandidates, Link)`：逐列以已解析 Attack 與最小方向集合送進同一 selector，只留下選回自身 ID 的列。每個唯一 ID 恰有一個候選位置；高 Priority 或同條件較小 ID 遮住的列不會繞過仲裁。省略 Link 或傳 nullptr 表示一般起手；提供集合時先限制合法 ID，空集合沒有後續，集合外高優先度不能攔截。每次取當前 Reader，失敗清空輸出，不保留跨 Reimport 的 Row 指標。
- `UTndaCommandReader::TrySelectLinkedCommand(GameInstance, Attack, Directions, Link, OutCommand)`：先限定 Link 候選，再套用一般選招排序；空集合不退回全表。Link 與其他欄位一起保存在 `FTndaCommand` 獨立副本，Reimport 後不改寫本招集合，下一招則重新查當前表格。
- `UTndaDamageReader::Prepare()`：複製所有 Row、以數值 ID 建立索引並要求 `Damage`、`Hitstun`、`Blockstun` 都 `≥ 0`、`HitPushX` 為有限數值；Editor 另檢查正式 CSV 的 `ID,Title,Damage,Hitstun,Blockstun,HitPushX` 六欄原文。
- `UTndaDamageReader::TryGetDamage(GameInstance, DamageId, OutDamage)`：命中當下的查表入口，每次經 `FindPreparedTable("Damage")` 取當前值並輸出獨立 `FTndaDamage` 副本；表格失效後下一次呼叫才重建，找不到 ID 時清空輸出並回傳 false。
- Editor 跨表檢查：Command 或 Damage 每次準備完成且兩表皆 Ready 時，確認每招 `DamageId` 存在於 Damage 表；無傷害招式略過；缺失以 `Row=<Command ID> Field=Damage` 列錯、停止 PIE，並將 Command 標為 Failed（Damage 表仍可查詢）。非 Editor 不執行跨表檢查。
- `TndaCommandData::HitboxNames()`／`HurtboxNames()`：三個 Hitbox 與四個 Hurtbox 骨骼名的唯一來源，同時是 CSV token 與角色元件識別；`ParseHitbox()`／`ParseHurtboxes()` 供 Reader 與測試共用。

Week 17 對戰準備的 LoadingMontages 階段若 Reader 或跨表驗證失敗，`ReportErrors` 保留 TableId、完整資產來源及欄位原因，交 GameFlow 共用 SystemMessageBox，確認後正常退出；不先顯示舊 Editor 對話框或立即停止 PIE。準備以外的查表／Reimport 錯誤仍沿用既有處理。

## 責任與位置

GameInstanceSubsystem 提供本專案現在與未來所有表格的讀取、整理、驗證與快取共用介面。每個 GameInstance 獨立管理，玩家／CPU 共用所屬實例；Project Settings 明確登記 TableId → DataTable 資產。

| 內容 | 專案根目錄下的位置 |
| --- | --- |
| 正式 CSV | _DataTable/CommandTable.csv、_DataTable/DamageTable.csv |
| 表格相關 Unreal 資產 | Content/DataTable/，Content Browser 為 /Game/DataTable/（DT_Command、DT_Damage） |
| 讀表／整理／驗證／快取 C++ | Source/TndaFighter/DataTable/ |

CommandTable.csv 固定十三欄：ID、Title、Keys、Montage、PlayRate、Priority、CameraShot、Damage、Hitbox、Hurtboxes、Link、Opener、FaceOpponentOnEnd。ID 為唯一整數，作為原生 Row Name；其餘十二欄進入 Command Row，Priority 預設 0，CameraShot 預設 `None`。Title 為 UI 名稱，Keys 使用 4、6、8、2、X、Y 語意符號，Montage 填短檔名。CameraShot 型別為原生 `ECombatCameraShot`，CSV 只接受英文 enumerator，目前是 `None` 與 `UpperBodyCloseUp`；`UMETA(DisplayName)` 的中文只供 Editor 顯示，不是 CSV 值。Damage 填 Damage 表的整數 ID，Hitbox 填 `hand_r`／`hand_l`／`foot_r` 之一，Hurtboxes 填 `head`／`pelvis`／`calf_l`／`calf_r` 的逗號清單（需引號）。Link 為合法後續招式 ID 的逗號清單，空整欄表示不能接招。Opener 是起手資格：空白或 `TRUE` 可從待機／防禦直接起手，`FALSE` 只能經其他招式的 Link 進入（連段步驟），其他文字（含小寫 `true`）整表拒絕。FaceOpponentOnEnd 是收招轉向（第十七週實作測驗，來源 Week 15 課前實作）：空白或 `FALSE` 為關閉（預設）、`TRUE` 為自然收招時瞬間轉向對手，其他文字以 `Field=FaceOpponentOnEnd` 整表拒絕；正式資料 ID 2「右腳踢頭」與 ID 6「越頂」為 `TRUE`。除 Link、Opener 與 FaceOpponentOnEnd 可空白外，每列都必須明填；唯一例外是無傷害招式（例如越頂，[ADR-0006](../../../docs/adr/0006-crossover-code-driven-trajectory-and-no-damage-command.md)）：Hitbox、Damage、Hurtboxes 三欄一起留空；Link 可填，但列的 Link 與 Montage 的三種 CommandLink Notify 必須同時有或同時無（[ADR-0009](../../../docs/adr/0009-crossover-link-gated-on-crossed.md)，否則以 `Field=Link` 報錯）。CSV 是正式來源，DataTable Editor 的臨時修改不會自動回寫 CSV。

DamageTable.csv 固定六欄：ID、Title、Damage、Hitstun、Blockstun、HitPushX。ID 規則與 Command 相同；Damage 為大於等於 0 的整數，0 代表命中但不扣血；Hitstun／Blockstun 為大於等於 0 的整數設計幀（每秒 60），分別是一般命中與防禦命中後受擊方的硬直長度，0 代表不硬直（[ADR-0005](../../../docs/adr/0005-centralized-combat-state.md)）。正式值（Hitstun／Blockstun）為輕擊 29／26、右腳踢頭 49／46、第二攻擊 32／28，Week 11 依被防禦幀優勢 X +3、Y −2、6X −10 與三段真連段調整；攻擊 Montage 放慢後一併重算（Week 11 初版為 20／17、18／18、20／16，Week 10 初值為 12／8、18／12、16／10）。Command 的 Damage 欄只保存 ID，扣血量與硬直都在命中當下由 Damage 表提供，因此 Reimport Damage 表後下一次命中就用新值；舊三欄、五欄 CSV 因表頭欄數不符會被擋下。

HitPushX（第十七週測驗 hit-push-shake，移植自 Week 08）是一般命中後沿雙方水平連線推動受擊者的距離（公分，可帶正負號與小數）：負值推遠、正值拉近、0 不推；原文只接受「一個正負號＋數字＋最多一個小數點」，科學記號、`nan`／`inf`、空白與尾隨文字都以 `Field=HitPushX` 擋下。正式值：輕擊 -30、右腳踢頭 20、第二攻擊 -30。推拉行為見 [Combat 的命中推拉](../Fighting/Docs/Combat.md#命中推拉與鏡頭震動第十七週測驗)。

使用原生 DataTable 匯入／Reimport，ImportKeyField 設為 ID，來源指向正式 CSV；不需要自訂匯入 handler。原始 ID 重複或數字轉換失敗可能在匯入時造成資料遺失，首次 Editor 讀表也要檢查正式 CSV 的格式與原始值；這不會自動套用尚未 Reimport 的來源內容。

來源驗證允許共享寫入，因此 LibreOffice Calc 保持 CSV 開啟時仍可啟動 PIE。檢查的是磁碟上已儲存的內容；試算表內未儲存的修改不會被讀取，修改完成後仍須儲存並 Reimport。來源遺失、被禁止讀取或內容非法時，仍會提示錯誤並停止 PIE。對登記表按 Reimport 時 Editor 會立即整表驗證（含 Command→Damage 跨表檢查），失敗當場彈出「資料驗證失敗 — Reimport」對話框並在 Output Log 以相同的 `DataTables TableId=` 格式列錯，不必等 PIE；PIE 執行中時，下一次查表仍照既有流程停止 PIE。

## 新增一張表的完整流程

以下以新增 `Example` 表為例，名稱與欄位僅供說明，專案目前沒有建立此表。完整流程為：**建立 CSV → 定義並編譯 Row 結構 → 匯入 DataTable 資產 → 登記 TableId → 接上程式讀取 → 驗證更新與打包**。

### 1. 建立 CSV 與欄位對照

在專案 `_DataTable/` 建立 UTF-8 的 `ExampleTable.csv`，例如：

```csv
ID,Title,Value
1,範例項目,10
```

採用本專案的 `ID` 作為匯入鍵時，每列 ID 必須唯一；匯入後成為 UE 的 Row Name。其餘欄名必須對應 Row 結構的屬性名稱與型別。新表自行定義所需欄位，不需要沿用 Command 的十二欄；Command 的整數 ID、Keys、Montage、CameraShot 與 Link 等驗證也不會自動套用到新表。

### 2. 定義 Row 結構並編譯

在 `Source/TndaFighter/DataTable/` 定義繼承 `FTableRowBase` 的 `FTndaExampleRow`，使用 `USTRUCT`、`GENERATED_BODY()` 與 `UPROPERTY` 宣告可匯入欄位；上例需要 `FString Title` 與 `int32 Value`。可參考 [TndaCommandData.h](TndaCommandData.h) 的宣告方式。`ID` 已作為 Row Name，不另宣告同名 Row 欄位。

新增反射結構後，先保存 Editor 內既有修改，再正常關閉 Editor、建置 Editor target 並重新開啟專案，讓匯入視窗可以選到新 Row Type。

### 3. 建立 DataTable 資產

在 Content Browser 的 `/Game/DataTable` 匯入 `ExampleTable.csv`，選擇 DataTable 與對應的 `TndaExampleRow`，資產命名為 `DT_Example`。開啟資產，把 **Import Key Field** 設為 `ID`，執行 UE 內建 **Reimport**，確認 Row Name、欄位值及 Asset Import Data 的來源路徑，再儲存資產。

CSV 是編輯來源；遊戲讀取的是匯入後的 DataTable 資產。只建立或儲存 CSV，不會讓遊戲直接讀到其內容。

### 4. 登記到共用管理

到 **Project Settings > Game > Tnda Data Tables > Tables** 新增 `Example → DT_Example`，確認登記保存到 `DefaultGame.ini`，重新啟動 PIE，讓新的 GameInstance 載入登記清單。三個名稱用途不同：`Example` 是程式查表的 TableId，`DT_Example` 是資產名稱，`1` 是查找單列的 Row Name。

### 5. 接上 Reader 與實際使用程式

一般表格登記後會使用 [UTndaDataTableReader](TndaDataTableReader.h)，準備全部 Row 的副本。遊戲程式從自己所屬的既有 GameInstance 取得 `UTndaDataTableSubsystem`，呼叫 `FindPreparedTable(TEXT("Example"))`；確認回傳值有效後，以 `TryGetRowCopy(TEXT("1"), OutRow)` 取得 `FInstancedStruct`，再按 `FTndaExampleRow` 型別讀取欄位。呼叫端必須處理查表或查列失敗。目前這些共用讀取方法是 C++ 介面，尚未提供 Blueprint Callable 節點。

若新表需要欄位合理性驗證、資產解析、排序或領域查詢，新增專用 Reader，覆寫 `Prepare()` 與 `Reset()`，並修改 [Subsystem 的 CreateReader()](TndaDataTableSubsystem.cpp)，讓 `Example` 建立該 Reader。目前 `Command` 建立 `UTndaCommandReader`、`Damage` 建立 `UTndaDamageReader`，其他 TableId 都使用通用 Reader；通用 Reader 不會代做各表的欄位驗證。Editor 的正式 CSV 來源檢查（可讀性、ImportKeyField、引號語法、表頭、每列欄數與 ID 唯一性）由 [TndaDataTableValidation](TndaDataTableValidation.h) 共用，各表只需提供自己的欄名與其餘欄位的檢查回呼。

每次需要取得最新資料時，都經過 `FindPreparedTable()`，使失效後的表格有機會重新準備；不要長期持有 Reader 並繞過此入口，也不要保存跨 Reimport 的原表 Row 裸指標。登記只完成資料供應，仍需要角色、UI 或其他使用端實際呼叫讀取介面，才會影響遊戲行為。

### 6. 驗證新增、修改與部署

- 首次啟動 PIE：確認新表成功載入，程式能以指定 TableId 與 Row Name 讀到預期欄位；不存在的列應取得失敗結果。
- 修改數值：**儲存 CSV → 在 DataTable Editor 按 Reimport → 程式下一次經共用入口讀取**。確認讀到新值；先前取得的獨立副本仍保留原值。停止 PIE 後儲存 DataTable 資產。僅儲存 CSV 或重啟 PIE，都不會替來源執行 Reimport。
- 修改結構：重新編譯 Row 結構、檢查資產使用的 Row Type，再 Reimport 並核對欄位。修改登記清單則要重新啟動 PIE。
- 打包驗證：目前 `/Game/DataTable` 已納入 `DirectoriesToAlwaysCook`，CSV 不需隨遊戲部署。若新表透過字串解析其他資產，還須確保那些資產被 cook，並在打包後驗證實際載入與使用。

## 匯入與課堂修改

1. 首次將 `_DataTable/CommandTable.csv` 匯入 `/Game/DataTable`，Row Type 選 `TndaCommandRow`，命名 `DT_Command`；Import Key Field 設為 `ID`，再次 Reimport 並儲存。
2. 修改正式 CSV 後，在 `DT_Command` 的 DataTable Editor 工具列按 **Reimport**，此入口也已驗證可在同次 PIE 使用。檢查 Asset Import Data 仍指向專案 `_DataTable/CommandTable.csv`，停止 PIE 後儲存 DataTable；來源刪列會一併移除舊 Row。
3. 十三欄及順序固定。Link token 裁切外側空白後須符合 ID 規則；拒絕空 token、重複／未知 ID、自接、循環、相鄰招式共用同一 Montage，以及指向無傷害招式（越頂只能起手，不能被接入）。不同 ID 仍可共用 Montage，只要不直接互接。正式資料有普通 X 三段連段 1→4→5（ID 5 重用 `AM_Attack_01`）、前方分支 1→4→2（ID 2 使用 `AM_Attack_03`），以及保留的 1→3 分支；ID 1 的 Link 為 `4,3`，ID 4 的 Link 為 `5,2`。ID 4／5 的 Opener 為 `FALSE`，ID 2 仍可獨立起手，ID 2／3／5 的 Link 空白。ID 2 與 ID 5 的 Priority 相同，第二段按相對前方 6 加 X 時，由方向較具體的 ID 2 勝出；中立 X 或 4X 選 ID 5。ID 6 越頂（Keys `6,Y`、`AM_CrossOver`）是無傷害招式，Damage／Hitbox／Hurtboxes 空白、Link 為 `2`（越過對手後才能接，見 Combat）、可起手；同優先度組合鍵優先，所以按住 6 按 Y 選越頂、只按 Y 仍選 ID 3。沒有起手資格又沒有任何 Link 指向的 Row 只記 Warning（`DataTables TableId=Command Row=<ID> 沒有起手資格`），不阻擋匯入。ID 採標準 int32 十進位寫法，不接受 `01`、`+1` 或重複值；Priority 是 int32，可為負值。PlayRate 必須能完整解析為有限正數，`1abc` 不合法。CameraShot 必須完全符合 `ECombatCameraShot` 的英文 enumerator；大小寫錯誤、外圍空白、DisplayName、空值與未知名稱都不合法。Damage 欄與 ID 相同寫法，且必須是 Damage 表既有的 ID。錯誤資料沿用既有停止 PIE 政策。
4. Keys 為 `X`／`Y` 或方向在前的單一組合，例如 `"6,X"`。只裁切 token 前後空白。Title 可含中文、逗號、引號與換行；CSV 欄位加雙引號，欄位內雙引號以兩個雙引號表示。
5. Montage 填 `/Game/Fighting/Anims` 內的短名。正式攻擊素材為 `AM_Attack_01`、`AM_Attack_02`、`AM_Attack_03`（另有無傷害招式 `AM_CrossOver`，見 Combat），分別使用同號 MM 動畫的一段（Week 11 起片段可只取 Sequence 的子範圍，但須從 Montage 零點開始、只播一次）；不填路徑或副檔名。有傷害招式的 Montage 必須恰有一段 Damage 與各一個 CommandLink Preorder／Enable／Disable；無傷害招式沒有 Damage Notify、恰有一段 `Airborne Arc`（目前限制，見 ADR-0008；有傷害招式暫不得帶 Airborne Arc），三種 CommandLink Notify 要嘛全無、要嘛各一（ADR-0009：帶標記時落地起可接招，Preorder 不得早於起跳、Enable 不得早於落地，否則以 `Field=LinkNotify` 列錯）。列與 Montage 種類不符以 `Field=Notify` 列錯；無傷害列的 Link 與 Montage 的 Link 標記必須同時有或同時無，否則以 `Field=Link` 列錯。通知缺漏、重複、錯序、非有限或越界一律 Error，取代缺 Damage 只警告的舊政策；Editor 完整列錯及提示後停止 PIE，打包版安全拒絕。標記是唯一時間來源，配置見 [Combat](../Fighting/Docs/Combat.md)。
6. Hitbox 與 Hurtboxes 同時留空即為無傷害招式，此時 Damage 原文也必須空白（Editor 看來源 CSV；打包版因原生匯入把空白轉成 0，只以兩個字串欄判斷），不參與 Command→Damage 跨表檢查；只留空其中一欄仍依下列規則報錯。其餘 Hitbox 必須恰為 `hand_r`、`hand_l`、`foot_r` 之一，區分大小寫。Hurtboxes 是 `head`、`pelvis`、`calf_l`、`calf_r` 的非空、無重複逗號清單，含逗號時整欄加雙引號；只裁切 token 前後空白，`head,` 或 `Head` 都不合法。
7. 驗證錯誤會先顯示對話框，說明表格、來源、錯誤數量與前三筆摘要；按確定後停止 PIE。完整細節到 Output Log 搜尋 `DataTables TableId=Command`，依 Row／Record 與 Field 修正 CSV、Reimport、重啟 PIE。原生匯入器可能先顯示重複 Row Name 提示，確認提示後仍會由整表驗證報告原始錯誤。
8. Damage 表：首次將 `_DataTable/DamageTable.csv` 匯入 `/Game/DataTable`，Row Type 選 `TndaDamageRow`，命名 `DT_Damage`，Import Key Field 設為 `ID` 後 Reimport 並儲存。修改扣血量或 Hitstun／Blockstun 後對 `DT_Damage` Reimport，PIE 中下一次命中即用新值；負值、非整數或缺欄會列錯並擋下，不會靜默補 0。Command 指向不存在的 Damage ID 時，對戰準備或下一次查表會以 `Row=<Command ID> Field=Damage` 列錯並停止 PIE；只修正 Damage 表不會清除 Command 的失敗狀態，需修正資料後 Reimport 並重啟 PIE。

`DefaultGame.ini` 明確將 `/Game/DataTable` 與 `/Game/Fighting/Anims` 加入 `DirectoriesToAlwaysCook`。這是短名資產的部署設定，實際 cook 驗收另記於 Week 06 驗收紀錄。

## 建置與驗收

- Week 09 的播放中 Reimport 驗收用 `tnda.Test.ReimportCommand`：只編入 Editor 且啟用開發測試的組態，固定將正式 `DT_Command` 從已登記 CSV 交給 `FReimportManager`，不儲存 package，也不停止或重建 PIE。它供 [link_controls_pie.py](../../../.scratch/week-09-cpu-ai/tests/link_controls_pie.py) 的 `reimport_update` 使用；測試保留原 CSV bytes，結束後還原來源與重載資產。一般教學仍用 Content Browser Reimport。
- 打包版的 `TndaFighter.DataTable.RuntimeSmoke` 是獨立於 Editor 測試的 1 項回歸。它先停用 fixture 的 CPU AI，等待雙方已有攻擊完整收尾與落地，再驗玩家／CPU 共用起手及固定 100 cm 的玩家 X→Y；保留 Started 與 HP 70 斷言。`-NullRHI` 的 Pose Tick 設定在等待前套用，避免沒有渲染時原攻擊不收尾。以 [run_packaged_automation.ps1](../../../.scratch/week-09-cpu-ai/tests/run_packaged_automation.ps1) 執行，不能只憑程序 exit 0 宣稱 Automation 通過。

- Editor 自動化測試：`Automation RunTests TndaFighter`，涵蓋表格生命週期、選招、起手資格、Command 十二欄與 Damage 五欄的錯誤矩陣、CameraShot enum、Director adapter、Link 候選與快照、預約期限與交接、Notify 時間與身分隔離、命中當下查表、跨表檢查、Reimport 即時驗證、生命值、防禦／受擊反應、命中規則及既有角色／動畫計算。
- 先建置 `TndaFighter Win64 Development`，再以 `RunUAT.bat BuildCookRun -project=<uproject> -noP4 -platform=Win64 -clientconfig=Development -skipbuild -nocompileeditor -cook -stage -pak -map=/Game/Fighting/stage1 -unattended` 產生打包資料。
- 執行 cook 前先正常關閉本專案 Editor。目前工具外掛也會隨 cook 啟動，兩個程序同時執行會爭用本機 HTTP 8000，使 UAT 因 Error 判定失敗。
- 打包測試從 `Saved/StagedBuilds/Windows/TndaFighter/Binaries/Win64/TndaFighter.exe` 啟動，明確傳入 `/Game/Fighting/stage1`，執行 `Automation RunTests TndaFighter.DataTable.RuntimeSmoke`。此測試只編入非 Editor Development，驗證正式表、CameraShot enum 快照與損壞數值保留、三份短名 Montage、無匹配後可再次出招及玩家／CPU 共用入口；Week 07 另查已 cook 的 `DT_Damage`，Week 08 擴充為預約 Y、完成 X→Y，兩招各命中一次後 CPU 為 70，並核對解除鎖定、關閉 Hitbox 與清空 Buffer。
- CSV 不需跟著部署。完整命令、回歸案例與來源證據見 [Week 07 驗收](../../../.scratch/week-07-hitbox-damage/verification.md)、[Fighting Camera Effects 驗收](../../../.scratch/fighting-camera-effects-architecture/verification.md)與 [Week 08 驗收](../../../.scratch/week-08-command-link/verification.md)。

## 整表處理與驗證

GameInstance 初始化時只登記表格路徑；每表首次讀取時才載入，走訪全部 Row，經各表專用讀取程式整理、驗證、建立索引與快取。CSV 原文與詳細資產檢查僅存在 Editor 組態；Link 安全與 Notify 數量／時間驗證在所有組態執行。正常快取命中不重跑整表資料檢查。

整理、資產解析與快取建立仍須供遊戲執行使用；執行期保留資料取得／物件失效、角色資格與播放失敗的操作檢查。這些不等於每次出招重新執行 Editor 合理性驗證。

Editor 驗證錯誤先完整列到 Output Log，包含來源、Row／ID、欄位、原因與總數；正在啟動或執行 PIE 時，由共用管理的 `ReportErrors()` 使用 `FMessageDialog::Open` 顯示摘要，確認後才安全請求停止 PIE。同一 GameInstance 只提示一次，其他錯表仍完整列錯。錯誤表不提供快取，也不回退舊資料；非 PIE 檢查只列錯。修正 CSV、Reimport 後重新啟動 PIE。登記表在 Editor 內 Reimport 完成時，`TndaDataTableEditorValidation` 另以暫時 Reader 走同一套 Prepare 與跨表檢查並彈出提示，只列錯不改變任何 GameInstance 的表格狀態；模組啟動時訂閱 `FReimportManager` 的 PostReimport，測試 `ReimportValidation` 直接呼叫 `ValidateTables()`。

## 更新與生命週期

- CSV Reimport／DataTable 修改後使該表快取失效，下一次讀取重新處理全部 Row；有效更新讓同次 PIE 的下一招使用新資料，當前攻擊維持原 Montage／PlayRate／CameraShot。驗證錯誤則停止 PIE，按正常世界結束流程清理當前攻擊。
- OnDataTableChanged 可處理重匯／表格編輯通知，通知可能重複；回呼只做失效，實際整表處理延到下一次讀取。
- 不保存跨 Reimport 的 Row 裸指標，也不長期保存角色或 AnimInstance。Subsystem 結束時解除委派並清除快取。
- Project Settings 的表格登記清單變更於下次 GameInstance／重開 PIE 套用。
- Montage 資產直接修改並儲存後，Reimport CommandTable 或重啟 PIE 觸發整表驗證；本週的自動失效通知來自 DataTable。

## Command 與角色

IA_Attack1 由 U／搖桿 X 觸發，送出 X；IA_Attack2 由 I／搖桿 Y 觸發，送出 Y。角色透過共用入口選招，仍自行管理行動資格、操作鎖定與播放生命週期。

每招是一個 Montage，僅有 DefaultSlot，且 Montage 與 Slot 動畫軌道長度一致。AM_Attack_02／03 本週使用 MM_Attack_02／03 建立，與既有 AM_Attack_01 一起供 CSV 替換展示。

方向已確認為 6＝前、4＝後；Keys 在攻擊鍵按下當下取得方向組合，先放開方向後按 X 不保留舊方向。合法形式只有單獨 X／Y，或一個方向＋一個攻擊，例如 6,X；不接受 6,8,X 或 X,Y。

符合條件的招式按 Priority 降冪、同值組合優先、最後數值 ID 升冪選擇。ID 收尾規則也套用到同值單鍵，實際斜向可同時符合兩條單方向條件；無匹配時不出招。角色相容性與實際 AnimGraph Slot 接線透過資產整合驗收確認，準備表格時不要求取得角色。Week 09 CPU 只對上述唯一候選索引等權抽選，再送共用 SubmitCommand，沒有固定三招清單或第二套合法性規則；流程見 [CPU 模組](../Fighting/Docs/Cpu.md)。

## 規格對應與已知簡化

共用管理對應 A1／A2、Q8～Q12 與 Q17，Command Reader 提供共用選招。非 Editor 保留載入、Row 複製、整理、失效與失敗閘門，Link 解析、連接安全與 Notify 時間檢查在所有組態執行；非 Editor 不包含 CSV／詳細資產合理性檢查、跨表檢查或停止 PIE；整表失敗時記錄失敗列與各項檢查旗標的 Warning，命中當下查不到 Damage ID 時由角色記 Warning 並不扣血。Hitbox／Hurtboxes 的 token 以原文字串比對，不用 `FName::ToString()`：非 Editor 建置的 FName 不保留大小寫，可能回傳引擎先登記的寫法。Week 07 的 Damage 表與 Command 新欄對應規格 Q1～Q4、Q12、Q22～Q24；Week 08 增加 Link 解析、整表連接檢查、候選集合、起招副本、單筆預約及接招執行，對應 [Week 08 規格](../../../.scratch/week-08-command-link/spec.md) Q5／Q15／Q16；通知與角色生命週期見 [Combat](../Fighting/Docs/Combat.md)，本次建置與驗收見 [Week 08 驗收](../../../.scratch/week-08-command-link/verification.md)。Week 09 CPU 共用候選與資料更新，見上述介面。
