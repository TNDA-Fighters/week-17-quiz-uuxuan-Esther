# Week 17 遊戲流程

## Entry UI 設計（2026-10-12）

入口選單只維護 `/Game/UI/WBP_EntryMenu`，父類別為 `TndaEntryMenuWidget`；舊 `SEntryMenuWidget` 已移除。Designer 保留 `Start`／`Exit`（與下方對戰模式的其他按鈕）Button 名稱、型別與 Is Variable，並關閉按鈕的 Is Focusable。容器、標題、中文內容、寬度、間距、字型與 Button Style 都在同一 WBP 編輯；Class Defaults 的 Selected Color／Unselected Color 決定選取色乘數。不要對 Background Color 另加 Binding，或為相同按鈕重複加入開始／退出／hover 事件。

原生父類別只保存 UI 選項、弱引用當前 EntryGameMode，將 Up／Down／Left／Right／Tab、Enter 與滑鼠事件轉送既有命令。初始選取開始且不播 Select，每次鍵盤切換或滑鼠重新移入播一次；滑鼠停留不重播，hover 後鍵盤仍從目前項目切換。按鈕不持有鍵盤焦點，Widget 本身接收鍵盤。

GameMode 用當前 PlayerController 建立 WBP、AddToViewport，再推入本機玩家的 [介面層堆疊](../UI/README.md#介面層堆疊)。堆疊負責 UI Only／DoNotLock、游標與立即及下一 Tick 的焦點。取消返回建立新的 entry World／Widget。EndPlay 先彈出主選單層，再清除退出 Timer、解除 Widget 來源事件與弱 owner、RemoveFromParent 並清空 UPROPERTY；Widget 不放在 GameInstance、跨 World 遮罩或 MoviePlayer 的持有鏈。開始、準備防重入、退出 click 等待（World timer 配合真實時間期限，避免長幀提早到期）、正常 QuitGame 與攝影棚檢查仍由既有 GameMode／GameFlow 處理。

WBP 類別由入口 GameMode 硬引用供 Cook 收錄，不提前引用戰鬥角色、表格、動畫或完整回饋設定。WBP 缺少、父類別不符或必要控件契約錯誤時記錄 Error，不建立第二份原生選單。FlopAI 編輯可能附加 Editor metadata；本資產已加入 [定向清理工具](../Editor/README.md)，清理後須用新程序確認無缺失 import。

### 主選單四項與對戰模式（第十七週實作測驗，2026-12-28）

`WBP_EntryMenu` 主頁為 `Start`（單人對戰）、`Versus`（雙人對戰）、`Challenge`（挑戰關卡）、`Exit`（離開遊戲）；挑戰頁為 `ChallengeFastHalf`（挑戰 1）、`ChallengeIronWall`（挑戰 2）、`ChallengeTimedHp`（挑戰 3）、`Back`（返回），挑戰頁按鈕在 Designer 預設 Collapsed。全部為 BindWidget、外觀複製 `Start`、Is Focusable 關閉。Up／Left 往前、Down／Right／Tab 往後，只在目前頁循環；Enter 等同點擊；切頁與返回都播選項切換音效，返回停在〈挑戰關卡〉。不新增 Esc 返回。

對戰模式為 `FTndaMatchRequest`（`TndaMatchTypes.h`）：`bVersus` 與 `ETndaChallengeMode`。按鈕經 `AEntryGameMode::HandleMatchRequested()` 交給 `BeginMatchFromEntry(World, Request)`，與原開始流程共用退出等待與防重入。請求成立才寫入 `RequestedMatch`；`AbortPreparation()`、準備失敗與 `Deinitialize()` 清回預設，新請求一定覆寫，所以上一場的特殊規則不會殘留。`GetRequestedMatch()` 在沒有成立中的請求時回傳預設值。stage1 的 `AFightingGameMode::InitGame()`（早於玩家登入與 CPU 生成）讀取一次存入 `ActiveMatch`，記 `Match mode applied: versus=… challenge=… source=menu|direct`；〈再來一局〉留在同一 World，模式不變。

新增挑戰：列舉最後加值 → WBP 挑戰頁加按鈕（放在 `Back` 前）→ `TndaEntryMenuWidget` 的挑戰頁清單與對應請求 → 戰鬥端依 `GetActiveChallenge()` 套用規則。

本輪建置及實測狀態見 [完整驗證](../../../.scratch/week-17-game-flow/verification.md)；重跑及人工案例見 [操作指南](../../../.scratch/week-17-game-flow/verification-brief.md)。

stage1 失敗訊息框已重新核對原始 PNG，標題、面板、原因與確認按鈕完整。先前的畫面缺漏結論是 Agent 判讀錯誤，已在完整驗證紀錄更正。

Editor 內退出可由 `Automation RunTests TndaFighter.GameFlow.PIE.EntryExit` 重跑鍵盤及滑鼠兩案。測試從正式選單輸入開始，確認足時等待 click、只結束 PIE、Editor entry World 保留及選單可回收；執行前先停止既有 PIE。

## Loading UI 設計（2026-10-12）

載入版面只維護 `/Game/UI/WBP_GameFlowLoading`。父類別為 `TndaGameFlowLoadingWidget`；在 Designer 保留以下四個控件名稱、型別與 Is Variable，其餘容器、間距、字型、色彩、背景與取消按鈕內容均可在同一份 WBP 編輯：

| 名稱 | 型別 | 流程供應內容 |
| --- | --- | --- |
| StageText | TextBlock | 階段標題／切圖／失敗文字 |
| Progress | ProgressBar | 當批真實完成比例；失敗時隱藏 |
| ProgressText | TextBlock | 完成數、百分比及資源名稱；失敗時隱藏 |
| Cancel | Button | 可取消時顯示；滑鼠與 Esc 轉送既有取消入口 |

若 FlopAI 編輯後重新附加 Editor 中繼資料，先依 [Editor 清理工具](../Editor/README.md) 預覽再定向清理；清單包含這份 Loading WBP，Standalone 不應留下 `/Script/FlopAI` 缺失 import。

上述動態屬性由原生父類別填入，不要另外對同一屬性建立 Binding。WBP 不負責載入、切階段、OpenLevel 或資源清理。UI 類別屬於入口硬引用，供 Cook 收錄；戰鬥資源仍在既有非同步批次請求。

GameFlow 以 GameInstance 作為即時 WBP 的 Outer，由 viewport 的 Slate 包裝保活；只弱引用流程，不保留舊 World。切圖前在 GameThread 由同一份 WBP 建立無互動 instance，填值、TakeWidget，依當時 viewport 像素尺寸與 UMG DPI 經 `FWidgetRenderer` 繪製 GPU RenderTarget。繪製完成並預先取得 Slate resource handle 後，MoviePlayer 只顯示 `SImage` 與引擎 `FDeferredCleanupSlateBrush`，不持有來源 WBP 或讀取 UObject。即時版繼續更新進度；快照在切圖期間保持靜態，取消隱藏。停止 MoviePlayer 並解除最後 Slate 持有者後，貼圖依引擎 GC／deferred cleanup 釋放；正式流程不強制 GC、不讀回像素或輸出 PNG。

WBP 建立／必要控件或 GPU 快照失敗會中止切圖，沿用首錯提示及確認退出。唯一 WBP 損壞時備援只提供黑底供共用錯誤框顯示，沒有另一份 loading 排版。非同步時序、滿格停留、取消資格、兩次 viewport draw 揭幕及失敗退出契約維持原規格。

快照尺寸在建立時固定，切圖期間的視窗尺寸／DPI 變動不重繪；任意 WBP 動畫在 MoviePlayer 上也保持擷取時畫面。本輪驗收見[紀錄](../../../.scratch/week-17-game-flow/verification.md)與[操作指南](../../../.scratch/week-17-game-flow/verification-brief.md)。

Standalone 若在〈開始對戰〉載入時出現缺失的 `/Script/FlopAI`，使用 [Editor 中繼資料清理工具](../Editor/README.md) 預覽並定向清理七個戰鬥 Blueprint；[本次驗證](../../../.scratch/flopai-metadata-cleanup/verification.md)已確認完整主選單流程能進入 Fight。

entry 的兩個選項在滑鼠移入、方向鍵或 Tab 切換時播放 `/Game/Fighting/Audio/Select`；每次移入／切換一次，初始焦點與滑鼠停留不觸發。音效由 GameFlow 持有獨立硬參照供 Cook 收錄，也供暫停選單共用。見[切換音效規格](../../../.scratch/ui-item-change-sound/spec.md)與[人工測試](../../../.scratch/ui-item-change-sound/verification-brief.md)。

`/Game/Fighting/entry` 使用 `AEntryGameMode`：左側 WBP 選單提供〈單人對戰〉〈雙人對戰〉〈挑戰關卡〉〈離開遊戲〉（見下方「主選單四項與對戰模式」）；右側主選單攝影棚由關卡放置一名 `AEntryPreviewActor`、唯一一台 `CameraActor` 與可自行增減的燈光。GameMode 只選用關卡攝影機，不在執行時生成這三類物件。製作者在 Editor 的 `EntryStudio` Outliner 資料夾調整角色、鏡頭及燈光；展示角色的 `PreviewMesh` 元件設定 Quinn Mesh，Actor 的 `Preview Montage` 設定 `/Game/Fighting/Anims/Menu/AM_MenuPreviewLoop`。配套 `/Game/Fighting/Anims/Menu/AS_MenuPreviewLoop` 保留原始 `AS_ComboHands` 的 66 幀，再加 18 幀漸變回起始姿勢，消除重播時的跳姿勢。展示不產生戰鬥角色、控制器或攻擊回饋。方向鍵、Tab、Enter 與滑鼠可操作；開始統一交給 `AEntryGameMode::HandleMatchRequested`。

`entry` 若缺少或重複展示角色／攝影機，或展示 Mesh／Montage 缺少、骨架不符，Output Log 會指出配置問題，不以 C++ 補生；選單仍可操作。修改關卡後以 PIE 檢查構圖與循環，再儲存關卡。選單攝影棚的調整規格與本輪驗證見[後續調整](../../../.scratch/week-17-entry-studio/spec.md)及[驗證紀錄](../../../.scratch/week-17-entry-studio/verification.md)。

### 選單展示角色進場

`AEntryPreviewActor` 的 Actor Hidden In Game 預設開啟，Editor 非 PIE 仍可編輯；BeginPlay 再次隱藏以保護舊關卡序列化的可見值。角色從 BeginPlay 起至少等待 1 真實秒，且播放中的展示 Montage 已推進並完成骨架更新後，才開始 0.5 真實秒的線性淡入。計時使用單調真實時間；淡入起點從實際解除隱藏時開始，長幀不會把等待時間算入淡入。隱藏期間採 `AlwaysTickPoseAndRefreshBones` 並停用 Update Rate Optimization，避免未渲染時動畫與骨架停留在參考姿勢。骨架完成事件在 PlayAnimation 後才註冊，另核對目前 Montage、播放時間與非強制參考姿勢，初始化完成本身不代表展示姿勢就緒。

正式 entry 的 PreviewMesh 各槽必須配置展示專用的 Masked／Dither 材質，提供 `EntryPreviewOpacity` scalar；關卡引用供 Cook 收錄，不由 C++ 硬編載入路徑。Actor 為每槽建立自己的 MID，同步從 0 推至 1，保留 Quinn 原有材質槽差異與遮罩；不得修改對戰角色共用的材質。隱藏時關閉 Cast Hidden Shadow；淡入時由展示材質遮罩控制本體與陰影。Mesh／Montage 缺少、骨架不符、材質缺參數或 MID 建立失敗時記錄 Error 並維持隱藏，選單操作維持既有流程。

淡入完成後停止 Actor Tick 並解除骨架完成事件，Mesh 的循環動畫仍持續。EndPlay 解除尚未完成的事件並清空暫存 MID 引用，新 entry 使用新 Actor 的獨立期限。此效果只管理展示角色，不阻擋開始、退出或切圖。規格、實際驗收狀態與人工操作入口見[進場規格](../../../.scratch/entry-preview-startup-fade/spec.md)、[完整驗證](../../../.scratch/entry-preview-startup-fade/verification.md)與[操作指南](../../../.scratch/entry-preview-startup-fade/verification-brief.md)；PIE 參數取樣不能代替 Shipping 第一個畫面、T Pose、兩個材質槽及陰影的視覺驗收。

Editor 可在正式 entry、無既有 PIE 時執行 `Automation RunTests TndaFighter.GameFlow.PIE.EntryPreview`，固定 12 案涵蓋提早操作、取消／暫停返回、錯誤配置、姿勢門檻及晚生成 Actor 的獨立期限。30／60 FPS 與長幀由操作指南的主機 runner 重跑。2026-10-14 全部 PIE 案例通過，三次 Shipping 啟動場景影格無 T Pose；Shipping 正式 UI、返回及幀率／長幀畫面仍依使用者決定保留待人工，不能宣告整體驗收完成。

Week 17 的預設地圖是 `entry`。點〈開始對戰〉立即建立跨 World 黑底載入條並真實切到 `loading`。第一批並行載入 Command／Damage 表、必要 PLAYER／CPU 類別、`/Game/Fighting/Settings/DA_FightingFeedback.DA_FightingFeedback`、固定場地 BGM，正式請求另含 stage1 World；第二批依 Command 列與固定防禦／受擊／勝敗動畫建立去重清單。每個直接請求有獨立 Handle，所有成功 Handle 保留到離場。第一批資料到齊才知道第二批動畫清單，兩批各自計數。Reader 與跨表驗證成功後才允許切 stage1。合法留空的可選表現欄位沿用既有規格；已設定引用失敗會中止，不能僅憑 null 認定是刻意留空。

`loading` 準備期間的進度為「成功完成數／當批去重直接請求總數」，個別完成立即更新，不按時間跑條、不平滑、不設 95% 上限。條下顯示 `已載入 2／3（66%）：DT_Damage`，百分比向下取整，條保留精確比例；新批次清空計數及名稱。相依資源不增加分母，但 Handle 錯誤、型別、硬相依 package 與引擎 import 失敗均須通過。前兩批到齊且驗證成功後滿格停留至少 0.3 真實秒；完成提示直接滿格至少 0.5 真實秒，不新增第三批。直接 stage1 不等待這三段停留。正常準備及停留期間可按〈取消並回主選單〉或 Esc，切圖開始後取消失效；取消使序號失效、撤銷 Handle／ticker、釋放 Reader 再返回 entry。

任何資源／內容驗證／初始化失敗只受理首錯，立即失效請求並停止後續工作。在黑幕上由 GameFlow 獨立載入 `/Game/UI/WBP_FatalMessageBox`，顯示名稱、完整來源與原因，唯一按鈕為〈確認並結束遊戲〉。滑鼠、Enter／Space 確認後正常退出；Esc／外點保持模態，PIE 只結束遊戲。訊息框資產載入、相依驗證、Widget 建立或掛載及堆疊推入失敗時改用原生對話框確認後退出。長診斷由致命 WBP 的可捲動區呈現，一般 Controller 模態仍使用原 WBP。揭幕後初始化出錯也重新建立黑幕。`tnda.GameFlow.FailAsset 1～9`：1 場地、2 角色、3 表格、4 動畫、5 已設定特效、6 已設定音效、7 已設定 BGM、8／9 揭幕前／後初始化；全部預期提示後退出。

驗證控制預設均為 0：`tnda.GameFlow.AssetDelay` 僅延後真實成功事件交付 `(索引+1) × 秒數`，供觀察逐項進度；`LoadDelay` 延後第一批整批驗證。開發測試後還原為 0。Log 每項成功／失敗保留 request、phase、completed、total、來源與結果。`DefaultEngine.ini` 保留 AssetRegistry 相依資料，封裝驗證須重新 Cook；只重編 C++ 後使用舊 Cook 資料不能證明此功能。準備與切圖期間攔截引擎 Linker／Streaming／UObjectGlobals 的載入失敗診斷，GameThread 提示首錯；揭幕時解除，避免改變一般戰鬥錯誤行為。

`stage1` 的 GameMode 等資源 Ready 才生成玩家與 CPU，角色配對、相機、HUD 及兩次 viewport draw 完成後揭幕；揭幕時移除載入遮罩，將 PlayerController 切回 Game Only 輸入並把鍵盤焦點交還遊戲 viewport，ROUND／READY 才開始。這避免 loading 的 UI Only 模式讓 FIGHT 後的玩家鍵盤輸入仍被 UI 接走。直接開 `stage1` PIE 也走相同資料準備。loading 只供 entry 的有效對戰請求進入；直接開 `loading` 而沒有請求時，下一 Tick 會在 Output Log 記錄 `Game flow: loading has no entry match request; returning to entry`，沿用共同清理並返回 entry，之後可按〈開始對戰〉走正式流程。舊的直接 loading → stage1 原型入口已移除。故障回復與賽後導覽已由 05、06 完成。

跨 World BGM 由 `UTndaGameFlowSubsystem` 持有：entry 循環 `bgm_main`，正式 loading 起播 `bgm_stage1`，stage1 揭幕時接續；每次 ROUND 提示開始都從頭重播 stage（包含中間回合、Draw 重打與手動重設），READY／FIGHT 接續不重播。結果切 win／lose，再戰先淡出、下一場 ROUND 開始再播 stage。取消與結果返回均以一真實秒交叉淡化到從頭播的 main。返回或 GameInstance 結束會釋放淡出舊音軌與戰鬥資源；選單 click 只載入獨立短音，不載入整份戰鬥表現設定。音訊回錄與實際試聽結果見[Week 17 紀錄](../../../.scratch/week-17-game-flow/verification.md)。

## 致命訊息與介面層堆疊

主選單與致命層的根／預設焦點見 [UI README](../UI/README.md#介面層堆疊)；戰鬥、暫停及一般訊息三種前態的故障注入結果見[完整驗證](../../../.scratch/ui-layer-stack/verification.md)，操作與還原見[人工指南](../../../.scratch/ui-layer-stack/verification-brief.md)。以下堆疊接管範圍限於五種操作層；上述載入遮罩揭幕時的 GameOnly／viewport 交接保留在 GameFlow。

GameFlow 非同步載入獨立 `/Game/UI/WBP_FatalMessageBox`；長診斷捲動版面與〈確認並結束遊戲〉文字由其 Designer 保存，原生基底僅設定文字、提供確認按鈕與事件，不重排容器。相依檢查、原生對話框備援及確認退出流程保留；備援只處理軟路徑／類別／相依、Widget 建立或掛載失敗及堆疊拒絕推入，不再檢查 Canvas 容器形狀。畫面成功掛載後，以本機玩家 `UTndaUILayerStack::ClearThenPush` 取代既有選單、結算、暫停或一般訊息層；堆疊接管 UIOnly、游標、立即與下一 Tick 焦點及背景根停用。World 暫停不改變，載入的 Slate overlay／MoviePlayer 仍由原流程管理，不納入操作層。

致命框確認以有效頂層 handle 判定操作資格；退出與 Deinitialize 經 `RemoveFailureMessage` 先 Pop 再解除事件與移除畫面。`PreparationSerial` 仍保護尚未建立 Widget 的資源／類別載入回呼。Entry 的開始、退出、選取與退出 timer 也檢查 MenuLayer，清層後舊回呼不能越過致命確認。契約與 Automation 見 [介面層堆疊](../UI/README.md#介面層堆疊)。

致命版面遷移的建置、堆疊自動化及未驗證項目見[完整驗證](../../../.scratch/fatal-message-wbp/verification.md)；故障注入8／9、長訊息、鍵鼠與Standalone操作見[人工指南](../../../.scratch/fatal-message-wbp/verification-brief.md)。2026-10-13新版EntryExit鍵盤／滑鼠兩案已通過；致命框人工驗收仍待完成，堆疊及Entry退出測試不證明致命框鍵鼠確認退出。
