# 戰鬥判定模組

## 責任

Week 07 在共用基底 `AFightingCharacter` 加入生命值、攻擊用 Hitbox 與受擊用 Hurtbox，讓玩家與 CPU 對稱地擁有判定元件；後續的[連續命中判定規格](../../../../.scratch/hitbox-continuous-detection/spec.md)將 Gameplay 命中改為正式動畫軌跡評估，避免長幀跳過中間骨骼姿勢。本文件記錄元件、碰撞通道、生命值與 Editor 設定；資料端（Damage 表、Command 的 `Damage`／`Hitbox`／`Hurtboxes` 欄與跨表檢查）見 [DataTable](../../DataTable/README.md)。設計依據另包含 [ADR-0002](../../../../docs/adr/0002-damage-resolved-at-hit-time.md) 與 [ADR-0003](../../../../docs/adr/0003-hit-parts-in-command-data-not-notify.md)。

原始碼：`FightingHealthComponent.h/.cpp`、`FightingDamageNotifyState.h/.cpp`、`FightingContinuousHitDetection.h/.cpp`（球體折線對膠囊幾何）、`FightingCharacter.h/.cpp`（元件建立、Active、動畫取樣與命中結算）

## 判定元件

`FightingHealthComponent.OnHealthChanged(Source, Current, Maximum)` 是正式 HP 通知，所有組態均存在。`ApplyDamage` 實際扣血及 `ResetToMaxHealth` 補滿／修正上限後發布；零傷害與未改值的補滿不造事件。觀察者首次掛載先讀 `CurrentHealth`／`MaxHealth`。事件只代表數值已改，不代表當幀 KO 或回合仲裁已完成。

`AFightingCharacter` 建構子以 `CreateDefaultSubobject` 建立 7 個判定元件並附掛在 Mesh 對應骨骼；骨骼名同時是元件識別、CSV token 與 `TMap` 查找鍵，唯一來源是 `TndaCommandData::HitboxNames()`／`HurtboxNames()`。

| 元件 | 類型 | 附掛骨骼 | 用途 |
| --- | --- | --- | --- |
| `Hitbox_hand_r`、`Hitbox_hand_l`、`Hitbox_foot_r` | `USphereComponent` | `hand_r`、`hand_l`、`foot_r` | 攻擊判定；Command 的 `Hitbox` 欄選其中一個，Active 階段才開啟。 |
| `Hurtbox_head`、`Hurtbox_pelvis`、`Hurtbox_calf_l`、`Hurtbox_calf_r` | `UCapsuleComponent` | `head`、`pelvis`、`calf_l`、`calf_r` | 受擊判定；常駐開啟，Command 的 `Hurtboxes` 欄決定本招允許命中哪些。 |

- `FindHitbox(BoneName)`／`FindHurtbox(BoneName)`：依骨骼名取得元件，名稱不在清單時回傳 `nullptr`。
- `TryGetHurtboxBone(Component, OutBoneName)`：以元件身分判斷是否為本角色的 Hurtbox，供命中流程比對 `CurrentAttack.Hurtboxes`。
- `GetHurtboxes()`／`GetActiveHitbox()`／`GetLastHitHurtbox()`：唯讀查詢，供 Combat Debug Draw 使用；`GetLastHitHurtbox()` 一併回傳命中時的世界時間，繪製據此把剛被命中的部位標紅 0.5 秒並標出骨骼名。
- 非 Shipping 的原生 `OnDebugHitResolved` 在正式非格擋命中扣血、排入反應及記錄 Log 後通知攻受雙方與引擎幀號。它不是結果或 HP UI 事件；同幀另一筆命中、出界及回合仲裁仍在其後。開發情境可在回呼縮短本局期限，停止時必須解除自己的訂閱。

兩份角色 Blueprint（`BP_FightingPlayerCharacter`、`BP_FightingCpuCharacter`）的 Components 樹可看到這 7 個元件，半徑、半高與相對位移逐 BP 調整並保存；C++ 建構子只提供預設值，正式數值以 Blueprint 保存值為準。Capsule 的軸是元件 Z，而 Manny 骨骼沿自身 X 軸延伸，因此 C++ 預設以 Pitch -90° 讓膠囊順著骨骼，再以 X 位移推到骨骼中段。

`bUpdateOverlapsOnAnimationFinalize` 維持引擎預設 `true`（兩份 BP 的 Mesh 已回讀確認），讓 Active Hitbox 的查詢與除錯顯示跟著骨骼刷新；Gameplay 扣血不以這些 Overlap 事件為權威來源。

## 碰撞通道與 Profile

`Config/DefaultEngine.ini` 的 `[/Script/Engine.CollisionProfile]` 新增 Object Channel `Hitbox`（`ECC_GameTraceChannel1`）與 `Hurtbox`（`ECC_GameTraceChannel2`），兩者的 DefaultResponse 都是 Ignore，因此既有 Pawn、WorldStatic、Camera 等 Profile 不會對新通道產生任何反應。

| Profile | CollisionEnabled | ObjectType | 回應 |
| --- | --- | --- | --- |
| `Hitbox` | NoCollision（靜止狀態） | Hitbox | 只對 `Hurtbox` Overlap；WorldStatic、WorldDynamic、Pawn、Visibility、Camera、PhysicsBody、Vehicle、Destructible、Hitbox 全部 Ignore。 |
| `Hurtbox` | QueryOnly | Hurtbox | 只對 `Hitbox` Overlap；其餘通道全部 Ignore。 |

Hitbox Profile 的 CollisionEnabled 定為 NoCollision 是刻意的：引擎的 `SetCollisionEnabled` 會把 Profile 標成 Custom（`BodyInstance.cpp` 的 `InvalidateCollisionProfileName`），若 Profile 寫成 QueryOnly、再在建構子關閉，Blueprint 就看不到 Profile 名稱，日後修改 ini 也不會傳遞。因此靜止狀態由 Profile 定義，Active 階段由角色切成 QueryOnly、結束後切回 NoCollision（第 03 批）。`BeginPlay` 另把所有 Hitbox 強制為 NoCollision、Hurtbox 強制為 QueryOnly，避免 Blueprint 誤改。

兩類元件都開啟 `bGenerateOverlapEvents`，對 Pawn、WorldStatic、Camera 皆 Ignore，因此不影響 Week 02～05 已驗收的推擠、對頂、場地牆與攝影機最大距離行為。

## 生命值

`UFightingHealthComponent` 由建構子建立為 `Health` 元件，`GetHealthComponent()` 取得：

| 屬性／函式 | 說明 |
| --- | --- |
| `MaxHealth` | EditAnywhere、ClampMin 1、預設 100；在角色 Blueprint 的 Class Defaults 調整，下一次 BeginPlay 生效。 |
| `CurrentHealth` | VisibleInstanceOnly、BlueprintReadOnly、Transient；只由本元件寫入。 |
| `ResetToMaxHealth()` | 把生命值設回 `MaxHealth`，並把低於 1 的 MaxHealth 修正為 1；`BeginPlay` 以此初始化；正式回合 Reset 也在完整清理後補滿。 |
| `ApplyDamage(int32)` | 直接減法並夾在 0，回傳實際扣除量；負值視為 0 不回血。從正值首次降到 0 時記一次 `Health depleted` Log，之後的命中仍回傳 0 且不再重複記錄。 |

扣血不走 `TakeDamage` 框架；`ApplyDamage` 只改血量，正式命中流程才根據歸零排入 KO，不能用測試補血／扣血代替終態結算。Week 08 起 `ApplyDamage` 的非負輸入一律呼叫擁有角色的 `ClearCommandBuffer()`，包括零傷害與生命值已歸零的命中；只清預約，不取消原攻擊或關閉剩餘窗口。`ResetToMaxHealth()` 也清預約；Week 13 正式回合重設會先清播放、硬直、離地、命中、預約及位移，再補滿 HP；單獨補血不能解除 KO／Victory，見 [Match](Match.md#完整重設與自動再戰)。

### 挑戰關卡回滿（挑戰 3 限時血量戰）

命中結算 `ApplyDamage()` 後若 HP ≤ 0 且 `AFightingGameMode::IsTimedHpBattle()`：不 KO，呼叫 `UFightingHealthComponent::BeginChallengeRefill()` 標記待回滿，HP 先留在 0，這一擊以「仍存活」評估，照 Hitstun 硬直（Log `Challenge refill pending`）。`AFightingCharacter::UpdateChallengeRefill()` 只在回合進行中且可行動（Neutral／Defending）時呼叫 `TickChallengeRefill()`，以 `ChallengeRefillSeconds`（GameMode，預設 1 秒）補滿整條的固定速率回血，到上限記 `Challenge refill: actor=… hp=…`。連段中被持續壓制時血條維持被打空的狀態，連段結束站穩後才補滿，參考格鬥遊戲訓練模式的回血時機。回滿途中再被打照常扣血；`ResetToMaxHealth()`（開場、回合重設）清除待回滿。一般對戰不會進入這條路徑。

## Damage Notify State 與 Active 階段

`UFightingDamageNotifyState` 是 Montage Editor 顯示為 `Damage` 的 `UAnimNotifyState`，沒有任何招式欄位；Hitbox／Hurtboxes 來自 Command（ADR-0003）。Begin／Tick／End 傳遞 `FAnimNotifyEventReference`，只接受角色主 Mesh；角色核對其中的 Montage instance ID、原 AnimInstance 與 Montage，預覽或舊播放通知安全忽略。

- `BeginActiveHitbox`：只在戰鬥狀態為 `Attacking` 且 `Animation == CurrentAttack.Montage` 時，依 `CurrentAttack.Hitbox` 找到元件、切成 QueryOnly 並記錄 `ActiveHitbox`；其他情況記 Verbose Log 後忽略。這個元件狀態供查詢與除錯顯示，Gameplay 命中另由下節的 Active 軌跡統一結算。
- `EndActiveHitbox`：Animation 相符且仍有 `ActiveHitbox` 時切回 NoCollision。
- `FinishAttack()`（正常結束與中斷共用）一律關閉 `ActiveHitbox` 並清空命中集合 `HitCharacters`，不只靠 NotifyEnd；`CancelAttack()`、離地、播放者重建與 EndPlay 都走這條路。
- `BeginActiveHitbox`：來源有效、未中斷、階段仍為 Active，且目前指定 instance 位置在 `[DamageBegin, DamageEnd)` 才開啟 `CurrentAttack.Hitbox`。Tick 只補處理 Begin 觸發偏移略早的情況；已開啟不重複設定或記 Log。引擎在切 QueryOnly 後刷新 Overlap，貼身時可立即命中。
- `EndActiveHitbox`：來源有效且當下位置已到 DamageEnd 才關閉；同時角色依素材時間進入 Link。舊 End 不能關掉新招的 Hitbox。
- 中斷開始即關 `ActiveHitbox` 並清預約，晚到的 Begin 不能重開；`FinishAttack()` 完整收尾與合法接招交接皆清空命中集合 `HitCharacters`，下一招可再命中同一對手。離地、播放者重建與 EndPlay 沿共用清理路徑處理，不只靠 NotifyEnd。
- 任何時刻最多一顆 Hitbox Active；`GetActiveHitbox()` 供除錯繪製。

三份正式 Montage（`AM_Attack_01`～`03`）各保留一段 Damage，Week 08 新增各一個 `CommandLink Preorder`、`CommandLink Enable`、`CommandLink Disable`。原生類別前綴 `UFighting`，對應教材的 `CommandLinkPreorderNotify`／`CommandLinkEnableNotify`／`CommandLinkDisableNotify`。在 Montage Editor 的 Notifies 軌道調整，標記本身沒有第二套時間欄位。

每秒 60 設計幀。四階段為 Startup `[0, DamageBegin)`、Active `[DamageBegin, DamageEnd)`、Link `[DamageEnd, Disable)`、Recovery `[Disable, 完整收尾)`。Link 期間 Enable 之前仍只能預約，Enable 到 Disable 可接；Disable 起清預約並拒絕輸入。PlayRate 改變實際經過時間，但不改 0.5 秒遊戲時間的預約期限。揮空也可接招。

### 無傷害招式與 `Airborne Arc`

越頂這類無傷害招式（Command 的 Hitbox、Damage、Hurtboxes 一起留空，見 [ADR-0006](../../../../docs/adr/0006-crossover-code-driven-trajectory-and-no-damage-command.md)）的 Montage 不放 Damage Notify；三種 Link Notify 要嘛全無、要嘛三個齊備（[ADR-0009](../../../../docs/adr/0009-crossover-link-gated-on-crossed.md)，齊備即 `HasLinkMarkers()`，落地後可接招）。`FFightingAttackTiming::ReadMontage` 把兩件事分開讀（[ADR-0008](../../../../docs/adr/0008-airborne-arc-decoupled-from-no-damage.md)）：沒有 Damage 標記即 `IsNoDamage()`；另有一段 `UFightingAirborneArcNotifyState`（Montage Editor 顯示 `Airborne Arc`，原始碼 `FightingAirborneArcNotifyState.h/.cpp`，舊名 `UFightingCrossOverAirborneNotifyState` 的轉址已在確認沒有資產引用後移除）即 `HasAirborne()`，並快照 `AirborneBegin`／`AirborneEnd` 與標記上的 `HorizontalDistanceCm`／`ApexHeightCm`（預設 200／110 cm）、`HeightCurve`／`ProgressCurve`，要求 `0 <= AirborneBegin < AirborneEnd < Length`、參數有限且不小於 0。曲線有 key 時以 `Field=AirborneCurve` 檢查：高度曲線在 0 與 1 為 0，進度曲線在 0 為 0、在 1 為 1 且不倒退，取樣值有限。

- 階段：Startup `[0, AirborneEnd)`；沒有 Link 標記時落地即 Recovery `[AirborneEnd, 完整收尾)`，有 Link 標記時落地起為 Link `[AirborneEnd, Disable)`、之後 Recovery。沒有 Active，所以空中被打屬破招、落地後（Link 或 Recovery）被打屬確反；Frame Bar 顯示發生格、接招窗口白線與後搖。
- `CanPreorder`／`CanLink` 只在帶 Link 標記時依標記時間回傳，沒有標記時恆為 false。角色端另加「越過」閘門：預約窗口要求本次攻擊已起跳且 `HasCrossedOpponent()`（對手方向與起跳面向相反），接招窗口再要求離地軌跡已完全結束（落地分開完成、不在 Falling）且腳下是 `ArenaFloor`；未齊時窗口只是尚未開，預約保留並每 Tick 重試到 Disable。落地分開後若已不在對手另一側（被推回起跳側、牆邊改推另一側）或落在場外／牆頂，預約作廢並記 `CrossedLost`／`NotOnArena`。由越頂交接到下一招的那一幀，角色以雙方當下位置瞬轉朝向對手；其他交接與越頂單獨收招不轉（Character 的越頂一節）。
- 目前限制以 `Field=AirborneNotify` 明確報錯：無傷害招式必須恰有一段 Airborne Arc（落地即 Startup 的終點），有傷害招式暫不支援 Airborne Arc；Airborne Arc 不只一段也拒絕。Link 標記只出現一部分依缺漏報錯；`Field=LinkNotify` 要求 Preorder 不早於起跳、Enable 不早於落地。列資料宣告的種類與 Montage 不符時，Command 驗證以 `Field=Notify` 報錯；無傷害招式的列 Link 與 Montage 的 Link 標記必須同時有或同時無，否則以 `Field=Link` 報錯。
- 正式資產 `AM_CrossOver`（Command ID 6，Keys `6,Y`，Link `2`）：片段為 `MM_Rifle_Jump_CrossOver`（30 fps、45 格、1.5 秒），片段倍率 2.0，Montage 第 f 設計幀對應 Sequence 第 f 格，長 45 設計幀；`Airborne Arc` 在第 8～32 幀，距離與高度沿用預設 200／110 cm，另設高度與進度曲線（快升、頂點滯空、快落、水平微減速）；`CommandLink Preorder` 第 8 幀、`Enable` 第 32 幀、`Disable` 第 41 幀（Blend Out 從第 41 幀開始，與三招正式資產一樣把 Disable 放在淡出之前，落地後有 9 幀寬限）。Blend In／Out 沿用 `AM_Attack_01` 的 0.1／0.0667 秒。
- Sequence 由 Rifle/Jump 的 Start（0～6）、Apex（0～19）、Fall_Land（0～12）、RecoveryAdditive（1～28）共 68 個來源 key 分段重取樣：第 0～8 幀下蹲蓄力、第 8 幀推地離地、第 18 幀頂點收腿、第 32 幀腳觸地、第 35 幀落地最深下蹲、第 45 幀回到站姿。Sequence 的取樣率必須與資產目標取樣率（30 fps）一致，否則壓縮時非整數格會觸發斷言。
- 原 Rifle/Jump 素材帶根骨位移（向前約 345 cm、垂直起伏），重取樣時根骨 XY 一律為 0；Z 在第 0～8 幀保留原抬升讓腳貼地，起跳後 4 幀內歸零，之後為 0，因此空中高度完全由離地軌跡決定（ADR-0006）。原素材的浮點曲線與 Fall_Land 的 Notify 未帶入。
- 無傷害招式出招時不建立連續命中判定的姿勢快照，也不記 Warning；本角色被打時，對手以逐幀實測的 Hurtbox 內插。
- 離地軌跡、互不阻擋與落地分開由角色依 `HasAirborne()` 執行，見 [Character 的越頂一節](Character.md#離地軌跡)。

所有標記比較（`PhaseAt`、`CanPreorder`、`CanLink`、連續判定的 Active 區間）都先加上 `FFightingAttackTiming::BoundaryTolerance`（1e-4 秒，與引擎 Notify 觸發偏移相同）。標記落在整數設計幀 k/60，而固定 60Hz 步進每幀的 Delta 是 float 的 1/60（略小於真值），精確比較會讓事件晚一幀；加上容差後，落在 k/60 的事件一定在第 k 幀發生，固定步進與即時步進結果一致。硬直計時器同樣提前容差到期，Frame Bar 的格數換算也共用這個容差。

### 正式 Montage 的幀表（Week 11 定稿）

Week 11 為了展示 Frame Advantage 重調三份正式 Montage：以片段的 Sequence 起點與終點裁掉原動畫前後段，讓出招姿勢對齊判定幀；6X 保留整段原動畫（含踏步的 Root Motion 與收招回到站姿）。之後依教學觀感把片段倍率放慢（X、Y 0.6，6X 由 2.857 改為 1.4286），Notify 隨姿勢等比移動、Damage 表硬直重新計算，幀優勢目標不變。Notify 放在整數設計幀上，下表為 Montage 時間軸的設計幀（0 起算，「發生 N」＝第 N 幀出判定＝DamageBegin 在 N−1）：

| Montage（招式） | 片段取樣 | 長度 | Preorder | Damage（Active） | 發生 | Enable | Disable | Blend Out |
| --- | --- | ---: | ---: | --- | ---: | ---: | ---: | ---: |
| `AM_Attack_01`（X、XXX） | `MM_Attack_01` 0.3167～0.6167 秒，倍率 0.6 | 30 | 2 | 7～12（5 幀） | 8 | 15 | 23 | 4 |
| `AM_Attack_02`（Y、XX） | `MM_Attack_02` 0.3333～0.7333 秒，倍率 0.6 | 40 | 3 | 10～17（7 幀） | 11 | 20 | 28 | 7 |
| `AM_Attack_03`（6X） | `MM_Attack_03` 整段 1.6667 秒，倍率 1.4286（100/70） | 70 | 6 | 14～28（14 幀） | 15 | 32 | 44 | 9 |

攻擊方的可行動時刻是 Montage 完整收尾（含淡出），也就是長度欄；受擊方是命中當幀加上 Damage 表的硬直。站距 85 cm、60 FPS 下（固定 60Hz 步進與 `t.MaxFPS 60` 結果相同），命中都落在 Active 第一幀，實測被防禦的幀優勢為 X +3（7＋26−30）、Y −2（10＋28−40）、6X −10（14＋46−70）；命中時 X 為 +6（7＋29−30），X→XX→XXX 受擊方全程處於 Hitstun（真連段：X 命中後 Hitstun 到第 36 幀，XX 在第 25 幀命中；XX 的 Hitstun 32 幀涵蓋第 42 幀的 XXX）。6X 的倍率取 100/70 而非 1.4，是為了讓長度落在整數 70 幀，Frame Bar 格數與幀優勢數字才不會差 1。6X 只取原動畫前 70 幀時，收招姿勢會讓對手在最小站距 70 cm 也打不到任何 Hurtbox，確反無法成立，因此改為播放整段。量測腳本與證據見[幀優勢驗證](../../../../.scratch/week-11-frame-advantage/verification.md)。

### 幀優勢與命中分類（Week 11）

共用角色基底在命中結算中產生兩種結果；玩家與 CPU 對稱，一般對戰與 `tnda.Debug.FrameScenario` 都適用。這兩種結果只有標籤與數字，不改變傷害、硬直、防禦或連段條件：

- **命中分類**：`TryApplyHit` 在套用硬直前呼叫 `RecordExchangeHit`，依受擊方命中當下的狀態分類，純規則為 `ClassifyHit`：
  - 受擊方在 Startup／Active 被打中：破招 `CounterHit`。若命中方是剛防禦或承受受擊方攻擊後恢復的一方（受擊方的 `RecentExchangeDefender` 就是命中方），改為截擊 `Interrupt`。
  - 受擊方在 Link／Recovery 被打中：確反 `Punish`。
  - 受擊方不在 Attacking 時不分類，所以連段第二擊起不再帶分類。
  - 結果寫入受擊方的 `LastReceivedHitClassification`／`LastReceivedHitClassificationTime`。
- **幀優勢**：每名角色以攻擊方身分記錄進行中的交換（`ExchangeDefender`）。
  - 交換在第一次命中或防禦命中時開始，之後同一攻擊方的命中都屬於同一交換；被打中的一方自己的交換會被取消。
  - `HandleWorldPostActorTick` 在命中、硬直、勝負與收招都套用後呼叫 `UpdateFrameAdvantage`。任一方回到 Neutral／Defending（可行動時刻）就以 `ResolveFrameAdvantage` 定案：
    - 攻擊方先恢復，取受擊方剩餘硬直，為正值。
    - 受擊方先恢復，取攻擊方剩餘攻擊期間（含淡出），為負值。
    - 同時恢復為 0。
    - 秒數換算設計幀並四捨五入。
  - 結果以各自的視角寫入雙方的 `LastFrameAdvantage`（`Frames`、`bOnBlock`、`bAttacker`、`WorldTime`）。揮空不會產生交換；連段中雙方都未恢復，不會定案。
- **Log**：固定格式，不受 Debug 開關影響，供自動化比對。
  - `FrameAdvantage: attacker=<名稱> defender=<名稱> attacker_frames=<±N> defender_frames=<∓N> on=Block|Hit last_command=<ID>`
  - `HitClassification: attacker=<名稱> target=<名稱> class=CounterHit|Interrupt|Punish target_command=<ID> target_phase=<階段>`

### 回合展示 `tnda.Debug.RoundScenario`（Week 13～14）

`player_ko`／`cpu_ko`／`double_ko` 只在有效正式 Fight 建立低血量與站位條件，再用 6X 動畫、Hitbox 及成對幀末取得 KO。未取得預期結果即失敗還原，不寫假終態或 Log。`reset` 使用 GameMode 正式入口，四階段均可操作。與下列 FrameScenario 共用唯一執行者，互相取代先還原；`FrameScenario off` 可取消任一種。Round 額外暫停玩家移動／後退防禦及 CPU 測試移動，停止時釋放自身控制層並還原教師原值。完整限制見 [Match](Match.md#教師回合展示與唯讀資訊)。

`timeover_draw`／`player_timeover_win`／`cpu_timeover_win` 建立正值相等／不等 HP，站穩後縮短當局為一秒，等正式 TimeOver 才完成。取消或取代時還原同局原期限；不重設 HP／站位，不更動次局長度。剩餘不足一秒拒絕，既有縮時情境取代以還原後期限判斷。

`ko_at_timeout` 以 CPU 低血量及玩家正式 6X 建立條件；實際命中回呼把當局期限縮至當幀，幀末才仲裁。完成需同一 Round 的實際命中、首次到期與結果幀號相等，且 HP／Depleted／KO 正確；自然提前到期、未命中或幀號不符都不宣告成功。此路徑不估算 Notify 時間，沿用相同取消／Reset／WorldCleanup 還原。

### 情境指令 `tnda.Debug.FrameScenario`（Week 11～12）

非 Shipping 的教學指令，`FightingFrameScenario.cpp` 以匿名命名空間註冊，一次建立並自動跑完一個攻防情境：

| 參數 | Player 起手 | 後續 | 結果（Log） |
| --- | --- | --- | --- |
| `A` | X（被防禦 +3） | 雙方在各自可行動的第一幀出 X | Player 破招 CPU（`CounterHit`） |
| `B` | Y（被防禦 −2） | 雙方在各自可行動的第一幀出 X | CPU 截擊 Player（`Interrupt`） |
| `C` | 6X（被防禦 −10） | Player 不追擊；CPU 出 X 並在接招窗口追加 X，打完 1→4→5 | CPU 確反 Player（`Punish`） |
| `D` | X（85 cm、CPU 不防禦） | Player 在接招窗口送中立 X，走 1→4→5 | 三次實際接觸、第二至第三擊 Hitstun 不中斷才記 `true_combo=1` |
| `E` | X（85 cm、CPU 不防禦） | 第二段 Preorder 預約相對前方 6X，走 1→4→2 | 同上，以 ID 2／`AM_Attack_03` 實際接觸驗真連段 |
| `F` | X（320 cm、CPU 不防禦） | 第二段預約 6X 後受控移位，將 CPU 放到 Player 另一側 | 舊快照仍選 ID 2；不以換邊後命中判定通過 |
| `G1` | 越頂 `6,Y`（250 cm、CPU 不防禦） | 每幀讀 `HasCrossedOpponent()`；到離地段中點仍未越過就送一次相對前方 6X | `crossed=0 submit=Rejected selected=none`：沒越過不能接（ADR-0009） |
| `G2` | 越頂 `6,Y`（100 cm、CPU 不防禦） | 越過那一幀送相對前方 6X（`Buffered`），落地由正式接招流程接 ID 2 | `crossed=1 submit=Buffered selected=2 facing_opponent=1`；`contact` 只記錄，ID 2 通常揮空（落點約在對手身後 100 cm） |

- **啟動**：合法配對的 A～G 先取消舊情境並還原，再排入目前 Round；等待正式 Fight 時不改 AI、防禦、Debug、幀率、生命值或站位。Fight 才保存 CPU AI 意圖、`CPUDefense`、Combat Debug 與引擎 `bUseFixedFrameRate`／`FixedFrameRate`，關 AI、開固定 60Hz、A～C 防禦 `on`／D～G `off`，並開 Combat Debug、取消舊攻擊與補滿血。固定幀率等待牆鐘，不改 World 倍率或暫停。
- **流程**：在 `FCoreDelegates::OnEndFrame` 推進，此時命中與硬直都已結算。雙方回到可行動且沒有 Montage 後，以中點與連線方向放回 85 cm、面對面，等 0.3 秒再由 Player 起手。A～C 的 CPU 進入 Blockstun 同幀改為 `off`（只防第一擊），之後依各自可行動時刻送 X；完成後印 `FrameScenario done: scenario=<代號> player_advantage=<±N>`。D／E 沿正式 Link 送招；E 在 Preorder 讀回方向 6 的預約，結果行列出實際 ID、Montage、Hurtbox 接觸、是否曾離開 Hitstun 與 `true_combo`。判定也檢查第二次命中的硬直到期時間，避免到期與第三擊同幀時被新 Hitstun 掩蓋；未命中不能列為真連段。F 先在 320 cm 揮空站距預約 6X，才受控移位到另一側；結果行記 `snapshot_direction=6 controlled_swap=1 selected=2`。F 畫面與 Log 都列受控移位前後站位、預約方向和實際選招。D／E／F 完成後保留結果畫面，切換情境時換成新結果，PIE 結束時清除；完成即還原設定。G1／G2 以 100／250 cm 站位（另檢查越頂 200 cm 落點在擂台內），Log 先印 `FrameScenario G2 air-input: frame=<越過幀> crossed=1 submit=Buffered buffered_six=1`（G1 為 `crossed=0 submit=Rejected buffered_six=0`），完成後印 `FrameScenario done: scenario=G1|G2 crossed=<0|1> submit=<結果> selected=<2|none> facing_opponent=<0|1> contact=<0|1>`；`facing_opponent` 取 ID 2 起招那一幀 Actor 前方與對手方向的點積是否大於 0，`contact` 是 ID 2 是否真的碰到 Hurtbox（只記錄）。結果畫面接上 ID 2 為綠色、否則黃色，保留規則同 D／E／F。
- **還原與 `off`**：完成、失敗、逾時、off、取代、Reset 或 WorldCleanup 均解除 OnEndFrame、清情境預約並且只還原一次 AI、防禦、Debug 及固定幀率。完成的 D／E／F／G 結果畫面保留至換情境、Reset 或 PIE 結束；設定已自動還原，不必等 off。重複 off 印 no scenario is active，不重複還原。尚在等待 Fight 的取消不套用設定。正式 RoundOver 封住新傷害與接招後，情境釋放保留勝方本招收尾；實際 Reset 才清播放。
- **失敗**：參數、World 或配對錯誤記 Warning，不排入請求。D～G 在改設定前檢查 ArenaFloor 安全站位；F 另查換邊、G 另查越頂落點。A～C 起手沒被防、CPU 無可行動幀便受擊，或正式開始操作後超過 10 遊戲秒時立即停止並還原。Round 改變或配對失效也取消，不補發上一場的招。
- **限制**：只經正式介面操作角色，不寫戰鬥狀態、幀優勢或分類。情境不重設回合以強清硬直；重播等雙方自然恢復。GameMode 透過 `FightingScenario::CancelForWorld` 同步取消等待與執行情境，受理與實際 Reset 共用這個冪等入口。

Automation `CommandLink.NotifyTiming` 只守資產必須提供的規則（預約早於 Damage、Enable 晚於 Damage 結束、接招窗口至少 5 幀）並把實際幀數寫進測試訊息，不再要求固定 4／5／10；調整資產後重跑即可看到新值。

Editor 與打包版共用通知解析，要求每種恰一、時間有限且 `0 <= Preorder < DamageBegin < DamageEnd < Enable < Disable < MontageLength`；缺 Damage 已改為 Error。作者可調整合法標記時間，上表只是這三份資產的配置，不是執行期硬限制。修改 Montage 後重新 Reimport Command 或重開 PIE 觸發準備／驗證，不支援任意修改進行中的動畫。

## 命中流程

成功出招後立即保存 Montage instance 起始進度、實際 Hitbox 附掛骨骼／相對 Transform／半徑，並從該 Montage 的 `UFightingDamageNotifyState` 解析開始含、結束不含的 Active 區間；不等待 `NotifyBegin` 才建立歷史。每次 `OnWorldPostActorTick` 先協調雙方攻擊 Root Motion 的接觸位移，再以完成後的 Actor 與 Mesh 世界位置處理「上次已處理進度到目前進度」與 Active 的交集：

1. 出招時由 Montage 的單一 Slot／動畫片段及目前 AnimInstance 的 `RequiredBones` 建立最多 256 段的整段局部姿勢快照；檢查時取出中間骨骼姿勢，再套用快照的 Hitbox 相對 Transform 與該時刻內插的 Mesh 世界 Transform。這使當次攻擊不混入中途 Reimport／元件修改，下一招則重新建置。
2. Montage 時間分段最多跨 1／120 秒；相鄰球心形成球體 sweep，對手 Hurtbox 以實際世界姿態轉成膠囊中心線，使用中心線最短距離判斷接觸。這保留彎曲軌跡，不把整個長幀首尾誤當成一條直線。
3. `OnWorldPostActorTick` 在雙方 Actor／Mesh 更新後取得同一幀端點。雙方位移、旋轉與相對運動按共同遊戲時間內插；若對手在前後兩個端點都播放同一個受支援的 Montage instance，其 Hurtbox 由自己的播放進度及姿勢快照重建。幀中才起招時，從本幀實際 Montage 進度與倍率估算起點：起點前由待機實測形狀連到零秒攻擊姿勢，起點後使用對手自己的動畫進度；這仍是首幀時間估計，不能取代任意 AnimBP 歷史重播。Mesh 被替換時丟棄跨幀候選，Mesh 無效期間不再使用殘留 Hurtbox。只走訪 `GetOpponent()` 與 `CurrentAttack.Hurtboxes` 指定部位；每段按最早接觸時間優先，同時接觸才沿用 Command 部位順序。雙方候選先收集再結算，已命中對手後不再取樣。
4. 單次更新先裁切 Active 並計算完整工作量；超過 256 段時記一次 Warning，停止該次攻擊後續新增命中，不做部分區間結果。每段最多檢查四個允許 Hurtbox；不搜尋其他 Actor。

一般更新與 Montage 正常結束回呼共用進度入口：回呼先保留截止進度，待下一次 `OnWorldPostActorTick` 取得雙方姿勢後補算最後一段 Active，再清除狀態。取消也先保留原 instance 中斷當下的截止進度並請求淡出，在下一次 World 後段只結算截止前的候選，之後不再新增；若呼叫發生於本幀 World 回呼之後，結算會落在下一幀。進度倒退或超出實際遊戲時間與播放倍率可達的前跳會重建基準，不把未播放的區間當成連續軌跡；引擎未推進的 wall-clock 時間不補算。

`OnComponentBeginOverlap` 不再綁定 Gameplay 扣血；所有幀率都由連續軌跡候選進入同一個結算入口。純規則 `EvaluateHitRule()` 依規格順序回報第一個不成立的原因，可在不依賴 World 的 Automation 測試：

1. `Inactive`：戰鬥狀態不是 `Attacking`、已中斷、已 Stop 但尚待淡出結果、不在 Active 階段、指定 instance 的目前位置不在 Damage 半開範圍，或觸發元件不是 `ActiveHitbox`。即使 Overlap 比當幀 Notify 清理先到達，也不能造成過期傷害。
2. `NotOpponent`：`OtherActor` 不是 `GetOpponent()`；自己與其他 Actor 一律忽略，因此任何角色的 Hitbox 碰到自己的 Hurtbox 不會命中。
3. `HurtboxNotAllowed`：`OtherComp` 不是對手的 Hurtbox，或其骨骼名不在 `CurrentAttack.Hurtboxes`；完全忽略、不加入集合，同一攻擊稍後碰到清單內 Hurtbox 仍可命中。
4. `AlreadyHit`：對手已在本次攻擊期間的 `HitCharacters` 內；同一招對同一角色最多扣一次血，同幀多個 Hurtbox 重疊也只有第一個接觸生效。

全部通過後才呼叫 `UTndaDamageReader::TryGetDamage(GameInstance, CurrentAttack.DamageId)`（ADR-0002：候選結算當下查表，Reimport 後下一次命中用新值）；查不到時記 Warning、不扣血也不加入集合。候選一旦通過規則就先加入 `HitCharacters`，因此防禦同樣消耗該揮擊對此對手的一次命中。

### 命中推拉與鏡頭震動（第十七週測驗）

移植自 Week 08 實作題（hit-push-shake）。一般命中扣血後，攻擊者呼叫受擊者的 `InitHitPush(Damage.HitPushX, 攻擊者位置)`：方向為雙方水平連線，正值拉近、負值推遠；**扣 0 也推**（挑戰 2 鐵壁、挑戰 3 對方 HP 為 0 時仍會被打退），HitPushX=0 只停止尚未完成的舊推拉。格擋不推。受擊者在離地軌跡（越頂）期間不推，推拉中途進入離地軌跡也直接結束。`TickHitPush` 在角色 Tick 開頭（記錄本幀地面移動起點之前）沿總位移線性推進 0.15 秒，以根 Capsule 掃掠移動，碰到牆或對手即停在接觸處；新命中取代舊推拉；`ResetRoundCombat` 與 EndPlay 都 `EndHitPush()`。Hit Log 追加 `push=`。

一般命中與格擋都遞增 `CameraShakeEventSerial`，由攝影機播放 0.15 秒、振幅 4 cm 的左右震動，見 [Camera 的命中震動](Camera.md#命中震動第十七週測驗-hit-push-shake移植自-week-08)。

### 連段傷害遞減與破招獎勵（第十七週測驗）

移植自 Week 12 課後實作（combo-scaling-counter）。參數在 `UFightingComboSettings`（Project Settings > Game > Tnda Combo Tuning），C++ 只放中性值，設計值存在 `Config/DefaultGame.ini`：Step 0.1、Floor 0.3、Round、破招傷害 ×1.2、破招硬直 +4 幀；每次命中才讀 CDO，PIE 中改值下一擊生效。

- **連段計數**：一般命中時受擊方仍在 Hitstun 就延續（`ReceivedComboHitCount + 1`），否則從 1 起算；`SetCombatState` 離開 Hitstun（恢復、Blockstun、KnockedOut）時歸零並記 `Combo end: target= hits= to=`；`ResetRoundCombat` 歸零。被擋、揮空不計數。
- **遞減**：第 n 擊倍率 = max(Floor, 1 − Step × (n − 1))；與破招倍率相乘後只做一次小數處理，原始傷害大於 0 時至少扣 1，0 維持 0。X 三段為 10／18／8。
- **破招獎勵**：只有 `CounterHit` 傷害 ×1.2、受擊硬直 +4 幀（Hitstun 0 的招式不加）；截擊、確反維持原結果。`RecordExchangeHit` 回傳本次分類供此使用。破招 X 為扣 12、硬直 33 幀。
- **順序**：遞減／破招 → 挑戰規則（挑戰 2 鐵壁把 CPU 扣血改 0）→ 扣血；挑戰 3 計分記挑戰規則後的值；命中推拉不受影響。Hit Log 的 `hitstun=` 是實際排入的幀數。
- **Log**：`ComboDamage: attacker= target= command= combo_hit= raw= combo_scale= class= counter_bonus= final= deducted= base_hitstun= hitstun=`。
- **頭頂標籤**：一般遊玩時，`UFightingBattleHUD` 每幀依 1P 與其對手的 `LastReceivedHitClassification`，在受擊者頭頂上方顯示「破招 COUNTER HIT」（橘）／「截擊 INTERRUPT」（青）／「確反 PUNISH COUNTER」（紅）約 1 秒（`PlayerHitClassText`／`CpuHitClassText`，`BindWidgetOptional`）；位置在頭頂上方 15 cm（驗收後由 60 cm 下移），與 Debug 面板的標籤接近，兩者同時開時可能部分重疊。
- **測試**：`TndaFighter.Fighting.Combat.ComboRule.*`。

### 一般命中回饋（Week 16）

連續求交沿用最早接觸比例，在該比例內插攻擊球心與受擊膠囊中心線，以膠囊表面求出 `Location` 與指向球心的 `Normal`；正式傷害結算成功且未防禦時，`AFightingCharacter` 發布 `FFightingCombatFeedback`，包含交手／回合、攻擊序列、攻受雙方、Montage、接觸種類與位置。零傷害和致命一擊同樣發布；揮空、無效候選與缺 Damage Row 不發布。事件只驅動表現，不參與扣血、去重或回合仲裁；同一招的多個 Hurtbox 仍由 `HitCharacters` 保證至多一組。雙方同幀互擊各有一筆事件。

玩家與 CPU Blueprint 的 `ReceiveCombatFeedback` 事件圖都讀取 `FeedbackSettings`，以 `ResolveHitFeedback` 選取聲音、Niagara、音量、音高與 3D 衰減，再呼叫 `PlayCombatFeedback`。兩份 Class Defaults 指向同一個 `/Game/Fighting/Settings/DA_FightingFeedback`；`AttackSounds` 以 Montage 對應三招 `m_attack_01_hit`／`02_hit`／`03_hit`，受擊聲為 `m_hitted`，兩段聲音從接觸點疊播。DA 的 `ActionVolume`、`HurtVolume`、`ActionPitch`、`ActionAttenuation`、`HitEffectScale` 與 `HitEffectNormalOffset` 控制本張呈現；BGM、播報及 UI 的音量分類先保留給後續工單。

命中特效 `/Game/Fighting/VFX/NS_FightingHitPlaceholder` 是複製既有 `NE_attack01` 後縮短發射器壽命與循環的佔位素材，原資產不變；元件實測約 1.5～1.8 遊戲秒結束，實際可見長度仍須在 Editor 視聽確認。`bEnableCombatFeedback` 關閉時只略過表現；舊交手、舊回合與已結束的攻擊序列事件不再播放。缺設定或個別素材時僅略過缺項並警告，警告以素材種類與 Montage 去重，Log 附設定資產路徑。RoundOver 讓已生成的短效果自然結束；Round／Match Reset 與 EndPlay 呼叫 `ClearCombatFeedback` 停止並清空播放登記，暫停時播放進度跟隨遊戲時間。驗證案例及人工視聽步驟見 [Week 16 驗證](../../../../.scratch/week-16-combat-feedback/verification.md)與[人工指南](../../../../.scratch/week-16-combat-feedback/verification-brief.md)。

合法候選接著呼叫受擊方的 `EvaluateDefenseIntent()` 決定防禦來源，與每幀更新 `Defending` 的是同一函式：CPU 先看 `CPUDefense` 覆寫（on 為 `CpuForced`、off 為 `None`），Auto 時正式 AI 的 `Defending` 階段且序列相符為 `CpuAI`；玩家讀取即時 `MoveAction`，以當下位置重算相對後退 4，並要求戰鬥狀態非 `Attacking`／`Hitstun`／終態（`Blockstun` 中仍可成立）。防禦命中不套用 Health，依 Damage Row 的 `Blockstun` 幀進入 `Blockstun` 並播放 `AM_Def`，記錄 `CpuForced`、`CpuAI` 或 `PlayerBackward` 來源；其他有效命中才呼叫 `Health->ApplyDamage()`，再由純判定 `EvaluateHitOutcome(bDefenseHit, HitstunFrames, HealthAfter)` 決定唯一結果：命中後 HP 仍大於 0 且 `Hitstun` 大於 0 進入 `Hitstun` 並播放 `AM_Hitted`；`Hitstun` 為 0 只扣血（`DamageOnly`）；`Damage` 為 0 但 `Hitstun` 大於 0 仍進入 `Hitstun`；HP 歸零的那一擊為 `KnockedOut`：不播 `AM_Hitted`、不進 Hitstun，改以同一延後機制進入終態（見下文「擊倒與勝利」）。防禦來源與結果是命中結算結果，不由 Montage 播放成功與否回推；兩份 Montage 都使用 DefaultSlot。

防禦與受擊都會立即停止角色自己的攻擊與 Active Hitbox，分別進入戰鬥狀態 `Blockstun`／`Hitstun`，並鎖住主動移動、面向與新攻擊。硬直長度不再是 Montage 長度：`BeginStun` 在命中當下把 Damage Row 的 `Hitstun`／`Blockstun` 設計幀（每秒 60）換算成秒，以 World 遊戲時間計時器倒數（暫停不累計），`HandleStunExpired` 是唯一解除點，到期以 Neutral 假定狀態評估防禦意圖（`EvaluateDefenseIntentAs`），一次轉移到 `Neutral` 或 `Defending`；反應 Montage 比硬直長時到期以資產 Blend Out 收掉，比硬直短時角色已停在待機仍鎖定到期，Montage 缺失或播放失敗只記 Warning，硬直照常倒數。硬直中再被命中時計時器以新命中那一擊的幀數重新起算、反應從頭重播，不累加、不取較長者；`Blockstun` 中未防住的命中改進入 `Hitstun`。新反應以自身 Blend In 進場，原攻擊以同一段時間淡出，舊反應重播時則使用舊資產的 Blend Out；`AM_Def` 與 `AM_Hitted` 目前分別使用 0.1 秒 Blend In、0.15 秒 Blend Out 與 Auto Blend Out，正式資料的硬直（12／8、18／12、16／10 幀）都短於 0.333 秒的 Montage，所以到期時會提前收掉。雙方候選先收集、再套用硬直與擊倒，故同幀互擊各自依命中當刻的狀態結算，不會因先處理的一方反應而取消另一方已收集的合法命中。`GetStunRemainingSeconds()` 提供剩餘秒數給 Combat Debug 與 PIE 腳本；計時器在 EndPlay 清除，反覆 PIE 不殘留。硬直到期後反應 Montage 的 Blend Out 只是視覺：`IsInNormalGroundState()` 與普通起手都忽略正在 Blend Out 的 Montage（引擎的 `IsAnyMontagePlaying()` 會把淡出中的 instance 也計入，故改查是否仍有 active Montage），到期當幀即可移動、面向與出招，新招與淡出交叉混合；攻擊位移的被動推擠同樣只依戰鬥狀態判定。

### 防禦接觸回饋（Week 16）

2026-10-13 共用一般命中特效 `NS_FightingHitPlaceholder` 已改為接觸點附近的小粒子：三個刀光 Mesh、偏移 flare 與 light 發射器停用，只留三組 Sprite，生成球／柱半徑 6 cm、柱高度 4 cm、發射窗口 0.04 s、Random Lifetime 0.08～0.16 s。Lifetime Mode 原為 Direct Set，必須切換 Random 才使用 Min／Max。音效、命中時機、Block／Landing 與攻擊拖尾未變。最終三招圖片沒有大刀光與折射，Y 接觸區較易被角色遮住；三案時序及十案回歸見[短撞擊驗證](../../../../.scratch/week-16-combat-feedback/verification.md#2026-10-13短促接觸點撞擊特效)。前文約 1.5～1.8 秒與大刀光佔位的描述屬修改前版本。

2026-10-13 三份 `m_attack_0N_hit` 已裁除約 96／173／130 ms 前導並加入 3 ms 淡入；實際匯出 PCM 的 −10 dBFS 強起音約在 2～3 ms。正式命中與防禦仍從素材第 0 秒播放，沒有提前 Gameplay 接觸事件；Block 沿用同一素材與原 0.85 音高。PIE 三招扣血當幀均已有對應聲音與 Niagara，最終裝置出聲延遲未錄音量測。三招畫面仍有大型白色刀光與折射，素材造型待替換，詳見 [起音修正驗證](../../../../.scratch/week-16-combat-feedback/verification.md#2026-10-13三招命中音效前導修正)。

正式 Guard 分支在防禦資格、Damage Row 與去重都通過後發布同一個 `FFightingCombatFeedback`，`Kind=Block`，位置與法線沿用該筆連續求交候選；它不另算接觸、不扣 HP，也不與同筆一般命中回饋重複。玩家後退與 CPU 正式防禦共用此路徑。Blueprint 仍由 `ReceiveCombatFeedback` 讀取共用 DA，`ResolveHitFeedback` 按 `Kind` 選 `BlockSounds`、`BlockEffect`、`BlockVolume`、`BlockPitch`、`BlockEffectScale` 與 `BlockEffectNormalOffset`；Block 僅在接觸點播一段動作聲，不取 `HurtSound`，不對刻意缺少的受擊聲警告。三招初始對應同一批 `m_attack_0N_hit`，但 `BlockSounds` 可獨立替換。

`/Game/Fighting/VFX/NS_FightingBlockPlaceholder` 複製一般命中佔位素材，停用刀光、偏移光暈與光源發射器，保留三組貼近接觸點的藍色短粒子；色彩與粒子壽命可在該 Niagara 的 `InitializeParticle` 參數調整，DA 預設縮放 0.6，聲量 0.6、音高 0.85。粒子壽命為 0.12～0.30 遊戲秒，整個元件實測約 1.5 遊戲秒才停止，畫面可見時長仍須人工確認。Block 沿用一般命中的 Fight／Match／Round／攻擊序列隔離、缺素材警告、暫停及 Reset／EndPlay 清理；缺聲或特效只略過缺項，不改 Guard 結算。正式 PIE 結果與人工比較步驟見同一份 [Week 16 驗證](../../../../.scratch/week-16-combat-feedback/verification.md)。

### 三肢體攻擊拖尾（Week 16）

正式 Damage Notify 開始 Active 時，Character 以 Montage 與當次播放 instance ID 呼叫 `ReceiveAttackTrail`；玩家與 CPU Blueprint 從 `DA_FightingFeedback.AttackTrails` 依 Montage 選 Niagara，再呼叫 Character 的 `PlayAttackTrail` 附掛在現有 Hitbox：`AM_Attack_01` 右手、`AM_Attack_02` 左手、`AM_Attack_03` 右腳。播放入口核對 instance ID 並拒絕同一 Active 的第二條拖尾，晚到的舊事件不能串接新招。揮空也啟動；是否命中不控制拖尾。正常離開 Active 停止發射，已生成粒子以自身壽命消散；受擊中斷、接招交接、RoundOver、Round／Match Reset 與 EndPlay 立即停止所有仍存活的拖尾。每次 Active 新建獨立元件，不讓 Ribbon 從舊招或重設前的位置跨接。

`/Game/Fighting/VFX/NS_FightingAttackTrail` 複製既有 `NE_attack01`，只保留一個粒子發射器並改成 Ribbon renderer。`InitializeParticle` 的 Lifetime Mode 設 Random、Min／Max 均為 0.22 遊戲秒；其他舊刀光發射器停用。三招現共用此資產，完成品可在 `AttackTrails` 分別替換；`TrailScale` 控制大小，顏色與壽命在 Niagara 複本調整。缺某一 Montage 的拖尾素材或整份設定時只警告並略過拖尾，`bEnableCombatFeedback` 關閉時不產生拖尾，不改正式攻擊與命中結算。實際畫面與時間證據見 [Week 16 驗證](../../../../.scratch/week-16-combat-feedback/verification.md)。

### 越頂實際著地回饋（Week 16）

2026-10-13 現場 LandingSound 原指向引擎 `Foliage_Placed`。依使用者選擇保留其聲音，新增專案副本 `/Game/Fighting/Audio/m_landing_impact`，裁除 86.146 ms 前導、加 3 ms 淡入並更新 DA 選材；強起音約 3.521 ms。LandingVolume=0.8、LandingPitch=1.0、落地判定與兩路 Niagara 保留，原引擎素材不改。首次與重複 6Y 接地三案均在離地軌跡結束當幀觀察到聲音與兩路特效，詳見[落地起音驗證](../../../../.scratch/week-16-combat-feedback/verification.md#2026-10-13landing-sound-前導修正)。下方 `m_crossover_landing` 是初版選材的歷史記錄。

`BeginAirborneArc` 於正式越頂離地建立一次著地回饋資格；被打斷、落下或 RoundOver 都保留資格。`LandAirborneArc` 在原生落地或軌跡踩上可站立面後，重新查詢分開後的地板，只在 `IsWalkableFloor` 時消耗一次；`FFindFloorResult.HitResult` 的接地點／法線供 3D 聲源與兩路 Niagara 使用。Character 以同步 `ReceiveLandingFeedback` 通知 Player／CPU Blueprint，由 Blueprint 從共用 DA 解析素材，再將本次序號與選材交回 `PlayLandingFeedback`；過期或重複回呼不播放。未接地仍下落時不播放，重複落地無第二次資格。`ResetRoundCombat` 在搬移角色前清掉資格並停播已生成元件，EndPlay 同樣清理；RoundOver 不清資格，故空中 KO 後首次落地仍有回饋，不重判正式結果。

`DA_FightingFeedback` 獨立設定 `LandingSound`、`LandingDustEffect`、`LandingRingEffect`、`LandingAttenuation`、音量／音高與兩路尺寸；現用 `m_crossover_landing`、共用 3D 衰減，以及從既有 Niagara 複製的兩個短效佔位資產。塵土佔位粒子壽命 0.16～0.32 遊戲秒、環佔位 0.28 遊戲秒，兩者都只留單一發射器；視覺造型待人工替換完成品，接線與時間證據見 [Week 16 驗證](../../../../.scratch/week-16-combat-feedback/verification.md)。素材缺失各警告一次並略過該項；關閉 `bEnableCombatFeedback` 只關聲光，不影響越頂與出界。

### 擊倒與勝利

Week 14 在完整幀末先處理既有 KO／RingOut，再比較到期時的目前 HP。TimeOver 敗方保留 HP，沿用下述終態清理；空中中止離地驅動後以原生重力下落，站穩分開並恢復 Pawn 碰撞。勝方本招收尾後 Victory，Draw 則雙方自然收尾回待機，不新增動畫。RoundOver 不再接受新命中或出界改判，兩秒 Reset 可中止長收尾。正式倒數與結果資料見 [Match](Match.md#正式倒數與到期結算week-14)。

Week 13 起，命中與出界入口先要求共同 Fight 資格。雙方同幀命中、出界與擊倒套用完成後，GameMode 定案唯一回合結果，進入 RoundOver 後清有效 Hitbox 與預約；晚到 Notify 不再開啟有效傷害。結果及等待介面見 [Match](Match.md#回合資格與唯一結果week-13)。勝方當前招式仍按下述契約收尾，重力與場地碰撞保留。

受擊方 HP 歸零的那一擊由 `EvaluateHitOutcome` 回 `KnockedOut`，與硬直一樣延後：先 `QueueKnockedOut(Depleted)`，等同幀雙方候選都結算後才由 `BeginKnockedOut(Cause)` 套用：清硬直計時器、原攻擊與反應以淡出釋放、清預約與主動移動，記錄成因並轉移到 `KnockedOut`（轉移 Log 的 reason 為 `Depleted`、`RingOut` 或 `TimeOver`），以反應播放槽播放 `AM_EndLost`。兩個結束 Montage（`AM_EndLost` 1.67 秒、`AM_EndWin` 1.13 秒）已在資產關閉 Auto Blend Out，播到末幀後停住不淡出；Montage 缺失或播放失敗只記 Warning，終態仍成立。純規則 `EvaluateHitRule` 新增 `TargetEnded`：對手已在 `KnockedOut`／`Victory` 時候選一律不成立、不扣血、不播反應，也不消耗本招命中；終態角色的 `SubmitCommand` 與對手已擊倒時的新起手／預約都被拒絕（`match ended`），`DoMove` 與 CPU 行動資格同樣因 `IsCombatStateActionable` 為 false 而無效，但自動面向持續（`UpdateFacing` 對落地的終態放行）。

勝負在雙方擊倒都套用後由 `ResolveMatchOutcome` 以純規則 `ResolveVictoryState(Self, bOpponentKnockedOut)` 決定：對手 `KnockedOut` 且自己非終態、非 `Attacking` 時立即 `EnterVictory`（清計時器與反應播放，轉移到 `Victory` 並播 `AM_EndWin`）；`Attacking` 則清預約、等本招完整收尾後在 `FinishAttack` 進入 `Victory`；同幀雙方歸零時兩邊都已是 `KnockedOut`，沒有勝方。Week 13 結果產生兩遊戲秒後，GameMode 完整 Reset 再戰，不等待長結束動畫；被動推擠對終態不生效（`CanBePushed` 只允許可行動、攻擊與硬直），終態角色仍受碰撞與重力。

出界（[ADR-0007](../../../../docs/adr/0007-ring-out-replaces-crossover-containment.md)）與 HP 歸零共用同一條延後套用：每幀結算點（`HandleWorldPostActorTick`）在命中候選結算後，對雙方呼叫 `QueueRingOutIfOutsideArena()`。角色 CharacterMovement 站穩在可行走地面、不在離地軌跡期間（`IsAirborneArcActive()` 為 false），且腳下地面的 Actor 沒有 `ArenaFloor` Tag，就由純規則 `ShouldRingOut(bStandingOnGround, bOnArenaFloor, Self, Opponent)` 判定出界並 `QueueKnockedOut(RingOut)`（Log `Ring out: actor=... location=... floor=...`）。任一方已是終態時不判定；兩方都以本幀開始時的狀態評估後才一起套用，因此同幀雙方出界、或一方出界一方 HP 歸零，都兩邊 `KnockedOut` 而沒有勝方；同一角色同幀兩種成因都成立時保留先排入的 `Depleted`。出界不改 HP，也不移動角色，落敗方停在著地處；勝方沿用上方勝利規則。`GetKnockOutCause()`（BlueprintPure，`None`／`Depleted`／`RingOut`／`TimeOver`）供 Debug 與 PIE 腳本區分成因。

## 成本與除錯

- 非 Shipping 可用 `tnda.Debug.ContinuousHitStats 1` 在 Output Log 量測本次出招的 `pose_samples`／`prep_ms`，以及實際更新的 `delta`／`segments`／`processed`／`queries`／`detect_ms`；預設 0 不輸出逐段資料。冷、暖出拳都會重建本次快照，不保留跨攻擊的全域動畫快取。
- `tnda.Debug.ContinuousHitUpdateBudget` 預設 256，僅供非 Shipping 測試把單次更新預算降到 1～256 以驗證降級；正式上限固定 256。準備整段 Montage 也以 256 段為上限。超限會停止本次新增命中並只記一次 Warning，攻擊操作鎖定仍依原 Montage 收尾；下一招重新嘗試。
- 玩家 Class Defaults 的 `Show Combat Debug` 或 PIE Console `tnda.Debug.ShowCombatDebug on|off` 顯示青綠色 Hurtbox、橙色 Active Hitbox、命中後 0.5 秒紅色受擊部位，以及本幀實際檢查的短段軌跡與 HP。關閉時不收集繪圖線段，不改判定。命中 Log 記 `montage_time` 和 `compensated`；一般遊戲不逐樣本記錄。

## Editor 設定與驗收

- Project Settings > Engine > Collision 可看到 `Hitbox`／`Hurtbox` 兩個 Object Channel 與 Profile；修改後保存到 `DefaultEngine.ini`。
- Blueprint Viewport 調整 7 個元件的尺寸與位移後編譯、保存；驗收時以 Python 回讀 BP 的元件覆寫值確認。
- Automation：`TndaFighter.Fighting.Health.ApplyDamage` 不依賴 World，涵蓋夾 0、重複扣血、負值與 MaxHealth 下限；`TndaFighter.Fighting.Combat.HitRule` 涵蓋命中規則順序、清單過濾、自傷排除、命中集合、`EvaluateHitOutcome` 的防禦／Hitstun／DamageOnly／KnockedOut 分支與設計幀換算；`TndaFighter.Fighting.Combat.CombatStateRule` 涵蓋戰鬥狀態終態、可行動與硬直分類的純規則；`TndaFighter.Fighting.Character.ReactionMontageBlend` 驗證防禦與受擊 Montage 的 Blend In／Out 契約、舊反應結束回呼不可解除重播後的新硬直、Montage 結束只釋放播放而硬直由計時到期解除，以及 Montage 缺失仍進入硬直；`TndaFighter.Fighting.Combat.ContinuousHitGeometry` 涵蓋弧線接觸、長弦誤傷反例、相對運動及零位移。Issue 01 的 `tests/issue01_t01_pie.py`、`tests/issue01_t06_pie.py` 與 `tests/issue01_contract_pie.py` 另走正式選招、Montage、連續判定與 Health；Issue 02～04 的 [PIE 測試](../../../../.scratch/hitbox-continuous-detection/tests)另涵蓋生命週期、三招幀率／倍率矩陣及移動對手。Development 打包版由 [run_packaged.ps1](../../../../.scratch/hitbox-continuous-detection/tests/run_packaged.ps1) 執行實際關卡、World Tick、動畫進度、hitch 及扣血斷言。逐項結果見 [驗收紀錄](../../../../.scratch/hitbox-continuous-detection/verification.md)。
- 完整驗收案例、Notify 時間範圍與命中實測數據見 [Week 07 驗收](../../../../.scratch/week-07-hitbox-damage/verification.md)。

## 目前限制

共同角色提供 `GetAttackSequenceSerial()` 作為同一角色內的攻擊序列身分：一般起手成功才遞增，Buffered 消耗與窗口內直接 Started 的合法交接保持同值，最後完整淡出後回傳零。CPU 據此追蹤一次後續的攻擊組；它不依招式 ID 或 CameraShot 判斷某次動作。個別播放的 Notify／回呼仍核對原 AnimInstance 與 Montage instance ID。

- 硬直已由 Damage 表資料驅動，HP 歸零或出界進入 KnockedOut、對手進入 Victory；沒有擊退；Week 13 已加入唯一回合結果與完整自動再戰。CPU 已可自主選招、一次合法後續及正式防禦，玩家可在命中當下以相對後退防禦。規則尚未區分上下段、不可防禦技或摔技，也沒有削血、Guard Meter 或 Just Guard；RoundOver 雙方不再接受新命中與輸入，兩遊戲秒後由 GameMode 正式重設。
- Hitbox 由 Command 資料指定，不檢查是否與動畫實際揮出的肢體一致；課堂實測左手球體碰不到時改資料即可。
- 重建來源目前限定既有教材的單一 DefaultSlot、單一非循環片段（可裁切前後段、可設片段倍率，取樣經 AnimTrack 換算）；局部姿勢抽離根位移，再以接觸協調後的實際世界位置建立判定軌跡，避免重複位移。不重播任意 AnimBP、IK、ragdoll、跨 Slot 或跳段。非攻擊對手的長幀 Hurtbox 採兩端實際膠囊線性／最短弧內插，有限 1／120 秒分段也不保證任意曲線的數學零漏判；規格所列正式三招與幀率／倍率範圍須以實測為準。
- 每份 Montage 必須恰一段 Damage；多段視為錯誤。相鄰同 Montage 不支援，由 Link 驗證拒絕。
- Combat Debug Draw（玩家 Class Defaults `Fighting Debug > Show Combat Debug`）已擴充：青綠色膠囊常駐描邊雙方 Hurtbox、橙色球描邊 Active Hitbox、紅色粗線加 `HIT <部位>` 紅字標示剛被命中的對手 Hurtbox（命中後維持 0.5 秒），畫面左右兩側面板含雙方 HP；圖例見 [玩家](Player.md)。
