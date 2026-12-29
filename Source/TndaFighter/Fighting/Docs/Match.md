# 對局與出生模組

## 責任

`AFightingGameMode` 是一名本機玩家對一名 CPU 的開場入口。玩家沿用 Unreal 標準生成與 Possess；GameMode 接續生成 CPU、建立雙向對手配對、設定雙方初始朝向，再建立相機並切換視角。

`BeginPlay()` 會為本機 GameViewport 明確啟用 Unreal 的 FPS 統計顯示。若 FPS 已經顯示則維持開啟，不使用會反向切換狀態的 console toggle；Dedicated Server 等沒有 GameViewport 的環境會略過。

原始碼：`FightingGameMode.h`、`FightingGameMode.cpp`

## 關卡設定

Week 17 起 `GameDefaultMap` 與 `EditorStartupMap` 均為 `/Game/Fighting/entry`；Development 打包執行檔不帶 map 參數會先進主選單。〈開始對戰〉經獨立的 `loading` World 準備後進固定 `stage1`。教師仍可指定 `/Game/Fighting/stage1` 直接 PIE，但 GameMode 會先等待同一必要資源準備結果，才呼叫標準玩家生成與 Possess；角色、相機、HUD 和 viewport 交接完成後才開始 ROUND／READY，直接 PIE 的場地 BGM 於首次 ROUND 提示開始起播，後續每回合同樣從頭重播。

每個戰鬥擂台放置兩個 Player Start Actor，名稱及 `PlayerStartTag` 分別為 `PlayerStart`、`CpuStart`。程式以 Tag 識別，要求每種恰有一個；Actor 顯示名稱和列舉順序不參與選取，PIE 自動注入的 `PlayerStartPIE` 也不計入。

`FindPlayerStart()` 在玩家生成前檢查兩種出生點，忽略 URL 具名入口與 Controller 的 StartSpot 快取，避免繞過固定 Tag 規則。`FinishRestartPlayer()` 先執行父類的 Possess、控制旋轉及玩家預設設定，再以 `CpuStart` 的 Transform 生成 CPU；碰撞策略為 `AdjustIfPossibleButAlwaysSpawn`。生成後建立玩家／CPU 雙向弱對手參照，不接受無效、自身或覆寫既有對手；配對失敗時移除本次 CPU 並停止開場。雙方以生成後的實際位置設定面向彼此的水平朝向，不等待落地。水平位置重合時保留原朝向。

GameMode Blueprint 的 `Class Defaults > Fighting Match > Cpu Class` 必須指定有效、非抽象的 `FightingCpuCharacter` 子類；`BP_FightingGameMode` 使用 `BP_FightingCpuCharacter`。`stage1` 的 CpuStart 保留原 CPU 膠囊中心 `(1800, 1926, 300.0001)`，不是舊 Spawner Actor 的原點高度。

## 相機設定與切換

GameMode Blueprint 的 `Fighting Match > Fighting Camera Class` 可指定相機子類，留空則使用原生 `AFightingCameraActor`。`BP_FightingGameMode` 指定 `BP_FightingCamera`，因此 `stage1` 正常流程會生成 `BP_FightingCamera_C`，並使用該 Blueprint 的構圖預設值。

`FinishRestartPlayer()` 在雙方定位完成後，以 GameMode 為 Owner 建立相機，呼叫 `InitializeForFighters()` 傳入玩家與 CPU。相機完成初始構圖及 SpringArm 插槽更新後，GameMode 才設定 View Target 與 Camera Cut；Controller 停用自動選鏡。構圖公式與參數見 [相機模組](Camera.md)。

## 失敗行為

出生點缺少／重複、玩家型別錯誤或 Possess 後失效、關卡中帶 `ArenaFloor` Actor Tag 的戰鬥區域地面不是恰好一個（出界判定依賴它，見 [Arena](Arena.md)；在 CPU 生成前檢查）、CPU 類別無效或生成失敗、玩家／CPU 配對失敗、Controller 非本機格鬥 Controller、相機類別不可生成或初始化失敗時：

- 以 Error 將關卡名稱與設定說明寫入 Output Log。
- 由 GameFlow 首錯模態指出關卡、GameMode 及 Tag／類別設定，〈確認並結束遊戲〉正常退出；PIE 僅結束遊戲。
- 只有缺少 GameFlow 的 Editor 備援才沿用原生「對局初始化設定錯誤」框，確認後延後停止 PIE。

出生點在登入階段失敗且已交 GameFlow 提示時，`UpdatePlayerStartSpot` 保留登入 Controller，避免 Engine 先因登入失敗銷毀它；不補生出生點或 Pawn，`bStartupFailed` 封住生成與開場，直到使用者確認退出。其他登入錯誤沿用 Engine。此分支尚須本次 PIE 驗收。

同一個 GameMode 生命週期只回報第一次錯誤，之後不接續生成，避免玩家出生重試反覆彈窗。PIE 在找不到出生點後可能嘗試原點備援；`SpawnDefaultPawnAtTransform()` 也會在設定失敗時拒絕生成，其餘情況沿用父類。

Week 17 的準備或角色／相機初始化失敗透過 GameFlow 的共同首錯入口，使請求失效、取消 Handle 並釋放戰鬥表格快取；保留或重建黑幕，以共用 SystemMessageBox 顯示來源及原因。唯一〈確認並結束遊戲〉正常退出，Esc／外點不返回 entry；直接 stage1 PIE 也遵循此流程，只結束 PIE、保留 Editor。訊息框本身失敗走原生提示；可操作對局不會在資源未 Ready 時生成。

標準玩家 Pawn 生成失敗時，沿用 Unreal 的 `FailedToRestartPlayer` 與生成 Log；此路徑不進入本模組的 `FinishRestartPlayer`，不會建立 CPU 或相機。

## 目前限制

本模組只支援一名本機玩家與一名 CPU，先取兩勝；中間回合結算 2.5 遊戲秒後自動沿用物件再戰，整場終局保持到〈再來一局〉請求正式整場重設。正式畫面見 [HUD](HUD.md)。

全部開場步驟成功後才以 `CpuCharacter->NotifyMatchReady()` 通知定位完成；真正戰鬥仍須 `Fight` 資格。Controller 是唯一 StateTree 執行者，非 Fight 停止執行但保留 AI 啟用意圖；Fight 再依意圖及測試移動仲裁。CPU 的攻擊組與接招見 [CPU](Cpu.md)。

## 回合資格與唯一結果（Week 13）

GameMode 從 Round 1／Preparing 開始，驗證雙向配對、同一 World、Possess、本機 Controller 與共用相機 View Target。雙方站穩 ArenaFloor 且不在離地軌跡時，進 Ready 等 2 遊戲秒才進 Fight。Preparing 超過 5 遊戲秒或必要對象失效，沿用錯誤政策並清除等待；正常準備採共用確認框，無 GameFlow 的原生備援才沿用 Automation 無互動框例外。暫停與時間倍率影響 World 時間；流程等待與正式戰鬥倒數分開。

## 正式倒數與到期結算（Week 14）

Week 15 新增 `GetHUDState()`／`OnHUDStateChanged`：Preparing／Ready 使用有效設定時長，Fight 使用正式剩餘值，RoundOver 使用凍結值；向上取整到百分秒，無效／Reset pending 不當作零。保留既有整秒事件，兩種事件共同原子派發，回呼 Reset 排到整批結束後才受理。每幀只發布最新展示值，不補發跳過的百分秒。

合法站穩後保存開場起點，前兩遊戲秒提示 ROUND、後兩遊戲秒提示 READY，滿四遊戲秒開放 Fight；FIGHT 文字保留半遊戲秒。期限沿起點計算，大幀跨過門檻不延長開場、倒數或提示。Widget 不自行計時，結果與 Reset 直接取代提示。

Week 16 的播報由 GameMode 在正式提示與唯一結果時發布，`BP_FightingGameMode.ReceiveAnnouncementCue` 從共用 DA 選 `s_round1`～`s_round5`、READY、FIGHT 或結果音源，再交回 GameMode 的單一 2D 音軌。ROUND 依顯示號選材，同號 Draw 重打依內部回合身分再次播放；#4／#5 只預留。結果依 Draw、RingOut、TimeOver、KO 優先序擇一，新語音取代舊語音。開場大幀只播當下仍有效提示，FIGHT 文字消失不停止語音；Reset／EndPlay 停止播報。音量與音高在 `DA_FightingFeedback` 分開設定，播報暫停時凍結，時間倍率不變調。缺素材只略過該語音，`SetAnnouncementsEnabled(false)` 可在執行期停用而不改正式對局。

`BP_FightingGameMode > Class Defaults > Fighting Match > Round > Round Duration Seconds` 預設 60 遊戲秒，必須有限且大於 0；0 不代表無限。每次 Ready 進 Fight 時重新讀 Class Defaults 並保存絕對 World 時間期限，進行中修改設定只影響下次 Fight。無效設定沿用初始化錯誤政策停止開戰。Preparing／Ready 不耗戰鬥時間，暫停不耗時，慢動作及逐格使用實際 World 遊戲時間。

`GetRoundTimer()` 回傳 `FFightingRoundTimer` 值副本，含 `Round`、`State`、`bResetPending`、`bValid`、`RemainingSeconds`。Fight 值非負；RoundOver 使用結果凍結值。未開始、必要對象失效、Reset 已受理或正在清理時不可用，不把 0 當作未開始。Reset 清舊期限，下次開戰完整起算。

`OnRoundTimerChanged` 在開戰發布完整初值，Fight 只有向上取整秒數變化才通知；卡頓跨秒只送目前值，不補歷史秒。RoundOver 另送一次凍結快照，Reset 受理送不可用／pending，清理送新回合 Preparing。事件帶完整生命週期資料，UI 初次掛載或重新訂閱時先讀 Getter；不得將舊回合快照寫回 Gameplay。同一次時間事件原子派發：回呼內的 Reset 先排入一次，全部訂閱者讀到相同快照；派發收束後於同幀受理並通知 pending，沒有任何遊戲時間前進或新攻防。一般呼叫與結果事件內 Reset 仍立即受理，實際清理一律下一流程 Tick。

`GetLatestRoundResult()` 保留最近已結算值，與 `GetRoundResult()` 的當局值分開；未結算中止不新增或清除它。教學摘要初次接上讀此 Getter，之後以既有唯一結果訂閱更新，跨再戰仍顯示原 HP、成因及凍結秒數。

`SubmitResolvedRound()` 仍只在正式成對幀末接受資料：先完成雙方命中、出界及擊倒，KO／RingOut／DoubleKO／DoubleRingOut／MixedKnockout 優先；沒有既有落敗才於首次達到期限的完整幀末比較目前 HP 整數值。較高者勝、相等 Draw，不比較 MaxHealth 比例，也不提早在 Actor Tick 封住最後一擊。

所有結果保存非負 `RemainingSeconds`，Log 另列 `remaining`、`expired`；快照及 2.5 遊戲秒再戰期限一旦定案就不改寫。TimeOver 唯一敗方成因為 TimeOver、保留 HP，沿用 KnockedOut 清理；勝方本招收尾後 Victory，未攻擊則直接進入。Draw 雙方自然收尾，不設勝敗終態。公開事件前已備妥完整結果與時間，事件重入 Reset 不撤回已定案結果。詳見 [Week 14 驗證紀錄](../../../../.scratch/week-14-round-timer/verification.md)。

共同角色 `IsRoundFight()` 限制移動、推擠、送招、預約、防禦、Hitbox 啟用及新命中／出界。玩家非 Fight 方向快照為 Neutral；CPU 不改教師的 AI 意圖。重力、落地與 RoundOver 當前招式的動畫位移保留。

`HandleWorldPostActorTick()` 先完成雙方命中、出界與待套用擊倒，再向 GameMode `SubmitResolvedRound()` 提交。只接受本回合與本局成員；結果從正式成因及 HP 快照取得，不接收外部勝方。單方 Depleted／RingOut 分別為 KO／RingOut；雙方同幀落敗為 DoubleKO／DoubleRingOut／MixedKnockout，皆 Draw；同角色同幀歸零及出界保留 Depleted。

`GetRoundState()`、`GetRoundNumber()`、`GetRoundWaitRemainingSeconds()`、`GetRoundResult()` 為唯讀資料；無等待回傳 -1，結果以 bValid 區分尚未定案。`OnRoundStateChanged` 每次階段轉移發布一次；`OnRoundResult` 每回合只發布一次值副本。結果 Log 含回合、勝方或 Draw、原因、HP、兩側成因、引擎幀及遊戲時間。RoundOver 清預約與有效 Hitbox，拒絕後續行動、傷害及出界改判，勝方原招收尾後才進 Victory。

實測及重跑入口見 [Week 13 驗證紀錄](../../../../.scratch/week-13-round-flow/verification.md) 與[人工指南](../../../../.scratch/week-13-round-flow/verification-brief.md)。

## 完整重設與自動再戰

Week 17 的 2D BGM 由 GameInstanceSubsystem 跨 World 持有，GameMode 仍依正式 Match 身分發布選曲事件。entry 循環主選單曲；正式流程在 loading 起播 `bgm_stage1`，切至 stage1 揭幕時接續，每次 ROUND 提示開始從頭重播場地曲；直接 stage1 PIE、原地再戰、中間回合、平手重打及手動 Round Reset 都使用相同規則。GameMode 在進入 Ready 階段（前兩秒為 ROUND）發布 Stage cue，強制同曲重播；後續 READY／FIGHT、HUD 刷新與 PAUSE 恢復不重播。第二勝確定後按玩家視角切 `WinBgm`／`LoseBgm`，與 stage 交叉淡化；Match Reset 淡出勝敗曲，下一場 ROUND 開始才重播場地曲。`BP_FightingGameMode.ReceiveBgmCue` 從玩家角色共用的 DA 解析音源、音量與 `BgmFadeSeconds`，交由 GameInstanceSubsystem 播放；預設淡化一真實秒。音樂設為 UI Sound，因此暫停仍播放且淡化繼續，時間倍率不改音高；GameMode EndPlay 只停止本場播報，GameInstance 結束才立即停止共用音軌。`BP_FightingGameMode` 的 `Enable Bgm` 可預設停用音樂，執行期 `SetBgmEnabled(false)` 會淡出當前音軌；缺素材只警告並保留已在播放的音軌。原始 MP3 保留於 `RawContent/bgm`；進場、取消及勝利返回的實際試聽已通過。詳見 [Week 17 驗證](../../../../.scratch/week-17-game-flow/verification.md)。

**殘血危機 BGM（第十七週實作測驗 crisis-bgm）**：`EFightingBgmCue` 末端新增 `Crisis`，`DA_FightingFeedback.CrisisBgm` 指向 `/Game/Fighting/Audio/bgm_crisis`（原檔 `RawContent/bgm/bgm_crisis.ogg`，循環）。GameMode 每幀 `UpdateCrisisBgm()`：只在 Fight 期間、整場未結束時檢查 1P，`ShouldPlayCrisisBgm(HP, MaxHP, CrisisHealthRatio)`（預設 0.2，BP_FightingGameMode Class Defaults 可調）成立就發 `Crisis`，回到門檻以上（挑戰 3 回血）就發 `Stage`；RoundOver 期間不切換，下一回合 Ready 照常發 Stage 自然切回，Win／Lose 照舊。CPU／2P 殘血不觸發；挑戰 1 的 1P 半血開局不到門檻。`BP_FightingGameMode.ReceiveBgmCue` 原本就把 Cue 原樣交給 `ResolveBgmCue`，不需修改。Log：`Crisis BGM: on|off player_hp=… ratio=…` 與 `BGM transition: … role=CrisisBgm`。自動測試 `TndaFighter.Fighting.Round.CrisisBgm`。

Week 15 的 `GetMatchState()` 保存 Match 身分、Player／CPU 勝場、DisplayRound、終局勝方與 FinalRound。`SubmitResolvedRound()` 先保存唯一回合結果、更新比分與整場終局，再通知展示及結果事件；同一交手的重複提交不計分。所有 Draw 均不加分，不限制實際交手次數。第二勝只發布一次 `OnMatchFinished`，清除自動再戰期限。

內部 RoundNumber 每次完整 Reset 都遞增；DisplayRound 只在有勝方的正常自動銜接時加一。Draw 自動重打及手動 Round Reset 均保持顯示號；手動 Reset 不撤回已定案勝場。終局拒絕 Round Reset。

`RequestMatchReset()` 只在整場終局受理，與 Round Reset 共用重入及 pending 護欄；時間事件內延後到整批發布完成才受理。請求不半途改比分，下一流程 Tick 才增加 Match 身分、清勝場與當場／最近結果，DisplayRound 歸一，再執行相同完整角色清理。內部 RoundNumber 持續增加，舊交手提交不能混入新 Match。連按只受理一次；不重生角色、Controller、配對、相機或 HUD。

`GetFeedbackSettings()` 對 Controller 提供配對玩家已指定的共用 DA，未完成配對回傳空；BGM／播報的 Blueprint 取材仍使用各自現有入口。UI click 由 Controller 管理，Match Reset 不停止該短音。

中間 RoundOver 從結果定案起等 2.5 遊戲秒，與動畫是否完成無關；整場終局不排再戰。`RequestRoundReset()` 可中止整場未結束且正常初始化後的四階段；終局、失效對象、初始化失敗及同批重複請求回傳 false。受理立即封住行動，下一個流程 Tick 清理，避免結果／狀態事件重入成對結算；暫停中受理的請求於恢復 Tick 後執行，不改暫停或時間倍率。

`IsRoundResetPending()` 是 BlueprintPure 唯讀 Getter，直接讀已受理尚未執行的 pending；供教學摘要在暫停中說明等待下一幀。它不新增階段、不推導手動／自動原因，也不改受理或清理時序。

受理 Reset 與實際清理都先呼叫 `FightingScenario::CancelForWorld`，取消等待 Fight 或執行中的情境並還原其設定；重複呼叫不重複還原。再沿用雙方角色、Controller、配對、相機及長期訂閱，清攻防暫態、硬直、播放、離地與暫時碰撞、輸入及歷史資料。保存首次碰撞調整完成的 Transform，不重讀 PlayerStart；重設回該站位、面向彼此、滿血並恢復原生重力找地板。共用相機立即重建正常構圖並 Camera Cut，不重生或重新 Possess。

每次實際重設只加一個 Round、清結果並發布一次 Preparing；仍須站穩擂台、ROUND／READY 各兩遊戲秒才開戰。被中止回合不產生結果。Reset 中的事件不能再次受理；播放 instance 身分、CommandBuffer 代次及硬直排程代次使舊事件失效。

## 對戰模式與雙人對戰（第十七週實作測驗）

主選單選到的模式由 GameFlow 帶進 stage1，`AFightingGameMode::InitGame()` 讀一次存為 `ActiveMatch`（見 [GameFlow](../../GameFlow/README.md)）。`IsVersusMatch()` 為 true 時：

- `AFightingCpuController::GetAIControlBlockReason()` 回傳 `Versus`，StateTree 不執行，`tnda.Debug.CPUAI on` 也無法接管。
- `AFightingCpuCharacter::UpdateVersusInput()` 每幀讀本機 1P Controller 的鍵盤：← → 依格鬥攝影機的畫面左右移動並分類 6／4，↑ ↓ 只作出招 8／2，小鍵盤 1／2 在按下當幀經共用 `SubmitCommand` 出 X／Y。按鍵邊緣由角色自行偵測，與 Controller／角色 Tick 先後無關。
- 2P 每幀以 1P 的地面移動參數（MaxWalkSpeed、MaxAcceleration、BrakingDecelerationWalking、GroundFriction）覆寫自己的移動元件，走路速度與 1P 相同；CPU 藍圖原本的 AI 速度不變，只影響本局。
- 防禦改用 1P 的 `EvaluateBackwardGuardEligibility()`（地面、可防禦狀態、方向 4），來源 `PlayerBackward`；CPU 防禦覆寫與 AI 防禦週期不使用。
- `AFightingPlayerController` 加入移除方向鍵的執行期 IMC 副本，1P 只剩 WASD 與手把；`IMC_Combat` 資產不變。
- Battle HUD 回合結果顯示 1P／2P WINS、終局 1P／2P WIN；結果 Log 勝方為 `2P`。勝負資料仍是 Player／Cpu 身分。

限制：1P 專屬的地面推擠沒有移植到 2P，2P 走向 1P 時只會被碰撞擋住。

## 挑戰 1：倒數加倍・半血開局（第十七週實作測驗）

`GetActiveChallenge() == FastTimerHalfHp` 時：

- 時限：`GetEffectiveRoundDuration()` 回傳 Class Defaults 的 `RoundDurationSeconds` × 0.5（60 → 30）；開場 HUD 顯示與開戰期限都改讀它。遊戲速度（TimeDilation）不變，所以是「倒數提早歸零」而不是加速播放。
- 半血開局：`ApplyChallengeStartingHealth()` 在第一回合初始化完成後、以及每次 `ResetRound()` 重設雙方之後，把 1P 的 HP 設為 CPU `MaxHealth` 的一半（`UFightingHealthComponent::SetStartingHealth()`）。1P 上限不變，血條一開場就只有一半；CPU 滿血。Log `Challenge applied: mode=FastTimerHalfHp duration=… playerHp=…/… cpuMax=…`。
- KO、出界、時間到、兩勝、再來一局照一般規則；不修改任何資產。

## 挑戰 2：把鐵壁逼出場（第十七週實作測驗）

`GetActiveChallenge() == IronWall` 時，命中結算經 `AFightingGameMode::ResolveChallengeDamage()` 把打在本局 CPU 身上的扣血量改為 0（Log `Iron wall: blocked damage=… target=…`）；Hitstun／Blockstun 仍取 DamageTable 原值，所以受擊硬直與動作照常，玩家可用連段壓制再以走路推擠把 CPU 逼出場。1P 被打照常扣血。勝負照一般規則：CPU 出界 1P 勝、1P 出界或 KO 則 CPU 勝、時間到比 HP（CPU 必為滿血）。不修改 DamageTable。

場地邊界牆在地面上會擋住所有推擠（見 [Arena](Arena.md)），所以挑戰 2 的 `BeginPlay()` 呼叫 `RemoveArenaBoundaryForChallenge()`：本 World 內所有帶 `ArenaBoundary` Tag 的牆關閉碰撞並隱藏（Log `Iron wall: removed 24 arena boundary walls`）。牆外是 Z=200 的外層高台（不帶 `ArenaFloor`），角色被推過擂台邊緣站上去即依既有規則出界。只影響這個 World，不改 stage1 資產；其他模式進場是新的 World，牆體照舊。1P 被推出去同樣出界。

## 挑戰 3：限時血量戰（第十七週實作測驗）

主選單〈挑戰關卡 → 挑戰3 限時血量戰〉的挑戰種類由 GameFlow 帶進 stage1，`InitGame()` 存入 `ActiveMatch`，以 `GetActiveChallenge()`／`IsTimedHpBattle()` 查詢；整個 World 不變，再來一局也保留；直接開 stage1 一律為 None。

| 條件 | 一般對戰 | 限時血量戰 |
|---|---|---|
| 每回合時限 | `RoundDurationSeconds`（60 秒） | `TimedHpRoundSeconds`（預設 30 秒，BP_FightingGameMode Class Defaults > Challenge） |
| 命中後 HP ≤ 0 | KO，對手得分 | 不 KO；血條停在 0，離開受擊硬直後於 `ChallengeRefillSeconds`（預設 1 秒）內補滿並續戰 |
| 單方／雙方出界 | 出界方輸／平手 | 平手，不計分，播 DRAW，回合重打 |
| 時間到 | 比剩餘 HP | 比本回合**累計傷害**（打中對方的傷害值，對方 HP 為 0 時照樣計入；被格擋不算），多者勝、相同平手 |
| 兩勝、再來一局 | 原規則 | 相同 |

`SubmitResolvedRound()` 先用 `ResolveRoundResult()` 算一般結果，再交給純函式 `ApplyChallengeToRoundResult()`：限時血量戰把 RingOut／DoubleRingOut 改成 Winner=None、bDraw=true，原因與成因保留 RingOut，所以 Log 會是 `draw=1 reason=RingOut`。時間到（`Reason=TimeOver`）則以 `SubmitResolvedRound()` 傳入的雙方累計傷害重新決定 Winner／bDraw，敗方成因為 TimeOver、平手雙方為 None；Round result Log 追加 `player_damage=`／`cpu_damage=`。

累計傷害（timed-hp-damage-score）：`AFightingCharacter::TryApplyHit()` 的一般命中扣血後呼叫 `RecordChallengeDamage(攻擊者, 傷害)`，只在挑戰 3、Fight 期間、攻擊者是本局 1P 或 CPU 時累加並記 `Damage score: attacker=1P|CPU|2P damage= total= opponent_total=`；格擋分支提早返回，不計分。第一回合初始化與 `ResetRound()` 都會歸 0。HUD 由 `GetHUDState()` 帶出 `bShowDamageScore`／`PlayerDamageScore`／`CpuDamageScore`，見 [HUD](HUD.md)。角色的 `ResolveMatchOutcome()` 與攻擊收尾在本回合已定案平手時不進 Victory，出界平手的另一方不擺勝利姿勢。自動測試 `TndaFighter.Fighting.Round.ChallengeRules` 涵蓋上述規則與回滿介面。

新增挑戰時：在 `ApplyChallengeToRoundResult()` 或命中結算依 `GetActiveChallenge()` 分支，不要改動一般模式的 `ResolveRoundResult()`。

## 教師回合展示與唯讀資訊

非 Shipping 提供 `tnda.Debug.RoundScenario player_ko|cpu_ko|double_ko|timeover_draw|player_timeover_win|cpu_timeover_win|ko_at_timeout|reset`。三種 KO 只在有效配對、Controller、共用相機及 Fight 受理，設置低血量、安全站位後經正式 6X 動畫、Hitbox、命中與幀末結算產生結果。`double_ko` 同幀送雙方攻擊；未取得實際雙 KO 就回報失敗，不補造結果。`reset` 呼叫正式 `RequestRoundReset()`，整場未結束的正常四階段可受理；整場終局、錯誤初始化與同批重複請求拒絕。

三種純到期情境等雙方站穩後，以正式生命值介面建立正值 HP，再把當局期限縮至一遊戲秒；不改 Class Defaults。完成時核對正式結果的 Round、Winner、Draw、Reason、HP、成因與凍結時間。剩餘不足一秒的自然回合拒絕受理；替換既有縮時情境則依還原後的原期限判斷。取消尚未定案的同局時還原原本絕對期限，不補回經過的時間；結果定案後不改凍結資料，次局仍從完整設定時間開始。

`ko_at_timeout` 等正式 6X 非格擋命中才縮至零，仍由同幀所有命中與出界處理完成後提交唯一 KO。Log 的 `RoundScenario hit-expiry` 及 `RoundScenario exact` 保存同一 Round、命中／到期／結果幀與 HP；幀號不符即失敗，不能以相近時間或既有 KO 冒充精確同幀。2.5 遊戲秒等待與下一局長度不變。Reset 在幀末提交前受理會封鎖當局；提交後受理只排入清理，保留最近已發布結果。

RoundScenario 與 FrameScenario 共用單一執行者；合法取代先停止並還原舊設定。Round 暫時停用 AI、防禦與 CPU 測試移動，並在玩家 Controller 增加一層移動忽略，阻止長按後退改成格擋。完成、失敗、逾時、off、Reset 或 WorldCleanup 都撤回自己的一層並還原教師設定；不重設教師原有輸入控制、時間倍率或暫停。取消使用 `tnda.Debug.FrameScenario off`。

`GetRoundDebugText()` 由正式唯讀資料組出 `Round | RoundState | RoundWait | RoundTimer`，Combat Debug 左面板與雙方 PrintFighters 共用它。RoundWait 是流程等待，Fight／整場終局為 `n/a`；RoundTimer 保留六位小數，未開始與 pending 標 n/a，RoundOver 附 frozen。PrintFighters 畫面將回合資料另起一行，Log 保留一行。教學摘要使用向上取整秒數，不反推正式結果。轉移、結果與重設 Log 仍由 GameMode 各發布一次；Week 15 正式呈現另見 [HUD](HUD.md)。
