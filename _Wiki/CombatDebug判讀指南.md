# Combat Debug 判讀指南

本頁逐欄說明 Combat Debug（右 `Ctrl` + `F12`）畫面上的每一項資訊，以及常見問題該看哪幾欄。攝影機與操控方向的幾何屬於另一個開關 Camera Debug（右 `Ctrl` + `F11`），不在本頁範圍。

![Combat Debug 畫面：上方 Frame Bar、左側 1P 面板、右側 CPU 面板](images/CombatDebug.webp)

## 開關方式

| 方式 | 說明 |
| --- | --- |
| 右 `Ctrl` + `F12` | PIE 或遊戲視窗取得焦點時切換開關；暫停中也能切換。左 `Ctrl` 或單獨 `F12` 沒有作用。 |
| Console `tnda.Debug.ShowCombatDebug on` / `off` | 效果相同，也接受 `1` / `0`。 |
| 玩家 Class Defaults `Fighting Debug > Show Combat Debug` | 設定預設開關，預設為關閉。 |

只在非 Shipping 組態有效。Debug 只讀取 Gameplay 狀態，開關不會改變任何判定。

Visual Studio 附加到 Editor 時，Windows 會把 `F12` 當成中斷鍵，按下會觸發中斷而不是切換面板；這時改用 Console 指令。

## 畫面配置

| 位置 | 內容 |
| --- | --- |
| 上方置中 | [Frame Bar](#frame-bar)：1P 與 CPU 的逐幀時間軸，右側是幀優勢數字 |
| 左側 | [1P 面板](#1p-面板) |
| 左側面板正上方 | [Time 方塊](#time-方塊)：時間倍率與暫停狀態 |
| 右側 | [CPU 面板](#cpu-面板) |
| 角色身上 | [判定標記](#判定標記)：Hurtbox、Hitbox、命中部位 |
| 受擊方頭頂 | [命中分類標籤](#命中分類標籤)：約 1 秒 |

## 顏色規則

兩個面板的值都依語意上色，掃一眼就能看出狀態：

| 顏色 | 代表 | 例如 |
| --- | --- | --- |
| 灰色 | 欄位名 | `State`、`Stun`、`Preorder` |
| 白色 | 一般數值 | `0.000 s`、`100/100`、`Neutral` |
| 綠色 | 開啟、可用、成立 | `OPEN`、`yes`、`on`、`Ready`、`Startup` |
| 暗灰 | 關閉、沒有、閒置 | `closed`、`no`、`off`、`None`、`Idle` |
| 黃色 | 有東西在阻擋，或處於後搖 | `Reason` 不是 `Ready`／`None` 時、`Link`、`Recovery`、`PAUSED` |
| 紅色 | 出招中或擊倒 | `Attacking`、`Active`、`Knocked Out` |
| 紫色 | 硬直 | `Hitstun`（深）、`Blockstun`（淺） |
| 青色 | 防禦中 | `Defending` |

戰鬥狀態與攻擊階段的顏色和 Frame Bar 的格子同色系，面板上的字和上方的格子可以直接對照。

面板高度只由欄位數決定；值欄寬度只增不減，數值變短時面板不縮回，所以面板不會每幀跳動。

## 共用欄位

1P 與 CPU 面板的前三段欄位相同。

### 角色標題（1P／CPU）

| 欄位 | 意義 | 怎麼看 |
| --- | --- | --- |
| `State` | 戰鬥狀態，是角色行為的唯一真相來源 | `Neutral` 待機、`Attacking` 出招、`Defending` 防禦、`Hitstun` 受擊硬直、`Blockstun` 防禦硬直、`Knocked Out` 擊倒、`Victory` 勝利。後兩者是終態，之後不再接受輸入。 |
| `Stun` | 硬直剩餘遊戲秒數 | 只在 `Hitstun`／`Blockstun` 大於 0。乘以 60 就是剩餘設計幀，例如 `0.100 s` 是 6 幀。 |
| `HP` | 目前生命值／最大生命值 | 防禦成功時不會減少。 |

### Attack：目前招式

| 欄位 | 意義 | 怎麼看 |
| --- | --- | --- |
| `Phase` | 攻擊階段 | `Idle` 沒出招；`Startup` 發生前（綠）；`Active` Hitbox 開啟（紅）；`Link` 後搖前段，可接招（黃）；`Recovery` 後搖後段，不能再接（黃）。 |
| `ID` | 招式 ID 與觸發的指令 | 例如 `3 Y` 是招式 3、由 Y 鍵觸發；沒出招時為 `0 None`。 |
| `Frame` | 目前在 Montage 時間軸的位置，單位設計幀（1/60 秒） | 從 0 起算，與 [Notify 對齊設計幀](Notify對齊設計幀.md) 的幀表同一把尺，可直接對照 Preorder／Damage／Enable／Disable。 |

### Link：接招輸入

一招的時間軸依序是 Preorder → Damage（Active）→ Enable → Disable。

| 欄位 | 意義 | 怎麼看 |
| --- | --- | --- |
| `Crossed` | 越頂是否已越過對手 | 只有帶離地段的招式（越頂）顯示 `yes`／`no`，其他招式為 `n/a`。越頂要 `yes` 才會開預約窗口；落地後若被推回原側會再變回 `no`、預約清空。 |
| `Preorder` | 預約窗口 | `OPEN` 表示已過 Preorder 標記、還沒到 Disable，這時按下一招會先存進 Buffer；越頂另要求 `Crossed yes`。 |
| `Window` | 接招窗口 | `OPEN` 表示在 Enable～Disable 之間，Buffer 裡的指令會立刻接上；也可以直接按鍵接招。 |
| `Buffer` | 已預約的指令 | 格式為「方向,指令 剩餘秒數」，例如 `6,Y 0.350 s`。預約期限 0.5 遊戲秒；沒有預約時顯示 `None 0.000 s`。被打中、Disable 到達或過期都會清空。 |

判讀重點：`Preorder OPEN` 但 `Window closed` 時，按鍵只會預約、不會立刻出招；等到 `Window` 變 `OPEN` 才真正接上。

## 1P 面板

### Input：即時方向

| 欄位 | 意義 | 怎麼看 |
| --- | --- | --- |
| `Relative` | 目前方向鍵相對對手的語意 | `Backward 4` 後退、`Forward 6` 前進、`Neutral` 沒按或按上下。換邊後同一顆鍵的語意會對調。 |
| `Desired Yaw` | 角色要轉向的目標 Yaw（世界角度） | 平滑轉身時，實際朝向會慢慢追上這個值。 |

### Guard：後退防禦

玩家的防禦是「命中當下按著相對後退」，這一段說明現在按下去會不會成立。

| 欄位 | 意義 | 怎麼看 |
| --- | --- | --- |
| `Live` | 本幀即時讀到的相對方向 | 與 `Relative` 同源；要擋就要看到 `Backward 4`。 |
| `Eligible` | 現在被打會不會防禦成功 | `yes` 成立、`no` 不成立。 |
| `Reason` | 不成立的原因 | 見下表。 |
| `DefIntent` | 目前的防禦意圖來源 | `PlayerBackward` 表示此刻被打會擋下；`None` 表示會吃傷害。 |
| `Last` | 最近一次被命中的結果 | `Guard/Player Backward` 擋下、`Hit` 吃到傷害、`None` 還沒被打過。 |

`Reason` 的值，依判斷順序：

| 值 | 意義 | 怎麼處理 |
| --- | --- | --- |
| `Ready` | 條件都成立（綠） | — |
| `NoControl` | 角色沒有 PlayerController | 通常是 PIE 初始化或切換控制中。 |
| `Airborne` | 角色在空中 | 落地後才能防禦。 |
| `Attacking` | 自己正在出招 | 出招中不能防禦，要等收招。 |
| `Hitstun` | 正在受擊硬直 | 挨打中不能防禦；`Blockstun` 則可以連續格擋。 |
| `KnockedOut`／`Victory` | 已進入終態 | 對局已分出勝負。 |
| `Direction` | 方向不是相對後退 | 改按遠離對手的方向鍵；換邊後記得換鍵。 |
| `InputUnavailable` | 讀不到移動輸入 | 檢查 `MoveAction` 設定。 |

## CPU 面板

### AI：行動決策

| 欄位 | 意義 | 怎麼看 |
| --- | --- | --- |
| `Stage` | StateTree 目前在做什麼 | 見下表。 |
| `Intent` | CPUAI 啟用意圖 | `on`／`off`，由 `tnda.Debug.CPUAI on|off` 切換。這是「是否啟用 AI」，不是防禦意圖。 |
| `Distance` | 雙方角色中心的水平距離（cm） | 不代表 Hitbox 射程；沒有對手時為 `-1`。 |
| `Near` | 近戰判定 | 距離 ≤ 100 cm 變 `yes`，> 120 cm 才變回 `no`；兩者之間保持上一個結果，避免在邊界來回切換。 |
| `ID` | 最近一次準備送出的招式 ID | `None` 表示那次決策沒有候選招式。 |
| `Wait` | 等待剩餘遊戲秒數 | 攻擊組或防禦結束後等 0.8 秒才重新決策；暫停時不扣。 |
| `Reason` | 阻擋 AI 的原因 | 見下表；`None` 表示沒有阻擋。 |

`Stage` 的值：

| 值 | 意義 |
| --- | --- |
| `Approach` | 距離太遠，正在走向對手 |
| `Near` | 已在近戰距離，準備選招 |
| `Attack` | 已送出起手並沿 Link 接招中 |
| `NoAttack` | 這次沒有可用的招或起手被拒絕，接著進入等待 |
| `Waiting` | 決策等待中，看 `Wait` 秒數 |
| `DefensePrepare` | 已抽中防禦，正在等反應時間 |
| `Defense` | 防禦中 |
| `Locked` | 共同資格不允許行動（出招、硬直、空中或終態） |
| `NotReady`／`ManualOff`／`TestMovement`／`InvalidParameters` | AI 沒有取得控制，原因同 `Reason` |

`Reason` 的值：

| 值 | 意義 |
| --- | --- |
| `None` | 沒有阻擋（暗灰） |
| `ManualOff` | 手動 `tnda.Debug.CPUAI off` |
| `TestMovement` | CPU 的 `Test Movement Mode` 開啟中，測試移動暫時接管 |
| `NotReady` | 開場未就緒、配對或控制失效 |
| `CannotAct` | CPU 正在出招、硬直、空中或已擊倒 |
| `InvalidParameters` | `ST_FightingCpu` 根參數不合法，整棵 AI 停止 |

### Defense：防禦決策

CPU 對 1P 的每一個新攻擊序列只抽一次防禦，機率 `DefenseChance`（預設 0.5）。

| 欄位 | 意義 | 怎麼看 |
| --- | --- | --- |
| `Phase` | 防禦週期階段 | `None` 沒有進行中的週期；`Preparing` 抽中、等反應時間（此時被打仍會受傷）；`Defending` 可以擋；`Finishing` 序列已結束，等反應動作收尾；`WaitPending` 收尾完成，準備進入等待。 |
| `Observed` | 最近一個「看過」的 1P 攻擊序列編號 | 每個序列只看一次；數字增加代表 1P 出了新的一組攻擊。 |
| `Sequence` | 目前追蹤中的序列編號 | `0` 表示沒有進行中的防禦週期。 |
| `Roll` | 最近一次抽到的亂數 [0, 1) | 小於 `DefenseChance` 就防禦；沒抽過為 `none`。 |
| `Ready` | 反應時間剩餘遊戲秒數 | `Preparing` 期間倒數，預設反應時間 0.05 秒。 |
| `Override` | 防禦覆寫 | `auto` 交給 AI 抽選；`on` 強制防禦；`off` 永不防禦。由 `tnda.Debug.CPUDefense on|off|auto` 切換。 |
| `DefIntent` | 此刻被打的防禦來源 | `CpuAI` AI 防禦中、`CpuForced` 覆寫 `on`、`None` 會吃傷害。 |

## Time 方塊

| 內容 | 意義 |
| --- | --- |
| `Time x1.0` | 目前時間倍率。小鍵盤 `+`／`-` 在 ×0.125～×4 六檔間切換。 |
| `PAUSED`（黃） | 已暫停，按 `Space` 切換。 |
| `Step N` | 本次暫停以來用小鍵盤 `.` 逐格前進的次數；恢復執行後歸零。 |

## Frame Bar

畫面上方兩條時間軸，上面是 1P、下面是 CPU，從同一個 X 起點開始，逐格對照就能看出誰先恢復。每格是一個設計幀（1/60 遊戲秒）。

| 格子顏色 | 意義 |
| --- | --- |
| 綠色 | Startup（只有 Hurtbox） |
| 紅色 | Active（Hitbox 開啟） |
| 黃色 | Link 與 Recovery（後搖） |
| 黃色上緣加白線 | 接招窗口（Enable～Disable） |
| 深紫 | Hitstun |
| 淺紫 | Blockstun |
| 半透明灰 | 可行動（待機或防禦） |

- **序列**：任一方離開可行動狀態時開始新的一段，並清掉上一段；雙方都回到可行動後停止記錄。結果會保留到下一次攻防，方便講解。
- **幀優勢數字**：每條右側顯示自己視角的幀優勢，藍色 `+N` 有利、紅色 `-N` 不利、白色 `0` 平手。連段途中不顯示，定案後才出現。
- **長度**：總寬固定，格數少時每格較寬，多時自動縮窄；太窄時變成連續色帶。
- **發生幀**：「第 N 幀出判定」的招式會畫成 N−1 格綠色。
- 關閉 Combat Debug 時仍在記錄，打開當下就能看到最近一段攻防。

## 判定標記

| 標記 | 意義 |
| --- | --- |
| 青綠色膠囊 | 雙方常駐的 4 個 Hurtbox（受擊區） |
| 橙色球 | Active 階段開啟中的 Hitbox（攻擊判定） |
| 紅色粗膠囊加 `HIT <部位>` 紅字 | 剛被命中的 Hurtbox 與部位名稱，維持 0.5 秒 |
| 橙色短線 | 1P 本幀實際檢查的連續命中軌跡 |
| 洋紅色短線 | CPU 本幀實際檢查的連續命中軌跡 |

## 命中分類標籤

命中「正在出招的角色」時，受擊方頭頂顯示約 1 秒：

| 標籤 | 條件 |
| --- | --- |
| `破招 COUNTER HIT`（橘） | 在對方 Startup／Active 時打中 |
| `截擊 INTERRUPT`（青） | 在對方 Startup／Active 時打中，而且自己剛擋下或承受對方攻擊後恢復 |
| `確反 PUNISH COUNTER`（紅） | 在對方 Link／Recovery（收招空檔）時打中 |

受擊方不在出招中時不分類，所以連段只有第一擊會出現標籤。分類只影響標籤與 Log，不改變傷害或硬直。

## 常見用法

### 量一招的幀數

1. 按 `Space` 暫停，出招後用小鍵盤 `.` 逐格前進。
2. 看 1P 面板 `Attack > Phase` 由 `Startup` 變 `Active` 的那一格，`Frame` 就是 Damage 起點。
3. 同樣找 `Active` → `Link`、`Window` 變 `OPEN` 與變回 `closed` 的格數，對照 [Notify 對齊設計幀](Notify對齊設計幀.md) 的幀表。
4. 也可以直接數 Frame Bar 的綠、紅、黃格數。

### 看被防禦後誰有利

1. 輸入 `tnda.Debug.FrameScenario A`（或 `B`、`C`）重現固定情境，或手動讓 CPU `tnda.Debug.CPUDefense on` 後出招。
2. 看 Frame Bar 右側的數字：1P 為 `-2` 表示被擋後 1P 晚 2 幀恢復，CPU 可以先動。
3. 對照兩條 Bar 最後一格黃色與淺紫色的結束位置，差距就是幀優勢。

### 按了卻接不上下一招

依序看 1P 面板的 `Link` 段：

- `Buffer` 一直是 `None`：按鍵時 `Preorder` 還沒 `OPEN`，或已過 Disable，輸入被拒絕；越頂時另看 `Crossed` 是否為 `yes`，以及越過後是否換按了新的前進鍵（原本的前進鍵已變成 4）。
- `Buffer` 有值但倒數到 0 才消失：預約過期，`Window` 在 0.5 秒內沒有開啟。
- `Buffer` 突然清空、`State` 變成 `Hitstun`：預約被打斷清除。

### 按後退卻沒擋住

看 1P 面板的 `Guard` 段：`Eligible` 必須是 `yes`、`DefIntent` 必須是 `PlayerBackward`。不是的話看 `Reason`，最常見的是 `Direction`（換邊後按錯鍵）和 `Attacking`（自己還在出招）。事後看 `Last` 可以確認上一擊是 `Guard/...` 還是 `Hit`。

### CPU 不動、不出招或不防禦

看 CPU 面板：

- `AI > Reason` 不是 `None`：先處理 Reason，例如 `ManualOff` 就輸入 `tnda.Debug.CPUAI on`。
- `Stage` 是 `Waiting`：正在等 `Wait` 倒數，屬於正常節奏。
- `Stage` 是 `Approach` 卻一直不靠近：看 `Distance` 是否被牆或推擠卡住。
- 不防禦：看 `Defense > Override` 是否為 `off`；`auto` 時看 `Roll` 是否大於等於 0.5（沒抽中），或 `Observed` 有沒有增加（沒看到新序列）。

## 相關文件

- [Notify 對齊設計幀](Notify對齊設計幀.md)：幀表與 Montage 標記位置
- [玩家模組](../Source/TndaFighter/Fighting/Docs/Player.md#combat-debug-draw)：Combat Debug、Frame Bar 與除錯熱鍵的實作規格
- [CPU 對手模組](../Source/TndaFighter/Fighting/Docs/Cpu.md#教學操作與-debug)：AI 參數與防禦決策
- [戰鬥判定](../Source/TndaFighter/Fighting/Docs/Combat.md)：四階段、幀優勢與 `tnda.Debug.FrameScenario`
