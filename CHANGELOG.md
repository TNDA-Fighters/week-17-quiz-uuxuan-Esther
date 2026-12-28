# Changelog

本檔記錄 TndaFighter 各週教材版本的主要變更，分類方式採精簡的 Keep a Changelog 結構。

招式指令、連招時機、幀優勢與對打策略，請見 [遊戲攻略 — week-17](_Wiki/遊戲攻略_week-17.md)。

## `week-17`

### 新增

- 遊戲與 Editor 的預設入口改為 `/Game/Fighting/entry`。主選單提供〈開始對戰〉與退出選項，旁邊的 Quinn 持續播放循環展示動作；初始選取開始，可直接用四個方向鍵／Tab 切換、Enter 確認，或用滑鼠操作。退出會等確認音效播畢才關閉遊戲；PIE 則只停止遊玩。
  - 檢視方式：從 `entry` 啟動獨立遊戲，先不點滑鼠，用方向鍵切換再回到開始，按 Enter 進場。另開一次選退出，確認不會把尾音截掉；等待退出期間連按也不會再開始一場。
- 主選單展示角色進場時先隱藏本體與陰影，至少等待 1 真實秒且展示動畫姿勢就緒後，再用 0.5 真實秒逐漸顯現；首次出現時已在做展示動作，完整顯示後繼續循環。隱藏與淡入期間仍可操作開始或退出，取消載入或從對戰返回主選單時會重新進場。
  - 檢視方式：從 `entry` 啟動遊戲，觀察右側角色與地面由隱藏到顯現，再看至少一輪展示動畫；另一次趁角色尚未完整顯示時按〈開始對戰〉，在載入準備期間按 Esc 返回，確認展示重新等待與淡入。在 Editor 尚未 Play 時，展示角色仍可見且可選取調整。
- 主選單的 3D 展示可直接在關卡調整：`EntryStudio` 資料夾內的 `EntryPreview`、`EntryCamera` 與 `EntryKeyLight` 決定角色位置、鏡頭與燈光。展示動畫有專用循環版本，尾端漸變回起始姿勢，不產生戰鬥攻擊聲光。
  - 檢視方式：停止遊戲，記下原值，暫改角色／攝影機位置或光源強度，重新啟動比較構圖並觀察至少三輪動畫。`PreviewMesh` 與 `Preview Montage` 可換成相同 Skeleton 的素材；完成後還原並儲存。循環動畫做法見 [AS_ComboHands 手動製作循環動畫](_Wiki/AS_ComboHands手動製作循環動畫.md)。
- 主選單、載入畫面與致命錯誤框都有可編輯的 Widget Blueprint：分別是 `/Game/UI/WBP_EntryMenu`、`WBP_GameFlowLoading`、`WBP_FatalMessageBox`。字型、間距、背景與按鈕版面可在 Designer 調整；暫停與結算版面則在 `/Game/Fighting/UI/WBP_BattleHUD`。本週也調整了選單、HUD 與訊息框的元件對位。
  - 檢視方式：先記錄原值，在 EntryMenu Designer 暫改左側選單位置，Compile／Save 後從 `entry` 重開確認；Loading 的背景或字型也可同樣比較，完成後還原。保留 Entry 的 `Start`／`Exit`，以及 Loading 的 `StageText`／`Progress`／`ProgressText`／`Cancel` 名稱與型別；不要替流程會更新的屬性另加 Binding。致命框的長文捲動區與〈確認並結束遊戲〉文字也由自己的 Designer 編輯。
- 按〈開始對戰〉後，會經過黑底載入畫面進入 `stage1`。第一批準備場地、角色、表格與聲光設定，第二批準備對戰動畫；進度條只依實際成功完成的資源更新，下方列出計數、百分比與最新名稱，例如「已載入 2／3（66%）：DT_Damage」。換批時重新計數，同時完成多個資源時可一次跳多格。
  - 檢視方式：在新的 Development 遊戲、開始前輸入 `tnda.GameFlow.AssetDelay 0.25`，再觀察兩批的數字與名稱。每批到齊且驗證通過後滿格至少停留 0.3 真實秒，最後完成提示至少 0.5 真實秒；測後還原 `0`。資源滿格後仍須等角色、攝影機與 HUD 就緒，揭幕才開始 ROUND／READY／FIGHT；等 FIGHT 後按 D、U 確認鍵盤已交回對戰。
- 載入與切圖沿用同一份 WBP 版面；準備資源時顯示即時進度，真正切圖時保留靜態畫面，避免中途換成另一種排版。正常準備及滿格停留期間，可按〈取消並回主選單〉或 Esc 返回，再重新開始；取消後的舊載入不會推進新對局，連按開始也只受理一場。
  - 檢視方式：在 `entry` 設 `tnda.GameFlow.LoadDelay 8`，開始後於準備期間按 Esc，返回後還原 `0`，再開始並等待 FIGHT。返回選單預設選取開始，鍵鼠可立即操作。直接開 `/Game/Fighting/loading` 而沒有開始對戰請求時會返回 `entry`；直接開 `stage1` 則會準備資源後進場，省略載入展示的滿格停留。
- 資源載入、資料檢查或對戰初始化失敗時，黑幕上的專用致命錯誤框只顯示第一個問題，列出資源名稱、完整來源與原因，長文可捲動。按〈確認並結束遊戲〉、Enter 或 Space 正常退出；Esc／框外點擊不關框。致命訊息會接管操作，原有選單、結算、暫停與一般訊息不能繼續操作；原先已暫停的對戰不會因此恢復。若錯誤框本身無法載入或建立，改用原生對話框確認後退出。
  - 檢視方式：每案使用新的 Development 遊戲，在 `entry` 輸入 `tnda.GameFlow.FailAsset 3` 後開始，查看表格錯誤；另開兩案改用 `8`／`9` 比較揭幕前／後故障。先試 Esc 與外點保留，再確認退出，PIE 應只停止遊玩。測後查回並還原故障值為 `0`；各模式與觸發時機見 [GameFlow 故障注入](_Wiki/開發除錯指令與熱鍵手冊.md#failasset-模式表)。
- `stage1` 新增 Esc 暫停選單：上方〈回主選單〉放棄當場對戰，下方〈離開〉關閉選單並繼續。雙方動作與倒數停止，ROUND／READY、中間回合等待及整場結算也能暫停。再次按 Esc 一律繼續，與目前選項無關；長按不反覆開關，原先由 Space 造成的除錯暫停會保留。
  - 檢視方式：獨立遊戲 FIGHT 後記下倒數與站位，按 Esc 停留三秒，再點〈離開〉或放開後再按 Esc，確認從原進度繼續。框外點擊會保留暫停選單；四個方向鍵／Tab 切換，Enter／Space 確認，預設選取〈離開〉。需要調整版面時，在 BattleHUD Designer 展開 `PauseOverlay`，完成後還原預設 Collapsed。
- 主選單、暫停與結算選單的鍵鼠選取保持一致；暫停／結算以金色底、白框與深色字標示目前選項。關閉覆蓋在結算上的暫停選單後，會回到玩家先前實際選取的按鈕。介面蓋住對戰時不會把操作送到背景，回到遊戲則隱藏游標並恢復戰鬥輸入。
  - 檢視方式：在結算先選〈回主選單〉，按 Esc，再選〈離開〉；回到結算時應仍選〈回主選單〉。也可將滑鼠停在暫停選單上方按鈕，再用方向鍵切到下方並按 Enter，確認只有下方高亮且實際繼續對戰。
- 三種選單加入短促的選項切換提示音，目前使用引擎內建 ping；滑鼠每次重新移入或方向鍵／Tab 每次切換各響一次，初始與恢復焦點、滑鼠停留不響。開框 pop、確認 click 可在暫停中播放；回主選單的 click 能跨切圖播完。本週也重新調整回合播報與確認音效音量。
  - 檢視方式：在主選單及暫停／結算按鈕間輪流用滑鼠與鍵盤切換，停留時應安靜；返回主選單時聽確認尾音。每次 ROUND／READY／FIGHT 與回合結束再比較播報、BGM 和按鈕聲的音量。
- 整場兩勝後，〈再來一局〉在原場地重開，比分歸 0：0、回到 ROUND #1；〈回主選單〉會真正返回 `entry`，釋放當場對戰資源，再開始時重新載入新對局。暫停選單同樣可以直接返回主選單。
  - 檢視方式：每次 FIGHT 後輸入 `tnda.Debug.RoundScenario cpu_ko`，連做兩回合進入 YOU WIN；先試再戰，下一次整場結束改試回主選單並重新開始，核對回合與比分。也可在正常戰鬥中按 Esc 返回，再確認新對局可以移動與出招。
- 音樂銜接涵蓋完整流程：主選單循環 BGM，載入時開始場地曲並接續至揭幕；每次 ROUND 都從頭播放場地曲，包括中間回合、平手重打與手動重設，READY／FIGHT 接續播放。整場勝負切換結果曲，再戰先淡出、下一次 ROUND 起播場地曲；取消或返回主選單時，約一真實秒交叉淡化到從頭播放的主選單曲。BGM 在暫停中持續，音高不隨時間倍率變動。
  - 檢視方式：從 `entry` 開始，聽載入到 ROUND 的銜接；FIGHT 後以 `tnda.Debug.RoundScenario double_ko` 比較重打時的曲首，再用 `cpu_ko` 完成兩勝，試再戰與回主選單。載入中取消也可比較返回音樂。
- 三招命中與防禦音效的前導已縮短，撞擊聲的主體更靠近實際接觸時刻；越頂落地改用專案內的短起音素材 `m_landing_impact`。它們仍在真正命中或接地時觸發，揮空不播命中聲，每次越頂首次接地只播放一組落地聲光。
  - 檢視方式：在 `stage1` 記下原設定後輸入 `tnda.Debug.CPUAI off`、`tnda.Debug.CPUDefense off`，近距分別按 U、I、前方向＋U，各做三次；再切 `CPUDefense on` 比較防禦聲。前方向＋I 越頂，比較第一次與重複落地的起音；完成後還原原設定，一般為 `CPUAI on`、`CPUDefense auto`。
- 一般命中特效改為接觸點附近的短粒子，移除大片刀光、偏移光暈及全身折射；手腳攻擊拖尾仍隨揮擊出現。聲光設定目前集中在 `/Game/Fighting/Settings/DA_FightingFeedback`，可調命中／防禦／落地、BGM、播報與確認音效的對應設定。
  - 檢視方式：沿用上項固定 CPU 的方式，近距比較三招，再拉遠揮空；只有真正接觸才有局部命中粒子，揮空仍可有拖尾。停止遊戲後記下 DA 的 `HitEffectScale` 或 `LandingVolume`，暫改再進場比較，完成後還原。單獨看素材可用 `tnda.Debug.PlayFeedback hit 1`～`3` 或 `landing`，但預覽不能代替實際命中判定。
- 獨立遊戲可從主選單完成載入進入對戰；本週另提供 Editor 清理工具，供使用 FlopAI 編輯後遇到 `/Script/FlopAI` 缺失引用時處理。新增的 [開發除錯指令與熱鍵手冊](_Wiki/開發除錯指令與熱鍵手冊.md) 整理操作入口、可用組態、觸發條件與還原方法。
  - 檢視方式：先停止 PIE，在 Editor Output Log 執行 `tnda.Editor.CleanFlopAI preview` 唯讀檢查。目前固定涵蓋十個戰鬥／UI Blueprint；只有確實需要清理且目標沒有未儲存修改時才用 `apply`，它會先備份再定向儲存。處理後重新啟動獨立遊戲，從 `entry` 開始確認進入 FIGHT；詳見 [CleanFlopAI](_Wiki/開發除錯指令與熱鍵手冊.md#cleanflopai)。
- 目前可用的除錯熱鍵（非 Shipping；本週沒有新增除錯熱鍵，遊戲視窗需取得焦點；本週新增的 Esc 是正式暫停選單操作）：
  - `Space`：暫停／恢復遊戲；戰鬥特效與播報暫停，BGM 與 UI 音效仍可播放。在暫停或結算選單中，Space 用於確認目前選項。
  - 小鍵盤 `+`／`-`：在 ×0.125、×0.25、×0.5、×1、×2、×4 六檔時間倍率間調整。
  - 小鍵盤 `.`：暫停後前進一個設計幀（1/60 遊戲秒）；執行中按下先暫停，長按不連走。
  - 右 `Ctrl`＋`F12`：開關 [Combat Debug](_Wiki/CombatDebug判讀指南.md#開關方式)，查看戰鬥狀態、招式與 Frame Bar。
  - 右 `Ctrl`＋`F11`：開關 Camera Debug，查看攝影機與相對方向幾何。
- 目前可用的 `tnda.Debug.*` Console 指令（非 Shipping；本週沒有新增指令；按 `` ` `` 開 Console；`on`／`off` 也可用 `1`／`0`，`ShowRoundDebug` 另排除 Test 組態）：
  - `tnda.Debug.PlayFeedback hit|block|trail [1|2|3]`、`tnda.Debug.PlayFeedback landing`、`tnda.Debug.PlayFeedback stop`：預覽或停止戰鬥聲光；招式數字預設 1，`landing`／`stop` 不接受數字。
  - `tnda.Debug.ShowRoundDebug on|off`：開關左上回合教學摘要，預設關閉。
  - `tnda.Debug.RoundScenario player_ko|cpu_ko|double_ko|timeover_draw|player_timeover_win|cpu_timeover_win|ko_at_timeout|reset`：展示 KO、到期勝負、同幀競合或請求回合重設；整場終局後不接受 `reset`，取消展示用 `FrameScenario off`。
  - `tnda.Debug.ShowCombatDebug on|off`：開關 Combat Debug，查看攻防資訊、命中判定與 Frame Bar，預設關閉。
  - `tnda.Debug.ShowCameraDebug on|off`：開關 Camera Debug，查看構圖與面向。
  - `tnda.Debug.FrameScenario A|B|C|D|E|F|G1|G2|off`：重播幀優勢、連段分支或越頂接 6X 情境，`off` 也能取消 RoundScenario 並還原設定。
  - `tnda.Debug.PrintFighters`：在畫面及 Output Log 印出雙方狀態、HP、招式、擊倒成因與回合資訊。
  - `tnda.Debug.CPUAI on|off`：開關 CPU 自主接近與出招，設定跨回合與整場再戰保留。
  - `tnda.Debug.CPUDefense on|off|auto`：讓 CPU 固定防禦、永不防禦，或交還自主判斷，設定跨回合與整場再戰保留。
  - `tnda.Debug.FighterOverlap on|off`：暫時允許雙方穿越以練習換邊；分開後才能關閉。
  - `tnda.Debug.ContinuousHitStats 1|0`：在 Output Log 顯示連續命中判定的取樣與耗時，預設 0。
  - `tnda.Debug.ContinuousHitUpdateBudget <1～256>`：測試用的單次更新分段上限，預設 256，一般不需調整。
- **本週新增**載入流程測試用 Console 設定（預設皆為 `0`，一般不需調整，測後還原）：
  - `tnda.GameFlow.AssetDelay <秒數>`：按資源索引延後實際成功事件的交付，方便看逐項進度。
  - `tnda.GameFlow.LoadDelay <秒數>`：延後第一批完成後的驗證，方便練習取消及重新開始。
  - `tnda.GameFlow.FailAsset <0～9>`：`0` 停用故障注入；`1` 場地、`2` 角色、`3` 表格、`4` 必要動畫、`5` 已設定特效、`6` 已設定音效、`7` 已設定 BGM、`8`／`9` 揭幕前／後初始化故障，用於觀察錯誤提示與退出。`1～7` 要在相應準備階段前設定；對戰中才設 `5～7` 是略過可選聲光的另一種測試，不會重新執行載入。
- **本週新增** `tnda.Editor.CleanFlopAI [preview|apply]`（僅 Editor，須停止 PIE）：省略參數等同 `preview`，唯讀列出固定十個 Blueprint 的 FlopAI 中繼資料；`apply` 先備份再移除並儲存，遇到未儲存目標會拒絕。一般遊玩不需執行。

### 已知限制

- 載入切換到 `stage1` 開始後，取消按鈕消失、Esc 不再取消；準備失敗的訊息框只提供確認退出，沒有返回選單或原地重試。正常取消及正常戰後返回仍可重新開始。
- 真正切圖期間顯示的是載入畫面的靜態快照；WBP 動畫會停在擷取畫面，途中改變視窗大小或 DPI 不會重新產生快照。準備資源時的即時進度不受此限制。
- Editor 若把 Esc 綁為停止 PIE，會攔截暫停／取消操作；練習時使用獨立遊戲，或先將 Editor 的停止 PIE 快捷鍵改為其他組合。
- 主選單展示 Mesh 與 Montage 必須使用相同 Skeleton，各材質槽都需使用以 `EntryPreviewOpacity` 驅動遮罩的 Masked／Dither 展示材質；更換素材時需保留這些條件。Mesh／Montage 缺漏、骨架不相容或材質缺少參數時，展示角色保持隱藏並記錄錯誤，選單仍可操作。關卡需保留一名展示角色與一台攝影機，缺漏或重複配置不會自動補生，展示或構圖可能不完整。
- 第二招 Y 的接觸區粒子可能被角色遮住，從部分視角較難看清；目前仍使用短效佔位素材。音效已縮短素材前導，但最終喇叭／耳機的出聲延遲沒有同步錄音量測，不能據此宣稱所有裝置都零延遲。
- FlopAI 後續編輯仍可能重新附加 Editor 中繼資料；清理工具只處理固定清單，遇到缺失引用時需重新預覽確認。

## `week-16`

### 新增

- `stage1` 的三招加入命中聲、短受擊聲與接觸點暖色特效；防禦成功時改播較低音量／音高的動作聲與冷色火花，不播受擊聲。揮空不會產生命中聲光。
  - 檢視方式：啟動 PIE，等 `FIGHT` 後輸入 `tnda.Debug.CPUAI off`、`tnda.Debug.CPUDefense off`，靠近 CPU，分別按 U、I、朝向對手的 A 或 D＋U，觀察三招命中。再設 `tnda.Debug.CPUDefense on` 重試，比較防禦聲光；結束後恢復 `CPUAI on`、`CPUDefense auto`。
- 三招在有效攻擊期間加入沿肢體移動的拖尾：U 是右手、I 是左手、前方向＋U 是右腳，揮空也能看見。正常收招後尾段消散；受擊中斷、接下一招、回合結束或重設會清除舊拖尾，避免留下跨位置長線。
  - 檢視方式：關閉 CPU AI，先拉遠距離分別揮空，再靠近命中比較。出招時按 `Space` 暫停、用小鍵盤 `.` 逐格，觀察拖尾跟隨肢體；恢復遊戲後確認尾段消散。
- 越頂首次真正接地時，腳下加入一次落地聲與兩路地面特效；離地和空中不播放。空中受擊後落地、站上牆頂或落到場外仍可觸發，回合重設搬移角色不會觸發，出界仍照原規則判定。
  - 檢視方式：`CPUAI off` 後，在擂台內靠近 CPU，按住朝向對手的 A 或 D 再按 I 越頂，觀察首次站穩時的聲光。每次重新越頂各觸發一次。
- 場地 BGM 從每場首次 `FIGHT` 開始循環播放，中間勝負、平手與手動回合重設都不中斷歌曲。玩家或 CPU 取得第二勝時，約一真實秒交叉淡化到對應的勝利／失敗音樂；〈再來一局〉會淡出結果音樂，新場首次 `FIGHT` 才從頭播放場地音樂。BGM 在暫停中仍播放，淡化與音高不受時間倍率影響。
  - 檢視方式：每次進入 `Fight` 後用 `tnda.Debug.RoundScenario cpu_ko`，連做兩回合，聽中間回合延續場地音樂、第二勝切勝利音樂；再戰後改用 `player_ko` 連做兩回合，比較失敗音樂。
- 開場加入 ROUND、READY、FIGHT 語音；ROUND 與 READY 各顯示兩遊戲秒，站穩後滿四遊戲秒才開放操作並開始戰鬥倒數，FIGHT 文字保留半遊戲秒。中間回合結果改為停留 2.5 遊戲秒後再戰；平手重打會播相同回合號。
  - 檢視方式：新開 PIE 比對 HUD 文字與語音，等 `FIGHT` 出現再按 U；接著在 `Fight` 輸入 `tnda.Debug.RoundScenario double_ko`，等再戰時確認回合顯示號不變、ROUND 語音重新播放。
- 每次回合結果只播一種結果語音：平手為 DRAW，單方出界為 RINGOUT，時間到分出勝負為 TIMEUP，其餘 KO 勝負為 KO。新語音會取代尚未播完的舊語音；暫停會停住播報，慢動作不降低音高。
  - 檢視方式：在各次 `Fight` 分別使用 `tnda.Debug.RoundScenario cpu_ko`、`player_timeover_win`、`timeover_draw`，聽 KO、TIMEUP、DRAW；若已整場終局，先按〈再來一局〉。播報途中可按 `Space` 比較暫停與恢復。
- 終局〈再來一局〉、〈回主選單〉及訊息框〈確認〉加入成功操作的 click 音效，開啟訊息框另有 pop。滑鼠與鍵盤都適用；遮罩外點或被遮擋的底層按鈕不發聲，再戰不截斷 click 尾音。UI 音效在暫停中仍可播放，時間倍率不改音高。
  - 檢視方式：終局點〈回主選單〉聽 click 與 pop，點遮罩外側確認沒有新聲音，再按 Enter 確認；以滑鼠或鍵盤啟動〈再來一局〉，比較各次操作音效。
- 新增不影響角色、HP 與比分的聲光預覽，可單獨看命中、防禦、三招拖尾與落地效果。一次顯示一組，新預覽會取代舊預覽，約兩遊戲秒後結束；暫停會停住展示進度，回合重設、再戰與停止 PIE 都會清除預覽。
  - 檢視方式：在 `stage1` PIE 輸入 `tnda.Debug.PlayFeedback hit 1`，依序改成 `hit 2`、`hit 3`、`block 1`～`block 3`、`trail 1`～`trail 3`、`landing`。拖尾會在鏡頭前方畫出移動弧線；輸入 `tnda.Debug.PlayFeedback stop` 立即停止。省略招式數字預設第 1 招；非法參數保留原預覽，落地預覽需鏡頭前方下方有可站立地面。
- 聲光素材集中在 `/Game/Fighting/Feedback/DA_FightingFeedback`，可分別調整動作、受擊、防禦、落地、BGM、播報與 UI 的音量及相關效果尺寸，三招拖尾也能各自替換。
  - 檢視方式：停止 PIE，記下原值，在 Content Browser 開啟 `DA_FightingFeedback`，暫改 `TrailScale` 或 `UiVolume`，重新 PIE 以拖尾預覽或終局按鈕比較；完成後還原。角色的 `Enable Combat Feedback`、GameMode 的 `Enable Bgm`／`Enable Announcements` 可停用對應表現，戰鬥與勝負規則仍照常。
- 目前可用的除錯熱鍵（非 Shipping；本週沒有新增熱鍵，PIE／Development 遊戲視窗需取得焦點）：
  - `Space`：暫停／恢復遊戲，戰鬥特效與播報會暫停，BGM 與 UI 音效仍可播放。
  - 小鍵盤 `+`／`-`：在 ×0.125、×0.25、×0.5、×1、×2、×4 六檔時間倍率間調整。
  - 小鍵盤 `.`：暫停後前進一個設計幀（1/60 遊戲秒）；執行中按下先暫停，長按不連走。
  - 右 `Ctrl`＋`F12`：開關 [Combat Debug](_Wiki/CombatDebug判讀指南.md#開關方式)，查看戰鬥狀態、招式與 Frame Bar。
  - 右 `Ctrl`＋`F11`：開關 Camera Debug，查看攝影機與相對方向幾何。
- 目前可用的 `tnda.Debug.*` Console 指令（非 Shipping；按 `` ` `` 開 Console；`on`／`off` 也可用 `1`／`0`，`ShowRoundDebug` 另排除 Test 組態）：
  - **本週新增** `tnda.Debug.PlayFeedback hit|block|trail [1|2|3]`、`tnda.Debug.PlayFeedback landing`、`tnda.Debug.PlayFeedback stop`：預覽或停止戰鬥聲光；招式數字預設 1，`landing`／`stop` 不接受數字。
  - `tnda.Debug.ShowRoundDebug on|off`：開關左上回合教學摘要，預設關閉。
  - `tnda.Debug.RoundScenario player_ko|cpu_ko|double_ko|timeover_draw|player_timeover_win|cpu_timeover_win|ko_at_timeout|reset`：展示 KO、到期勝負、同幀競合或請求回合重設；整場終局後不接受 `reset`，取消展示用 `FrameScenario off`。
  - `tnda.Debug.ShowCombatDebug on|off`：開關 Combat Debug，查看攻防資訊、命中判定與 Frame Bar，預設關閉。
  - `tnda.Debug.ShowCameraDebug on|off`：開關 Camera Debug，查看構圖與面向。
  - `tnda.Debug.FrameScenario A|B|C|D|E|F|G1|G2|off`：重播幀優勢、連段分支或越頂接 6X 情境，`off` 也能取消 RoundScenario 並還原設定。
  - `tnda.Debug.PrintFighters`：在畫面及 Output Log 印出雙方狀態、HP、招式、擊倒成因與回合資訊。
  - `tnda.Debug.CPUAI on|off`：開關 CPU 自主接近與出招，設定跨回合與整場再戰保留。
  - `tnda.Debug.CPUDefense on|off|auto`：讓 CPU 固定防禦、永不防禦，或交還自主判斷，設定跨回合與整場再戰保留。
  - `tnda.Debug.FighterOverlap on|off`：暫時允許雙方穿越以練習換邊；分開後才能關閉。
  - `tnda.Debug.ContinuousHitStats 1|0`：在 Output Log 顯示連續命中判定的取樣與耗時，預設 0。
  - `tnda.Debug.ContinuousHitUpdateBudget <1～256>`：測試用的單次更新分段上限，預設 256，一般不需調整。

### 已知限制

- 命中、防禦與落地目前使用佔位特效，三招拖尾也共用同一素材；落地尚非完成版塵土／擴散環造型。正常鏡頭下的辨識度、遮擋、混合音量、空間感與 BGM 無縫循環尚待人工視聽確認。
- 〈回主選單〉仍只顯示「提示／尚未實作」訊息框；可確認關閉後再戰，尚不能透過該按鈕離開對戰關卡。

## `week-15`

### 新增

- `stage1` 加入正式 Battle HUD：Player 血條固定在左、CPU 固定在右，不會因換邊互換。兩側都有黑色底、紅色延遲層與青綠色即時層；受傷時青綠層立刻縮短，最後一次傷害約 0.3 遊戲秒後紅層才開始線性追上。Player 從左端扣血、剩餘量靠右；CPU 從右端扣血、剩餘量靠左。暫停會停住追趕，時間倍率會同步影響速度；補血、回合重設、整場再戰與 HUD 重新掛載會直接同步兩層。
  - 檢視方式：啟動 `stage1` PIE，靠近 CPU 按 U；CPU 右側青綠層會立即由右端縮短並露出紅層。讓 CPU 命中 Player，左側血條會以鏡像方向呈現。連續受傷會從最後一次傷害重新等待；輸入 `tnda.Debug.RoundScenario reset` 可確認雙方血條同步補滿且沒有殘留紅色動畫。
- HUD 中央加入百分秒戰鬥倒數與開場提示。雙方站穩後依序顯示一遊戲秒的 `ROUND #1`、一遊戲秒的 `READY` 與半遊戲秒的 `FIGHT`；開戰後才開始預設 `60″00` 倒數。提示與倒數都採遊戲時間，會跟著暫停、慢動作及逐格操作；時間到仍由正式回合規則在幀末結算，不由畫面文字自行判勝負。
  - 檢視方式：開始 PIE，觀察 `ROUND #1`、`READY`、`FIGHT` 後倒數開始；`FIGHT` 出現時按 U 已能出招。按 `Space` 暫停、用小鍵盤 `-` 降速或小鍵盤 `.` 逐格，確認提示、倒數與 Gameplay 同步，體驗後把倍率還原成 ×1 並恢復遊戲。
- 每場改為先取兩勝。每次單方獲勝會點亮該側一格紅色勝場標記，第一格靠中央、第二格靠外；和局不加分，也不增加 HUD 顯示的 `ROUND #`。未達兩勝時顯示 `PLAYER WINS`、`CPU WINS` 或 `DRAW`，兩遊戲秒後自動進入下一次交手；取得第二勝時顯示 `YOU WIN`／`YOU LOSE` 並停留在終局。和局可讓同一場交手超過三次。
  - 檢視方式：在 `Fight` 依序使用 `tnda.Debug.RoundScenario cpu_ko`、`player_ko` 與 `double_ko`。可先做成 1：1，再連續執行 `double_ko`，確認比分及 `ROUND #3` 不變；最後讓任一方取得第二勝，確認外側勝場格亮起並顯示整場結果。
- 中途的手動回合重設只重設當次交手，保留本場比分與 HUD 顯示回合號；整場終局後拒絕回合重設，避免清掉已公布的勝負。
  - 檢視方式：尚未終局時輸入 `tnda.Debug.RoundScenario reset`，確認角色與血量回到開場但既有勝場保留；取得第二勝後再輸入同一指令，終局畫面應保持不變。
- 整場終局加入置中的〈再來一局〉與〈回主選單〉按鈕，兩者上下排列。〈再來一局〉可用滑鼠點擊或鍵盤 Enter 啟動新 Match；它會清除比分、舊結果與勝場格，補滿雙方 HP，從 `ROUND #1` 重新開始，同時沿用原角色、Controller、相機與單一 HUD。快速連按只會受理一次，重新開戰後 Gameplay 輸入會恢復。
  - 檢視方式：任一方取得第二勝後按〈再來一局〉，確認比分歸零、四格勝場標記清空、雙方滿血並重新顯示 `ROUND #1`；進入 `FIGHT` 後按 U，確認能正常出招。下一場可用 Enter 再試一次。
- 新增可重用的單一確認系統訊息框。終局按〈回主選單〉會先寫入 Log，再顯示「提示／尚未實作」；半透明遮罩會停用底層 HUD，Esc、Tab、方向鍵、點遮罩或點底層按鈕都不會關閉。只能以〈確認〉或 Enter 關閉，之後焦點回到〈回主選單〉，仍可選擇再戰。
  - 檢視方式：終局按〈回主選單〉，嘗試 Esc、外點與底層〈再來一局〉，確認訊息框與比分保持；按〈確認〉關閉後，再用鍵盤選擇〈再來一局〉。
- 教學回合摘要改為預設關閉，Combat Debug 維持預設關閉，正式 Battle HUD 成為一般遊玩畫面；既有開關仍可隨時打開，不會改寫 Blueprint 預設。
  - 檢視方式：新開 PIE，確認左上教學摘要與 Combat Debug 都未顯示；分別輸入 `tnda.Debug.ShowRoundDebug on`、`tnda.Debug.ShowCombatDebug on` 檢查原功能，結束後設回 `off`。
- 目前可用的除錯熱鍵（非 Shipping；本週沒有新增熱鍵，PIE／Development 遊戲視窗需取得焦點，暫停中也有效）：
  - `Space`：暫停／恢復遊戲，Battle HUD 的開場提示、戰鬥倒數與延遲血條會一起暫停。
  - 小鍵盤 `+`／`-`：在 ×0.125、×0.25、×0.5、×1、×2、×4 六檔時間倍率間調整。
  - 小鍵盤 `.`：暫停後前進一個設計幀（1/60 遊戲秒）；執行中按下先暫停，長按不連走。
  - 右 `Ctrl`＋`F12`：開關 [Combat Debug](_Wiki/CombatDebug判讀指南.md#開關方式)，查看戰鬥狀態、招式與 Frame Bar。
  - 右 `Ctrl`＋`F11`：開關 Camera Debug，查看攝影機與相對方向幾何。
- 目前可用的 `tnda.Debug.*` Console 指令（非 Shipping；按 `` ` `` 開 Console；`on`／`off` 也可用 `1`／`0`；本週沒有新增指令名稱）：
  - `tnda.Debug.ShowRoundDebug on|off`：開關左上回合教學摘要；本週改為預設關閉。
  - `tnda.Debug.RoundScenario player_ko|cpu_ko|double_ko|timeover_draw|player_timeover_win|cpu_timeover_win|ko_at_timeout|reset`：展示正式 KO、到期勝負、同幀競合或請求回合重設；整場終局後不再接受 `reset`，取消展示用 `FrameScenario off`。
  - `tnda.Debug.ShowCombatDebug on|off`：開關 Combat Debug，查看攻防資訊、命中判定與 Frame Bar，預設關閉。
  - `tnda.Debug.ShowCameraDebug on|off`：開關 Camera Debug，查看構圖與面向。
  - `tnda.Debug.FrameScenario A|B|C|D|E|F|G1|G2|off`：重播幀優勢、連段分支或越頂接 6X 情境，`off` 也能取消 RoundScenario 並還原設定。
  - `tnda.Debug.PrintFighters`：在畫面及 Output Log 印出雙方狀態、HP、招式、擊倒成因與回合資訊。
  - `tnda.Debug.CPUAI on|off`：開關 CPU 自主接近與出招，設定跨回合與整場再戰保留。
  - `tnda.Debug.CPUDefense on|off|auto`：讓 CPU 固定防禦、永不防禦，或交還自主判斷，設定跨回合與整場再戰保留。
  - `tnda.Debug.FighterOverlap on|off`：暫時允許雙方穿越以練習換邊；分開後才能關閉。
  - `tnda.Debug.ContinuousHitStats 1|0`：在 Output Log 顯示連續命中判定的取樣與耗時，預設 0。
  - `tnda.Debug.ContinuousHitUpdateBudget <1～256>`：測試用的單次更新分段上限，預設 256，一般不需調整。

### 已知限制

- 〈回主選單〉目前尚未導向實際主選單，只會顯示「提示／尚未實作」訊息框；目前可用的終局離開方式是停止 PIE，或關閉訊息框後選擇〈再來一局〉。
- 目前對戰仍只支援一名本機玩家對一名 CPU；正式 Battle HUD、勝場與終局操作也以這兩個固定身分呈現。

## `week-14`

### 新增

- `stage1` 加入正式戰鬥倒數，預設每回合 60 遊戲秒，只在 `Fight` 開始計時；站穩與 READY 倒數不扣戰鬥時間。回合長度可在 `BP_FightingGameMode > Class Defaults > Fighting Match > Round > Round Duration Seconds` 調整，修改後從下一次開戰生效；必須大於 0，填 0 不代表無限時間，無效設定會停止開戰。
  - 檢視方式：先記下原值，暫改成 5 秒後在 `stage1` 啟動 PIE，輸入 `tnda.Debug.CPUAI off`，雙方都不攻擊。觀察 READY 結束才開始五秒倒數，時間到後平手，再過兩遊戲秒滿血再戰。體驗結束後還原原值。
- 時間到時比較雙方當下的 HP 整數值，較高者勝、相同則為 `TimeOver` 平手，不比較剩餘血量百分比。到期落敗者保留 HP 並播放敗北動作；勝方完成本招後進入勝利動作，平手則雙方自然收尾。定案後不再接受新攻擊或傷害，兩遊戲秒後重設，不會等動畫播完才再戰。
  - 檢視方式：關閉 CPU AI 與防禦（`tnda.Debug.CPUAI off`、`tnda.Debug.CPUDefense off`），靠近 CPU 按 U 打中一次，再退開等到期；左上摘要會顯示勝方 1P、原因 `TimeOver`，CPU 的結算 HP 仍大於 0。
- 倒數到期的最後一幀仍會處理雙方命中與出界；若該幀已發生 KO 或出界，優先依這些原因結算，否則才用該幀扣血後的 HP 判定到期勝負。
  - 檢視方式：在 `Fight` 輸入本週新增的 `tnda.Debug.RoundScenario ko_at_timeout`，玩家會以實際 6X 擊倒 CPU，命中當幀倒數同時歸零，摘要仍顯示 `KO`。在 Output Log 找 `RoundScenario exact`，可對照 `hit_frame`、`expiry_frame`、`result_frame` 三個相同的幀號。
- 左上六行回合摘要加入戰鬥倒數，整秒向上取整（例如剩餘 3.5 秒顯示 4 秒），與 READY／再戰等待分開列出。未開戰顯示「尚未開始 n/a」，結算後凍結當時剩餘秒數；最近已結算結果也保留該秒數，跨回合仍顯示原回合編號、結算 HP 與落敗原因。
  - 檢視方式：輸入 `tnda.Debug.ShowRoundDebug on` 觀察整秒；要看小數時輸入 `tnda.Debug.PrintFighters`，`RoundTimer` 是六位小數的戰鬥時間，`RoundWait` 是流程等待，兩者不同。完成一次到期勝後等自動再戰，確認目前 HP 已滿、倒數重新開始，而最近結果仍保留上一筆的 HP 與 0.000 秒；關閉再開啟摘要也會保留。
- 暫停、慢動作與逐格操作同樣控制戰鬥倒數；手動重設會清除舊倒數，下次 `Fight` 從完整設定時間開始。中止尚未結束的回合不會產生勝負，也不會清掉最近已結算結果。
  - 檢視方式：`Fight` 時按 `Space` 暫停，倒數停止；小鍵盤 `.` 每按一次前進 1/60 遊戲秒，小鍵盤 `-` 降速後再按 `Space` 恢復，倒數也會變慢。暫停時輸入 `tnda.Debug.RoundScenario reset`，摘要顯示「重設待處理 n/a」；關閉 Console 後按小鍵盤 `.` 才重設，之後恢復遊戲並等 READY 結束，倒數從完整時間開始。
- 新增三種快速到期展示：`timeover_draw` 展示同血量平手、`player_timeover_win` 展示 1P 勝、`cpu_timeover_win` 展示 CPU 勝。情境會安排站位與正值 HP，等雙方站穩後將當局剩餘時間縮為一遊戲秒；下一回合仍使用完整設定時間。
  - 檢視方式：在 `Fight` 輸入 `tnda.Debug.RoundScenario timeover_draw`，之後每次自動再戰並進入 `Fight`，再把最後一個參數換成另外兩種。比對摘要的勝方／平手、`TimeOver` 與雙方結算 HP。展示期間會暫時接管 CPU AI、防禦與玩家移動，結束後還原原設定。
- 到期展示可取消或換成其他 Round／Frame 情境；若當局尚未結算，會恢復原本的到期時間，已經經過的時間不補回，也不回復展示調整過的 HP。已定案的結果不會因取消而改寫。
  - 檢視方式：在新回合先用小鍵盤 `-` 降速，再輸入 `tnda.Debug.RoundScenario player_timeover_win`；等倒數縮至一秒、尚未結算時，輸入 `tnda.Debug.FrameScenario off`。倒數會回到原回合此刻應有的剩餘時間，CPU AI、防禦與移動控制也恢復；最後用小鍵盤 `+` 調回原時間倍率。
- 目前可用的除錯熱鍵（非 Shipping；本週沒有新增熱鍵，PIE／Development 遊戲視窗需取得焦點，暫停中也有效）：
  - `Space`：暫停／恢復遊戲，戰鬥倒數與流程等待一起暫停。
  - 小鍵盤 `+`／`-`：在 ×0.125、×0.25、×0.5、×1、×2、×4 六檔時間倍率間調整。
  - 小鍵盤 `.`：暫停後前進一個設計幀（1/60 遊戲秒）；執行中按下先暫停，長按不連走。
  - 右 `Ctrl`＋`F12`：開關 [Combat Debug](_Wiki/CombatDebug判讀指南.md#開關方式)，查看戰鬥狀態、招式與 Frame Bar。
  - 右 `Ctrl`＋`F11`：開關 Camera Debug，查看攝影機與相對方向幾何。
- 目前可用的 `tnda.Debug.*` Console 指令（非 Shipping；按 `` ` `` 開 Console；`on`／`off` 也可用 `1`／`0`，回合摘要另排除 Test 組態；本週擴充 `RoundScenario` 參數，沒有新增指令名稱）：
  - `tnda.Debug.ShowRoundDebug on|off`：開關左上的六行回合摘要，預設開啟，本週加入倒數與結算剩餘時間。
  - `tnda.Debug.RoundScenario player_ko|cpu_ko|double_ko|timeover_draw|player_timeover_win|cpu_timeover_win|ko_at_timeout|reset`：展示正式 KO、到期勝負、同幀競合或請求重設；本週新增 `timeover_draw`、`player_timeover_win`、`cpu_timeover_win`、`ko_at_timeout`，取消展示用 `FrameScenario off`。
  - `tnda.Debug.ShowCombatDebug on|off`：開關 Combat Debug，查看攻防資訊、命中判定與 Frame Bar，本週加入詳細戰鬥倒數。
  - `tnda.Debug.ShowCameraDebug on|off`：開關 Camera Debug，查看構圖與面向。
  - `tnda.Debug.FrameScenario A|B|C|D|E|F|G1|G2|off`：重播幀優勢、連段分支或越頂接 6X 情境，`off` 也能取消 RoundScenario 並還原設定。
  - `tnda.Debug.PrintFighters`：在畫面及 Output Log 印出雙方狀態、HP、招式、擊倒成因與回合資訊，本週加入小數倒數，畫面回合資料另起一行。
  - `tnda.Debug.CPUAI on|off`：開關 CPU 自主接近與出招，設定跨回合保留。
  - `tnda.Debug.CPUDefense on|off|auto`：讓 CPU 固定防禦、永不防禦，或交還自主判斷，設定跨回合保留。
  - `tnda.Debug.FighterOverlap on|off`：暫時允許雙方穿越以練習換邊；分開後才能關閉。
  - `tnda.Debug.ContinuousHitStats 1|0`：在 Output Log 顯示連續命中判定的取樣與耗時，預設 0。
  - `tnda.Debug.ContinuousHitUpdateBudget <1～256>`：測試用的單次更新分段上限，預設 256，一般不需調整。

### 已知限制

- 目前不累積勝場，也沒有獨立的血條／倒數 HUD；本週時間與結果透過教學摘要及除錯工具查看。Test／Shipping 不提供回合摘要與 `ShowRoundDebug` 指令。
- 回合摘要與 Combat Debug 完整面板同開仍會疊字。看倒數與勝負時可用 `tnda.Debug.ShowCombatDebug off`；需要看攻防面板時先用 `tnda.Debug.ShowRoundDebug off`。摘要在同一程序有多個 PIE／Game World，或全域畫面訊息關閉時也會隱藏。
- RoundScenario 的戰鬥展示只在 `Fight` 受理；三種純到期展示要求原回合至少還有一秒，站穩時若已不足一秒也會停止。倒數快結束時，等下一回合再執行。

## `week-13`

### 新增

- `stage1` 加入正式回合流程：雙方先在 `Preparing` 等待站穩，再進入 `Ready` 倒數 2 遊戲秒，最後進入 `Fight` 才能移動、攻擊與防禦。倒數期間按下攻擊不會保留到開戰；持續按住方向則會在開戰後恢復移動／後退防禦，攻擊要放開再按。
  - 檢視方式：啟動 PIE，先按住 A 與 U，觀察左上摘要的「開戰倒數 Ready」；進入「戰鬥中 Fight」後只會恢復方向操作，放開 U 再按才出拳。按 `Space` 可暫停倒數，小鍵盤 `-` 可放慢；倒數依遊戲時間前進，半速時等待約 4 秒。
- 每回合只結算一筆勝負：單方 HP 歸零為 `KO`、站穩場外為 `RingOut`（不扣 HP）；同一幀雙方歸零、雙方出界或一方歸零另一方出界，分別為 `DoubleKO`、`DoubleRingOut`、`MixedKnockout`，都判平手。結算後不再接受新的移動、攻擊、防禦或傷害；勝方先完成本招再播勝利動作。
  - 檢視方式：等 `Fight` 後輸入 `tnda.Debug.RoundScenario double_ko`，看左上摘要顯示「平手 Draw｜雙方歸零 DoubleKO」，雙方結算 HP 都是 0；Output Log 的 `Round result` 可對照回合、勝方、原因與兩側 HP。出界可先用 `tnda.Debug.CPUAI off` 固定 CPU，把 CPU 推到短牆邊，後退約半個身位，再按住朝向 CPU 的 A 或 D 並按 I 施展越頂、落到場外，觀察 `RingOut` 與保留的 HP。
- 結算 2 遊戲秒後自動再戰：回合編號加一，雙方滿血回到開場位置並面向彼此，相機回到正常雙人構圖，硬直、舊招式、預約與 Frame Bar 清空，再經過站穩與 READY 倒數。CPU AI、防禦覆寫、Debug 開關、時間倍率與暫停設定會保留。
  - 檢視方式：`Fight` 時輸入 `tnda.Debug.RoundScenario cpu_ko`，CPU 倒下後等待自動進入下一回合，核對雙方當前 HP 恢復滿血；下一次 `Fight` 可再輸入同一指令，連續練習不必重開 PIE。若在回合結束時按 `Space`，自動再戰也會等到恢復遊戲才繼續。
- 左上預設顯示六行回合教學摘要：當前回合與階段、流程等待、雙方當前 HP／戰鬥狀態、最近一次正式結算的勝方或平手、結算 HP／各自落敗原因，以及時間倍率／暫停／逐格次數。下一回合開始後仍保留最近一次結算，並標出它的回合編號；關閉摘要期間也會更新結果，重開 PIE 才清空。`Fight` 沒有戰鬥倒數。Combat Debug 與 `PrintFighters` 也加入回合編號、階段及剩餘等待資訊。
  - 檢視方式：新開一次 PIE，輸入 `tnda.Debug.ShowCombatDebug off` 方便閱讀摘要，等 `Fight` 後用 `tnda.Debug.RoundScenario cpu_ko` 產生 R1 結果；自動進入 R2 後，雙方當前 HP 是滿血，最近已結算仍標 R1、CPU 結算 HP 為 0。用 `tnda.Debug.ShowRoundDebug off`／`on` 關閉再開啟，結果仍在。
- 可手動中止回合並重新開始：輸入 `tnda.Debug.RoundScenario reset`，在 `Preparing`、`Ready`、`Fight` 或 `RoundOver` 都可重設；被中止的回合不產生勝負，最近已結算的展示結果繼續保留。暫停中受理後，摘要會顯示「重設已受理，等待下一幀」，恢復遊戲或逐格才實際重設；重複請求不會多加回合。
  - 檢視方式：按 `Space` 暫停，輸入 `tnda.Debug.RoundScenario reset`，確認待重設提示；關閉 Console，按一次小鍵盤 `.`，回合編號加一並回到 `Preparing`。暫停與時間倍率維持原設定，按 `Space` 恢復後才繼續 READY 倒數。
- 新增三種 KO 展示：`tnda.Debug.RoundScenario player_ko` 讓 1P 被擊倒、`cpu_ko` 讓 CPU 被擊倒、`double_ko` 展示同幀雙 KO。每案會安排低血量與站位，再以實際 6X 動畫命中完成結算；執行時暫停 CPU 自主行動與玩家移動／後退防禦，結束或取消後恢復原設定。
  - 檢視方式：在 `stage1` 的 `Fight` 依序輸入三種指令，每案等自動再戰並重新進入 `Fight` 才執行下一案；比對摘要中的勝方與落敗原因。非 `Fight` 的 KO 請求會被拒絕，不會留到開戰後補做；中途可用 `tnda.Debug.FrameScenario off` 取消。
- `FrameScenario A～G2` 配合正式回合：READY 期間輸入會等到同一回合的 `Fight` 才開始；等待時不改 AI、防禦或 Debug 設定，完成、失敗或取消時自動還原。重設回合會取消尚未開始及正在執行的情境。
  - 檢視方式：先輸入 `tnda.Debug.ShowRoundDebug off` 與 `tnda.Debug.ShowCombatDebug on`，再在 READY 時輸入 `tnda.Debug.FrameScenario A`，等開戰後看 X 被防禦的幀優勢與反打；數字讀法見 [Frame Bar](_Wiki/CombatDebug判讀指南.md#frame-bar)。另一次 READY 輸入 A 後立即輸入 `tnda.Debug.FrameScenario off`，開戰後不會補做展示。A／B／C 分別展示 +3／−2／−10 與破招／截擊／確反，D／E 展示三段分支，F 展示已預約方向，G1／G2 展示越頂未越過／越過後接 6X。
- 目前可用的除錯熱鍵（非 Shipping；本週沒有新增熱鍵，PIE／Development 遊戲視窗需取得焦點，暫停中也有效）：
  - `Space`：暫停／恢復遊戲，回合等待也一起暫停。
  - 小鍵盤 `+`／`-`：在 ×0.125、×0.25、×0.5、×1、×2、×4 六檔時間倍率間調整。
  - 小鍵盤 `.`：暫停後前進一個設計幀（1/60 遊戲秒）；執行中按下先暫停，長按不連走。
  - 右 `Ctrl`＋`F12`：開關 [Combat Debug](_Wiki/CombatDebug判讀指南.md#開關方式)，查看戰鬥狀態、招式與 Frame Bar。
  - 右 `Ctrl`＋`F11`：開關 Camera Debug，查看攝影機與相對方向幾何。
- 目前可用的 `tnda.Debug.*` Console 指令（非 Shipping；按 `` ` `` 開 Console；`on`／`off` 也可用 `1`／`0`，回合摘要另排除 Test 組態）：
  - `tnda.Debug.ShowRoundDebug on|off`：開關左上的六行回合摘要，預設開啟；**本週新增**。
  - `tnda.Debug.RoundScenario player_ko|cpu_ko|double_ko|reset`：展示三種正式 KO 或請求重設回合；**本週新增**，取消展示用 `FrameScenario off`。
  - `tnda.Debug.ShowCombatDebug on|off`：開關 Combat Debug，查看回合與攻防資訊、命中判定及 Frame Bar。
  - `tnda.Debug.ShowCameraDebug on|off`：開關 Camera Debug，查看構圖與面向。
  - `tnda.Debug.FrameScenario A|B|C|D|E|F|G1|G2|off`：重播幀優勢、連段分支或越頂接 6X 情境，`off` 也能取消 RoundScenario；本週改為等待正式開戰、結束自動還原設定。
  - `tnda.Debug.PrintFighters`：在畫面及 Output Log 印出雙方狀態、HP、招式、擊倒成因與回合等待資訊。
  - `tnda.Debug.CPUAI on|off`：開關 CPU 自主接近與出招，設定跨回合保留。
  - `tnda.Debug.CPUDefense on|off|auto`：讓 CPU 固定防禦、永不防禦，或交還自主判斷，設定跨回合保留。
  - `tnda.Debug.FighterOverlap on|off`：暫時允許雙方穿越以練習換邊；分開後才能關閉。
  - `tnda.Debug.ContinuousHitStats 1|0`：在 Output Log 顯示連續命中判定的取樣與耗時，預設 0。
  - `tnda.Debug.ContinuousHitUpdateBudget <1～256>`：測試用的單次更新分段上限，預設 256，一般不需調整。

### 已知限制

- 目前只支援一名本機玩家對一名 CPU；不累積勝場，沒有正式戰鬥倒數、血條 HUD 或專屬出界動畫／音效，回合資訊以教學摘要與除錯工具呈現。
- 回合摘要在同一程序同時存在多個 PIE／Game World，或引擎全域畫面訊息關閉時會隱藏；回到單一 World／恢復全域訊息後，原先開啟的摘要會恢復。Test／Shipping 不提供此摘要與 `ShowRoundDebug` 指令。
- 回合摘要與 Combat Debug 的左右完整面板同開會疊字，臨時訊息也可能把摘要往下推。講解回合時可用 `tnda.Debug.ShowCombatDebug off`；需要攻防條帶時再開，條帶位置見 [Frame Bar](_Wiki/CombatDebug判讀指南.md#frame-bar)。任意額外訊息量不保證沒有遮擋。
- 附加 Visual Studio 等除錯器時，Windows 可能把右 `Ctrl`＋`F12` 當成中斷鍵；此時改用 `tnda.Debug.ShowCombatDebug on|off`。

## `week-12`

### 新增

- `stage1` 加入越頂招式：按住朝向對手的方向（相對前方 6）再按 I／搖桿 Y，角色先蹲下、第 8 幀起跳，平地第 32 幀落地、第 45 幀收招。靠近 CPU 使用會從頭頂越到身後並換邊；距離太遠則落在面前。越頂不造成傷害，也沒有幀優勢；離地時雙方可穿過，落地若重疊會分開。沒有越過對手時落地背對站到收招才轉身；越過後可接 6X（見下一項）。斜向站位時鏡頭在空中保持角度，落地後平順回到雙人構圖。
  - 檢視方式：`stage1` PIE 後輸入 `tnda.Debug.CPUAI off`，貼近 CPU，按住朝向 CPU 的 A 或 D 再按 I；換邊後繼續按同一方向會變成後退。拉開約 3～4 個身位重試，會落在 CPU 面前。右 `Ctrl`＋`F12` 開 Combat Debug，可在 [Frame Bar](_Wiki/CombatDebug判讀指南.md#frame-bar) 看到越頂只有綠色發生格與黃色後搖，沒有紅色命中格。
- 越頂越過對手後可以接右腳踢頭：越頂在空中從對手頭頂越過中心線後，換按**新的**前進方向（越過後左右反轉，原本的前進鍵已變成後退）再按 U，落地那一幀立刻轉身踢出 6X（ID 2）；落地後 9 幀內才按也接得上。沒有越過（距離太遠、撞牆被擋回面前、落點被分開規則推回原側）或落在牆頂／場外時都不能接，越頂照常收招。CPU 越過你之後也會這樣接踢，可以用後退防禦擋。
  - 檢視方式：輸入 `tnda.Debug.CPUAI off`，貼近 CPU 出越頂，看 1P 面板 [Link 的 `Crossed`](_Wiki/CombatDebug判讀指南.md#link接招輸入)：起跳後為 `no`、越過中心變 `yes`，同時 `Preorder` 變 `OPEN`；此時改按住另一顆方向鍵再按 U，`Buffer` 顯示 `6,X`，落地當幀 [Attack 的 `ID`](_Wiki/CombatDebug判讀指南.md#attack目前招式) 變成 `2 X`。拉開距離出越頂，`Crossed` 全程 `no`、按 U 沒有反應。
- `DT_Command` 新增越頂 ID 6（`6,Y`），Hitbox、Damage、Hurtboxes 留空、Link 填 `2`；`AM_CrossOver` 另有三個 CommandLink 標記（第 8／32／41 幀）決定預約與接招的時間範圍，「有沒有越過」則由遊戲即時判定，不寫在資料裡；`AM_CrossOver` 的 `Airborne Arc` 標記控制離地時段、水平距離與高度，目前為第 8～32 幀、向前約 200 cm、最高約 110 cm。想對照資料時，在 DataTable Editor 查看 ID 6，再於 Montage Editor 查看 `Airborne Arc`；一般體驗不需修改設定。
- 場地邊界現在依越頂當下的實際高度擋人：地面仍過不了牆；空中多數情況可越過 50 cm 短牆，100 cm 基準牆要接近跳躍頂點才可能越過，高牆會擋下。若越過牆後站穩在綠色戰鬥區域外（外層高台、低樓層或牆頂），立即出界落敗，HP 不變，對手進入勝利狀態；空中尚未站穩時不結算。
  - 檢視方式：輸入 `tnda.Debug.CPUAI off`，把 CPU 推到 `stage1` 的短牆邊，後退約半個身位後朝 CPU 施展越頂；落到場外時看 Combat Debug 的 [`State`](_Wiki/CombatDebug判讀指南.md#共用欄位) 顯示 `Knocked Out (Ring Out)`、CPU 顯示 `Victory`。改在高牆邊施展，會被擋回場內。每次落敗後重開 PIE 再試。
- X 三段連段的第三段可依方向分支：靠近 CPU 依序按 U 接出 ID 1→4，第二段的接招時機按住相對前方 6 再按 U，改接 ID 2／`AM_Attack_03`（6X）；不按方向或按相對後方 4 再按 U，仍接 ID 5／`AM_Attack_01`。在近距離命中時，1→4→2 的第二、三擊之間對手持續處於受擊硬直，是真連段。換邊後新按的方向依新站位判斷；已預約的 6X 則保留按下時的方向。CPU 自主出招時也可能選到兩種第三段；輸入 `tnda.Debug.CPUAI on` 可觀察 CPU 接段。
  - 檢視方式：輸入 `tnda.Debug.CPUAI off`、`tnda.Debug.CPUDefense off` 與 `tnda.Debug.ShowCombatDebug on`，在 CPU 左側做 U→U→按住 D＋U，比對 1P 面板 [Attack 的 `ID`](_Wiki/CombatDebug判讀指南.md#attack目前招式) 依序為 1、4、2；第三段改按中立 U 則為 1、4、5。換到 CPU 右側時，相對前方改為 A；[Input 的 `Relative`](_Wiki/CombatDebug判讀指南.md#input即時方向) 與 [Link 的 `Buffer`](_Wiki/CombatDebug判讀指南.md#link接招輸入) 可對照方向和預約。
- `tnda.Debug.FrameScenario` 新增 D／E／F／G1／G2 展示：`D` 自動打出普通分支 1→4→5；`E` 在第二段先預約 6X，再打出 1→4→2，結果會列出三次實際接觸與是否為真連段；`F` 在揮空距離預約 6X 後受控移動 CPU 換邊，顯示舊方向仍選 ID 2，預期不會命中。`G1` 在 250 cm 出越頂（越不過），空中送 6X 被拒，畫面顯示黃色 `crossed no | air 6X Rejected | selected ID none`；`G2` 在 100 cm 出越頂，越過那一幀送 6X，落地接 ID 2 並面向對手，畫面顯示綠色 `crossed yes | air 6X Buffered | selected ID 2`。在 `stage1` PIE 中輸入各代號即可重播，輸入 `tnda.Debug.FrameScenario off` 還原 CPU AI、防禦與固定幀率；畫面上的已完成結果仍會保留，必要時另關 Combat Debug。
- 目前可用的除錯熱鍵（非 Shipping；本週沒有新增熱鍵，PIE／Development 遊戲視窗需取得焦點）：
  - `Space`：暫停／恢復遊戲。
  - 小鍵盤 `+`／`-`：在 ×0.125～×4 的六檔時間倍率間調整。
  - 小鍵盤 `.`：暫停後前進一個設計幀；執行中按下先暫停。
  - 右 `Ctrl`＋`F12`：開關 [Combat Debug](_Wiki/CombatDebug判讀指南.md)，查看戰鬥狀態、招式與 Frame Bar。
  - 右 `Ctrl`＋`F11`：開關 Camera Debug，查看攝影機與相對方向幾何。
- 目前可用的 `tnda.Debug.*` Console 指令（非 Shipping；按 `` ` `` 開 Console）：
  - `tnda.Debug.ShowCombatDebug on|off`：開關 Combat Debug，查看雙方戰鬥資訊與命中判定。
  - `tnda.Debug.ShowCameraDebug on|off`：開關 Camera Debug，查看構圖與面向。
  - `tnda.Debug.FrameScenario A|B|C|D|E|F|G1|G2|off`：重播幀優勢、連段分支或越頂接 6X 情境，並用 `off` 還原設定；本週新增 D／E／F／G1／G2。
  - `tnda.Debug.PrintFighters`：在畫面及 Output Log 印出雙方狀態、HP、招式與擊倒成因。
  - `tnda.Debug.CPUAI on|off`：開關 CPU 自主接近與出招。
  - `tnda.Debug.CPUDefense on|off|auto`：讓 CPU 固定防禦、永不防禦，或交還自主判斷。
  - `tnda.Debug.FighterOverlap on|off`：暫時允許雙方穿越以練習換邊；分開後才能關閉。
  - `tnda.Debug.ContinuousHitStats 1|0`：在 Output Log 顯示連續命中判定的取樣與耗時。
  - `tnda.Debug.ContinuousHitUpdateBudget <1～256>`：測試用的單次更新分段上限，預設 256，一般不需調整。

### 已知限制

- 出界目前沿用一般擊倒／勝利動作，沒有專屬出界動畫、音效或 UI，也沒有回合重置；要再戰須重開 PIE。
- CPU 選招不考慮場地牆，可能自行越頂出界；牆邊能否越過也取決於接近牆時的跳躍高度。
- 越頂沿用 Rifle 系列動畫，雙手仍呈持槍姿勢；尚無落地震動、特效或音效。
- `FrameScenario F` 的換邊是受控移位測試，只用來觀察預約方向快照，不代表一般對戰中的自然換邊或真連段。
- 越頂接出的 6X 起腳點離對手約一個身位，不保證命中（`FrameScenario G2` 會打中，實戰要看落點）；它是換邊後的起手，不是保證命中的連段。

## `week-11`

### 新增

- X 三段連段：待機按 U 出第一段（ID 1，`AM_Attack_01`），在接招窗口內再按 U 接第二段（ID 4，`AM_Attack_02`），再按一次接第三段（ID 5，重用 `AM_Attack_01`）。第三段沒有後續，期間按 U 沒有反應，收招後按 U 從第一段重新起手；第一段窗口內按 I 仍接 Y（ID 3，上半身特寫）。太早、過期或 Disable 之後按都不會接段，揮空也能接。
  - 檢視方式：`stage1` PIE 後輸入 `tnda.Debug.CPUAI off`、`tnda.Debug.CPUDefense off`、`tnda.Debug.ShowCombatDebug on`，靠近 CPU 連按 U，1P 面板 `Attack > ID` 依序顯示 `1 X`、`4 X`、`5 X`；等 `Phase` 變成 `Recovery` 才按 U 則停在 ID 1。退到打不到的距離照做，揮空也能打出三段。面板欄位見 [Combat Debug 判讀指南：共用欄位](_Wiki/CombatDebug判讀指南.md#共用欄位)，接不上時照 [按了卻接不上下一招](_Wiki/CombatDebug判讀指南.md#按了卻接不上下一招) 逐欄排查。
- `CommandTable.csv` 新增第 12 欄 `Opener`（起手資格）：空白或 `TRUE` 可從待機直接出招，`FALSE` 只能經其他招式的 Link 進入，所以待機按 U 不會跳到第二、三段。填入其他文字（含小寫 `true`）會擋下整張表；沒有起手資格又沒有任何招式能接到的列只在 Output Log 警告。改 CSV 後對 `DT_Command` Reimport，在 DataTable Editor 可看到 ID 4／5 的 Opener 為 `FALSE`，下一次出招就用新設定。
- CPU 攻擊組沿 Link 一路接到底：每一招都有一次接招機會，最長打出 1→4→5 三段，也可能走 1→3；同一招被拒絕不重試，整組打完才等待約 0.8 秒。輸入 `tnda.Debug.CPUAI on` 後站著不動觀察約 30 秒，CPU 面板 `AI > ID` 與 `Stage` 會顯示接段過程。
- 三招重新調整幀數，用來教 Frame Advantage：X（`AM_Attack_01`）是第 8 幀出拳的輕拳，被防禦 +3、命中 +6；Y（`AM_Attack_02`）第 11 幀出判定，被防禦 −2；6X（`AM_Attack_03`）第 15 幀出判定，被防禦 −10。X→XX→XXX 命中時對手全程處於受擊硬直，是真連段。
  - X、Y 的 Montage 裁掉原動畫前後段，讓出拳姿勢對齊判定幀，並以 0.6 倍速播放（30、40 幀）；6X 保留整段動畫，以約 1.43 倍速播放（70 幀），收招時對手仍打得到，可以確反。
  - Damage 表硬直為輕擊 29／26、右腳踢頭 49／46、第二攻擊 32／28（Hitstun／Blockstun）。
  - 6X 可命中的部位包含 `head` 與 `pelvis`，踢擊打得到站立的對手。
  - CPU 的防禦反應時間 `DefenseReactionTime` 為 0.05 秒（3 幀），第 8 幀出判定的 X 第一擊也擋得到。
  - 招式時間點落在整數幀時，固定 60Hz 與一般 60 FPS 的結果一致，判定、接招窗口與硬直結束都在標記的那一幀發生。
  - 各招 Notify 幀表與在 Montage Editor 對齊的方法見 [Notify 對齊設計幀](_Wiki/Notify對齊設計幀.md)。
- 幀優勢與命中分類：被防禦或命中後，先恢復的一方恢復的那一刻定案幀優勢，Output Log 印出 `FrameAdvantage: … attacker_frames=+3 defender_frames=-3 on=Block`。打中正在出招的對手時另印 `HitClassification`：Startup／Active 被打是破招 `CounterHit`，剛防完或挨完打的一方反打是截擊 `Interrupt`，收招被打是確反 `Punish`。連段中間與揮空都不會印，分類不改變傷害或硬直。
- Combat Debug 畫面改版（右 `Ctrl`＋`F12` 或 `tnda.Debug.ShowCombatDebug on`），只顯示戰鬥幀資訊，各欄位意義與判讀方式見 [Combat Debug 判讀指南](_Wiki/CombatDebug判讀指南.md)：
  - 畫面上方置中出現兩條 Frame Bar（上 1P、下 CPU），一格一個設計幀：Startup 綠、Active 紅、後搖黃（接招窗口上緣加白線）、Hitstun 深紫、Blockstun 淺紫、可行動半透明灰。右側以藍色 `+N`／紅色 `-N`／白色 `0` 顯示各自視角的幀優勢，連段途中不顯示。Bar 保留到下一次攻防開始，關閉 Combat Debug 時仍在記錄。
  - 打中出招中的對手時，受擊方頭頂顯示「破招 COUNTER HIT」（橘）、「截擊 INTERRUPT」（青）或「確反 PUNISH COUNTER」（紅）約 1 秒；連段只有第一擊會出現。
  - 1P 面板在左、CPU 面板在右，改為直式排列，數值依語意上色（綠色開啟／可用、黃色後搖或有阻擋、紅色出招中、紫色硬直、青色防禦），顏色與 Frame Bar 同色系；時間倍率與暫停狀態顯示在 1P 面板正上方的 Time 方塊。
  - 攝影機與操控方向的幾何（對手連線、戰鬥中點、螢幕 X 軸、面向箭頭、相對方向小球）移到獨立的 Camera Debug，用右 `Ctrl`＋`F11` 或 `tnda.Debug.ShowCameraDebug on|off` 開關，與 Combat Debug 互不影響。
- 非 Shipping Console 新增 `tnda.Debug.FrameScenario A|B|C|off`，一鍵重現三種幀優勢情境：`A` 是 X 被防禦 +3 後雙方同時出 X，Player 破招；`B` 是 Y 被防禦 −2，CPU 截擊；`C` 是 6X 被防禦 −10，CPU 確反並打完 X→XX→XXX。指令會自己關閉 CPU AI、以固定 60Hz 執行、開啟 Combat Debug，跑完停在結果畫面；再執行一次可重播，`off` 把 CPU AI、CPUDefense 與幀率設定還原成第一次執行前的值，停止 PIE 也會還原。
  - 檢視方式：輸入 `tnda.Debug.FrameScenario A`，看 Frame Bar 右側 1P `+3`、CPU `-3`，以及 CPU 頭頂「破招」；`B` 看 1P `-2` 與 Player 頭頂「截擊」；`C` 看 1P 紅色 `-10`、CPU 藍色 `+10`、Player 頭頂「確反」，CPU 面板招式依序 1→4→5。跑完按 `Space` 暫停講解，或對照 Output Log 的 `FrameAdvantage`、`HitClassification`。參數打錯時只印 `Usage` 警告、不啟動。數字與標籤的讀法見 [Combat Debug 判讀指南：Frame Bar](_Wiki/CombatDebug判讀指南.md#frame-bar) 與 [命中分類標籤](_Wiki/CombatDebug判讀指南.md#命中分類標籤)。
  - 手動練習：`tnda.Debug.CPUDefense on` 後出招讓 CPU 擋下，看 Frame Bar 兩條最後一格黃色與淺紫色的結束位置差距；或按 `Space` 暫停、出招後用小鍵盤 `.` 逐格前進，看 1P 面板 `Attack > Phase` 由 `Startup` 變 `Active` 時的 `Frame`，量出發生幀。完整步驟見 [量一招的幀數](_Wiki/CombatDebug判讀指南.md#量一招的幀數) 與 [看被防禦後誰有利](_Wiki/CombatDebug判讀指南.md#看被防禦後誰有利)。
- 目前可用的除錯熱鍵（非 Shipping；PIE 或 Development 遊戲視窗取得焦點時直接按，暫停中也有效）：
  - `Space`：暫停／恢復，與 Console `pause` 互通；暫停時硬直、預約期限與 CPU 等待都不流逝。
  - 小鍵盤 `+`／`-`：時間倍率在 ×0.125、×0.25、×0.5、×1、×2、×4 之間加快／放慢一檔。
  - 小鍵盤 `.`：暫停中前進一個設計幀（1/60 遊戲秒）；執行中按下只會暫停。
  - 右 `Ctrl`＋`F12`：開關 Combat Debug，畫面判讀見 [Combat Debug 判讀指南](_Wiki/CombatDebug判讀指南.md)。
  - 右 `Ctrl`＋`F11`：開關 Camera Debug（本週新增）。
- 目前可用的除錯 Console 指令（按 `` ` `` 開 Console；`on`／`off` 也可寫成 `1`／`0`）：
  - `tnda.Debug.ShowCombatDebug on|off`：開關 Combat Debug（Frame Bar、1P／CPU 面板、Hurtbox／Hitbox 與命中軌跡）。
  - `tnda.Debug.ShowCameraDebug on|off`：開關 Camera Debug（本週新增）。
  - `tnda.Debug.FrameScenario A|B|C|off`：一鍵重現破招／截擊／確反情境（本週新增）。
  - `tnda.Debug.PrintFighters`：在畫面與 Output Log 印出雙方狀態、HP、招式、階段、硬直與防禦意圖各一行。
  - `tnda.Debug.CPUAI on|off`：開關 CPU 自主接近與出招；`off` 讓 CPU 當木樁。
  - `tnda.Debug.CPUDefense on|off|auto`：`on` CPU 一律防禦、`off` 永不防禦、`auto` 交回 CPU 自己決定。
  - `tnda.Debug.FighterOverlap on|off`：暫時讓雙方可互相穿越以便換邊，完全分開後才能 `off`。
  - `tnda.Debug.ContinuousHitStats 1|0`：在 Output Log 列出每次出招的命中判定取樣數、段數與耗時。
  - `tnda.Debug.ContinuousHitUpdateBudget <1～256>`：測試用，覆寫單次更新的連續判定分段上限，預設 256，一般不需調整。
  - 引擎內建的 `pause`、`slomo <倍率>` 可與熱鍵混用；`Log LogTndaFighter Verbose` 可在 Output Log 看到預約、接招與招式階段的紀錄。

### 已知限制

- Preorder 到 Enable 只有 13 幀，短於 0.5 秒的預約期限，人手做不出「預約過期」的情境；起手當幀就按的「太早」情境也很難用手重現。
- 人手很難剛好在可行動的第一幀出招，破招／截擊／確反建議先用 `tnda.Debug.FrameScenario` 展示，再用 `Space` 與小鍵盤 `.` 逐格觀察。
- 硬直沒有強制清除的方法：上一輪還在挨打時執行 `tnda.Debug.FrameScenario`，要等雙方自然恢復（約 1 秒）才開始。
- `tnda.Debug.FrameScenario` 開啟期間整個 Editor 都鎖在固定 60Hz，執行 `off` 或停止 PIE 後才恢復。
- 附加 Visual Studio 等除錯器時，`F12` 會被 Windows 當成中斷鍵，右 `Ctrl`＋`F12` 無法切換 Combat Debug，改用 `tnda.Debug.ShowCombatDebug on|off`。所有除錯熱鍵與指令在 Shipping 版都不存在。

## `week-10`

### 新增

- 每名角色隨時只有一個戰鬥狀態：Neutral、Attacking、Defending、Hitstun、Blockstun、KnockedOut、Victory。`stage1` PIE 後輸入 `tnda.Debug.ShowCombatDebug on`，雙方文字第一欄顯示 `State`，並多了硬直剩餘秒 `Stun`、防禦意圖 `DefIntent` 與 CPU 的 `Override`。
- `DamageTable.csv` 新增 `Hitstun`、`Blockstun` 兩欄（設計幀，每秒 60）：被打中依 `Hitstun` 幀鎖定並播 `AM_Hitted`，防禦成功依 `Blockstun` 幀鎖定並播 `AM_Def`；動畫比硬直長會提前收掉，比硬直短則停在待機直到到期，到期當下就能移動或出招。正式值為輕擊 12／8、右腳踢頭 18／12、第二攻擊 16／10；改 CSV 後對 `DT_Damage` Reimport，下一次命中就用新值。遊戲暫停時硬直不流逝。
- 站在 CPU 左側按住 A（右側按住 D）時角色進入 `Defending`：可後退行走、可按 U／I 出招，不播任何動畫；命中當下與畫面顯示用同一個判定。防禦硬直中持續按住可連續格擋，放開或按錯方向則下一擊正常扣血並改進受擊硬直。
- 非 Shipping Console 的 `tnda.Debug.CPUDefense on|off|auto` 取代舊的 `tnda.Debug.CpuAlwaysDef`（已移除）：`on` 讓 CPU 固定進入 `Defending`、被打中只播 `AM_Def` 不扣血；`off` 讓 CPU 永不防禦；`auto` 交還 CPU 自己的防禦決策。`on`／`off` 期間 CPU 不再自行抽選防禦，切換不會中斷已開始的防禦硬直。
- 生命值歸零的那一擊讓角色進入 `KnockedOut`，播 `AM_EndLost` 並停在最後一幀，不再播挨打動作；對手完成本招後進入 `Victory`，播 `AM_EndWin` 停在最後一幀。之後雙方都不接受移動、攻擊與命中，CPU 也停止接近與出招；重開 PIE 再戰。先前「生命值歸零後仍可持續展示、命中扣 0」的行為已由此取代。`CPUAI off` 後靠近 CPU 連按十次 U 即可觀察。
- `tnda.Debug.PrintFighters` 一次在畫面與 Output Log 各印出雙方一行：名稱、戰鬥狀態、HP、目前招式、攻擊階段、硬直剩餘秒與防禦意圖，不必開啟 Debug 繪製也能查狀態。
- 新增除錯熱鍵，PIE 或 Development 遊戲視窗取得焦點時直接按，不必開 Console；暫停中也有效，每次按下都會在畫面與 Output Log 顯示目前時間狀態：
  - `Space`：暫停／恢復，與 Console `pause` 互通；暫停時硬直、指令預約期限與 CPU 等待都不流逝。
  - 小鍵盤 `+`／`-`：時間倍率在 ×0.125、×0.25、×0.5、×1、×2、×4 之間加快／放慢一檔，到兩端停住；硬直、預約期限與動畫一起等比變速，重開 PIE 回到 ×1。
  - 小鍵盤 `.`：暫停中前進剛好一個設計幀（1/60 遊戲秒），適合逐格看 Startup／Active／Link 窗口；執行中按下只會暫停，按住不連發。
  - 右 `Ctrl`＋`F12`：開關 Combat Debug，效果等同 `tnda.Debug.ShowCombatDebug on|off`；左 Ctrl＋F12 或單按 F12 沒有作用。開啟時 1P 面板最後一行顯示 `Time x<倍率>`，暫停中再加 `PAUSED | Step <逐格次數>`。
- 目前可用的除錯 Console 指令一覽（PIE 或 Development 遊戲中按 `` ` `` 開 Console 輸入；`on`／`off` 也可寫成 `1`／`0`）：
  - `tnda.Debug.ShowCombatDebug on|off`：開關 Combat Debug，左下 1P、右下 CPU 面板顯示戰鬥狀態、HP、硬直、招式階段、預約與 AI／防禦資訊，並畫出 Hurtbox、Hitbox 與命中軌跡。
  - `tnda.Debug.PrintFighters`：不開 Debug 繪製，一次在畫面與 Output Log 印出雙方狀態各一行。
  - `tnda.Debug.CPUAI on|off`：開關 CPU 自主接近與出招；`off` 讓 CPU 站著當練習木樁，重開 PIE 恢復 `on`。
  - `tnda.Debug.CPUDefense on|off|auto`：`on` CPU 一律防禦、`off` 永不防禦、`auto` 交回 CPU 自己決定。
  - `tnda.Debug.FighterOverlap on|off`：暫時讓 1P 與 CPU 可互相穿越以便換邊；雙方完全分開後才能 `off` 還原，仍重疊時會拒絕並在 Output Log 說明。場地牆不受影響。
  - `tnda.Debug.ContinuousHitStats 1|0`：在 Output Log 列出每次出招的命中判定取樣數、段數與耗時，預設 0 不輸出。
  - 引擎內建的 `pause`、`slomo <倍率>` 可與上述熱鍵混用；輸入 `Log LogTndaFighter Verbose` 可在 Output Log 看到預約接受、拒絕、消耗與招式階段切換的紀錄。

### 變更

- `AM_Attack_01`、`AM_Attack_02`、`AM_Attack_03` 的 Preorder、Damage、Enable、Disable Notify 改為對齊 60 FPS 設計幀，Frame Data 可用整數描述，逐格除錯也能剛好停在階段切換。調整後各招的設計幀：

  | Montage | Preorder | Damage | Enable | Disable |
  | --- | ---: | ---: | ---: | ---: |
  | `AM_Attack_01` | 16 | 22–30 | 36 | 44 |
  | `AM_Attack_02` | 20 | 26–30 | 38 | 46 |
  | `AM_Attack_03` | 10 | 20–28 | 40 | 50 |

  間隔不再沿用 Week 08 的「Damage 前 4 幀、後 5 幀、再後 10 幀」，以上表為準。為何要對齊、如何在 Montage Editor 精確放置，見 [Notify 對齊設計幀](_Wiki/Notify對齊設計幀.md)。

### 已知限制

- 附加 Visual Studio 等除錯器時，Windows 會把 F12 當成中斷鍵，右 `Ctrl`＋`F12` 會觸發中斷而不是切換 Combat Debug；此時改用 `tnda.Debug.ShowCombatDebug on|off`。所有除錯熱鍵與指令在 Shipping 版都不存在。
- 沒有回合 Reset：任一方倒地後只能重開 PIE；同一幀雙方同時歸零時兩人都倒地、沒有勝方。倒地或勝利的角色不再被推擠，但仍受碰撞與重力。
- `CPUDefense on` 期間 CPU 在攻擊中或受擊硬直中被打仍算防禦成功（與舊指令行為相同）；玩家的後退防禦則在攻擊中與受擊硬直中不成立。
- 對戰仍沒有上下段、不可防禦技、摔技、Guard Meter、擊退或多回合。

## `week-09`

### 新增

- `stage1` 開始 PIE 後，CPU 會自行接近 1P、從合法招式中出招，並可在 X 的接招時機接上 Y；每組攻擊完整收尾後會等待約 0.8 秒再決策。可輸入 `tnda.Debug.CPUAI off` 固定 CPU，改回 `on` 觀察自主行動。
- 玩家與 CPU 的 X／Y／6,X 攻擊會隨動畫向前水平移動；接觸地面上的對手時可推動對方，雙方出招、對頂、追趕或貼牆時仍不會互相穿透。進入 `stage1` 後靠近 CPU 按 U 出 X，或按 I 出 Y，即可觀察位移與推擠。
- CPU 的攻擊命中玩家當下，玩家若仍站在地面、未出招或挨打，且位於畫面左側時按住 A、右側時按住 D，就會後退防禦、不扣生命值並播放 `AM_Def`；換邊後必須改按新的後退方向。
- CPU 新增正式防禦：首次看到玩家的非零傷害攻擊時，距離 120 cm 內有機會先準備 0.2 秒，成功後同一組 X→Y 攻擊的命中不扣 CPU 生命值並播放 `AM_Def`。在 `ST_FightingCpu` 將 `DefenseChance` 暫設為 1、編譯後重開 PIE，可穩定觀察此行為；`tnda.Debug.ShowCombatDebug on` 可顯示準備、防禦與抽選狀態。

### 已知限制

- 正式 CPU 防禦只對首次觀察到的非零傷害攻擊抽選一次；準備期間的命中仍會正常扣血，且攻擊離開 120 cm、已揮空或已進入同組後續時不會重新抽選。
- 玩家後退防禦不適用於離地、攻擊或受擊中；A＋D 會抵銷為中立。對戰仍沒有上下段、不可防禦技、摔技、Guard Meter、擊退、KO 或回合流程。

## `week-08`

### 新增

- `CommandTable.csv` 新增 `Link`，正式 CSV 共十一欄。`Link` 以逗號分隔合法後續 Command ID；正式資料設定 X（ID 1）→Y（ID 3），6,X（ID 2）與 Y 不接後續。整表驗證拒絕格式錯誤、重複、未知、自接、循環及相鄰同 Montage。
- 新增 Link 限定選招：先排除 Link 集合外的候選，再沿用 Priority／組合鍵／ID 排序。當前招式保留起招時的資料快照；Buffer 消耗時重新查表，因此 Reimport 只影響下一招。
- 玩家與 CPU 共用 `SubmitCommand` 入口，回傳 Rejected／Buffered／Started。每名角色只保留一筆語意與方向快照，期限為 0.5 秒遊戲時間；有效輸入可覆寫並重新計時，無效輸入不會清除或延長既有預約，遊戲暫停期間不扣期限。
- 三份攻擊 Montage 加入 Preorder／Enable／Disable Notify，保留既有 Damage 時間，依 Damage 前 4 幀、後 5 幀、再後 10 幀配置。Startup／Active／Link／Recovery 直接取 Montage 秒數判定，不受 FPS 或 PlayRate 改寫；單次更新跨過整個窗口時不補接。
- 接招前先完成下一招的資料與播放檢查；準備失敗時讓原招收尾。命中與揮空都能接招，新招依自身 Blend In 進場，舊招依自身 Blend Out 退場；交接期間維持移動與面向鎖定、關閉舊 Hitbox，下一招另建命中集合及播放 instance。
- Buffer 會在過期、Disable、正常結束、中斷、離地、失去對手、播放者更換與 EndPlay 時清除。外部停止 Montage 時，系統確認播放 instance 進入中斷淡出後關閉 Hitbox 並清除 Buffer；晚到的舊 End、Damage 或 Link Notify 不會重開窗口或誤接下一招。防禦或正傷害觸發反應時會終止受擊者的攻擊；零傷害及 HP 已歸零只清 Buffer，不播放反應或取消攻擊。
- Combat Debug 顯示目前招式、Startup／Active／Link／Recovery、素材設計幀、窗口、預約內容與剩餘期限。

### 已知限制

- 正式資料只提供 X→Y 二段；尚無擊退、KO、回合 Reset 或 CPU 自主選招。KO／Reset 只有共用清理契約，相鄰同 Montage 與單招多段 Damage 不支援；外部系統取消攻擊須走 `CancelAttack`。

## `week-07`

### 新增

- 新增 `DamageTable.csv`、`DT_Damage` 與 Project Settings 登記 `Damage`；`CommandTable.csv` 新增 `Damage`（Damage ID）、`Hitbox`（`hand_r`／`hand_l`／`foot_r` 三選一）、`Hurtboxes`（`head`／`pelvis`／`calf_l`／`calf_r` 的引號逗號清單）三欄。Editor 讀表另檢查 Command 的 Damage ID 都存在於 Damage 表，缺失時列錯並停止 PIE。
- 共用角色基底新增生命值元件（`MaxHealth` 預設 100、Class Defaults 可調）、3 個 Hitbox 球體與 4 個 Hurtbox 膠囊，附掛在 Mesh 骨骼；兩份角色 Blueprint 可在 Viewport 調整尺寸。新增 `Hitbox`／`Hurtbox` Object Channel 與 Profile，只互相 Overlap，不影響推擠、場地牆與攝影機。
- 新增 `Damage` Anim Notify State；三份 `AM_Attack_01`～`03` 各放一段標示 Active 階段。Notify 不帶部位或傷害值：用哪個 Hitbox、能打哪些 Hurtbox 來自 Command 資料，扣血量在命中當下查 Damage 表，Reimport 後下一次命中即用新值。
- 新增連續命中判定：依正式 Montage 的動畫姿勢，在 Damage Active 時間內以不超過 1／120 秒的時間間隔重建 Hitbox 球心軌跡，檢查是否接觸對手 Hurtbox 的膠囊形狀。長幀跨越 Active 區間時仍檢查中間軌跡，彎曲揮擊也依實際路徑判定。
- 命中判定會在雙方角色與 Mesh 更新後，依同一遊戲時間評估對手位移、旋轉與支援的 Montage 姿勢；正常結束或取消時仍處理已播放的 Active 區間。跳段、傳送或對手／Mesh 失效時不使用無效的跨幀軌跡。
- 命中流程：只有攻擊者的唯一對手、清單內的 Hurtbox 才算命中；同一次揮擊對同一角色最多扣一次血，清單外接觸不消耗命中；攻擊結束或中斷時關閉 Hitbox 並清空命中集合。任何角色的 Hitbox 不會碰到自己的 Hurtbox；機制對玩家與 CPU 對稱，本週示範 1P 打 CPU。
- Editor 內對登記表按 Reimport 後立即整表驗證（含 Command→Damage 跨表檢查），失敗當場彈出「資料驗證失敗 — Reimport」對話框並列 Log，不必等 PIE；PIE 中的失效重建與停止流程不變。
- Combat Debug Draw 擴充：常駐描邊雙方 Hurtbox、Active 階段描邊 Hitbox、顯示本幀檢查的命中軌跡與雙方生命值；命中後 0.5 秒內標紅接觸的 Hurtbox，並以 `HIT <部位>` 標出名稱。非 Shipping 可用 `tnda.Debug.ContinuousHitStats 1` 查看姿勢取樣、判定段數與耗時；命中 Log 記錄 `montage_time` 與 `compensated`。
- 對戰開場自動啟用本機 GameViewport 的 FPS 統計顯示；已開啟時維持原狀，沒有 GameViewport 時略過。
- 玩家與 CPU 在一般地面原地轉向時，使用既有步行動畫呈現腳步；只補動畫速度，不改角色位置、碰撞或移動輸入，`Turning Animation Speed` 可在動畫 Blueprint 調整。
- 新增非 Shipping 的 `tnda.Debug.CpuAlwaysDef 1|on|0|off`；開啟時僅 1P 對目前配對 CPU 的有效命中會改為防禦，CPU 不扣血並播放 `AM_Def`。開關只影響後續命中，World 結束時清除，不會改寫 Blueprint、Class Defaults 或日後 AI 設定。
- 有效命中會依結果播放反應：防禦播放 `AM_Def`，實際扣血大於 0 時由受擊者播放 `AM_Hitted`；HP 已為 0、傷害為 0 或反應無法播放時，既有命中／扣血結果不回滾。反應會中止角色自己的攻擊與 Active Hitbox，並在完整淡出前鎖住主動移動、面向與新攻擊；連續命中可重新播放反應，同幀互擊仍各自結算。

### 已知限制

- 沒有擊退、KO、回合、連段、CommandBuffer 或 CPU 自主選招；防禦僅為非 Shipping 的除錯狀態，生命值歸零後只記一次 Log，後續命中仍走完流程但扣 0 且不播放受擊。
- Hitbox 由資料指定，不檢查是否與動畫實際揮出的肢體一致；明確揮空或資料配置不符時不會命中。
- 連續判定支援目前單一 DefaultSlot、單一完整非循環動畫片段與原地攻擊；非攻擊對手的長幀 Hurtbox 以幀首尾姿態內插，有限取樣不保證任意動畫曲線都不漏判。引擎未推進的時間不會補算。
- 單次更新最多處理 256 段；超過時記一次 Warning，停止該次攻擊後續新增命中，下一招可重新判定。
- 每份 Montage 本週只放一段 Damage Notify State。

## `week-06`

### 新增

- 新增 `CommandTable.csv`、`DT_Command` 與 GameInstance DataTable Subsystem。Project Settings 以 `TableId → DataTable` 明確登記資料表；初始化預載、整表整理與快取，Reimport 或 DataTable 修改後會在下一次讀取重新建立快取。
- 基本攻擊改為資料驅動選招：CSV 以 `ID`、`Title`、`Keys`、`Montage`、`PlayRate`、`Priority` 描述招式。符合多筆時依 Priority 由大到小、同值組合鍵優先、最後數值 ID 由小到大選擇。
- 加入 I／搖桿 Y 的第二攻擊輸入，與既有 U／搖桿 X 分別送出 X／Y 語意；攻擊鍵按下當下取 4／6／8／2 方向，不保存輸入歷史。正式資料提供 X、6,X 與 Y 三招。
- 新增 `AM_Attack_02` 與 `AM_Attack_03`，讓 CSV 能選擇三份單次 DefaultSlot Montage；角色保存當次選中資料副本，因此有效 Reimport 不會改寫正在播放的招式，下一招才採用更新。
- Editor 會檢查 CSV、Keys、數值、Montage、Slot、Skeleton 與片段設定；錯誤會完整記錄並安全停止 PIE。`DT_Command` 與攻擊動畫已納入 cook，打包版從已匯入資料表讀取，不依賴原始 CSV。
- Command 新增原生 `CameraShot` enum 欄位；正式 Y 招指定 `UpperBodyCloseUp`，在完整 Montage 期間平滑切到雙人上半身特寫，結束後回到雙方當下的正常構圖。純 C++ `FFightingCameraDirector` 以私有 adapter 管理效果、雙方仲裁與直接 crossfade；CameraActor 只收集世界狀態並套用 Pose，仍保留 SpringArm 近牆碰撞安全。

### 已知限制

- 本週只支援 X／Y 或一個方向加一個攻擊鍵，例如 6,X；不支援輸入歷史、時間窗口、多方向組合或 X,Y 組合。
- 尚未實作 Hitbox、Hurtbox、傷害、連段、指令緩衝與 CPU 自主選招 AI。
- 修改 CSV 後必須對 `DT_Command` 執行 Reimport；Project Settings 的表格登記變更則在下一個 GameInstance／重新啟動 PIE 才會生效。
- 正式 registry 目前只有 `None` 與 `UpperBodyCloseUp`；additive forwarding contract 已建立，但尚未加入 Shake adapter 或 AnimNotify。

## `week-05`

### 新增

- 加入基本攻擊語意 `X`，名稱沿用搖桿 X 按鈕：玩家在 `stage1` 按鍵盤 U 或搖桿 X 會播放一次 `AM_Attack_01`；長按不連發，攻擊鎖定期間再次按下不會排隊或重啟。
- 建立玩家與 CPU 共用的攻擊生命週期，包含合法開始檢查、播放實例身分追蹤、完整 Blend Out 後才解鎖、取消、中斷、播放者重建與 World 結束清理。
- 攻擊期間停用主動移動、自動面向與自訂推擠，但保留當下 4／6 方向判定、重力、Pawn／場地碰撞與攝影機最大距離修正；Montage 的 Root Motion 僅對當次播放實例停用，角色維持原地攻擊。
- 新增 Boolean `IA_Attack1`，在 `IMC_Combat` 將鍵盤 U 與搖桿 X（`Gamepad_FaceButton_Left`）綁到同一個攻擊動作，並新增單次、非循環的 `AM_Attack_01`；玩家與 CPU Blueprint 共用此 Montage。CPU 可透過共用入口出招，但不新增自主選招 AI。
- 在既有 `IMC_Combat` 加入搖桿十字方向鍵的四向 `IA_Move` mapping，沿用鍵盤四方向的軸向設定，並保留 WASD、鍵盤方向鍵與左類比搖桿操作。

### 已知限制

- Week 05 只涵蓋單次基本攻擊與操作鎖定；尚未實作 Hitbox、Hurtbox、傷害、連段、指令緩衝、多招式選擇或自主攻擊 AI。
- Montage 目前必須維持單一非循環 Section、Auto Blend Out 與 `DefaultGroup.DefaultSlot`；任意 Skeleton 或 Slot 配置的通用相容性驗證留待後續週次。

## `week-04`

### 新增

- 在 `stage1` 的綠色 `SM_Cylinder` 外緣加入 24 段可見 WorldStatic 短牆，明確標示半徑 `900 cm` 的合法戰鬥區域。
- 1P 與 CPU 的主動移動、推擠及目前的跳躍都會被場地邊界阻擋；碰牆後可立即往內移動，切線與斜向輸入仍可沿牆滑動。
- Pawn Overlap 測試模式只影響角色彼此，場地牆持續阻擋雙方。

### 已知限制

- Week 04 只提供不可穿越的可見場地邊界；尚未實作 Ring Out、KO、回合結束、場外出生修正或自動回場。

## `week-03`

### 新增

- 加入地面角色推擠與對頂。角色可推動待機對手、在正面相向時對頂、沿斜向繞行，也支援同向追上、牆邊受阻與推落場地邊緣。
- 加入 CPU 測試移動模式，預設關閉；啟用後可選擇相對 1P 靠近或遠離的慢速、快速模式，方便重現推擠與對頂情境。
- 建立玩家與 CPU 共用的 `AFightingCharacter` 基底，由 GameMode 設定唯一的雙向對手配對，並讓角色移動、攝影機與戰鬥資料共用同一組角色。
- 加入 `Neutral`、`Backward4`、`Forward6` 相對方向判定。方向在輸入事件產生時保存，換邊不會回頭改寫已記錄的語意。
- 加入地面待機與一般移動期間的自動面向。角色換邊後會平順轉向對手，接近重疊時沿用最後有效方向，避免方向與旋轉反覆跳動。
- 加入非 Shipping 的 `tnda.Debug.FighterOverlap on|1|off|0` 與 `tnda.Debug.ShowCombatDebug on|1|off|0` 指令；前者供 PIE 動態換邊，後者切換 Combat Debug Draw，方便查證方向與面向。

### 已知限制

- 專案目前沒有可播放的 Root Motion Montage，因此 Root Motion 期間暫停自動面向的執行期案例尚未覆蓋。
- 現有內容沒有可重現的非 Montage、非 Root Motion 攻擊、受擊或挑釁生命週期，這些特殊動作期間的推擠暫停情境尚未完整覆蓋。

## `week-02`

### 新增

- Play 後直接進入 `stage1`，由 PlayerController 控制 1P，CPU 則由場上的 Spawner 生成並停留在出生位置。
- 加入以格鬥攝影機為基準的 W／A／S／D 移動，以及待機、移動和受阻時對應的 locomotion 動畫。
- 加入 1P 與 CPU 的雙人共同構圖攝影機。攝影機會追蹤雙方中點、維持水平站位與 16:9 可見區域，並依角色距離平順拉近或拉遠。
- 加入穩定的攝影機換邊與近距離處理，避免角色交換左右位置或接近重疊時，鏡頭突然翻轉或跳向另一側。
- 加入雙方最大距離限制，讓兩名角色維持在共同構圖內。

