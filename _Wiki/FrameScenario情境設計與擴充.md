# FrameScenario：一鍵情境的設計與擴充

`tnda.Debug.FrameScenario A|B|C|D|E|F|G1|G2|off` 是非 Shipping 的課堂展示工具。它安排站位、送招時機和對手行為，讓正式戰鬥系統產生結果；它不指定命中、硬直、幀優勢或「真連段成功」。本頁說明目前的實作邊界，以及日後新增情境時要維持的契約。課堂操作和各幕要證明的事，另見 [Week 12 課堂指南](../.scratch/week-12-relative-direction-branch/verification-brief.md)。

## 先回答：劇本要寫在哪裡？

目前**沒有**「一個情境一個 JSON／DataAsset／Blueprint」的劇本格式。劇本直接寫在 [`FightingFrameScenario.cpp`](../Source/TndaFighter/Fighting/FightingFrameScenario.cpp)：`ResolvePlan` 決定這一幕的設定，`HandleEndFrame` 管共用的等待、站位與起手，`HandleBranchFrame`（D～F）、`HandleCrossOverFrame`（G1／G2，越頂接 6X）或後段交換流程（A～C）決定每一拍的觸發條件、動作和觀察。新增代號不等於新增劇本；只有把每一拍及其失敗出口寫完，才會真的演出新情境。

寫 C++ 前，先填這張劇本卡。**一拍是一個「當條件成立 → 做一次動作 → 檢查回傳／觀察」**，不要寫成「等 N 秒後強迫播放某招」。Montage 的窗口可能因資料或播放速度變動，應讀 `IsCommandPreorderOpen()`、`IsCommandLinkOpen()` 與實際 ID。

```text
代號／一句話目的：
這幕不證明什麼：
演員與前置條件：Player 0、CPU、是否允許終態？場地安全條件？
布置：站距、面向、CPU AI／防禦、固定幀率、是否重置 HP。
拍 1：當〔角色狀態／招式 ID／窗口〕成立，呼叫〔公開介面與參數〕；要求回傳〔Started／Buffered〕；失敗時〔警告與停止方式〕。
拍 2：當〔...〕成立，做〔...〕；確認〔...〕；失敗時〔...〕。
拍 3：當〔...〕成立，做〔...〕；確認〔...〕；失敗時〔...〕。
收幕條件：何時算演完？讀哪些實際 ID、Montage、接觸、硬直或幀優勢？
畫面與 Log：觀眾應看到哪一項可核對資料？哪些只是預約／已送招，不能算結果？
復原：重播要清哪些本輪旗標？途中 off、完成後 off、PIE 結束各還原什麼？
驗收：成功案例、拒絕／逾時、回歸案例，以及預期的失敗或揮空結果。
```

### 填好的範例：E「預約 6X，接出真正命中的第三段」

E 的目的不是「播放踢擊動畫」，而是讓觀眾看到：第二段預約 `X + [6]`，窗口打開後選到 ID 2，三段實際命中且第二、三擊間沒有離開 Hitstun。它**不**驗證實體 U／方向鍵映射，也不驗證 CPU 自主選招。

| 拍 | 觸發條件（每個 `OnEndFrame` 檢查） | 只做一次的動作 | 必須觀察到；否則怎麼辦 |
| --- | --- | --- | --- |
| 布置 | 角色配對、非終態，85 cm 安全站位；雙方可行動且沒有 Montage | 停 CPU AI、防禦設 off、固定 60 Hz、取消舊攻擊並補 HP；放到 85 cm，連續待機 0.3 遊戲秒 | 入口不合法先拒絕；等待雙方恢復後若已無安全站位，放置前 `Stop("unsafe")`。 |
| 起手 | `Settle` 完成 | `P.SubmitCommand("X", {})` | 必須回 `Started`；否則 Warning 並立即 `Stop("failed")`，停止送招及還原設定。 |
| 第一段接第二段 | 實際 ID 1、Link 窗口已開，且本輪尚未送第二段 | 先標記已送，再呼叫 `P.SubmitCommand("X", {})` | 必須回 `Started`；否則立即 `Stop("failed")`。實際下一招應讀到 ID 4，不能直接把 ID 4 填進結果。 |
| 預約第三段 | 實際 ID 4、Preorder 已開、Link 尚未開，且本輪尚未送第三段 | `P.SubmitCommand("X", {6})`，再讀 `GetCommandBufferStatus` | 非 `Buffered` 會 Warning 並立即 `Stop("failed")`；Buffer 回讀若不是 `attack=X`、方向含 6 且剩餘時間大於 0，Log 會顯示 `snapshot_direction=invalid`，不得宣稱快照成功。 |
| 窗口消耗 | ID 4 的 Enable 到來 | **劇本不再送一次 X**；正式 Command Link 消耗舊預約 | 實際攻擊應變成 ID 2／`AM_Attack_03`。若仍是 ID 5 或沒出招，這幕失敗，不能用「已預約 6」宣稱成功。 |
| 收幕 | 攻擊結束、雙方可行動且沒有 Montage | 讀實際 ID／Montage、三次接觸與第二至第三擊的 Hitstun；印 `done` 並保留結果畫面 | 只有 ID `1,4,2`、三次依序接觸且 Hitstun 未中斷，才記 `true_combo=1`。沒有接觸就如實記 0。 |
| 謝幕／復原 | 演出完成，或中途想停止 | 完成時自動 `Stop("done")`；中途執行 `tnda.Debug.FrameScenario off`，PIE 結束也會自動清理 | 還原原本的 AI、防禦、Combat Debug 與固定幀率；完成結果可留在畫面，途中提示須清掉。已發生的站位、HP 變動不回溯。 |

這張表在程式裡不是六個計時器。共用的「布置／起手」由 `Execute`、`BeginExecution`、`HandleEndFrame` 處理；「第一段接第二段／預約第三段」在 `HandleBranchFrame` 以 ID、窗口和 `bFirstBranchSent`／`bThirdBranchSent` 當門閂。`bThirdBranchSent` 在提交時就設為 true，避免下一個 EndFrame 重送；提交被拒絕就呼叫 `Stop("failed")`，解除回呼、進入 `Done` 並還原設定。`ResetProgress` 會在重播時清掉這些門閂。相關原始碼是 `HandleBranchFrame` 的 ID 1、ID 4 和完成分支，以及 `ResetProgress`。

| 劇本卡上寫的東西 | 實際修改位置 |
| --- | --- |
| 代號、起手、選用哪條流程 | `FFrameScenarioPlan`、`ResolvePlan`；Console 說明與錯誤 Usage 也要加入代號。 |
| 演員、終態與站位前置條件 | `Execute` 的入口檢查；特殊站位先經 `CanPlaceBranch`，不能改完設定才發現放不下。 |
| 開場等待、放置與起手 | `HandleEndFrame` 的 `WaitIdle`／`Settle`；若共用規則足夠，無須另寫一次。 |
| 每一拍的「當…就…」 | `HandleBranchFrame` 或 A～C 的交換流程；用狀態、招式 ID、窗口與一次性旗標作條件。 |
| 實際結果與完成條件 | `RecordBranchContact`、`HandleBranchFrame` 的收幕區；讀角色狀態後才寫 Log／畫面。 |
| 重播、停止和 PIE 結束 | `ResetProgress`、`Stop`、`HandleWorldCleanup`；檢查新旗標與暫時畫面會清掉。 |

下面是 E 的第三拍縮寫，放在 `HandleBranchFrame` 的語境中閱讀；錯誤 Log 和 Buffer 讀回請看原始碼，不要把縮寫當成完整可貼上的函式：

```cpp
if (Id == 4 && !bThirdBranchSent &&
    P.IsCommandPreorderOpen() && !P.IsCommandLinkOpen())
{
    bThirdBranchSent = true;
    if (P.SubmitCommand(TEXT("X"), TArray<int32>{ 6 }) != EFightingCommandResult::Buffered)
    {
        UE_LOG(LogTndaFighter, Warning, TEXT("FrameScenario E: 6X preorder failed"));
        Stop(TEXT("failed"));
        return;
    }
    // 接著讀 GetCommandBufferStatus，記錄真的保存了 X 和 [6]。
    return;
}
```

**寫下一幕時，照這個順序落到程式**：`ResolvePlan` 加代號與設定 → 確認 `Execute` 的前置檢查／站位是否適用 → 在對應 Handler 寫每一拍的「狀態＋窗口＋一次性門閂」與 `SubmitCommand` 回傳檢查 → 在結果區讀實際資料 → 把新門閂加到 `ResetProgress` → 檢查 `Stop`／`WorldCleanup` → 更新 Usage、Wiki、功能文件和 PIE 驗收。只加 `ResolvePlan` 的 `case`，或只在結果行預填預期 ID，都不算完成。

### 練習：如果要寫 H「窗口內直接送 6X」（G1／G2 已用於越頂接 6X，見 Combat 文件的情境表）

以下是**設計範例，現有指令沒有 H**。劇本卡可沿用 E 的 85 cm、起手與第二段；第三拍改成「實際 ID 4 且 Link 已開時，送 `X + [6]`，要求 `Started`」，收幕讀實際 ID 2 與接觸，真連段仍由實測決定。這一幕可與 E 對照預約和立即接招的差異。

不能只在 `ResolvePlan` 寫 `bForwardBranch=true`：目前這個旗標同時代表**方向 6**和**Preorder 預約**，這樣 H 會照 E 的時機送招。若真的實作 H，需把「第三段方向」和「提交時機」分開表示，再同步調整 `HandleBranchFrame` 的就緒條件、`SubmitCommand` 參數、預期回傳、Buffer 讀回及結果預期 ID。H 不需 F 的受控移位；新增前先寫一個獨立 PIE 案例，確認它確實在 Link 窗口回 `Started`，而不是誤走 E 的 `Buffered`。G1／G2 是另一種寫法的實例：它們不靠時間標記決定送招時機，而是每幀讀角色的 `HasCrossedOpponent()`，越過那一幀才送 6X（G1 到離地段中點仍未越過就送，用來示範被拒）。

## 設計定位

核心類別是 [`FFrameScenarioCommand`](../Source/TndaFighter/Fighting/FightingFrameScenario.cpp)，位於匿名命名空間，並由 `#if !UE_BUILD_SHIPPING` 包住。檔案尾端建立一個全域註冊物件；建構時註冊 Console 指令及 `OnWorldCleanup`，執行情境時才註冊 `OnEndFrame`。沒有情境 Actor、Blueprint 或另外一套選招規則。

| 責任 | 所在位置 | 原則 |
| --- | --- | --- |
| 解析 A～F、G1／G2、驗證場景、保存和還原設定 | `FFrameScenarioCommand::Execute`、`BeginExecution`、`Stop` | 等正式 Fight 才保存與暫改 AI、防禦、Combat Debug 與幀率；特殊站位先檢查安全範圍。 |
| 安排站位、等待、送招和讀取結果 | `HandleEndFrame`、`HandleBranchFrame`、`HandleCrossOverFrame` | 只在正式窗口呼叫角色公開入口，不直接寫戰鬥狀態。 |
| 接受攻擊、預約、消耗預約 | [`AFightingCharacter::SubmitCommand`／`ConsumeCommandBuffer`](../Source/TndaFighter/Fighting/FightingCharacter.cpp) | Buffer 存攻擊與輸入時的方向；消耗時再依當下 Link 查招。 |
| 從 DataTable 的合法 Link 選招 | [`UTndaCommandReader::SelectCommand`](../Source/TndaFighter/DataTable/TndaCommandReader.cpp) | 先限制 Link 集合，再依攻擊與方向匹配候選。 |
| 命中、硬直、幀優勢 | 正式 Fighting 流程 | 情境只讀已發生的結果，不用預設幀數冒充實測。 |

以 E／F 的第三段為例，資料從指令走到正式接招的路徑如下；D 在接招窗口直接送中立 X，不經第三段的預約階段。

```mermaid
sequenceDiagram
    actor Teacher as Console
    participant Scenario as FrameScenario
    participant Fighter as FightingCharacter
    participant Reader as CommandReader
    participant Engine as Engine Frame
    Teacher->>Scenario: Execute(E 或 F)
    Engine-->>Scenario: OnEndFrame
    Scenario->>Fighter: SubmitCommand(X, [6])
    Fighter->>Reader: 檢查目前 Link 有合法候選
    Reader-->>Fighter: 可預約
    Fighter-->>Scenario: Buffered
    Engine->>Fighter: 接招窗口 Enable
    Fighter->>Reader: 以保存的 X、[6] 和 Link 重選
    Reader-->>Fighter: ID 2
    Scenario->>Fighter: 讀實際招式、接觸、硬直
    Scenario-->>Teacher: done Log 與結果畫面
```

這條路徑可從 `HandleBranchFrame` 的提交與 Buffer 回讀、`AFightingCharacter::SubmitCommand` 的 `Buffered` 回傳、[`UFightingCommandLinkEnableNotify::Notify`](../Source/TndaFighter/Fighting/FightingCommandLinkNotify.cpp) 經 `DispatchLinkNotify` 到 `HandleCommandLinkNotify`／`ConsumeCommandBuffer`，以及 `UTndaCommandReader::TrySelectLinkedCommand` 接到 `SelectCommand` 逐段核對。`SubmitCommand` 在預約時會檢查目前存在合法候選，但不把候選 ID 存進 Buffer；消耗時使用保存的方向重新查當時有效的 Link。

## 一次情境如何推進

`FFrameScenarioPlan` 保存代號、起手攻擊和目前幾種後續行為。`ResolvePlan` 將 A～F、G1／G2 對應到計畫；A～C 走既有幀優勢攻防，D～F 走玩家第三段分支，G1／G2 走越頂接招。`EPhase` 有 `WaitFight`、`WaitIdle`、`Settle`、`Exchange`、`Done` 五個階段；`off` 是停止與還原入口，不是額外階段。

```mermaid
stateDiagram-v2
    [*] --> WaitFight: Execute；綁定當前回合
    WaitFight --> WaitIdle: 正式 Fight 且未暫停 / BeginExecution
    WaitIdle --> Settle: 雙方可行動且無 Montage；安全站位
    Settle --> Exchange: 待機滿 0.3 遊戲秒；起手 Started
    WaitFight --> Done: off、Reset、失效或 WorldCleanup / Stop
    WaitIdle --> Done: 逾時、不安全、取消或失效 / Stop
    Settle --> Done: 起手失敗、逾時、取消或失效 / Stop
    Exchange --> Done: 完成、失敗、逾時、取消或失效 / Stop
    Done --> WaitFight: 重播或切換；重新等待 Fight
    Done --> [*]: WorldCleanup；清除結果提示
```

1. **入口與等待 Fight**：`Execute` 要求遊戲 World、互相配對的 Player 0／CPU、CPU Controller 與正式 FightingGameMode。合法新請求先停止及還原舊情境，再綁定當前回合並進入 `WaitFight`；尚未進入 Fight 時不暫改設定。回合編號或配對失效會停止，等待不跨回合保留。
2. **保存與準備**：同一回合正式 Fight 且未暫停時，由 `BeginExecution` 保存當下 CPU AI、防禦覆寫、Combat Debug、`bUseFixedFrameRate` 與 `FixedFrameRate`。D～F、G1／G2 先用 `CanPlaceBranch` 檢查起手、F 換邊目的地及 G 越頂落點的安全範圍。執行時暫停 CPU AI、開啟固定 60 Hz、顯示 Combat Debug，取消雙方攻擊並補滿 HP。A～C 起手讓 CPU 防禦，D～F、G1／G2 關閉 CPU 防禦。
3. **等待與站位**：`HandleEndFrame` 等雙方可行動且沒有 Montage，特殊站位再次通過安全檢查後，以目前中點與雙方連線安排固定距離，等連續待機 0.3 **遊戲秒**才起手。A～E 用 85 cm；F 用 320 cm，故意讓前兩段揮空；G1 用 250 cm，G2 用 100 cm。
4. **攻防**：`Exchange` 期間每幀讀角色實際招式與窗口。D 在第二段 Link 窗口直接送中立 X；E／F 在 Preorder 已開、Link 尚未開時送 `[6] + X`，要求回傳 `Buffered` 並讀回 Buffer。F 在預約後保持 1P 原位，把 CPU 移到 1P 的另一側。A～C 依雙方可行動時刻送招，C 的 CPU 在每段合法 Link 窗口追加一次 X。G1／G2 起手 6Y，越過當幀送 6X；G1 到離地段中點仍未越過也會送一次，用來觀察正式拒絕。
5. **完成**：D～F 等雙方再次待機，才輸出實際 ID、Montage、接觸、硬直連續性與結果畫面；G1／G2 輸出 crossed、submit、selected、面向與接觸；A～C 輸出本輪幀優勢，若本輪未定案則寫 `none`。完成時立即 `Stop("done")`，解除送招回呼、進入 `Done` 並還原設定；D～F、G1／G2 的結果提示可保留。`done` 表示流程結束，是否達成展示目標仍須核對實際結果欄位。

`HandleEndFrame` 在引擎幀尾執行，此時本幀命中與硬直 Timer 已結算，適合觀察「剛恢復可行動」並送下一招。暫停時不推進；十 **遊戲秒**上限從 `BeginExecution` 起算，包含等待待機、站位穩定與演出，不包含 `WaitFight`。逾時會立即 `Stop("timeout")`，預期送招回傳不符會 `Stop("failed")`，兩者都停止送招並還原設定。

## 為何結果可信

`HandleBranchFrame` 分開記錄「我們送了什麼」與「遊戲真的發生什麼」：

- `BranchCommandIds`／`BranchMontages` 只在角色實際攻擊的 ID 改變時記錄，不拿計畫中的預期路徑填入結果。
- `RecordBranchContact` 透過角色的 `GetLastHitHurtbox` 讀最近一次正式命中的 Hurtbox 與遊戲時間，並以時間去重。Log 的 `contacts=ID@幀:Hurtbox` 是接觸紀錄，不是送招次數。
- D／E 的 `true_combo=1` 要同時滿足預期 `1→4→5` 或 `1→4→2`、三次依序接觸，以及第二次到第三次接觸前未離開 Hitstun。程式也保存第二擊造成的硬直到期時間；若到期與第三擊在同一 World Tick 先後發生，不會被第三擊的新 Hitstun 蓋掉。
- F 的目的只有舊方向快照：`snapshot_direction=6 controlled_swap=1 selected=2`。320 cm 下 `contacts` 為空、`true_combo=0` 是預期結果，不能把 F 當成真連段或自然越頂的證據。

目前 D／E 的實測結果及 F 的受控換邊紀錄見 [Week 12 完整驗證](../.scratch/week-12-relative-direction-branch/verification.md)。這個工具直接送攻擊和相對方向語意，因此不能代替玩家 Enhanced Input、CPU 自主抽選或正常換邊後新按鍵的驗收。

## 還原與生命週期

- **重播／切換**：合法新請求先 `Stop("replace")` 還原舊情境並清掉舊提示，再由 `ResetProgress` 清本輪旗標、接觸與硬直到期時間，進入 `WaitFight`。正式執行時重新保存當下教師設定，不沿用上一輪快照。
- **完成／`off`**：完成時自動 `Stop("done")`；中途 `off` 也走 `Stop`，解除 `OnEndFrame`、清除 Buffer，並還原保存的 CPU AI、防禦覆寫、Combat Debug 與固定幀率。D～F、G1／G2 已完成的結果畫面保留供講解；未完成提示會清除。`off` 不倒轉已發生的傷害、HP 重設或站位。Round 與 Frame 共用執行者，`FrameScenario off` 也可停止 Round，並還原其持有的移動控制與尚未定案的縮時。
- **PIE 結束**：`OnWorldCleanup` 走 `Stop("world-cleanup")` 還原設定並清除結果；角色與 World 以弱參照持有，清理時不延長它們的生命週期。
- **拒絕與異常**：入口參數、配對或 GameMode 不合法時先拒絕，不取代原情境。特殊站位不安全走 `Stop("unsafe")`；一般送招失敗、逾時、回合失效、正式執行後離開 Fight 或 Reset，也都透過 `Stop` 立即停止並還原持有的設定。尚在 `WaitFight` 時沒有設定快照，不做多餘還原。

固定幀率使用引擎的 `bUseFixedFrameRate`，因此 60 Hz 會等待真實時間；只設定 `FApp` 的 FixedTimeStep 會使課堂畫面快轉。這是展示行為的一部分，不要為了讓測試跑快就換成另一種時間來源。

## 新增情境時怎麼做

1. **先寫一句可驗證的主張**：例如「接招窗口內直接輸入」或「預約後換邊仍沿用舊方向」。明確列出受控條件、要觀察的正式資料，以及不打算證明的事。參照 [Week 12 課堂指南](../.scratch/week-12-relative-direction-branch/verification-brief.md)的 D／E／F 區分。
2. **選現有路徑**：幀優勢攻防可沿 A～C 的交換流程；玩家連段可沿 D～F 的 `HandleBranchFrame`。在 `ResolvePlan` 加代號與必要的計畫欄位，同步更新 Console 的 Usage。若新流程不符合現有旗標，先在對應 Handler 增加清楚的轉移條件，避免讓多個布林組合暗示沒有定義的情境。
3. **讓正式系統作判定**：以 `SubmitCommand` 提交攻擊與相對方向，依 `Started`／`Buffered`／`Rejected` 推進。預約要在 Preorder、立即接招要在 Link 窗口；不要直接指定 `CurrentAttack.Id`、寫 Buffer 內部欄位，或手動設定 Hitstun、命中與幀優勢。
4. **把站位當成前置條件**：新增移位或特殊距離時，在更動 AI／幀率前檢查起手與目的地；真正移位前再檢查一次。移位後停止 Movement，並在畫面和 Log 清楚標出受控測試，避免觀眾誤認為正式移動機制。
5. **完整處理結果與清理**：新增的每輪旗標放進 `ResetProgress`；結果讀實際 ID、Montage、接觸與狀態，失敗時寫可定位的 Warning。檢查重播、途中 `off`、完成後 `off`、逾時與 `WorldCleanup`，確保沒有上一輪提示或全域幀率殘留。
6. **同步教學與驗收**：更新 [Combat 文件](../Source/TndaFighter/Fighting/Docs/Combat.md)的情境表、對應課堂指南及驗收證據。至少檢查新情境、A～F 與 G1／G2 回歸、完成／失敗／逾時／`off` 復原與拒絕條件；若宣稱命中或真連段，要有正式接觸與逐幀 Hitstun 證據。

現有的 [D／E／F PIE 腳本](../.scratch/week-12-relative-direction-branch/tests/frame_scenario_branch_pie.py)、[中途與完成後 `off` 腳本](../.scratch/week-12-relative-direction-branch/tests/frame_scenario_mid_off_pie.py)、[同幀硬直到期反例](../.scratch/week-12-relative-direction-branch/tests/frame_scenario_stun_boundary_pie.py)和 [A／B／C 原情境腳本](../.scratch/week-11-frame-advantage/tests/frame_scenario_pie.py)可作為驗收入口。實際執行前依[UE 建置與 Editor 驗證指引](../.agents/references/ue-build-and-editor.md)確認 Editor 狀態，避免覆蓋未儲存資產。
