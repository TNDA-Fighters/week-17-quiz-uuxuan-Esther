# Fighting

`Fighting` 實作一名本機玩家對一名 CPU 的格鬥關卡流程。功能依責任分成九個文件模組；各文件記錄
介面、Editor 設定、失敗行為與目前限制。這些模組是文件與職責分組，原始碼仍屬於同一個
`TndaFighter` Unreal Module。

Week 17 正式入口改從 `entry` 經 `loading` 進 `stage1`。`AFightingGameMode` 在 `UTndaGameFlowSubsystem` 回報必要資源 Ready 前暫緩玩家與 CPU 生成；角色、相機、HUD 與載入畫面交接完成才啟動 ROUND／READY。教師直接在 `stage1` PIE 也會先準備同一批必要資源。角色的四個防禦／受擊／勝敗 Montage 在進入戰鬥 World 後取得，避免原生類別的預設物件讓 entry 提早載入戰鬥動畫。原有整場兩勝規則與原地 Match Reset 沒有改動；結算後〈回主選單〉已直接返回 entry 並釋放當場資源。GameMode 仍負責正式 BGM cue 與選材，實際音軌交由 GameInstanceSubsystem 跨 World 持有；EndPlay 只清戰鬥播報等本場聲音。流程證據見 [Week 17 驗證](../../../.scratch/week-17-game-flow/verification.md)。

正式入口若在 stage1 第一個 Tick 或既有角色／相機檢查時發現初始化失敗，`ReportStartupError` 交由跨 World 黑幕顯示原因，確認後才回 entry；揭幕後才失敗時會重建已移除的黑幕。直接 stage1 PIE 仍用 Editor 錯誤對話框結束。戰鬥表現設定取材時，可選的 Niagara、動作聲與 BGM 缺值會傳回空素材供現有播放端略過，不影響回合仲裁。Week 17 的 `tnda.GameFlow.FailAsset` 僅供受控缺失驗證，正常值為 0。

正式畫面使用 Battle HUD，回合課堂示範預設關閉六行教學摘要，獨立 Console 為 `tnda.Debug.ShowRoundDebug on|off`；正式資料與結果副本責任見 [Player](Docs/Player.md#回合流程教學摘要)。四張工單的 [驗證紀錄](../../../.scratch/round-flow-teaching-debug/verification.md)及 [教師操作指南](../../../.scratch/round-flow-teaching-debug/verification-brief.md)包含結果保留、暫停待重設、多 World／全域抑制、兩解析度與真實 Frame Bar 的限制。

## 模組索引

共用命中特效已縮為接觸點附近的短粒子，大刀光與折射來源停用；三招 PIE 畫面／時序及十案回歸通過。參數、第二招遮擋限制與證據見 [Combat](Docs/Combat.md) 與 [短撞擊驗證](../../../.scratch/week-16-combat-feedback/verification.md#2026-10-13短促接觸點撞擊特效)。下方音效初測的大刀光描述屬修改前觀察。

Landing Sound 現使用專案副本 `m_landing_impact`，保留 Foliage_Placed 聲音並裁短前導，接地三案 PIE 通過；細節與裝置聽測限制見 [Combat](Docs/Combat.md) 與 [落地起音驗證](../../../.scratch/week-16-combat-feedback/verification.md#2026-10-13landing-sound-前導修正)。

三招命中音效已於 2026-10-13 修整前導，正式接觸事件仍是播放起點；PIE 時序與既有十案回歸通過。特效仍為大型刀光佔位，裝置聽測待驗，查核入口見 [Combat](Docs/Combat.md) 與 [本輪證據](../../../.scratch/week-16-combat-feedback/verification.md#2026-10-13三招命中音效前導修正)。

stage1 按 Esc 顯示 BattleHUD 內建暫停層，World 對戰暫停。上方〈回主選單〉返回 entry，下方〈離開〉恢復對戰；結算與暫停按鈕支援滑鼠及方向鍵／Tab／Enter／Space，焦點以金色底、白色粗框及深色字清楚標示。切換播放 Select 音效。Designer 版面與責任見 [Battle HUD](Docs/HUD.md)，[規格](../../../.scratch/stage1-pause-menu/spec.md)、[驗證紀錄](../../../.scratch/stage1-pause-menu/verification.md)及[人工指南](../../../.scratch/stage1-pause-menu/verification-brief.md)。C++ 編譯及實際操作尚待使用者執行。

| 模組 | 主要類別 | 文件 |
|---|---|---|
| 共同角色資料 | `AFightingCharacter` | [Character](Docs/Character.md) |
| 對局與出生 | `AFightingGameMode` | [Match](Docs/Match.md) |
| Battle HUD | `UFightingBattleHUD` | [HUD](Docs/HUD.md) |
| 玩家 | `AFightingPlayerController`、`AFightingPlayerCharacter` | [Player](Docs/Player.md) |
| 攝影機 | `AFightingCameraActor` | [Camera](Docs/Camera.md) |
| CPU 對手 | `AFightingCpuCharacter`、`AFightingCpuController` | [CPU](Docs/Cpu.md) |
| 動畫資料 | `UFightingAnimInstance` | [Animation](Docs/Animation.md) |
| 戰鬥區域 | `/Game/Fighting/stage1` 場地 Actor | [Arena](Docs/Arena.md) |
| 戰鬥判定 | `UFightingHealthComponent`、`AFightingCharacter` 的 Hitbox／Hurtbox | [Combat](Docs/Combat.md) |

目前的命中權威是 [連續命中判定](../../../.scratch/hitbox-continuous-detection/spec.md)：Damage Notify 只界定有效時間與 Active 元件顯示；Gameplay 由同幀雙人動畫／位移軌跡產生候選，再依 Command 與 Damage 表結算，不依賴 `BeginOverlap` 扣血。

## 啟動流程

GameInstance 初始化時由 `UTndaDataTableSubsystem` 登記 Project Settings 的表格路徑；進入對戰前載入並準備 Command 快取，直接 stage1 PIE 也走同一準備流程。Editor 驗證失敗會列錯並請求停止 PIE。讀表責任見 [DataTable](../DataTable/README.md)。

1. `stage1` 載入既有 `SM_Cylinder` 戰鬥區域與 24 段 WorldStatic 可見場地邊界；邊界是關卡靜態內容，不由執行期生成。
2. `AFightingGameMode` 檢查 `PlayerStart`、`CpuStart` 兩個 Tag 的唯一出生點，由 Unreal 標準流程建立並 Possess 玩家。
3. `AFightingPlayerController` 掛載 Enhanced Input，並停用自動選鏡。
4. `AFightingGameMode` 在標準玩家初始化完成後，於 `CpuStart` 生成 CPU，建立 `AFightingCharacter` 的玩家／CPU 雙向弱參照，再依雙方實際位置設定初始朝向。
5. `AFightingGameMode` 建立相機並傳入同一組角色；相機同步完成初始構圖與 SpringArm 插槽更新後，GameMode 才切換 View Target，直接呈現完整格鬥畫面。
   開場全部成功後通知 CPU 定位就緒。Week 13 仍先以 Preparing 等雙方站穩，Ready 倒數 2 遊戲秒才開放 Fight；玩家、CPU、測試移動及手動送招共用資格。正式 Controller 再依教師意圖啟動唯一 StateTree，參數見 [CPU](Docs/Cpu.md)，回合責任見 [Match](Docs/Match.md)。
6. 每個角色 Tick 由 `AFightingCharacter` 更新最後有效對手方向，並在一般地面狀態控制 Actor Yaw；Controller、Character Movement 與 AnimBP 不另寫世界面向。
7. 每個 `PrePhysics` 幀，`AFightingPlayerCharacter` 解算一般行走推擠或對頂；攻擊 Root Motion 經 CharacterMovement 產生後，於格鬥攝影機讀取位置前協調接觸中尚未完成的水平位移。格鬥攝影機仍套用既有最大距離限制；角色位移仍受 WorldStatic 牆阻擋。

## 規格對應

- [Week 16 音效與特效規格](../../../.scratch/week-16-combat-feedback/spec.md)：01～07 的正式動作、BGM、播報與 UI 回饋已接入流程；08 的預覽入口與整合驗證已加入，人工視聽待執行，詳見[八張工單](../../../.scratch/week-16-combat-feedback/README.md)。一般命中由 C++ 在正式接觸點發布事件，Player／CPU Blueprint 從同一份 `DA_FightingFeedback` 選三招 Hit 的動作聲、受擊聲與暖色 Niagara，或 Block 的單段接觸聲與較小冷色 Niagara；拖尾則在正式 Active 由 Character 依 Montage 附掛右手、左手或右腳 Hitbox。接觸效果、拖尾與落地聲光在 Reset／EndPlay 清理；越頂首次真實接地由 C++ 查地板並發布事件，Player／CPU Blueprint 從共用 DA 選 3D 落地聲與兩路短 Niagara，再由 Character 於地面播放，空中受擊與 RoundOver 不丟著地資格。Week 17 正式入口在 loading 起播 stage BGM 並跨 World 接續；每次 ROUND 提示開始都從頭重播 stage，包含直接 stage1、下一回合、Draw 重打與原地再戰；READY／FIGHT 接續，第二勝交叉淡化至玩家視角的 win／lose，Match Reset 淡出後等新場 ROUND；戰鬥三首音樂由共用 DA 設定。ROUND／READY 各兩遊戲秒，中間結果等待 2.5 遊戲秒；GameMode 依正式提示與唯一結果選單一 2D 語音，Reset 清理，HUD 重掛不重播。Controller 的三按鈕成功操作播 click、訊息框顯示播 pop，UI 短音不因 Match Reset 截斷。現有 Niagara 暫用 `NE_attack01` 的調整複本，完成品日後人工替換；[驗證紀錄](../../../.scratch/week-16-combat-feedback/verification.md)與[人工指南](../../../.scratch/week-16-combat-feedback/verification-brief.md)區分自動流程和待人工視聽。
- [Week 13 回合規格](../../../.scratch/week-13-round-flow/spec.md)：工單 01～05 已完成回合流程、唯一成對結果、完整 Reset、A～G 與 RoundScenario 共用執行權及回合 Debug；最終 Automation 45/45、PIE 101/101，含 11 次連續自動再戰及滿血 CPU 自主戰鬥。[完整驗證](../../../.scratch/week-13-round-flow/verification.md)、[人工指南](../../../.scratch/week-13-round-flow/verification-brief.md)。

- [Week 04 場地邊界規格](../../../.scratch/week-04-arena-boundary/spec.md) 定義 24 段可見牆、角色碰撞，以及新增高牆後的 `CAMCOL_01～04` 攝影機碰撞擴充。
- [出界規格](../../../.scratch/ring-out/spec.md) 定義站穩在戰鬥區域外即落敗，以及越頂依實際高度碰撞場地牆（[ADR-0007](../../../docs/adr/0007-ring-out-replaces-crossover-containment.md)）；實測見[驗證紀錄](../../../.scratch/ring-out/verification.md)，人工操作見[操作指南](../../../.scratch/ring-out/verification-brief.md)。
- [Week 05 基本攻擊規格](../../../.scratch/week-05-basic-attack/spec.md) 定義共用 X 指令、單次 Montage、完整淡出鎖定與中斷清理；實測結果見 [驗收紀錄](../../../.scratch/week-05-basic-attack/verification.md)。
- [攻擊 Root Motion 與地面推擠規格](../../../.scratch/attack-root-motion-push/spec.md) 取代舊攻擊原地限制；四張工單的 T01～T20 已完成 PIE 與 Automation 驗收，逐項證據見[驗證紀錄](../../../.scratch/attack-root-motion-push/verification.md)，人工重跑步驟見[操作指南](../../../.scratch/attack-root-motion-push/verification-brief.md)。
- [CPU 防禦決策與玩家後退防禦規格](../../../.scratch/combat-defense-rules/spec.md) 定義一次性 CPU 防禦抽選、StateTree 狀態、命中當下的玩家後退判定與共用防禦結果；三張工單的 T01～T28 與 Windows Development 結果見[驗收紀錄](../../../.scratch/combat-defense-rules/verification.md)，人工重跑見[操作指南](../../../.scratch/combat-defense-rules/verification-brief.md)。

## Week 06 操作

在 `stage1` 啟動 PIE，以 WASD、鍵盤方向鍵、搖桿左類比或十字方向鍵移動；U／搖桿 X（`Gamepad_FaceButton_Left`）送語意 X，I／搖桿 Y（`Gamepad_FaceButton_Top`）送語意 Y。攻擊時讀取當下方向，6 為前、4 為後、8／2 為 W／S；不使用輸入歷史。每次按下只嘗試一次，長按不連發；Week 08 起，攻擊中依預約與接招窗口處理新輸入。普通起手須落地且沒有其他仍在播放的 Montage（正在 Blend Out 的不算）；轉身途中可以出招，保留當下朝向。

攻擊期間停止輸入驅動的主動移動與自動轉向，直到自然結束或中斷淡出完全結束；Montage 的水平 Root Motion 仍可帶動角色。接觸時依雙方當幀的法線位移協調推擠、對頂與追趕，保留側向繞行；接觸／牆邊 X→Y 只由新招接手位移。方向語意仍持續更新：D 出招後改按 A 會更新 4／6；持續按方向可在解鎖後恢復移動，已鬆鍵則回 Idle。重力、Pawn／牆碰撞與攝影機最大距離修正保持有效。

玩家與 CPU 共用 `TryExecuteCommand(Command, Directions)`、`CancelAttack()`、`GetCombatState()`／`IsAttacking()`、`CurrentCommand` 與 `CurrentAttack`。`GetActiveCameraShotRequest()` 在完整攻擊期間提供 CameraShot、Command ID 與 ActivationSerial，包含 Montage 自身 BlendOut；CPU 無 Controller 也能出招，但不會自主選招。既有測試移動模式在攻擊期間暫停、收尾後恢復。

選招來自 `_DataTable/CommandTable.csv`，依 Priority 降冪、同值組合優先、數值 ID 升冪決定。修改倍率、Montage 短名或 CameraShot 後對 `DT_Command` Reimport，當前攻擊保留原資料，下一招套用更新。CameraActor 每個 PostPhysics Tick 把雙方狀態交給純 C++ Director；Director 以 `ECombatCameraShot` 查找私有 adapter，並依 Priority 與 activation 新舊仲裁唯一主構圖。正式 `UpperBodyCloseUp` 會平滑切到雙人上半身特寫，最後一方完整收尾後回到即時正常雙人構圖。三份 AM_Attack_01～03 均使用 DefaultSlot 與完整單次片段；直接編輯並儲存 Montage 後，須 Reimport CommandTable 或重開 PIE 才重新驗證。操作與錯誤修復見 [DataTable](../DataTable/README.md)，鏡頭規則見 [Camera](Docs/Camera.md)。

## Week 07 操作

在 `stage1` 靠近 CPU（約 70～100 cm）按 U 出 X：右手 Hitbox 的有效時間由 `AM_Attack_01` 的 Damage Notify 決定；正式資產目前為第 7～12 設計幀（約 0.117～0.2 秒），實作不寫死這組數字。軌跡接觸 CPU 的 head／pelvis／calf 任一允許 Hurtbox 就依 Damage 表扣血，並播放 `AM_Hitted`；Output Log 包含招式、部位、動畫接觸時間、是否補查與實際扣除量。同一次揮擊只扣一次；6,X 使用右腳且只允許 head，Y 使用左手。CPU 以 `TryExecuteCommand` 出招同樣能扣玩家生命值與觸發 1P 受擊。非 Shipping 時可在 Console 使用 `tnda.Debug.CPUDefense on|off|auto`：`on` 讓可待機的 CPU 固定 `Defending`，被 1P 有效命中時播放 `AM_Def` 且不扣 HP；`off` 永不防禦；`auto` 交還 StateTree。修改 `_DataTable/DamageTable.csv` 後對 `DT_Damage` Reimport，下一次命中就用新值；生命值歸零那一擊讓受擊方進入 `KnockedOut` 播 `AM_EndLost` 停在末幀，對手本招收尾後進入 `Victory` 播 `AM_EndWin`，RoundOver 雙方都不接受新輸入與命中；結果產生 2.5 遊戲秒後正式重設並再戰。玩家 Class Defaults 開啟 `Show Combat Debug` 可看到 Hurtbox、Active Hitbox、補查短段、雙方 HP，以及命中後 0.5 秒標紅並標名的被命中部位。對 `DT_Command`／`DT_Damage` Reimport 時 Editor 會立即驗證並在失敗時彈出對話框，不必等 PIE。細節見 [Combat](Docs/Combat.md) 與 [DataTable](../DataTable/README.md)。

CPU 防禦與受擊反應的實際驗收結果及人工步驟見 [驗證紀錄](../../../.scratch/cpu-guard-hit-reaction/verification.md) 與 [操作指南](../../../.scratch/cpu-guard-hit-reaction/verification-brief.md)。

回歸工具位於 [hitbox-continuous-detection/tests](../../../.scratch/hitbox-continuous-detection/tests)；Development 打包版可用 `run_packaged.ps1` 對正式 `stage1` 跑三招命中／揮空、正常幀、500 ms wall-clock 長幀跨完整 Active 及取消後下一招，共九案。測試只在明確傳入 `-TndaHitboxScenario=` 時啟動，不影響一般遊戲。移動對手與雙方出招的 PIE 參考先跑 `issue04_relative_pie.py`，再用 `verify_issue04_reference.py` 檢查正式元件與 Notify 的高頻幾何軌跡是否和 5 FPS 結果一致；錯開起招另由 `issue04_staggered_pie.py` 與同一參考驗證器檢查。參考案例會暫時降低整個 Game World 的時間流速，結束時恢復。逐項實測見 [連續命中驗收紀錄](../../../.scratch/hitbox-continuous-detection/verification.md)。
## Week 08 操作

X（ID 1）的 Link 為 `4,3`；出 X 後，於 Preorder 開始至 Disable 前再按 U 可預約第二段 ID 4，按 I 則預約 Y（ID 3）。ID 4 的 Link 為 5，同樣再按 U 接第三段 ID 5（重用 `AM_Attack_01`），ID 5 沒有後續，之後按 U 從 ID 1 重新起手。ID 4／5 沒有起手資格（Opener=FALSE），待機按 U 只會出 ID 1。預約保存按下當時的方向，只有合法的新輸入可覆寫並重新計算 0.5 秒遊戲時間；暫停不扣期限。到 Enable 若仍有效即接招，窗口內新按則立即接招。6,X 與 Y 的 Link 空白，只能各自起手，揮空仍可接招。

連招交接會讓新 Montage 使用自身 Blend In，並讓舊 Montage 同時使用自身 Blend Out，因此兩招在舊招淡出期間交叉混合；目前三份攻擊 Montage 的設定分別為 `0.1 s` 與 `0.15 s`。

攻擊依 Startup／Active／Link／Recovery 四階段前進；Disable 才進 Recovery，完整收尾才解除移動與面向鎖定。每秒 60 設計幀，執行期直接讀 Notify 秒數；Week 11 重調後 X 第 8 幀出判定、被防禦 +3，Y −2，6X −10，各資產幀表見 [Combat](Docs/Combat.md#正式-montage-的幀表week-11-定稿)。跨過整個窗口不補接。玩家與 CPU 共用 `SubmitCommand` 的 Rejected／Buffered／Started 結果；舊 bool 入口只在 Started 回傳 true。

Show Combat Debug 顯示雙方戰鬥狀態、硬直剩餘秒、招式、階段、設計幀、預約與窗口、Buffer 及剩餘秒數。命中結果由 `EvaluateHitOutcome` 決定：防禦命中進入 `Blockstun`、扣血後 HP 仍大於 0 且 `Hitstun` 大於 0 進入 `Hitstun`，兩者都以 Damage Row 的設計幀啟動計時器並中斷原攻擊；`Hitstun` 為 0 只扣血、只清預約並保留本招與剩餘窗口。完整規則見 [Character](Docs/Character.md)、[Combat](Docs/Combat.md)，證據見 [Week 08 驗收](../../../.scratch/week-08-command-link/verification.md) 與 [Week 10 驗收](../../../.scratch/week-10-combat-state/verification.md)。

## Week 09 操作

開場定位與配對完成後，CPU 自動接近並按唯一候選等權選招；每組從起手沿合法後續一路接招（正式資料最長 1→4→5 三段），完整收尾後等待 0.8 遊戲秒。StateTree 公開參數、`tnda.Debug.CPUAI on|off`、測試模式互斥與 Combat Debug 的教學步驟見 [CPU](Docs/Cpu.md)。Week 09 當時 Development 執行檔預設直接載入 stage1；Week 17 起預設進入 entry，直接進 stage1 須明確指定地圖。可重跑的 Automation、PIE 與真實打包驗收見 [Week 09 驗證](../../../.scratch/week-09-cpu-ai/verification.md)。

## 玩家後退防禦

CPU 的合法命中會在結算當下直接讀取 1P 的 `IA_Move`，並用目前雙方位置重新判斷相對方向。玩家位於畫面左側時持續按 A、位於右側時持續按 D，且仍受 PlayerController 控制、落地、未出招也未處於挨打反應，即可讓該次命中不扣 HP 並播放 `AM_Def`。A＋D 抵銷為中立；後退斜向與搖桿沿用既有 4／6 投影規則。換邊後必須改按新的後退方向，單純曾經按過或沿用 `CurrentRelativeDirection` 快照都不算防禦。

防禦反應期間只要每次命中時仍按住正確後退方向，就能連續防禦；放開、改按前進或換邊後未換鍵，下一擊會正常扣血並由 `AM_Hitted` 取代防禦反應。持續後退本身不播放防禦動畫，角色正在攻擊、離地或挨打時也不能用輸入取消成防禦。HP 已為 0 不會停用這套規則；本功能仍不包含 KO、倒地、上下段、不可防禦技或 Guard Meter。

## CPU 正式防禦

`ST_FightingCpu` 根參數新增唯一可編輯來源 `DefenseDistance=120 cm`、`DefenseReactionTime=0.05 s`、`DefenseChance=0.5`。CPU 第一次觀察每個非零玩家攻擊序列時，就把該序列標為已看過；正式控制、配對、落地、測試模式與距離都合格時，才與攻擊選招共用同一份角色亂數做一次抽選。Chance 0 關閉正式防禦，Chance 1 穩定抽中；無效或失敗結果、AI 恢復與 X→Y 後續都不對同序列補抽。

抽中後 StateTree 先進入 `DefensePrepare`，立即停止接近與起手，但 0.05 遊戲秒（3 設計幀）內仍會正常受傷；暫停不消耗這段時間。到期且同一序列仍存在才進入 `Defense`，之後即使退到 500 cm、揮空或進入 Link／Recovery 都維持到整組攻擊收尾。同序列後續命中不扣 HP 並播放 `AM_Def`；序列和防禦反應都結束後才進入既有 0.8 秒 `Wait`，新合格攻擊可中斷等待。`tnda.Debug.CPUDefense on|off|auto` 是獨立覆寫：`on` 不經距離、機率或準備期直接固定 `Defending`（來源 `CpuForced`），on／off 期間正式 AI 不抽選、不進 `DefensePrepare`，`auto` 才恢復抽選；正式 `Defense` 階段期間 CPU 狀態同樣為 `Defending`（來源 `CpuAI`）。

## 防禦 Debug 與教師展示

1. 開啟 `ST_FightingCpu`，在根節點調整三個 Defense 參數並編譯；先用 Chance 1 展示穩定防禦，再切回正式預設 0.5。
2. PIE 輸入 `tnda.Debug.ShowCombatDebug on`。畫面左側為 1P 面板、右側為 CPU 面板，文字不再跟隨角色。CPU 面板顯示 Defense phase、最近已觀察 `Observed`、正式追蹤 `Sequence`、Roll、Ready 剩餘秒數、`Override`（auto／on／off）與目前防禦意圖 `DefIntent`（第一行的 `Intent` 是 CPUAI 啟用意圖）；既有距離、選招、等待與停用原因仍在同一段文字。
3. 1P 面板顯示即時的 Live 4／Neutral／6、Eligible、Reason、目前 `DefIntent`（持續按住合格後退即為 `PlayerBackward`，狀態欄同時顯示 `Defending`），以及最近一次 Guard 的來源或 Hit。讓玩家站左側按 A、站右側按 D，再刻意按反方向比較結果。
4. 輸入 `tnda.Debug.ShowCombatDebug off` 後，新增與既有 Combat Debug 一併消失；開關只讀正式 Gameplay 狀態，不建立 HUD 或改變決策。
5. 不開 Debug 繪製也可輸入 `tnda.Debug.PrintFighters`：雙方各一行「名稱 | State | HP 目前/最大 | Attack ID 語意 | Phase | Stun 秒 | DefIntent」同時寫入 Output Log（Display）與畫面訊息 5 秒。
6. Week 11 幀優勢展示：輸入 `tnda.Debug.FrameScenario A`（防禦 +3 破招）、`B`（防禦 −2 截擊）或 `C`（防禦 −10 確反，CPU 打完 X→XX→XXX）。A～G 等正式 Fight 才暫時關 AI、開固定 60Hz 與 Combat Debug；完成、失敗或取消即還原，D～G 保留結果畫面。重播先還原舊情境，`tnda.Debug.FrameScenario off` 可提前取消；Reset 連等待情境一起取消，不跨回合補招。規則見 [Combat](Docs/Combat.md#情境指令-tndadebugframescenarioweek-11～12)。
7. Windows Development 自動 smoke 可用 `-TndaDefenseAcceptance` 啟動 stage1；它依序驗證玩家左右後退、防禦強制覆寫、CPU 正式 X→Y 防禦及 Debug 關閉，完成後在 Log 輸出 `DEFENSE_ACCEPTANCE result=PASS` 並退出。一般遊戲未帶此旗標時不啟用驗收流程。
8. Week 13：`tnda.Debug.RoundScenario player_ko|cpu_ko|double_ko` 只在 Fight 建立正式命中條件；`reset` 經 GameMode 重設，正常四階段可用。與 A～G 互相取代先還原，`FrameScenario off` 可取消任一種。Combat Debug 的 Round Flow 與 PrintFighters 追加 `Round | RoundState | RoundWait`，Fight 無流程等待顯示 n/a；操作及限制見 [Match](Docs/Match.md#教師回合展示與唯讀資訊)。
9. Week 14：`RoundScenario timeover_draw|player_timeover_win|cpu_timeover_win` 在 Fight 建立正 HP 並縮短當局至一秒，等正式結果；`ko_at_timeout` 使用實際 6X 命中回呼刺激同幀到期，核對幀號後才完成。取消還原原期限，下一回合仍是完整配置時間，`FrameScenario off` 同樣適用。

## 除錯熱鍵

非 Shipping 的 PIE／遊戲中不必開 Console：`Space` 暫停／恢復、小鍵盤 `+`／`-` 在 ×0.125～×4 六檔間變速、小鍵盤 `.` 暫停中前進一個設計幀（1/60 遊戲秒）、右 `Ctrl`＋`F12` 切換 Combat Debug（等同 `tnda.Debug.ShowCombatDebug on|off`）、右 `Ctrl`＋`F11` 切換攝影機與操控方向的 Camera Debug（等同 `tnda.Debug.ShowCameraDebug on|off`）。Combat Debug 在 1P 面板正上方顯示 `Time x<倍率> | PAUSED | Step <N>`。按鍵行為與限制（附加除錯器時 Windows 會攔截 F12）見 [Player](Docs/Player.md#除錯熱鍵)，驗收見[除錯熱鍵驗證](../../../.scratch/debug-time-hotkeys/verification.md)與[操作指南](../../../.scratch/debug-time-hotkeys/verification-brief.md)。

## Week 14 倒數

五張工單已完成正式倒數、TimeOver、公開時間事件及五個教材情境。整合 PIE 46/46，包含連續十回合、完整 60 秒自然倒數、玩家正式輸入、CPU 自主連段、15 種到期收尾與 Frame A～G 回歸；原生畫面及 W14-01～33 對照見[驗證紀錄](../../../.scratch/week-14-round-timer/verification.md)。教師人工操作仍待填寫。

教學摘要把有效倒數向上取整，未開始／重設待處理顯示 n/a，RoundOver 標凍結，流程等待另列。Combat Debug 與 PrintFighters 的 `RoundTimer` 保留六位小數；PrintFighters 畫面回合資料分行。`OnRoundTimerChanged` 只通知整秒與生命週期變化，卡頓不補播歷史秒；初次訂閱先讀 `GetRoundTimer()`。最近結果可由 `GetLatestRoundResult()` 讀取，教學摘要跨再戰保留原 HP、成因及結算時間。

GameMode Class Defaults 的 `Round Duration Seconds` 預設 60 遊戲秒，每次正式 Fight 保存新期限。Preparing／Ready 不消耗；暫停、逐格與慢動作沿用 World 時間。幀末先處理命中、KO／RingOut，再以到期當幀的目前 HP 比較；TimeOver 敗方保留 HP，Draw 自然收尾。兩遊戲秒後原角色與相機重設再戰。`GetRoundTimer()` 回傳回合、有效性及小數剩餘時間，Reset 已受理即不可用；結果保存自己的 HP 與時間，不受晚到命中改寫。詳見 [Match](Docs/Match.md#正式倒數與到期結算week-14)、[本次實測](../../../.scratch/week-14-round-timer/verification.md)與[人工指南](../../../.scratch/week-14-round-timer/verification-brief.md)。

## 已知簡化

- 目前有資料選招、攻擊播放、操作鎖定、單筆 CommandBuffer、X→XX→XXX 三段連段與 X→Y 分支、CPU 自主攻擊與正式防禦、玩家後退防禦、生命值、Hitbox／Hurtbox、資料驅動扣血與防禦／受擊反應（見 [Combat](Docs/Combat.md)）；沒有方向分支連段、上下段、不可防禦技、摔技、Guard Meter 或擊退；硬直由 Damage 表驅動，HP 歸零進入 KnockedOut／Victory，兩遊戲秒後由 GameMode 完整重設再戰（見 [Combat](Docs/Combat.md)）。
- 高牆遮擋目前使用 SpringArm 標準 `Camera` Channel 碰撞；受阻時實際鏡頭會拉近，可能放大角色畫面占比。
- 目前不讓牆體半透明，也不只針對 `ArenaBoundaryTall` 處理；任何阻擋 `Camera` Channel 的場景物件都會縮短實際鏡頭臂長。

## PIE 換邊驗收

非 Shipping PIE 可用 `tnda.Debug.FighterOverlap on`（也可用 `1`）暫時讓已配對的玩家與 CPU 穿越。以 A／D 完成換邊並讓 Capsule 完全分離後，執行 `tnda.Debug.FighterOverlap off`（也可用 `0`）精確還原原始 Pawn Response；若仍重疊，`off` 會拒絕執行並在 Output Log 說明。完整指令與 Combat Debug Draw 圖例見 [Character](Docs/Character.md) 與 [Player](Docs/Player.md)。

原始碼註解與文件同步規則定義在 [Source 原始碼協作規則](../../AGENTS.md) 與本目錄的 [Fighting 原始碼協作規則](AGENTS.md)。

## 雙人對戰（第十七週實作測驗）

主選單〈雙人對戰〉進場時，CPU 角色改由 2P 鍵盤操作（← → ↑ ↓、小鍵盤 1／2），1P 只用 WASD；細節見 [Match 文件](Docs/Match.md)。

## 收招轉向與出招面對對手（第十七週實作測驗）

- 出招時一定要面對對手：`StartAttack` 成功時（待機起手與連段交接）呼叫 `SnapFacingToOpponent()`，以當下雙方位置把 Yaw 直接轉向對手。原本只有越頂交接才瞬轉（ADR-0009），已併入這條規則。
- 收招時可設定是否瞬間轉向對手：CommandTable 的 `FaceOpponentOnEnd` 在起招時保存為 `bFaceOpponentOnEndThisAttack`；`FinishAttack` 在 `ReleaseAttackPlayback` 清除本招資料前判斷，只有自然收招（非強制清理、非取消、未被受擊打斷）且設定為 TRUE 時瞬轉。關閉時回到一般地面狀態後仍依 `FacingInterpolationSpeed` 慢慢轉向，屬正常現象。
- 兩者都記 Log `Facing snap: actor=… reason=AttackStart|AttackHandoff|AttackEnd yaw=… from=…`。

## 連段遞減與破招獎勵（第十七週實作測驗）

參數在 Project Settings > Game > Tnda Combo Tuning（`UFightingComboSettings`，保存在 `Config/DefaultGame.ini`）；規則、Log 與頭頂分類標籤見 [Combat 的連段傷害遞減與破招獎勵](Docs/Combat.md#連段傷害遞減與破招獎勵第十七週測驗)。
