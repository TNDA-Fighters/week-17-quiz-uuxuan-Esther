# 共同角色模組

## 責任

`AFightingCharacter` 是玩家與 CPU 共用的抽象原生基底，保存當次對局唯一的弱對手參照，並提供戰鬥中點、穩定的水平對手方向、相對方向分類與共同自動面向。這個類別不搜尋、選擇或更換對手。Week 07 起它也建立生命值元件與 3 個 Hitbox、4 個 Hurtbox 判定元件，細節見 [戰鬥判定](Combat.md)。

Week 17 正式入口的角色類別可在選單階段被預取，但四個防禦、受擊與勝敗反應 Montage 要到角色進入戰鬥 World 的 `BeginPlay` 才取得；在角色原生建構階段載入會經類別預設物件讓 entry 提早持有戰鬥動畫。正式入口及直接 stage1 PIE 都在生成角色前準備必要素材；返回 entry 並釋放舊 World 後，這四個角色持有的 Montage 參照會一起釋放。缺失反應素材仍沿用原有 Warning 與戰鬥狀態規則。

原始碼：`FightingCharacter.h/.cpp`

## 對手配對

`AFightingGameMode` 在標準玩家初始化後生成唯一 CPU，再把玩家與 CPU 設為彼此的對手。`Opponent` 是 `Transient` 的弱參照，可由 Blueprint 唯讀觀察；角色被銷毀或 World 結束時會自然失效。本階段不處理死亡補生、回合重設或重新配對。

`SetOpponent()` 拒絕無效角色、自己，以及把已有有效對手的角色改配給另一人；相同對手可安全重複指定。Gameplay 不會以距離、畫面左右或 Actor Tag 選擇替代角色。

## 共用位置資料

`TryGetCombatMidpoint()` 回傳雙方世界位置的中點。尚未配對或對手已失效時會輸出零向量並回傳 `false`。

共同基底每幀更新由自己指向對手的水平單位向量。雙方水平距離大於 `10 cm` 時更新 `LastValidOpponentDirection`；距離不大於門檻時沿用最後有效值。若配對後尚未出現有效方向，`TryGetOpponentDirection()` 會輸出零向量並回傳 `false`，呼叫端不得自行推測方向。

## 戰鬥狀態

`ECombatState` 是每名角色同一時間唯一的集中式狀態（[ADR-0005](../../../../docs/adr/0005-centralized-combat-state.md)）：`Neutral`、`Attacking`、`Defending`、`Hitstun`、`Blockstun`、`KnockedOut`、`Victory`。私有 `CombatState` 在正式流程只經唯一轉移入口 `SetCombatState(NewState, Reason)` 改寫（Automation 以 friend 直接設定初始狀態，只為隔離回呼身分驗證）；相同狀態直接忽略，每次成功轉移以 `LogTndaFighter` 的 Log 等級記錄 `actor`、`from`、`to` 與 `reason`，不必開 Verbose 就能在 Output Log 觀察。播放清理（`ReleaseAttackPlayback`／`ReleaseReactionPlayback`）與轉移分開，因此被命中打斷的攻擊記為 `Attacking → Hitstun`，重播反應記為 `Hitstun → Hitstun` 不重複記錄，Log 的來源就是真實前一狀態。`CanTransitionCombatState(From, To)` 是不依賴 World 的純規則：`KnockedOut` 與 `Victory` 是終態，只允許停留在自身；違反時轉移入口記 Warning 並拒絕。

唯讀入口：`GetCombatState()`（BlueprintPure）、`IsAttacking()`（等同 `Attacking`）、`IsInReaction()`（`Hitstun`／`Blockstun`）、`GetReactionType()`（`Blockstun` 為 Defense、`Hitstun` 為 Hit）、`GetStunRemainingSeconds()`（硬直計時器剩餘遊戲秒）。舊的 `bIsAttacking`／`bIsReacting` 旗標已移除，Python／Blueprint 一律改呼叫 `is_attacking()`、`is_in_reaction()` 或 `get_combat_state()`（舊屬性存取會得到永遠為真的 bound method，腳本不會報錯但會誤判）；`AttackPhase` 是 `Attacking` 的子階段，只在該狀態非 Idle。純規則 `IsCombatStateActionable()` 定義只有 `Neutral` 與 `Defending` 可主動移動與起手，`IsCombatStateStunned()` 定義反應鎖定；`Hitstun`／`Blockstun` 由命中當下查 Damage 表的設計幀啟動 World 計時器（提前 `FFightingAttackTiming::BoundaryTolerance` 1e-4 秒到期，固定 60Hz 下才不會晚一幀），到期才依當下意圖回 `Neutral` 或 `Defending`（見[戰鬥判定](Combat.md)）；`Defending` 由每幀評估的防禦意圖 `EvaluateDefenseIntent()`（BlueprintPure，回傳 None／CpuForced／CpuAI／PlayerBackward；虛擬實作 `EvaluateDefenseIntentAs(AssumedState)` 讓攻擊收尾與硬直到期能以 Neutral 假定狀態一次算出目標）在待機時進入／離開，純規則 `ResolveIdleState(Current, Intent)` 只在 `Neutral`／`Defending` 之間切換，權限同 `Neutral`、不播動畫；`GetLastResolvedDefenseSource()` 提供最近一次命中結算採用的來源；`KnockedOut` 由 HP 歸零那一擊、出界或正式到期判負進入（`GetKnockOutCause()` 回傳 `Depleted`／`RingOut`／`TimeOver`，出界與到期不改 HP）、`Victory` 由對手擊倒（攻擊中等本招收尾）進入，純規則 `IsCombatStateEnded()`、`ResolveVictoryState()` 與 `ShouldRingOut()` 定義終態、勝利與出界判定（見[戰鬥判定](Combat.md#擊倒與勝利)）。`GetFighterSummaryText()`（BlueprintPure）輸出一行摘要供 `tnda.Debug.PrintFighters` 與腳本使用，最後一欄 `KO` 為擊倒成因。

## 一般地面狀態

`IsInNormalGroundState()` 只在戰鬥狀態可行動（`Neutral`／`Defending`）、落地、沒有仍為 active 的 Montage 且未使用 Root Motion 時回傳 `true`；正在 Blend Out 的 Montage 不算佔用，硬直到期後反應淡出那段時間角色已可移動、面向與出招。攻擊鎖定與反應鎖定都由戰鬥狀態表達，不再讀分散旗標。普通起手與共同自動面向維持這個門檻；攻擊位移的接觸協調只看戰鬥狀態與落地，`Neutral`／`Defending`、`Attacking` 及 `Hitstun`／`Blockstun` 都可參與被動位移，反應者只接受被動位移，不恢復輸入或主動移動。任一方離地即不新增被動推擠。

## 基本攻擊生命週期

`SubmitCommand(FName Command, const TArray<int32>& Directions)` 是 BlueprintCallable 共用入口，回傳 `EFightingCommandResult::Rejected／Buffered／Started`。Command 為當次 `X`／`Y`，Directions 為當下的 `4`／`6`／`8`／`2` 集合，空集合表示沒有方向。普通起手仍需要有效對手、Mesh、AnimInstance 與一般地面資格；CPU 不要求 Controller，玩家覆寫入口另檢查控制權。相容入口 `TryExecuteCommand` 轉交相同規則，只有 `Started` 回傳 true，`Buffered` 回傳 false。

角色呼叫 `UTndaCommandReader::TrySelectCommand()`，由所屬 GameInstance 的共用管理者提供已整理資料，依 Priority 降冪、組合優先、數值 ID 升冪選擇。角色不讀 CSV、不保存 DataTable、不執行整表合理性檢查。`BasicAttackMontage` 已移除；沒有候選或資料取得失敗時回傳 false，不建立鎖定。播放者或播放失敗另記 Warning。

正式 CSV：X（ID 1）使用 `AM_Attack_01` 且 Link=`4,3`，Y（ID 3）使用 `AM_Attack_02`，6,X（ID 2）使用 `AM_Attack_03`／foot_r／`head,pelvis`（Week 11 起加上 pelvis：踢擊最高點離站立對手頭部仍有約 17 cm，只允許 head 會永遠揮空）；這三招可普通起手，CameraShot 分別為 `None`、`None`、`UpperBodyCloseUp`。X 三段連段的第二段 ID 4（`AM_Attack_02`，Link=5）與第三段 ID 5（重用 `AM_Attack_01`，Link 空白）的 Opener 為 `FALSE`，只能經 Link 進入；ID 2／3／5 的 Link 空白；ID 6 越頂的 Link 為 `2`，只在越過對手後可接（見下方離地軌跡一節）。素材均為對應 MM 的單次片段（Week 11 起可裁切前後段、設片段倍率，見 [Combat](Combat.md#正式-montage-的幀表week-11-定稿)）、唯一 DefaultSlot、非循環 Default Section、Auto Blend Out。詳見 [DataTable 操作文件](../../DataTable/README.md)。

播放成功並取得 instance 後才轉入 `Attacking`，並提交 Transient、BlueprintReadOnly 的 `CurrentCommand` 與 `CurrentAttack`。後者保存 ID、Title、Keys、Montage、PlayRate、Priority 與 CameraShot 副本，可辨識使用相同 Montage 的不同列；完整收尾後清空。有效 Reimport 不改寫當次副本或 instance，下次出招才用新資料。開始時清除待消耗輸入、主動速度／加速度及衍生角色推擠意圖，保留方向語意。正式攻擊保留 AnimBP 的 Montage Root Motion；CharacterMovement 消耗前只取世界水平平移，不套用根骨旋轉或升降。沒有 Root Motion 的素材自然原地播放，不另設逐招開關。出招接觸待機者時，後段依本幀未經 Pawn 阻擋截短的位移需求以 Sweep 協調雙方；受阻距離當次捨棄。淡出與連招交接只停止舊 instance 後續 Root Motion，姿勢仍按原 Blend 淡出。

`GetActiveCameraShotRequest()` 是共用攝影機的純 C++ 唯讀查詢；有效攻擊回傳當次 `ECombatCameraShot`、Command ID 與 ActivationSerial，其他狀態回傳無效 request。Character 不引用 CameraActor。

`CancelAttack()` 保存原 instance 的截止進度、封住後續新增候選，再使用資產 Blend Out 請求中斷；World 後段僅結算截止前的連續軌跡接觸。它同時清預約、關 Hitbox 與窗口，且不延長已淡出的時間。鎖定直到原 AnimInstance／instance ID 的 `OnMontageEnded` 才解除；舊事件不能清除新攻擊。

UE 同次動畫更新中先派 Notify，再派 Montage 淡出委派。instance 已 Stop 而結果未派送時，暫停預約、接招與傷害並關碰撞；收到結果後，中斷清預約，自然淡出仍使用原 Disable 邊界。雙方在 `OnWorldPostActorTick` 收集各自的有效連續軌跡候選後再結算；傳送、Mesh／播放者更換或進度不連續時丟棄舊軌跡。幾何與近似範圍見 [戰鬥判定](Combat.md)。

Tick 在更新面向前檢查離地（離地軌跡期間除外）／對手失效並請求中斷；播放者重建或 instance 消失時記錄原因並直接清理。一般命中與防禦命中各自啟動 `AM_Hitted`／`AM_Def` 反應並進入 `Hitstun`／`Blockstun`，反應會中斷自己的攻擊並鎖住主動操作，直到 Damage 表硬直計時到期才回 `Neutral`；找不到資產或無法播放時只記 Warning，不改變已結算的 HP／防禦結果。EndPlay 先使回呼失效再釋放本次播放。收尾不改 Movement Mode、位置、Yaw、Controller 或對手（越頂在空中被中斷時例外：改為 `Falling` 落下，見下方越頂一節）；重力、碰撞與攝影機最大距離修正始終有效。

## 指令預約與接招

`FFightingCommandBuffer` 只保存 Attack、Directions、SubmittedAt 與 Generation，不保存下一招 Row。受理前先在本招 `CurrentAttack.Link` 快照中確認候選；無效新輸入保留有效舊預約與期限，有效新輸入才覆寫並刷新。消耗時使用保存的方向重新選最新下一招，因此換邊不改預約方向，Reimport 可更新下一招資料。

期限為 0.5 秒遊戲時間：世界 Timer 自動清除，消耗時再檢查 `Now < SubmittedAt + 0.5`，等於期限即無效。Timer 帶 Generation，舊回呼不能清新預約；暫停不推進世界時間。`ClearCommandBuffer()` 可重複呼叫，只清語意與 Timer。零傷害或生命值已歸零的命中只清預約，保留原攻擊與剩餘窗口；實際扣血或 CPU 防禦命中會啟動反應並中斷原攻擊。Disable、完整收尾、中斷、離地、失去對手、播放者失效與 EndPlay 都沿共用清理路徑處理。

合法交接先確認下一招能建立播放，再讓舊播放身分失效、解除委派、關 Hitbox、清命中集合並停止舊 instance，接著提交新身分與 Startup。全程保持 `Attacking` 與 Actor Yaw，不經 Neutral。準備失敗只消耗該筆預約，原招繼續收尾，不在下一幀或待機重試。

`FFightingAttackTiming::ReadMontage()` 從實際 Notify 讀入唯一時間快照，區分 Startup、Active、Link、Recovery；Link 階段包含等待與可接窗口，空 Link 不影響階段。所有窗口包含起點、不包含終點，並以指定 instance 處理當下位置判斷，不用 Tick 累加整數幀。若引擎 Notify 的觸發偏移略早於標記，下一次更新仍沿相同素材邊界補處理；一次跨過整個窗口則清預約、不補接。

`GetAttackPosition()` 回傳本次素材秒數；`IsCommandPreorderOpen()`／`IsCommandLinkOpen()` 與 `GetCommandBufferStatus()` 提供 Blueprint／PIE 的唯讀觀察。後者回傳 Attack、Directions、剩餘遊戲秒數，過期時回傳 None／空方向／0。Notify 缺漏、重複或時間錯誤使讀表／起招失敗，不沿用前一次時間資料；詳細配置見 [戰鬥判定](Combat.md)。

## 共同自動面向


共同基底將最後有效水平對手方向換算成 BlueprintReadOnly `DesiredFacingYaw`，並由 Character Gameplay 寫入 Actor Rotation。第一次取得有效方向時立即朝向對手；之後以 `FMath::RInterpTo` 平滑追向。Editor 可調的 `FacingInterpolationSpeed` 預設為 `10`、最小值為 `0`；設為 `0` 時，只要角色符合一般地面資格，就會在當幀直接套用目標 Yaw。

雙方水平距離不大於 `10 cm` 時，`DesiredFacingYaw` 沿用最後有效方向。若配對後從未取得有效方向，Gameplay 保留目前 Actor Rotation，不從零向量建立任意面向。對手參照失效時也會停止寫入旋轉。

自動面向只在一般地面待機或移動期間更新 Actor Rotation。角色離地、播放 Montage 或使用 Root Motion 時仍會更新有效的目標方向，但暫停寫入 Actor Rotation；恢復資格後從當下角度平滑追向，不突然補寫整段旋轉。

玩家與 CPU 都關閉 `bUseControllerRotationYaw`、`bUseControllerDesiredRotation` 與 `bOrientRotationToMovement`，因此 Controller、Character Movement 與共同面向不會同時競爭 Actor Yaw。

## 離地軌跡

離地軌跡（ADR-0006；牆體碰撞依 ADR-0007；與無傷害脫鉤、參數資料驅動依 [ADR-0008](../../../../docs/adr/0008-airborne-arc-decoupled-from-no-damage.md)）在 Montage 的 `Airborne Arc` 期間由 `UpdateAirborneArc()` 接管位移，只看本次攻擊的時間資料 `HasAirborne()`，與招式打不打人無關；越頂是目前唯一使用它的招式。每個 Actor Tick 先於 `UpdateAttack()` 執行，進度一律取自本次攻擊的素材位置（含邊界容差），與 Startup／Recovery 分界同源。`IsAirborneArcActive()` 在起跳到落地分開完成期間為 true（含空中被中斷後的落下），供攝影機與 PIE 腳本讀取。

| 時機 | 行為 |
| --- | --- |
| 起跳（素材位置到達 `AirborneBegin`） | 記下起點與 Actor 前方（攻擊期間面向已凍結，即出招當下面向）；本角色 Capsule 對 Pawn 改為 Ignore（Pawn 間阻擋取雙方較小值，所以雙方都不互擋，推擠與對頂也因此暫停）；CharacterMovement 切成 `Flying`。每次攻擊最多起跳一次，長幀一次跨過整段時不補跳。 |
| 離地期間 | 由 `FFightingAttackTiming::AirborneArcAt(進度)` 取得（水平, 高度）：目標水平位置 = 起點 + 面向 × 水平距離 × 進度曲線值 × 預判落點縮放，目標高度 = 起跳高度 + 頂點高度 × 高度曲線值；曲線留空時進度為線性、高度為拋物線 `4 × 進度 × (1 − 進度)`。參數與曲線取自起招時快照的標記屬性（越頂為 200 cm／110 cm，高度曲線第 18 幀到頂）。每幀以**目前實際位置**的 Capsule 先水平（抬 5 cm）、再垂直掃掠（起點若因抬高量而壓進牆頂、且正在下降，就推出重疊並在牆頂落地；貼著牆面的側向重疊照高度曲線放置），對手不參與：夠高就越過牆，水平撞牆後剩餘離地期間停在擋住處、只依高度曲線改變高度（不沿牆滑動）；下降途中碰到可站立的面（例如牆頂）就在該處提早落地。`UpdateAttack` 不因這段離地收招。 |
| 落地（到達 `AirborneEnd`） | 以 `FindFloor` 檢查腳下：有可站立地面就切回 `Walking`（外層高台這種 10 cm 落差會直接貼齊），沒有就以 `AbortAirborneArcDrive("no floor at airborne end")` 改為 `Falling`，站穩後才落地（這段落下仍算離地軌跡期間，本招不因離地收招）；不再強制回到起跳高度。落地後若與對手水平重疊，依 `ResolveAirborneLandingTargets()` 推到目前所在的一側並恰好接觸（完全重合視為未過中心、退回起跳側），被牆擋住才改推另一側；最後還原起跳前保存的 Pawn 回應。 |
| 空中失去攻擊（受擊、強制收尾、EndPlay） | `ReleaseAttackPlayback()` 當場呼叫 `AbortAirborneArcDrive("attack lost")`：清除水平速度、改為 `Falling` 由重力落下，互不阻擋維持到站穩，再做同樣的分開與還原。 |

**預判落點（landing-prediction）**：每幀以純規則 `ResolveAirborneLandingScale()` 依對手**目前**位置（相對起跳點，沿起跳面向的距離與橫向距離）計算整段水平距離的縮放，讓落點本身與對手相距至少「Capsule 半徑和 + 2 cm」：預定落點已越過對手投影就延伸到對手另一側，還沒越過就縮短到對手前方；對手橫向已錯開或本來就不重疊時為 1，結果夾在 0.5～1.6 倍。起跳當下直接採用（此時水平位移為 0），之後以每秒 4.0 的速率追上目標，對手在空中期間移動時平順跟隨。高度曲線與時間不變，牆照原規則擋。落地分開保留為保險（被牆擋住、對手突然移動、縮放被上下限夾住）；Verbose Log `AirborneArc landed … pushed=` 為 1 表示用了保險分開。

距離與高度是 `UFightingAirborneArcNotifyState` 的屬性 `HorizontalDistanceCm`、`ApexHeightCm`（預設 200／110 cm），軌跡形狀是 `HeightCurve`（x 為進度 0～1、y 為頂點高度比例）與 `ProgressCurve`（y 為水平距離比例），在 Montage Editor 選取該 Notify 調整，起招時快照，進行中的攻擊不受後續修改影響；不進 CSV。以越頂的 200 cm 為例，起跳時雙方中心距離小於 200 cm 就會越過中心：約 130 cm 內落點與對手不重疊，130～200 cm 由預判延伸到對手身後恰好不接觸；200～270 cm 落點在面前但會重疊，由預判縮短到對手面前；更遠直接落在面前（以上都不再靠落地瞬移）。靠牆時結果取決於牆高與碰到牆時的進度（頂點時 Capsule 底部約高於起跳地面 110 cm）：50 cm 短牆大部分離地期間都越得過，越過後落在外層高台即出界；100 cm 基準牆只有接近頂點時才越得過內緣，常見結果是落在牆頂出界，較晚碰到則被擋下；高牆永遠擋住。被擋下時離地者停在牆邊、依分開規則落在對手面前或側邊。落在場外或牆頂由[出界](Combat.md#擊倒與勝利)判定落敗。

落地到本招完整收尾前仍是攻擊鎖定，面向凍結，所以越過後會背對對手約 13 幀；收招後由共同自動面向平順轉身。

### 越過後接招（ADR-0009）

`HasCrossedOpponent()`（BlueprintPure）回報本次攻擊是否已越過對手：本次攻擊已起跳、起跳當下對手在面向前方（面向還在轉時背對起跳的跳躍從第一幀就「對手在後方」，不算越過），且以雙方當下位置算出的對手方向與起跳面向（`AirborneDirection`）相反；純規則為 `IsCrossed(TakeoffDirection, OpponentDirection)`（水平點積小於 0，零向量為 false）。帶離地段的無傷害招式（越頂）把它當成接招閘門：

| 時機 | 規則 |
| --- | --- |
| 預約 | `IsCommandPreorderOpen()` 除了 Preorder 標記時間，還要求已越過。越過中心後對手方向反轉，所以玩家要換按新的前進鍵才是 6（`SampleAttackDirections` 以輸入當下對手位置判定）；起跳時按住的那顆鍵在越過前不算開窗、越過後變成 4。CPU 的後續流程只看同一個窗口，越過才送招。 |
| 接招 | `IsCommandLinkOpen()` 除了 Enable 標記，還要求 `AirbornePhase == None`（落地分開完成，含自然落下站穩）且 `IsStandingOnArenaFloor()`。Enable Notify 在動畫更新中派送，而落地分開在下一個 Actor Tick 才完成；只看標記會在仍重疊、仍為 Flying 時交接。未齊時窗口只是尚未開，預約保留，`UpdateAttack` 每 Tick 重試到 Disable 或預約過期。 |
| 作廢 | 落地分開完成後（`bAirborneArcUsed` 且 `AirbornePhase == None`）已不越過（落點被推回起跳側、牆邊改推另一側）清預約 `CrossedLost`；仍越過但腳下不是 `ArenaFloor`（牆頂、場外）清預約 `NotOnArena`，出界照常判定。 |
| 面向 | `ConsumeCommandBuffer` 由越頂交接成功的那一刻，以雙方當下位置把 Actor Yaw 瞬轉朝向對手（Log `Command link facing`）；不用 `DesiredFacingYaw`，它在本 Tick 稍後才更新。其他連招交接與越頂單獨收招不轉。 |

正式資料為越頂（ID 6）接右腳踢頭（ID 2）：越過後空中或落地後 9 幀內按相對前方 6 加 X，落地當幀（第 32 幀）或按下當幀接出 ID 2 並面向對手。越過後落點約在對手身後 100 cm，ID 2 是否命中依 Hurtbox 實測，不是接招條件。

## PIE 換邊展示指令

非 Shipping 組態可在執行中的 PIE Console 使用 `tnda.Debug.FighterOverlap on|off`（也可用 `1|0`）：

- `on` 只把目前 World 中已完成雙向配對的 1P 與 CPU Capsule 對 Pawn 的回應暫時設為 `Overlap`，並保存兩者第一次啟用前的原始值。重複執行 `on` 不會覆蓋最初保存值。
- `off` 會先以兩個直立 Capsule 的實際尺寸檢查是否仍相交；仍重疊時拒絕恢復並要求先分離。完全分離後，兩者會精確恢復保存的 Pawn Response。沒有已保存狀態時重複 `off` 只回報目前已關閉。
- 無參數或參數不是 `on`／`1`／`off`／`0` 時會輸出用法；非 PIE／Game World、玩家無效、沒有 CPU 對手或配對不互為對手時會在 Output Log 說明原因。
- 指令狀態只存在於當前 World；停止 PIE 時由 `WorldCleanup` 清除。它不修改 Blueprint、Class Defaults 或關卡資產，下一次 PIE 會回到原本的 Pawn Block。

Overlap 展示期間，共同推擠解算不再施加被動位移，讓 A／D 能實際穿越 CPU；恢復 Block 後自動回到正常推擠與對頂規則。

## 相對方向分類

`ERelativeDirection` 定義 `Neutral`、`Backward4` 與 `Forward6`。`ClassifyRelativeDirection()` 是不依賴 World 的純計算入口：本次世界移動方向與對手方向都會先移除 Z 並正規化，Dot Product 嚴格大於 `0.1` 時為 `Forward6`，嚴格小於 `-0.1` 時為 `Backward4`，其餘為 `Neutral`。零向量不具方向，也會回傳 `Neutral`。

分類只解讀 Gameplay 已換算完成的世界移動，不會反過來修改 Character Movement。對手距離不大於 `10 cm` 時，分類使用共同基底保存的最後有效對手方向；尚無有效方向時安全回到 `Neutral`。

## 目前限制

共同基底提供配對、可觀察資料、純方向分類、自動面向、集中式戰鬥狀態、資料驅動攻擊、單筆指令預約與沿 Link 銜接、生命值、命中後的防禦／受擊反應、KO／Victory，以及非 Shipping 換邊展示指令。Week 13 共同 `IsRoundFight()` 是正式行動入口的上層前提，未初始化、Preparing、Ready、RoundOver 與 Reset 都拒絕新行動；結算時 `CloseRoundCombat()` 清預約與 Hitbox，保留動畫收尾。只有 GameMode 的完整 Reset 可解除終態，普通狀態轉移限制不變。

`ResetRoundCombat()` 是受保護的回合清理入口，清 Timer 與播放身分、待結算硬直／KO、成因、Hitbox、Link、預約、離地軌跡與暫時 Pawn 回應、根位移與移動輸入、判定幀歷史、幀優勢及最近命中。攻擊序列與鏡頭啟用計數保持遞增，避免新回合重用舊身分；長期 World／RootMotion 訂閱不解除。

歷史生命週期驗收見 [Week 05](../../../../.scratch/week-05-basic-attack/verification.md)，選招與回歸見 [Week 06](../../../../.scratch/week-06-command-data/verification.md)，Active、傷害與成對幀末結算見 [戰鬥判定](Combat.md)，正式回合責任見 [Match](Match.md)。
