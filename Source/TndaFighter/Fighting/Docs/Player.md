# 玩家模組

## 責任

`AFightingPlayerController` 負責本機玩家的 Enhanced Input 與實際格鬥視角查詢；`AFightingPlayerCharacter` 繼承共同的 `AFightingCharacter`，接收移動輸入，並把輸入方向換算到目前畫面座標。

原始碼：`FightingPlayerController.h/.cpp`、`FightingPlayerCharacter.h/.cpp`

## Controller 設定

stage1 的 Esc 暫停 UI 由 BattleHUD 內建暫停層呈現；Controller `ShowPauseMenu` 管理 World 暫停並推入暫停模態層；`ClosePauseMenu` 只解除本選單取得的 World 暫停並彈出該層。輸入模式、游標與原結算選取由[介面層堆疊](../../UI/README.md#介面層堆疊)集中復原；Controller 不保存回焦指標。結算預設〈再來一局〉，暫停預設〈離開〉；兩層都以 Battle HUD 為根，按鈕回呼須持有仍可操作的頂層憑證。〈離開〉走 `HandleResumeRequested`；暫停及結算的〈回主選單〉共用 `HandleMenuRequested`，清理暫停後沿用 entry 導覽。已有系統訊息、暫停層、載入交接或未收尾的除錯逐格時拒絕新暫停請求。HUD 來源失效與 EndPlay 清理兩種介面，避免留下暫停。SystemMessageBox 的一般訊息在暫停層存在時也拒絕開啟。

Controller 訂閱 BattleHUD 的 `OnSelectionChanged`，暫停／結算有效且 UI 音效啟用時播放共用 Select 短音；事件在 HUD 移除或重接前解除，聲音沿用 `UiAudioComponents` 停止及 EndPlay 清理。焦點提示與鍵鼠操作由 [Battle HUD](HUD.md) 管理。

`ShowSystemMessageBox(Title, Message, Confirmed)` 提供共用單確認模態入口，`SystemMessageBoxClass` 仍在 Controller Blueprint 指定 WBP。Controller 轉呼叫堆疊 `ShowMessage` 並只保存 `MessageLayer` 憑證；Widget、確認 delegate、背景停用與輸入焦點都由堆疊管理，Controller 不再包含 UIOnly／GameOnly 或回焦指標。活動模態期間停用底層 HUD，UIOnly 焦點在確認；重複請求由堆疊拒絕且不覆蓋原憑證。確認先彈出、移除模態及恢復開框前的實際結算選取，再由 Controller 播放確認音效並執行一次行為；行為可以重新開框。來源失效、離開結果或 EndPlay 彈出憑證並丟棄舊行為。Week 17 的 `HandleMenuRequested` 已直接釋放當場資源並返回 entry，不經模態提示；詳見 [共用系統訊息框](../../UI/README.md)。

Week 16 的 UI 短音從玩家與 CPU 共用的 `DA_FightingFeedback` 選取 `UiClickSound`／`UiPopSound`，`UiVolume`／`UiPitch` 可獨立調整。再戰只在 `RequestMatchReset()` 受理後播 click；回主選單成功受理時播 click 並直接離場；共用訊息框仍在其他用途的成功開框時播 pop、有效確認時播 click。缺素材僅警告一次並略過聲音。`SetUiSoundsEnabled(false)` 停止既有短音，但不阻止操作；聲音設為 2D UI 音效，暫停與時間倍率不變調，一般短音由 Controller EndPlay 清理；回主選單 click 跨切圖自然播畢、自動銷毀，戰鬥 Reset 不截斷再戰 click。

## Week 16 表現預覽

Development／Test PIE 或本機遊戲的 Console 使用 `tnda.Debug.PlayFeedback hit|block|trail [1|2|3]`、`tnda.Debug.PlayFeedback landing`、`tnda.Debug.PlayFeedback stop`。命中、防禦與拖尾省略招式時預設第 1 招；1／2／3 依 `DA_FightingFeedback.AttackSounds` 的 Montage 順序，分別對應右手 X、左手 Y、右腳 6X。大小寫不拘。`landing` 與 `stop` 不接受第二參數；未知種類、非 1～3 的索引及多餘參數會寫 Warning／用法，不會取代現有預覽。沒有本機 Fighting World、共用 DA、對應 Montage 或任何可播素材時也只警告並保留現有預覽。

Controller 先檢查參數與素材，再於目前攝影機前方 300 cm 建立一個無碰撞 `AFightingFeedbackPreviewActor`。Hit／Block 以正式 `ResolveHitFeedback` 選材，落地用 `ResolveLandingFeedback`，拖尾用 `FindAttackTrail`；落地預覽先向下追蹤 WorldStatic 可行走地面，找不到時警告並保持現有預覽；聲音與 Niagara 採正式流程使用的世界座標播放 API。拖尾系統附在獨立展示 Actor 上，0.6 遊戲秒內依招式移動：右手向右上、左手向左上各 140 cm 弧線與 110 cm 高，右腳向右平掃 180 cm 並下探 70 cm，使 Ribbon 留下軌跡。預覽不呼叫命中、傷害、著地或結果入口，不碰角色與比分；預覽自然 2 遊戲秒結束。新預覽取代舊預覽、`stop`、Round／Match Reset 或 EndPlay 都會停止其聲音／Niagara 並銷毀展示 Actor。暫停時 Actor 的移動與壽命停止，時間倍率改變預覽的遊戲秒進度。正常攝影機可視性與聲音品質仍須人工確認。

Controller 以 `BattleHUDClass` 建立單份正式 Battle HUD。`RefreshBattleHUD()` 先解除舊按鈕與資料來源，再依玩家與固定對手補讀 HP 快照及訂閱正式生命值事件；開場配對完成、BeginPlay 與回合階段轉移會呼叫，沒有 Widget Tick 或屬性 binding 輪詢 HP。HUD 移出 viewport 後可由相同入口重新掛載並恢復結果焦點；來源失效丟棄舊畫面前已解除操作回呼。EndPlay 沿用相同解除路徑並移除 HUD。版面與資料分工見 [Battle HUD](HUD.md)。

整場終局的正式快照讓 Controller 推入結算層，由[介面層堆疊](../../UI/README.md#介面層堆疊)套用 UIOnly、顯示游標並聚焦再戰按鈕；同一狀態的重複通知不搶焦點。按鈕只轉送 `RequestMatchReset()`，pending 快照收起操作並彈出結算層；堆疊空了才回 GameOnly／隱藏游標。Controller 清按鍵避免確認鍵殘留。Preparing／Ready 仍由正式回合資格限制戰鬥；不清除教師額外加入的輸入忽略層。新 Match 清掉教學摘要留存的前場結果，Round Reset 則保留。

`DefaultMappingContexts` 內的 Enhanced Input Mapping Context 會以優先權 `0` 加入本機 `LocalPlayer`。遠端 Controller 不會掛載本機輸入。

`AFightingPlayerController` 在建構時停用 `bAutoManageActiveCameraTarget`，避免標準玩家初始化覆寫 GameMode 指定的視角。相機建立及類別設定由 [GameMode](Match.md) 負責；Controller 不保存另一份相機參照，`IsFightingCameraActive()` 與 `GetFightingCameraRotation()` 直接查詢實際 View Target。

## 移動輸入

正式 HUD 的時間與開場提示以 `GetHUDState()` 初始化，之後只接 `OnHUDStateChanged`，不以 Controller Tick 更新；重接及 EndPlay 一併移除舊來源事件。

Week 13 起，Preparing／Ready／RoundOver 的 `DoMove()`、即時方向取樣、防禦及共同送招入口皆先要求 Fight，方向快照維持 Neutral；`CloseRoundCombat()` 在結算當下就清方向。Fight 後持續按住的移動軸重新取樣，攻擊仍只綁 Started，非 Fight 被拒絕的按下不補發，需放開再按。這個回合資格位於下述角色戰鬥狀態之前。

`AttackAction`／`AttackAction2` 在 Class Defaults 指定 Boolean 攻擊動作，以 `Started` 分別向 `SubmitCommand` 送出 `X`／`Y` 及當下方向集合；未指定時不建立無效綁定。每次按下只嘗試一次，長按不連發也不刷新預約期限。共用入口區分拒絕、已預約、已起招；依本招 Link 與時間決定是否接受預約或立即接段，規則見 [共同角色](Character.md)。兩個事件依 Enhanced Input 回呼到達順序處理，不把 X+Y 當成一招。

`BP_FightingPlayerCharacter.AttackAction` 指向 `/Game/Fighting/Input/Actions/IA_Attack1`，`AttackAction2` 指向同目錄的 `IA_Attack2`。`IMC_Combat` 保留 WASD、鍵盤方向鍵、左類比搖桿（`Gamepad_Left2D`）與十字方向鍵的 13 筆 `IA_Move` 映射；U／`Gamepad_FaceButton_Left` 對應 `IA_Attack1`，I／`Gamepad_FaceButton_Top` 對應 `IA_Attack2`。兩個 IA 均為 Boolean，沒有 Hold／Pulse 或其他 Trigger，共 17 筆 mapping。

十字方向鍵沿用鍵盤四方向的軸向設定：

| 搖桿按鍵 | UE Key | `IA_Move` 輸出 | Mapping Modifier |
|---|---|---|---|
| 十字上 | `Gamepad_DPad_Up` | `(0, 1)` | `SwizzleAxis`（YXZ） |
| 十字下 | `Gamepad_DPad_Down` | `(0, -1)` | `SwizzleAxis`（YXZ）、`Negate` |
| 十字左 | `Gamepad_DPad_Left` | `(-1, 0)` | `Negate` |
| 十字右 | `Gamepad_DPad_Right` | `(1, 0)` | 無 |

攻擊的 `SampleAttackDirections()` 直接讀 `UEnhancedPlayerInput::GetActionValue(MoveAction)`；UE 已完成所有 Action 的當幀合成才開始事件回呼，不能使用回呼結束後才更新的 Component value binding，也不讀上一幀 `DoMove` 快照。`IA_Move` 使用 Cumulative，A+D／W+S 抵銷的軸不提供方向。X 軸依當下攝影機右向與雙方位置判為 6／4，Y 正／負分別為 8／2；斜向可同時提供兩個條件。換邊後重新判定，鬆開方向後不保留輸入歷史。

戰鬥狀態不可行動（`Attacking`、`Hitstun`、`Blockstun` 等）時，`DoMove()` 仍依當下輸入更新 4／6／Neutral，再阻擋 `AddMovementInput()` 並清除推擠意圖。持續按方向時，完整淡出解鎖後下一次正常輸入更新恢復移動；已鬆鍵則保持 Idle。`UnPossessed()` 清除待消耗輸入、推擠意圖與方向，並請求原攻擊淡出；玩家沒有 Controller 時不能出招。

Controller 的正式 `IsMoveInputIgnored()` 同時限制 DoMove 與即時 MoveAction 讀取，輸入及後退防禦回 Neutral。RoundScenario 取得一層忽略並在任何停止路徑釋放自己的層，不清除教師原有控制層。

`MoveAction` 輸出 `Vector2D`，X 代表左右，Y 代表前後。`AFightingPlayerCharacter::DoMove()` 讓硬體輸入與 Blueprint／UI 共用同一套方向換算。

共用攝影機啟用後，移動方向以實際攝影機的水平旋轉為準；View Target 不是有效格鬥相機時，角色改用 Controller Rotation。兩種路徑都只使用 Yaw，避免攝影機俯角產生垂直移動分量。

目前原生類別綁定 `MoveAction`、`AttackAction` 與 `AttackAction2`，Blueprint EventGraph 為空；未綁定 Look 或跳躍輸入。跳躍構圖驗證使用既有 `ACharacter::Jump()`。

## 4／6 相對方向快照

`DoMove()` 保留原本的攝影機相對世界移動；它只在完成世界方向換算後，將本次移動方向交給共同基底分類。玩家保存 BlueprintReadOnly 的 `CurrentRelativeDirection`，並只在語意改變時透過 `OnRelativeDirectionChanged` 發布新值。換邊不會主動重算或改寫先前通知；仍按住或再次觸發輸入時，才依當下配對位置產生新值。`MoveAction` 的 `Completed` 或 `Canceled` 會把目前值設回 `Neutral`。

| 玩家畫面位置 | A／畫面左 | D／畫面右 |
| --- | --- | --- |
| CPU 左側 | `Backward4` | `Forward6` |
| CPU 右側 | `Forward6` | `Backward4` |

純 W／S 在正常構圖下與對手方向垂直，因此為 `Neutral`。斜向輸入不依按鍵名稱硬編碼，而是沿用世界移動方向對對手方向的 `±0.1` Dot Product 門檻。對手方向尚未有效時也會回到 `Neutral`，不以角色旋轉或固定世界軸猜測。

### 命中當下的後退防禦

方向快照只供移動與顯示；玩家的防禦意圖 `EvaluateDefenseIntent()` 每幀與命中當下都重新讀取 `UEnhancedPlayerInput` 的 `MoveAction` 值，並以當下雙方位置投影成 4／Neutral／6（`GetBackwardGuardBlockReason()` 提供同一優先序的不成立原因）。玩家在 CPU 左側按 A、右側按 D，即為相對後退 4；A＋D 抵銷，後退斜向與類比沿用同一門檻。換邊後必須改按新的後退鍵，舊的 `CurrentRelativeDirection` 不能取得防禦。

玩家還必須有 PlayerController 控制、落地，且戰鬥狀態非 `Attacking`、`Hitstun`、`KnockedOut`／`Victory`（原因欄以狀態名回報）；`Blockstun` 中仍可成立，因此可連續格擋，第二擊落在 Blockstun 內時直接再防並重新起算；放開、改按前進或換邊未換鍵時，下一擊正常扣血並由 Hit 反應取代。按住後退本身不播放動畫，只有命中結算成功才播放 `AM_Def`；HP 歸零那一擊進入 `KnockedOut`，之後沒有防禦。

`KnockedOut`／`Victory` 後 `DoMove` 與攻擊鍵都無效（`IsCombatStateActionable` 為 false、`SubmitCommand` 回 Rejected），角色只持續自動面向並停在結束動作末幀。意圖成立且角色原本可為 `Neutral` 時，戰鬥狀態成為 `Defending`：可後退行走、可起手出招、不播動畫；放開或改按其他方向立即回 `Neutral`。攻擊收尾與硬直到期都以 Neutral 假定狀態評估意圖後一次轉移到 `Neutral` 或 `Defending`（Log 只有一行），不會多停一幀在 Neutral。

## 角色面向與動畫責任

玩家停用 `bUseControllerRotationYaw` 與 Character Movement 的移動方向轉身。Actor Yaw 由 `AFightingCharacter` 依固定對手配對統一控制；第一次有效方向立即對正，後續換邊平滑轉向。離地、播放 Montage 或使用 Root Motion 時不覆寫 Actor Rotation，恢復一般地面狀態後再追向。

`ABP_Manny_Combat` 只讀取 Character、Movement Component、Velocity、Ground Speed、Is Falling 與 Direction 等 Gameplay 結果來選擇 Pose。它不寫入 Actor Rotation，也沒有另一套依世界位置判斷左右面向的規則；Mesh 的相對旋轉仍只負責 Manny 資產軸向，不代表 Gameplay 面向。

## 回合流程教學摘要

Development／Debug 類組態的本機 Fighting Controller 預設關閉六行教學摘要，獨立指令為 `tnda.Debug.ShowRoundDebug on|1|off|0`，不新增快捷鍵，也不改 Combat Debug／Camera Debug、CPU 意圖或時間設定。Test／Shipping 不註冊這份顯示路徑；唯讀 `GetRoundTeachingDebugText(DisplayState)` 返回空文字與 Unsupported。

當前回合、四階段與等待取自 GameMode，Preparing 顯示等待就緒／站穩與準備逾時；Ready 是開戰倒數，RoundOver 是距離重設，全部採遊戲秒；Week 14 的 Fight 正式倒數與流程等待分開，向上取整顯示。雙方 HP 與 CombatState 每次重讀正式角色資料；未就緒使用占位。

第 4～5 行只使用 GameMode 的正式 OnRoundResult 值副本；BeginPlay／補接有效 GameMode 時由 GetLatestRoundResult 初始化。標示「最近已結算 Rn」、勝方或 Draw、整體原因及雙方結算 HP／各自成因；沒有結果時明示尚無，並以不適用占位。Controller 只保存一筆，跨自動／手動 Reset 及 off 保留，新正式結果才替換；GameMode 在 Reset 清除當局結果，另保留最近已結算副本。R1 定案、R2 未定案中止後，R3 仍標 R1，不稱上一回合。出界不減 HP，雙方出界及混合原因的 Draw 不由當前 HP 猜測。

同一 GameMode 只訂閱一次；off 只停止繪製，正式結果照常更新。EndPlay 解除自己訂閱、清空值副本及訊息；重開 PIE 沒有前次結果，Round Reset 不重綁。此副本是展示記憶，不是另一個回合結果來源或歷史列表。

Controller Tick 在暫停期間持續更新單一專用 key（低 32 位 `0x524E4442`），以 1.5 倍字體提交引擎左上訊息區。重設受理後，等待列優先顯示「重設已受理，等待下一幀」；讀正式 `IsRoundResetPending()`，拒絕不造提示，實際 Reset 後清除。

每個 World 只允許本機 Player 0 寫入。同一 Engine 有多個有效 PIE／Game World 時回傳 MultiWorld 並移除摘要，Editor／EditorPreview 不計入。引擎 `GAreScreenMessagesEnabled`、`bEnableOnScreenDebugMessages` 或 `bEnableOnScreenDebugMessagesDisplay` 關閉時回傳 GlobalMessagesOff，不修改其設定。功能 off 回傳 Off；抑制保留原開啟意圖與本 World 結果觀察，恢復資格後自動更新。資格轉移才記 Log，不逐幀記錄。

關閉與 EndPlay 只清自己曾提交的 key／訂閱／副本；非寫入者不移除別人的訊息，既有熱鍵與 PrintFighters 保留。固定 key 不保證固定座標，臨時訊息會把摘要下推；與完整 Combat Debug 面板同開可能遮擋，保留既有面板排版。

1280×720、1920×1080 已核對完整必要文字及真實 Y 格擋的 Frame Bar；摘要維持 1.5 倍。主要回合講解單開摘要，攻防條帶觀察可同開 Combat Debug，左右完整文字面板的重疊仍為已知限制。臨時訊息下推摘要，任意訊息量不保證無遮擋。

唯一唯讀觀察入口回傳文字與顯示狀態；Visible 代表允許提交，不能代替像素驗收。Development 已測 Editor binary `-game` 的真實 Game World，沒有新增封裝驗收；Test／Shipping 與 Debug 類組態僅靜態查核。[規格](../../../../.scratch/round-flow-teaching-debug/spec.md)、[驗證紀錄](../../../../.scratch/round-flow-teaching-debug/verification.md)、[教師操作指南](../../../../.scratch/round-flow-teaching-debug/verification-brief.md)。

## Combat Debug Draw

玩家 Class Defaults 的 `Fighting Debug > Show Combat Debug` 預設為關閉。可在 PIE instance 勾選，或在執行中的非 Shipping PIE／遊戲 Console 輸入 `tnda.Debug.ShowCombatDebug on`（也可用 `1`）開啟、輸入 `tnda.Debug.ShowCombatDebug off`（也可用 `0`）關閉，即可用一幀一刷的 Debug Draw 觀察共同資料，不需要 Debug UI 資產。Console 指令直接修改 Player 0 instance 既有的 `bShowCombatDebug`，不改寫 Blueprint Class Defaults；參數不是 `on`／`1`／`off`／`0`、目前不是遊戲 World，或 Player 0 不是 `AFightingPlayerCharacter` 時，會在 Output Log 說明原因。

Combat Debug 只顯示戰鬥幀相關資訊：下列判定標記、上方的 [Frame Bar](#frame-barweek-11) 與左右兩側的文字面板。攝影機與操控方向的幾何改由 [Camera Debug Draw](#camera-debug-draw) 顯示。

Round Flow 的 Round、RoundState、RoundWait、RoundTimer 與雙方 PrintFighters 取自 GameMode 同一段唯讀文字。RoundWait 是流程等待；RoundTimer 顯示正式倒數六位小數、frozen 或 not started／reset pending n/a。教學摘要將倒數向上取整，和流程等待分開；RoundOver 保留凍結值，受理 Reset 優先顯示重設待處理。最近結果跨再戰保留原 HP／成因／結算剩餘時間，重新接上先讀 `GetLatestRoundResult()`，不以新局滿血取代舊結果。PrintFighters 的畫面回合資料分行，Log 仍為一行。

- 橙色／洋紅色短線：分別為玩家／CPU 本幀實際檢查的連續命中軌跡；只有開啟除錯時才收集線段，不影響 Gameplay 候選。
- 青綠色膠囊：雙方常駐的 4 個 Hurtbox（Week 07）；橙色球：Active 階段開啟中的 Hitbox；紅色粗線膠囊加 `HIT <部位>` 紅字：剛被命中的對手 Hurtbox，命中後維持 0.5 秒。
- 文字以兩個直式半透明面板貼齊畫面左右兩側並靠底（Canvas 回呼，與 `ShowDebug` 同機制，不受 on-screen messages 開關影響）：左側是 1P 面板（綠色標題），右側是 CPU 面板（橙色標題），中間留給角色與 Hurtbox；文字不再跟隨角色頭頂。
  - **排版**：一個欄位一行，欄位名一欄、值一欄各自對齊，欄位縮排在分段標題下，分段之間留半行。分段依序為角色名（大字：`State`、`Stun`、`HP`）、`Attack`（`Phase`、`ID` 與指令、`Frame`）、`Link`（`Crossed`、`Preorder`、`Window`、`Buffer`；`Crossed` 只在本招帶離地段時為 yes／no，其他招式為 n/a，見 [Character 的越過後接招](Character.md#越過後接招adr-0009)）；1P 再加 `Input`（`Relative`、`Desired Yaw`）與 `Guard`，CPU 再加 `AI`（首欄 `Stage`）與 `Defense`（首欄 `Phase`）。
  - **顏色**：欄位名灰色、值白色；`OPEN`／`yes`／`on`／`Ready` 綠色，`closed`／`no`／`off`／`None`／`Idle` 暗灰，非 Ready／None 的 `Reason` 黃色（有東西正在阻擋）。戰鬥狀態與攻擊階段沿用 Frame Bar 色系：Startup 綠、Active／Attacking 紅、Link／Recovery 黃、Hitstun／Blockstun 紫，Defending 青。
  - **時間**：[除錯熱鍵](#除錯熱鍵)的時間狀態橫向一行，獨立貼在 1P 面板正上方，`PAUSED` 為黃色。
  - 面板高度只由欄位數決定；值欄寬「只增不減」，數值變短時不縮回，面板不會每幀跳動（紀錄保存在玩家角色上，重開 PIE 重新累積）。
  - 座標與文字量測都以 DPI 換算（`StrLen` 的 DPI-aware 結果是實體像素，須除回 DPI），PIE 視窗 125% 縮放時欄位仍對齊、面板貼齊邊緣。CPU 面板約 28 行，視窗很矮時會超出上緣，也可能蓋到右上角的 `stat fps`。
  - Guard、AI、Defense 分段拆自 `GetBackwardGuardDebugText`／`GetAIDebugText` 的既有字串，字串格式不變，Log 與自動測試照舊比對。
- `State` 為戰鬥狀態（擊倒時附上成因，例如 `Knocked Out (Ring Out)`）、`Stun` 為硬直剩餘遊戲秒（無硬直為 0）；Frame 為素材位置乘 60，Buffer 包含按下時方向與剩餘遊戲秒數。Link 階段在 Enable 前 Window 仍 closed，Enable 到 Disable 為 OPEN（各招幀數見 [Combat](Combat.md#正式-montage-的幀表week-11-定稿)）；Disable 起為 Recovery。沒有攻擊時顯示 Idle，沒有預約時 Buffer 為 none。
- 開啟 `Log LogTndaFighter Verbose` 可查看預約接受／覆寫、拒絕、消耗、階段切換與清理原因；只有狀態事件記錄，不逐幀輸出。
- CPU 另提供唯讀 `AI` 階段、`Intent`、水平 `Distance`、`Near`、最近選中 `ID`、遊戲秒 `Wait`、`Reason`，以及 `Defense` phase、`Observed`、`Sequence`、`Roll`、`Ready`、`Override` 與防禦意圖 `DefIntent`；控制原因與操作見 [CPU 教學步驟](Cpu.md#教學操作與-debug)。玩家行顯示即時方向、後退防禦資格／原因、目前 `DefIntent` 來源與最近一次 Guard 來源或 Hit。Debug 關閉時移除該角色的螢幕訊息，不參與 CPU 選招、防禦或控制仲裁。

### Frame Bar（Week 11）

Combat Debug 開啟時，畫面上方置中會出現上下兩條 Frame Bar（位在左右兩側 Debug 面板之間）：上面是 1P，下面是 CPU。兩條從同一個 X 起點開始，逐格比較就能看出誰先恢復。

- **格子**：每格一個設計幀（1/60 遊戲秒）。格數以序列起點到本次取樣的遊戲時間換算，加上攻擊時間共用的邊界容差（1e-4 秒），固定 60Hz 步進下也不會少一格。
  - Startup 綠色，只有 Hurtbox；Active 紅色，Hitbox 啟用。
  - Link 與 Recovery 黃色（The Three Phases 的「後搖」）；接招窗口（Enable～Disable）在黃格上緣多一條白線。
  - Hitstun 深紫、Blockstun 淺紫；可行動（待機或防禦）為半透明灰。
- **伸縮**：總寬固定 240 px，格數少時每格 8 px，多時縮窄，讓整段序列放得下；格寬小於 3 px 時改為連續色帶。
- **序列與保留**：任一方離開可行動時開始新序列並清掉上一段，雙方都可行動後停止。結果保留到下一次攻防開始，方便講解。
- **幀優勢數字**：顯示在每條 Bar 右側，各自是自己的視角（有利藍色 `+N`、不利紅色 `-N`、平手白色 `0`），數值來自共用規則層的 `LastFrameAdvantage`（見 [Combat](Combat.md#幀優勢與命中分類week-11)）。只顯示屬於目前序列的定案結果，所以連段中間不會殘留上一段的數字。
- **命中分類標籤**：命中出招中的角色時，受擊方頭頂顯示約 1 秒：`破招 COUNTER HIT`（橘）、`截擊 INTERRUPT`（青）、`確反 PUNISH COUNTER`（紅）。
- **取樣**：`FWorldDelegates::OnWorldTickEnd` 在每個 World Tick 結束時取樣，此時命中、硬直與收招都已結算完畢。
  - 新序列以上一個 Tick 的時間為起點，起手當幀算作第 1 格，所以「第 N 幀出判定」會畫成 N−1 格綠色。
  - 低幀率時一次 Tick 跨越多幀，會用同一類別補滿格子；30 FPS 下可能與 60 FPS 差 1 格。
  - 關閉 Combat Debug 時仍會取樣，開啟當下就看得到最近一段攻防。
- **測試入口**：`GetFrameBarTrackText(0|1)` 以一格一字元輸出（`.`、`S`、`A`、`R`、`L`、`H`、`B`），供 PIE 腳本核對。

實作在 `FightingFrameBar.h/.cpp`（純邏輯：格子分類、顏色、寬度、共用時間軸紀錄器）與 `AFightingPlayerCharacter::SampleFrameBar`／`DrawFrameBars`。Frame Bar 只讀狀態，不參與任何判定。

Shipping 組態不執行繪製。這個開關只觀察 Gameplay 結果，不建立自己的方向、配對或旋轉判定。

## Camera Debug Draw

玩家 Class Defaults 的 `Fighting Debug > Show Camera Debug` 預設為關閉，與 Combat Debug 互相獨立。非 Shipping 的 PIE／遊戲 Console 輸入 `tnda.Debug.ShowCameraDebug on|1|off|0`，或按右 `Ctrl` + `F11` 切換；指令只修改 Player 0 instance 的 `bShowCameraDebug`，失敗原因的 Log 與 Combat Debug 指令相同。

- 黃線：玩家目前保存的對手參照。
- 青色球：雙方戰鬥中點。
- 洋紅箭頭：目前攝影機的螢幕 X 軸。
- 綠箭頭：玩家最後有效對手方向。
- 藍箭頭：`DesiredFacingYaw`。
- 玩家上方的小球：灰色為 `Neutral`、紅色為 `Backward4`、綠色為 `Forward6`。

## 除錯熱鍵

非 Shipping 組態中，`AFightingPlayerController::SetupInputComponent` 以 C++ 直接綁定下列按鍵，不經 Input Action 或 `IMC_Combat`；Shipping 組態整段不編譯。綁定設為暫停中仍執行。規格見 [除錯熱鍵規格](../../../../.scratch/debug-time-hotkeys/spec.md)。

| 按鍵 | 行為 |
| --- | --- |
| `Space` | 暫停／恢復切換。使用引擎的 World 暫停狀態，與 Console `pause` 互通；硬直計時器、CommandBuffer 期限與 CPU 等待在暫停中不流逝。 |
| 小鍵盤 `+`／`-` | 時間倍率在 ×0.125、×0.25、×0.5、×1、×2、×4 之間上／下移一格，到兩端停住。以 `SetGlobalTimeDilation` 寫入 World，硬直、CommandBuffer 與動畫等比縮放；目前倍率不在檔位上（例如 Console `slomo 0.3`）時先對齊最近檔位（對數距離）再移動。暫停中也可調整，恢復後沿用。重開 PIE 回到 ×1。 |
| 右 `Ctrl` + `F12` | 切換 Combat Debug：讀 Player 0 目前的 `bShowCombatDebug`，以相反值執行 `tnda.Debug.ShowCombatDebug on|off`，與 Console 指令共用同一狀態與同一條路徑（雙方 Combat Trace 同步）。F12 按下時必須按住右 Ctrl 且未按住左 Ctrl；左 Ctrl + F12 與單獨 F12 不動作。暫停中也可切換，面板立即出現或消失。 |
| 右 `Ctrl` + `F11` | 切換 [Camera Debug](#camera-debug-draw)：讀 Player 0 目前的 `bShowCameraDebug`，以相反值執行 `tnda.Debug.ShowCameraDebug on|off`。左右 Ctrl 判定、暫停中可切換與畫面／Log 訊息格式（`Camera Debug on|off`、`Debug hotkey CameraDebug: ...`）同 Combat Debug。 |
| 小鍵盤 `.` | 暫停中前進剛好一個設計幀（1/60 遊戲秒），不受倍率與實際 FPS 影響；執行中按下只暫停、不前進。只在按下時觸發，按住不連發；上一格尚未完成時再按會被忽略。 |

逐格的做法：按下時保存本 World Settings 的 `MinUndilatedFrameTime`／`MaxUndilatedFrameTime`，兩者都暫設為「1/60 ÷ 目前倍率」後解除暫停；`UWorld::Tick` 的 `FixupDeltaSeconds` 因此把下一幀的遊戲時間夾成剛好 1/60 秒並完整 Tick 一次，與實際 FPS 無關。Controller 的 `Tick` 在那一幀重新暫停並原樣還原兩個上下限；若那一幀開始前又被暫停（同幀按 Space 或 Console `pause`），只還原設定並記 `Step cancelled`，不計格數。用 `Tick` 而非 `PlayerTick`，是因為暫停中引擎只呼叫 `TickPlayerInput` 與 `Tick`（World 在每幀開頭決定是否暫停，中途重新暫停不影響其他 Actor 本幀的 Tick）；PIE 在逐格那一幀結束時，`EndPlay` 也會還原。不使用 `FApp` 固定時間步長：UE 5.8 的 `FAppTime` 經 TaskGraph 繼承式上下文傳遞，在 Tick 內還原會被外層快照蓋回，曾造成固定步長殘留、恢復後整個 Editor 持續加速。

每次熱鍵動作寫一行 `LogTndaFighter` Display Log（例如 `Debug hotkey Pause: Time x1.0 | PAUSED | Step 0`、`Debug hotkey Slower: Time x0.5`、`Debug hotkey Step (world 61.4558 s): Time x1.0 | PAUSED | Step 16`），並在畫面顯示同內容約 2 秒，連按時新訊息取代舊訊息。Combat Debug 開啟時，1P 面板正上方的時間方塊顯示同一段時間狀態：未暫停為 `Time x<倍率>`，暫停中為 `Time x<倍率> | PAUSED | Step <N>`。N 是本次暫停以來成功逐格的次數，由 Controller 保存，以任何方式恢復執行（Space、Console `pause`）時歸零。切換 Combat Debug 的畫面訊息為 `Combat Debug on|off`，Log 為 `Debug hotkey CombatDebug: Combat Debug on|off`，後面接著既有指令的 Log。

限制：Windows 在有除錯器（例如 Visual Studio）附加到程序時，系統保留 F12 作為中斷鍵，按下會觸發中斷而不是切換面板；未附加除錯器時沒有影響。熱鍵只在 PIE 視窗或遊戲視窗取得焦點時生效。

## 受阻時的移動動畫

`UFightingAnimInstance` 負責 `ABP_Manny_Combat` 的 locomotion 資料。原生類別優先使用角色真實 Velocity；角色仍有移動輸入，但因 CPU 碰撞或格鬥攝影機邊界使真實速度低於 `Blocked Movement Animation Speed` 時，會改用輸入加速度方向與此速度產生動畫用 Velocity。AnimBP 只讀取結果，不再用 EventGraph 重複計算。

`Ground Speed`、`Should Move` 與 `Direction` 都由動畫用 Velocity 計算。`Blocked Movement Animation Speed` 預設為 `300 cm/s`，對應目前 BlendSpace 的 Walk sample，可在 `ABP_Manny_Combat` 的 Class Defaults 調整；玩家頂住 CPU 或攝影機邊界時仍會維持移動動作，放開輸入後會回到 Idle。欄位與生命週期細節見 [動畫資料模組](Animation.md)。

## 地面推擠與對頂

玩家角色在 `PrePhysics` 以固定配對解算一般行走推擠，不搜尋最近 CPU；已出招者仍可被行走者推動並保留原攻擊。攻擊來源的 Root Motion 由 CharacterMovement 本幀抽取，在攝影機與命中快照前依未完成的水平位移協調接觸。普通起手、自動面向與一般行走推擠仍使用 `IsInNormalGroundState()`；攻擊位移的接觸協調則只看雙方是否落地與戰鬥狀態（`Neutral`／`Defending`、`Attacking`、`Hitstun`／`Blockstun` 皆可被推）；任一方離地後不新增地面推擠。

解算讀取 CPU 的本幀主動加速度，以及 1P 由 `MoveAction` 的 `Triggered` 保存的畫面空間意圖，而不把被動位移寫回移動輸入。`Completed` 或 `Canceled` 會立刻清除 1P 意圖，避免鬆鍵後持續推動。這使待機角色被推動時仍維持 Idle，主動頂住對手的角色則沿用既有受阻 locomotion。角色接觸且只有一方朝對方移動時，解算會先以 Capsule Sweep 取得被推者當幀實際可達的水平位移，再讓推動者以相同 Sweep 跟上；若任一方受阻，便收斂到雙方都能到達的位移，避免單幀推距把兩人拉開而形成隔幀啟停。推動者放開輸入時不再加入被動位移，也不額外產生慣性。

雙方都有朝向彼此的地面意圖時，解算不施加被動位移，保留 Pawn Blocking Collision 形成對頂；因為兩方仍有主動加速度，兩方都持續播放移動動作。斜向接觸只使用使角色接近的水平分量，讓原生 CharacterMovement 保留沿對手側邊繞行的分量。同向追上時，只補足後方沿接觸線速度超過前方的差額，讓前方最終同步而不被額外加速；前方較快時自然拉開距離。

本專案目前只有一名 1P 與一名 CPU。推擠不處理多角色選擇、連鎖推動、空中推擠、特殊動作推擠或依速度決定誰推贏。現有角色與共用 AnimBP 尚無可辨識非 Montage、非 Root Motion 的攻擊／受擊／挑釁狀態；這些動作必須在未來提供自身生命週期訊號後，才能納入資格判定。

## 目前限制

`AFightingPlayerController` 不監聽 Pawn 銷毀，也不會在 Pawn 被移除後自動重生。GameMode 的回合 Reset 沿用原角色與 Controller，清方向、Frame Bar 與取樣時間，保留 Debug 與輸入訂閱。持續按住方向在 Fight 重新採樣；攻擊 Started 不重播，必須放開再按。
