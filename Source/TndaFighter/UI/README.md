# 共用系統訊息框


`USystemMessageBox` 是無 Tick 的展示基底；`/Game/UI/WBP_SystemMessageBox` 提供全畫面半透明遮罩、`TitleText`、`MessageText` 與唯一 `ConfirmButton`。版面、文字樣式及間距由 WBP 編輯，訊息框不讀取戰鬥結果。

呼叫本機 `FightingPlayerController.ShowSystemMessageBox(Title, Message, Confirmed)` 顯示。`Confirmed` 是可選擇不綁定的動態 delegate；已存在活動訊息框、非本機或未設定類別時回傳 false，不替換既有文字與行為、不排隊。Controller Blueprint 的 System UI > System Message Box Class 必須指定此 WBP。

一般模式下，Controller 將類別、文字與確認行為交給 `UTndaUILayerStack::ShowMessage`，只保存回傳的層憑證。堆疊建立並掛載訊息框、停用不同根的背景、切入 UIOnly 並把焦點交給確認。Esc、Tab、方向鍵及遮罩外點保持訊息框；只有確認能關閉。確認先彈出層、解除來源事件、移除畫面、恢復背景原本的 enabled 與實際 Slate 焦點，再呼叫行為，因此行為可安全開啟另一個訊息框。結果畫面返回玩家開框前的選取（例如〈回主選單〉）；堆疊空了回 GameOnly。

每個訊息框 instance 只發布一次確認；通知帶來源物件，堆疊只接受仍位於頂層的對應憑證。HUD 來源失效、離開結果狀態或 Controller EndPlay 會彈出本身的訊息憑證，由堆疊移除畫面並丟棄確認行為，舊視窗回呼不能執行新行為。Controller 不再保存訊息回焦指標或活動 Widget，也不設定 UIOnly／GameOnly；成功開框及確認音效仍在 Controller。

Week 17 的結算〈回主選單〉由 Controller `HandleMenuRequested` 直接返回 entry，離場前釋放當場資源；共用訊息框仍可供其他文字使用。

stage1 的 Esc 暫停 UI 已移入 BattleHUD；本共用訊息框保留單確認模式。暫停層及鍵鼠焦點操作見 [Battle HUD](../Fighting/Docs/HUD.md)。

Week 16 的開框 pop 與確認 click 由 Controller 在成功顯示／有效確認後播放，引用 `DA_FightingFeedback` 的 `UiPopSound`、`UiClickSound`、`UiVolume`、`UiPitch`。重複開框、遮罩外點與舊視窗回呼不播；素材缺失不阻止既有模態及焦點行為。2D UI 短音在暫停中可播放，不由戰鬥 Reset 清除，Controller EndPlay 會停止一般 UI 短音；回主選單 click 跨切圖播畢後自動銷毀。


致命載入或初始化失敗由 GameFlow 非同步載入獨立 `/Game/UI/WBP_FatalMessageBox`，不依賴戰鬥 Controller 初始化。它與一般 `/Game/UI/WBP_SystemMessageBox` 共用 `USystemMessageBox`，但各自保存 Designer 版面與確認文字。原生公開 interface 只提供 `SetMessage`、`GetConfirmButton`、`OnConfirmed`；不建立容器或改按鈕標籤。WBP 保留 `TitleText`、`MessageText`、`ConfirmButton` 三個 BindWidget，其餘容器可自由編排。

致命 WBP 保存640×520面板、560×310 ScrollBox、20級自動換行訊息及〈確認並結束遊戲〉；`/Game/UI` 永遠 Cook，致命資產列入 `tnda.Editor.CleanFlopAI` 清理清單。GameFlow 負責載入、相依檢查、掛載、清空後推入、接收確認及退出；載入／類別／相依／建立／掛載／推入失敗走原生提示。Esc與外點保持模態，Enter／Space交按鈕事件；instance guard僅發出一次確認。一般 WBP及Controller未改。建置、六項堆疊測試及2026-10-13新版EntryExit兩案通過的證據見[完整驗證](../../../.scratch/fatal-message-wbp/verification.md)；故障注入及[人工操作指南](../../../.scratch/fatal-message-wbp/verification-brief.md)仍列出待驗的視覺、捲動、致命鍵鼠退出及Standalone，不能用Entry選單退出回歸代替這些人工項目。

## 介面層堆疊

| 介面層 | 推入與畫面擁有者 | 根 Widget | 預設焦點 | 模態 |
| --- | --- | --- | --- | --- |
| 主選單 | `AEntryGameMode`／`Push` | `UTndaEntryMenuWidget` | 選單本身（初始選取開始） | 否 |
| 整場結算 | `AFightingPlayerController`／`Push` | Battle HUD | `RematchButton`〈再來一局〉 | 否 |
| 對戰暫停 | `AFightingPlayerController`／`Push` | 同一份 Battle HUD | `ResumeButton`〈離開〉 | 是 |
| 一般訊息 | Controller 呼叫 `ShowMessage`；堆疊持有畫面 | `USystemMessageBox` | `ConfirmButton`〈確認〉 | 是 |
| 致命訊息 | `UTndaGameFlowSubsystem`／`ClearThenPush` | GameFlow 持有的致命 WBP（`USystemMessageBox`） | `ConfirmButton`〈確認並結束遊戲〉 | 是 |

五層均顯示游標。互斥、背景停用與焦點規則如下；重跑入口與目前限制見 [完整驗證](../../../.scratch/ui-layer-stack/verification.md)及[人工操作指南](../../../.scratch/ui-layer-stack/verification-brief.md)。

`UTndaUILayerStack` 隸屬本機玩家並跨 World 存活。擁有者先建立及顯示畫面，再以 `FTndaUILayerDesc` 描述預設焦點、根 Widget、游標與診斷來源，經 `Push` 取得憑證；EndPlay 在移除 Widget 前以 `Pop` 回收。堆疊不建立、移除或保活這些外部畫面物件，也不控制 World 暫停與音效。`ShowMessage` 是例外：此操作自行建立一般訊息框並負責其掛載、保活及移除，呼叫者仍只持有憑證。

目前主選單由 `AEntryGameMode` 推入；根與預設焦點同為 `UTndaEntryMenuWidget`。推入立即套用 UIOnly／DoNotLock，下一個 CoreTicker Tick 再補焦點；過期層或已失效的目標不會搶回焦點。推入先快照下層的實際 Slate 鍵盤焦點；彈出頂層優先恢復快照，失效才回到下層的預設焦點，空堆疊回 GameOnly、隱藏游標並把焦點交還 game viewport。無效憑證被忽略並以 Warning 記錄來源。

平台操作集中在內部 adapter；Automation `TndaFighter.UI.LayerStack.*` 透過公開 Push／Pop 驗證，使用記錄型 fake 控制下一 Tick，不需 PIE。主選單鍵鼠回歸沿用 `TndaFighter.GameFlow.PIE.EntryExit`。Controller 已推入結算層（根 Battle HUD／預設〈再來一局〉）與暫停模態層（同根／預設〈離開〉）。同時只接受一個模態，第二次推入記 Warning 並回傳無效憑證。`IsValid` 查堆疊成員資格，`IsActive` 另要求目前位於頂層；owner 用後者拒絕被遮蔽或過期按鈕意圖。Push 會剔除焦點已失效的舊層並記 Warning。World 暫停與音效仍由 Controller 管理。

不同根的下層在覆蓋期間停用；結算及暫停共用 Battle HUD 根，不互相停用。每次 Push／Pop／失效層剔除都重算覆蓋集合，非頂層先結束不會提早開啟仍被覆蓋的背景。恢復時使用首次停用前的原值，原本 disabled 的根維持 disabled。模態另由內部 adapter 枚舉目前 World、目前 LocalPlayer 的 viewport 根，因此純戰鬥中沒有結算／暫停層時，HUD 也會被訊息框停用；不逐幀掃描後來新增的 Widget。回焦時 UIOnly 的 Slate 目標與立即回焦使用同一快照，避免輸入模式在下一幀把〈回主選單〉覆寫成預設〈再來一局〉。

`TndaFighter.UI.LayerStack.MessageLifecycle` 使用正式訊息 WBP 與其確認事件，僅替換 viewport／輸入平台操作，不需 PIE；涵蓋文字傳遞、背景停用、先清理再 callback、callback 重開與舊確認無效。`RootLifecycle` 補足同根、非頂層移除、原 disabled 狀態、空堆疊背景及暫停拒絕訊息的契約。`FatalLifecycle` 載入正式致命 WBP，驗證清空後舊憑證與自建訊息失效、舊確認不執行、補焦點只作用於新層，以及背景原始 enabled 的復原。

致命框由 GameFlow 在完成非同步載入、文字與畫面掛載後呼叫 `ClearThenPush`；根是該訊息框，預設焦點是確認按鈕。操作先驗證新描述，再清除所有舊層與堆疊自建的一般訊息，恢復先前停用根的原值，最後依新模態重新停用背景。舊 owner 的 handle 與下一 Tick 工作立即失效。GameFlow 自行保有並移除致命畫面，先 Pop 再移除 Widget；World 暫停保持原樣。Entry 的開始、退出、選取與已排程退出也檢查頂層憑證，致命框出現後不接受舊選單操作。
