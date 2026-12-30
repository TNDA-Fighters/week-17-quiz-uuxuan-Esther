# Battle HUD

## 暫停選單與鍵鼠焦點

輸入層的 owner／根／預設焦點對照見 [UI README](../../UI/README.md#介面層堆疊)。本輪正式 handler 與 Slate 取樣結果見[完整驗證](../../../../.scratch/ui-layer-stack/verification.md)，真實鍵鼠與音效仍依[人工指南](../../../../.scratch/ui-layer-stack/verification-brief.md)驗收。

`/Game/Fighting/UI/WBP_BattleHUD` 的 Designer 保存 `PauseOverlay`（CanvasPanel，預設 Collapsed）、全畫面 `PauseBackdrop`、中央 `PauseCard` 與 `PauseCardBody`，內含上方 `PauseMenuButton`〈回主選單〉及下方 `ResumeButton`〈離開〉。按鈕 280×64，間隔 20 UI 單位，沒有標題或說明。調整位置、尺寸、字型或遮罩顏色可直接在 Designer 完成；保留三個原生 BindWidget 名稱 `PauseOverlay`、`PauseMenuButton`、`ResumeButton`。

Controller 的 Esc 或 HUD 結算介面的 Esc 進入 `ShowPauseMenu()`，由 Controller 暫停 World；HUD `SetPauseMenuVisible()` 先顯示自己的暫停層並保留原 Slate 焦點，再由[介面層堆疊](../../UI/README.md#介面層堆疊)快照原選取、切 UIOnly 並聚焦〈離開〉。結算按鈕由遮罩、活動按鈕範圍與頂層憑證阻擋操作，不先停用按鈕而丟失原焦點。彈出暫停層回到實際選取，快照失效才退回〈再來一局〉；NativeTick 只同步焦點提示，不播放切換聲。〈離開〉發布 `OnResumeRequested`，回主選單發布 `OnMenuRequested`；Controller 處理復原／導覽。一般 SystemMessageBox 不參與暫停選單。

暫停與結算按鈕使用相同的滑鼠／鍵盤選取：滑鼠移入同步鍵盤焦點，上／下／左／右與 Tab 切換，Enter／Space 啟動焦點操作。`SelectedButton` 為唯一選取；選取按鈕顯示金色底、3 UI 單位白框及深色字，未選取顯示深色底與白字。滑鼠留在舊按鈕時，鍵盤切換仍只亮一個。提示在選取時立即更新，Slate 額外焦點變更由 UI Tick 同步，不依賴 World 時間；紅色延遲血條在 World 暫停時停止。

滑鼠每次移入與鍵盤切換發布一次 `OnSelectionChanged`，Controller 播放 `/Game/Fighting/Audio/Select`，遵守 UI 音效開關及停止流程。初始、恢復焦點、Esc 與遮罩外點不播切換聲。暫停中再次按 Esc 等同〈離開〉並恢復對戰，沿用確認 click；長按重複事件忽略。遮罩外點保留暫停層，回到〈離開〉。實際操作與視覺驗收仍待使用者編譯後執行，見[規格](../../../../.scratch/stage1-pause-menu/spec.md)與[操作指南](../../../../.scratch/stage1-pause-menu/verification-brief.md)。

整場終局將 `RematchButton` 與 `MenuButton` 置中上下排列，〈再來一局〉在上、〈回主選單〉在下；兩者分別只轉送再戰／回主選單意圖。Controller 管理按鈕訂閱；開啟共用訊息框時停用整個 HUD，關閉後恢復。`/Game/Fighting/UI/WBP_BattleHUD` 可調整雙按鈕版面，訊息框另見 [共用 UI](../../UI/README.md)。

`FightingBattleHUD.h/.cpp` 是純展示基底，`FightingPlayerController` 持有唯一 instance 與正式來源訂閱。HP 由 `FightingHealthComponent.OnHealthChanged` 更新；首次掛載同步快照，回合轉移補送相同快照時保留既有延遲動畫。

Controller Blueprint 的 Class Defaults > Fighting UI > Battle HUD Class 指向以 `FightingBattleHUD` 為父類的 Widget Blueprint。版面為雙方各疊兩個 ProgressBar：`PlayerDamageBar`／`CpuDamageBar` 是紅色延遲層並帶黑色背景，`PlayerHealthBar`／`CpuHealthBar` 是背景透明的青綠色即時層。Player 兩層使用 `RightToLeft`，受傷時從左往右扣、剩餘量靠右；CPU 兩層使用 `LeftToRight`，受傷時從右往左扣、剩餘量靠左。

挑戰 3「限時血量戰」另有兩個可選元件（`BindWidgetOptional`，WBP 沒有也能執行）：`PlayerDamageScoreText`／`CpuDamageScoreText` 位於各自血條正下方（1P 錨點 0.43 靠右對齊、CPU 錨點 0.57 靠左對齊，與 PLAYER／CPU 標籤同高），黃字黑影、字級 20，預設 Collapsed。`ShowState()` 依快照的 `bShowDamageScore` 顯示 `DAMAGE <累計傷害>`，其他模式收起；數字每回合歸 0。

`ShowHealth()` 在正式扣血事件先立即更新青綠層，紅層保持原比例；0.3 遊戲秒後紅層才以每秒一整條的線性速度追上。連續受傷會從最後一次傷害重新等待 0.3 秒，相同比例快照不重新計時；補血、回合／整場 Reset、首次掛載及重新掛載則同步兩層並取消舊延遲。動畫使用 World Delta，暫停不推進、時間倍率會同比影響。Widget 不輪詢正式 HP，顏色、大小與間距仍由 Widget Blueprint 編輯。

`TimerText` 與 `PromptText` 是同名 TextBlock。GameMode `GetHUDState()` 提供百分秒、階段及提示快照，Controller 訂閱 `OnHUDStateChanged` 並呼叫 `ShowState()`；WBP 不自行倒數。準備顯示完整設定時長，Reset pending 顯示 `--″--`，正式剩餘秒向上取整為百分秒。站穩後 ROUND 兩遊戲秒、READY 兩遊戲秒、開戰 FIGHT 半遊戲秒；快照直接取代文字，沒有延遲隱藏回呼。播報由 GameMode 的正式提示與結果事件負責，HUD 重掛只讀快照，不重新播聲音。

四個 Border 為 `PlayerWinInner`／`PlayerWinOuter`／`CpuWinInner`／`CpuWinOuter`，第一勝靠中央、第二勝靠外。WBP 編輯尺寸／位置；Class Defaults 的 `WinColor`／`EmptyWinColor` 編輯亮紅及未亮顏色。`ShowState()` 直接套用正式勝場數，Draw 不亮格。提示顯示正式 `MatchState.DisplayRound`，不使用內部交手編號。

中間結果顯示 PLAYER WINS／CPU WINS／DRAW，第二勝立即改 YOU WIN／YOU LOSE 並保持。`RematchButton` 只在有效終局顯示；Widget 原生初始化只接一次 OnClicked，再透過 `OnRematchRequested` 轉送 Controller。接受 Match Reset 的 pending 快照立刻收起按鈕；一般對戰仍走 GameOnly，暫停與終局選單切 UIOnly。〈回主選單〉及訊息框由 05 加入。教學摘要與 Combat Debug 預設關閉，原開關保留。

三個既有按鈕的 click 由 Controller 在正式受理後播放；開啟訊息框另播 pop。按鈕的滑鼠與鍵盤路徑仍共用原生 OnClicked，模態遮擋或重入遭拒不播。音檔與 UI 專用音量／音高見[玩家控制](Player.md)與[共用 UI](../../UI/README.md)。

[Week 15 規格](../../../../.scratch/week-15-battle-hud/spec.md)、[驗證紀錄](../../../../.scratch/week-15-battle-hud/verification.md)。

## 血條受擊震動與低血量警示（第十七週實作測驗 healthbar-feedback）

來源為 Week 15 課堂實作，測驗頁門檻：血量 > 15% 時受擊震動、≤ 15% 時改 UI 材質。`ShowHealth()` 只把「已初始化、非 `bImmediate`、比上次目標低」視為受擊；開場、回合重設、挑戰 1 半血同步與回血都不震動。

- **震動**：`ShouldShakeHealthBar` 成立時從頭計時，`NativeTick` 以 World 時間推進（暫停為 0），即時層與延遲層一起 `SetRenderTranslation`，偏移 `A × (1 − t/T) × sin(2πft)`；預設 T = 0.25 秒、A = 8、f = 30 Hz，到時長回原位。
- **警示**：每次 `ShowHealth` 以 `IsLowHealth` 更新（含立即同步）。進入時保存原 `WidgetStyle` 與 `FillColorAndOpacity`，即時層 `FillImage` 改為 `LowHealthFillMaterial`（`/Game/Fighting/UI/M_HealthBarCritical`，暗紅↔亮紅每秒約 1.5 次脈動）並把填色改白色；解除（挑戰 3 回血、下一回合補滿）時還原。材質未指定時改紅色填色備援。警示中受擊不震動。
- **參數**：`HealthShakeSeconds`、`HealthShakeAmplitude`、`HealthShakeFrequency`、`LowHealthRatio`、`LowHealthFillMaterial` 在 `WBP_BattleHUD` Class Defaults（Fighting UI | Health Feedback）。
- **測試**：`TndaFighter.Fighting.HUD.HealthFeedback`。
