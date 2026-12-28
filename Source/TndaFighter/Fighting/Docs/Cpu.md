# CPU 對手模組

## 責任

Week 13 的 GameMode Fight 是共同戰鬥資格。非 Fight 由 Controller 仲裁回 `RoundInactive` 並停止 StateTree、接近、攻擊組與正式防禦資料，保留教師 AI 啟用意圖；測試移動及手動送招同樣受共同資格限制。Fight 再依既有意圖及測試模式恢復控制，不取消 RoundOver 勝方仍在收尾的本招。

`AFightingGameMode` 在玩家初始化完成後建立唯一 CPU 並完成一對一配對；`AFightingCpuCharacter` 繼承共同的 `AFightingCharacter`，仲裁正式 AI 與測試移動；`AFightingCpuController` 持有唯一 `StateTreeAIComponent`，管理啟用意圖與控制生命週期。

原始碼：`FightingCpuCharacter.h/.cpp`、`FightingCpuController.h/.cpp`、`FightingCpuStateTree.h/.cpp`

## 出生設定與生成

關卡中的 `CpuStart` 是 Player Start Actor，`PlayerStartTag` 為 `CpuStart`。GameMode 使用它的 Transform 生成 CPU，建立玩家／CPU 雙向弱參照，再依雙方實際位置設定水平朝向；定位完成不等待落地。配對拒絕無效、自身或覆寫既有對手，不會改選最近角色；失敗時移除本次生成的 CPU 並停止開場。

GameMode 的 `Class Defaults > Fighting Match > Cpu Class` 必須指定有效且非抽象的 `AFightingCpuCharacter` 子類，使用 `AdjustIfPossibleButAlwaysSpawn` 處理出生碰撞。

## 設定錯誤

CPU 設定、出生點與生成錯誤統一交由 GameMode 回報；PIE 提示後停止對局，打包版保留 Error Log。完整契約見 [對局與出生](Match.md)。

## 角色與 AI 狀態

`AFightingCpuCharacter` 預設 `AutoPossessAI=PlacedInWorldOrSpawned`；正式角色使用 `BP_FightingCpuController`。Controller 的 `StateTree` 元件由 C++ 建立，Blueprint 只設定 `StateTreeRef`。Possess 不會自行啟動；GameMode 完成配對、定位與相機初始化後呼叫 `NotifyMatchReady()`，角色 Tick 再檢查同 World 的合法雙向配對及控制歸屬，才啟動 StateTree。

舊有的 `ST_CombatEnemy` 與三份 Evade／Fallback／Flank EQS 已移除。Week 09 實作前回讀確認 Controller Blueprint 沒有 StateTree 元件，現由原生類別提供唯一執行者。新的 `ST_FightingCpu` 使用 AI Component schema，Evaluator 讀取角色中心水平距離與 `IsInNormalGroundState()`；資產選擇「接近／攻擊／等待／資格暫停」並管理轉移，Controller Tick 不實作行動決策。

StateTree 公開參數為 `EnterDistance=100 cm`、`ExitDistance=120 cm`、`ApproachSpeed=400 cm/s`、`WaitDuration=0.8 秒`。節點直接綁定這些參數；進入值必須大於零且小於離開值，速度與等待須大於零，全部須為有限值，否則回報 Warning 並停止動作。距離 ≤100 進近戰，>120 才離開；中間保持前次結果，首次或恢復時從非近戰初始化。接近沿目前對手方向送 `AddMovementInput`，保留加速、重力與碰撞，不依賴 NavMesh；近戰判定不是必中射程。

### 正式防禦決策

根參數另提供 `DefenseDistance=120 cm`、`DefenseReactionTime=0.05 秒`、`DefenseChance=0.5`，三者是 Defense 節點的唯一可編輯來源。反應時間在 Week 11 由 0.2 秒下修：招式重調後最快的 X 第 8 幀就命中，0.2 秒（12 幀）會讓 CPU 永遠擋不到第一擊。距離與反應時間須為有限非負值，機率須為有限且位於 `[0,1]`；任一無效都沿用整棵 AI 的 `InvalidParameters` 停止政策。Chance 0 關閉正式防禦，Chance 1 穩定抽中；正式防禦和攻擊選招共用同一個 CPU `FRandomStream`。

CPU 對每個新出現的非零玩家 `AttackSequenceSerial` 只觀察一次，第一次看見就記錄，不因不合格、抽選失敗、X→Y 後續、AI 恢復或反應結束補抽。正式控制、開場、雙向配對、測試模式關閉、一般落地且距離不超過 DefenseDistance 時才抽選；同幀抽中優先於 CPU 起手。抽中後進入 `DefensePrepare`，停止主動接近與起手，以 World 遊戲時間等待 ReactionTime；暫停不扣時間，完成前被打仍正常扣血並取消本次防禦，序列提早結束則不進空防。

準備完成時只確認同一序列與控制仍有效，不重查距離；進入 `Defense` 後維持到該序列歸零，因此退遠、揮空、Link 或 Recovery 都不提早離開。同序列的合法命中不扣 HP 並播放 `AM_Def`。序列和防禦反應都結束後才進入 0.8 秒 Wait；新的合格序列可中斷 Wait。CPUAI off、測試模式、失去控制／對手、EndPlay 與 World cleanup 清除正式防禦資料但不截斷已開始的反應；恢復時只把當前既有序列標成已看過。正式 `Defending` 階段期間 CPU 的戰鬥狀態為 `Defending`、意圖 `CpuAI`；`CPUDefense on`／`off` 期間不抽選、不進 `DefensePrepare`，序列仍會被消耗，切回 `auto` 只對下一個新序列生效。

### 攻擊組、沿 Link 接招與等待

近戰且具備正常資格時，資產選擇攻擊 Task。角色當下呼叫 `GetCommandCandidates`，只對每個唯一 ID 的索引做一次 `FRandomStream::RandRange`，再以已解析的 Attack／Direction 送入共用 `SubmitCommand`。只有 Started 才建立本次攻擊組；無候選或 Rejected 也轉入相同等待，同幀不換招重試。追趕與等待不預選，新增合法資料可參與下一次決策。

起手 Started 後保存共同 `GetAttackSequenceSerial()` 身分。每一招第一次觀察到正式 Preorder 開啟，從本招 `CurrentAttack.Link` 快照限制候選，再等權抽選並送共同 `SubmitCommand`；可回傳 Buffered 或在窗口內直接 Started。每一招只做一次決策，同一招的拒絕、過期、受擊清預約都不重送；送出前受擊仍保留機會，揮空也不額外取消。長幀跨過整窗則不補送。接上的下一招以招式 ID 區分，另有一次機會，因此攻擊組沿 Link 一路接到沒有後續為止：正式資料為 1→4→5、1→4→2 兩種三段終點或 1→3。ID 4 的 Link 候選 ID 5／2 各有唯一位置、等權抽選；ID 2 使用相對前方 6 的語意交給共用 `SubmitCommand`。判斷只看招式 ID 與 Link，第三段重用 `AM_Attack_01` 也不被跳過；起手候選不含沒有起手資格的 ID 4／5，但包含無傷害的越頂（ID 6，Keys `6,Y`）：它與 X、6X、Y 各佔一個等權位置。越頂的 Link 為 `2`，但預約窗口只在越過對手後才開（[ADR-0009](../../../../docs/adr/0009-crossover-link-gated-on-crossed.md)，見 [Character](Character.md#越過後接招adr-0009)），所以 CPU 越過 1P 時沿同一後續流程送語意 6 的 X、落地接踢，沒越過時攻擊組只有越頂一招；CPU 不另加決策。CPU 越頂與 1P 走同一套離地軌跡、互不阻擋與落地分開規則（見 [Character](Character.md#離地軌跡)）；CPU 決策本身不因越頂另開分支。1P 越頂不會命中，所以 CPU 就算已決定防禦該序列，也不會產生防禦命中或幀優勢。

攻擊組身分與已嘗試紀錄保存在 CPU，Task 重選不重置；共同序列直到最後一招完整淡出或 CancelAttack 收尾才結束。StateTree 接著轉入等待 Task，以 World 遊戲時間計時。等待不主動追趕，對手退開也不提前結束；暫停不扣時間，期滿才重新量距離與判斷資格。傷害、Notify、CameraShot、本招快照與更新規則全由共同戰鬥流程負責；HP 歸零那一擊進入 KnockedOut，之後 StateTree 停止行動（見「目前限制」）。

CPU 與玩家共用 Montage 水平 Root Motion：自主 X→Y 的兩招各依自己的播放進度移動，交接不重播舊招位移。CPU 在地面出招期間仍可被玩家的攻擊或一般行走推動，不因被推取消原招；雙方朝向彼此主動移動時依當幀位移對頂。自主選招與接招的本次回歸證據見[攻擊 Root Motion 驗證紀錄](../../../../.scratch/attack-root-motion-push/verification.md)。

正常遊戲每個 CPU 使用新亂數種子；驗收可呼叫 `SetAIRandomSeed(Seed)`，只在候選、資料與事件順序一致時保證相同抽選。唯讀 `AISelectedCommandId`、`AIWaitRemaining` 提供最後準備提交的起手／後續 ID 與剩餘遊戲秒數，不作為決策快取。後續選擇及預約消耗都查最新 Command；目前攻擊及其 Link 快照不受更新改寫。

非 Shipping Console 的 `tnda.Debug.CPUAI on|off`（也接受 `1|0`）沿 Player 0 的既有配對呼叫 Controller `SetAIEnabled`，只保存當次 Controller 的意圖。無遊戲 World、合法配對或 Controller 時回報 Warning，不快取待套用命令。off 清移動、輸入預約及攻擊組的後續權限，已開始的本招自然播完；再次 on 捨棄舊等待、重新初始化距離，等原攻擊完整結束才可再決策，不重新認領或預約。相同值重複呼叫不重啟。對手或 Controller 失效則透過共用 `CancelAttack()` 收尾，不尋找替代對手。合法配對恢復後重新初始化距離；UnPossess／EndPlay 停止 Task 並移除 Tick 前置關係。

### 教學操作與 Debug

1. 在 `ST_FightingCpu` 根參數調整七個數值並編譯；Controller 的唯一 StateTree 元件引用該資產，節點 bindings 不另存可編輯副本。先用正式 100／120／400／0.8 與 Defense 120／0.2／0.5 展示。
2. PIE 後輸入 `tnda.Debug.ShowCombatDebug on`，觀察 `AI` 階段、`Intent`、當下水平 `Distance`、近戰記憶 `Near`、最近選中 `ID`、剩餘遊戲秒 `Wait`，以及 Defense phase、最近已觀察 `Observed`、正式追蹤 `Sequence`、Roll、Ready、`Override`（auto／on／off）與目前防禦意圖 `DefIntent`（第一行的 `Intent` 是 CPUAI 啟用意圖）。
3. `Reason` 為 `ManualOff`、`TestMovement`、`NotReady`、`CannotAct` 或 `InvalidParameters` 時，分別表示手動停用、測試覆蓋、未就緒／控制失效、共同攻擊／空中資格鎖及參數錯誤。`None` 表示沒有這些限制；等待仍由 `AI: Waiting` 與秒數說明。對手無效的距離顯示 −1。
4. 在接近、攻擊及等待中交替 `CPUAI off`／`on`，或重複同值，觀察本招正常收尾與恢復。後續已 Started 時不回滾成起手。
5. 將 CPU runtime `Test Movement Mode` 改為快／慢靠近或遠離；正式速度會還原成原 600 cm/s 基準，慢模式輸入比例 25%。模式期間 `CPUAI` 只更新意圖，off 不關測試模式；退出測試時只有最後意圖 on 才恢復正式 AI。共同攻擊鎖仍阻擋測試移動。
6. `tnda.Debug.ShowCombatDebug off` 關閉唯讀顯示；Debug 不送招、不改決策，也不保存跨 PIE 的角色或意圖。重新 PIE 從正式預設 on 開始。

### CPU 測試模式

`AFightingCpuCharacter` 的 Class Defaults 內有 `CPU Test Movement` 類別屬性，用於 PIE 與教學驗收，不是正式 AI：

| 屬性 | 預設值 | 用途 |
| --- | --- | --- |
| `Test Movement Mode` | `關閉測試流程` | 預設不提供測試移動輸入。開啟後可選相對 1P 的靠近／遠離，各有慢與快四種模式；慢速使用 CPU 原本最高移速的 25%，快速使用 100%。 |

測試流程啟用時先暫停正式 AI、清預約並還原 AI 暫時覆寫的最高速度，再送測試輸入；Editor runtime 屬性切換也經過同一仲裁。關閉後依 Controller 保存意圖恢復。CPU 每幀讀取共同對手方向，換位後繼續所選靠近或遠離模式；無 Controller 仍可用 `CharacterMovement` 消耗測試輸入。正式與測試移動都須符合共同正常地面資格。

## 角色面向

Week 08 的 CPU 直接呼叫共用 `SubmitCommand("X", {})` 起手，再於 Preorder 內呼叫 `SubmitCommand("Y", Directions)` 預約；回傳 Rejected／Buffered／Started。Link、0.5 秒期限、受擊清理與無縫交接均使用基底規則；舊 `TryExecuteCommand` 僅在 Started 時為 true，不能用 false 推論預約失敗。`CurrentAttack.Link` 是本招快照，下一招在消耗當下重新查表。

CPU 可由呼叫者使用共同 `TryExecuteCommand("X", {})`、`TryExecuteCommand("Y", {6})` 與 `CancelAttack()`；起招仍須有效正式對局的 Fight 資格。呼叫者直接提供攻擊語意及目前方向集合，不模擬鍵盤；和玩家使用同一 GameInstance 的 Command 快取。攻擊包含完整淡出期間不提供測試移動輸入，收尾後沿用原 `TestMovementMode` 恢復。這些手動入口與正式 StateTree 自主流程共用戰鬥規則。

`GetTestMovementMode()`／`SetTestMovementMode()` 供共用 Console 情境暫停及還原教師測試移動；設定沿用下一 Tick 的原仲裁，不另建立控制旗標。RoundScenario 保存原模式，停止時先還原模式再還原 AI 意圖。

`BasicAttackMontage` 已移除，Montage 與倍率來自正式 CSV 選中列；`CurrentAttack` 可唯讀觀察該次 ID／Keys／Montage／PlayRate／DamageId／Hitbox／Hurtboxes。測試移動預設 Disabled，正式 AI 預設啟用。CPU 與玩家共用生命值及判定元件，`BP_FightingCpuCharacter` 可獨立調整 7 個元件尺寸與 `MaxHealth`，見 [戰鬥判定](Combat.md)。

CPU 停用 `bUseControllerRotationYaw`、Character Movement 的 `bUseControllerDesiredRotation` 與移動方向轉身。它和玩家一樣由 `AFightingCharacter` 寫入 Actor Yaw，測試移動與正式 AI Controller 都不能覆蓋共同對手面向。CPU 的 Tick 依序為角色仲裁、StateTree、CharacterMovement，讓同幀只消耗取得控制的移動來源。`ABP_Manny_Combat` 只根據 Gameplay 與 Character Movement 的結果選擇 Pose，不負責世界面向。

正常遊戲的 CPU Capsule 對 Pawn 維持原本的 `Block`。非 Shipping PIE 若要展示真正換邊，可使用 `tnda.Debug.FighterOverlap on`（也可用 `1`）暫時讓已配對雙方穿越；完全分離後必須使用 `off`（也可用 `0`）還原。指令不會改寫 CPU Blueprint 或 Class Defaults。

### CPU 防禦覆寫除錯

非 Shipping 的 PIE／Game World 可用 `tnda.Debug.CPUDefense on`（或 `1`）、`off`（或 `0`）、`auto` 設定配對 CPU 的防禦覆寫：`on` 讓可待機的 CPU 固定進入 `Defending`（意圖 `CpuForced`），只有 1P 的有效命中落在 CPU 時才播放 `AM_Def` 且 HP 維持不變；`off` 讓 CPU 永不防禦（意圖 `None`）；`auto` 清除覆寫、交還 StateTree。on／off 期間正式 AI 不抽選。覆寫由 `AFightingCpuCharacter::SetDefenseOverride()` 持有（`GetDefenseOverride()` 唯讀；介面在所有組態存在，只有 Console 入口限非 Shipping），隨角色與 World 一起消失，不改寫 Blueprint、Class Defaults 或日後 AI 設定；命中結算與 Debug 都經 `EvaluateDefenseIntent()` 讀它，不讀任何指令靜態物件。切換不截斷已開始的 Blockstun 或反應動作，只更新待機的 Neutral／Defending；用法錯誤或找不到配對時記 Warning。CPU 的意圖不看戰鬥狀態（與舊指令相同）：`on` 期間 CPU 在 Attacking／Hitstun 中被打仍為防禦命中。舊 `tnda.Debug.CpuAlwaysDef` 已移除，不留別名。

`tnda.Debug.FrameScenario A|B|C` 會經同一組正式介面關閉 CPU AI、把防禦覆寫設為 `on`，CPU 擋下第一擊後改為 `off`，再由指令代替 CPU 送招；`off` 把兩者還原成執行前的值。細節見 [Combat](Combat.md#情境指令-tndadebugframescenarioweek-11)。

## Development 打包展示

完成 Windows Development cook／stage／package 後，直接開啟 `Saved/StagedBuilds/Windows/TndaFighter.exe`。預設 stage1 會建立正式配對並自動接近、選招、沿 Link 接招及等待。玩家仍可用既有 U／I 與方向鍵操作；Console 的 `tnda.Debug.CPUAI on|off`、`tnda.Debug.CPUDefense on|off|auto` 與 `tnda.Debug.ShowCombatDebug on|off` 也可在 Development 使用。

自動驗收使用 [run_packaged.ps1](../../../../.scratch/week-09-cpu-ai/tests/run_packaged.ps1)，先依專案規則關閉 Editor。腳本直接監督真正的 Game binary、不傳 map URL；`-TndaCpuAcceptance` 才掛上驗收觀察與 seed 7，不替 AI 送招或校準位置。連續完成三組、實際 X→Y、HP 下降及等待才通過，另保存畫面、Log 和程序退出碼；一般啟動不注入種子或 Debug。既有 Hitbox 打包 fixture 明確停用自身 CPU 的 AI，避免移動靶改變原驗收站位。

30／60／120 FPS 可用 [fps_pie.py](../../../../.scratch/week-09-cpu-ai/tests/fps_pie.py) 的 `fps_limit` 重跑；以 World delta 記實際平均／中位 FPS，並核對角色位移、連段及完整收尾到下組的遊戲秒數，測後還原 `t.MaxFPS`。

## 目前限制

CPU 攻擊組沿 Link 接招，不做命中確認或必中條件；揮空也照常接下一段。正式防禦只觀察攻擊序列、距離與一次機率，不預測 Hitbox 是否真的命中，也沒有上下段、不可防禦技、摔技或 Guard Meter。正式與測試移動都只沿對手方向直線行進，牆面受阻時不繞路或瞬移。選招不看場地邊界：越頂（ID 6）仍與其他起手等權抽選，CPU 把對手逼到短牆或基準牆邊時可能越過牆而自己出界（[ADR-0007](../../../../docs/adr/0007-ring-out-replaces-crossover-containment.md)），也不會刻意把對手逼向牆邊。任一方進入 `KnockedOut`／`Victory` 後，CPU 的 `IsInNormalGroundState()` 為 false，Evaluator 的 `bCanAct` 停止接近、起手與防禦抽選（`AIStage` 停在 `RoundInactive`），`tnda.Debug.CPUAI` 意圖不變、StateTree 資產結構未改；GameMode 接受成對幀末結果後，兩遊戲秒自動完整重設並沿用同一名 CPU。CPU AI 基線見 [Week 09](../../../../.scratch/week-09-cpu-ai/README.md)，防禦驗收見 [combat-defense-rules](../../../../.scratch/combat-defense-rules/verification.md)。

## 回合清理

Reset 清除實際接近輸入與速度覆寫、攻擊組和後續嘗試、已觀察及追蹤的防禦序列、準備期限、決策等待與近戰記憶。AI 啟用意圖、防禦覆寫、測試移動及亂數序列保留；Fight 重新啟動 StateTree，首招重新觀察，不繼承上一回合等待。
