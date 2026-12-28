# Notify 對齊設計幀

本頁說明攻擊 Montage 的 Notify 為什麼要落在設計幀格線上，以及如何在 Montage Editor 精確放置。適用於 Damage（Notify State）與 CommandLink 的 Preorder、Enable、Disable。

## 為什麼要對齊

專案有兩種「幀」，單位不同：

| 名稱 | 每秒 | 用途 |
| --- | ---: | --- |
| 設計幀 | 60 | Frame Data、Hitstun／Blockstun、Combat Debug 顯示、逐格除錯（小鍵盤 `.` 前進 1/60 秒） |
| 動畫幀 | 30 | 專案所有 AnimSequence 的取樣率；Montage Editor 的 Frame 欄位與拖曳吸附都用這個 |

執行期直接讀 Notify 的秒數判定 Startup／Active／Link／Recovery（[ADR-0004](../docs/adr/0004-montage-notifies-as-frame-data-source.md)），所以 Notify 沒對齊也能運作。要對齊，是因為 Frame Data 需要能用整數說明：

- **Frame Data 才能用整數描述**：`0.3761` 秒換算成設計幀是 `22.57`，講義、驗收與 Combat Debug 只能寫「約 23 幀」。對齊後才能說「Active 第 22–30 幀，共 8 幀」。
- **逐格除錯對得上**：小鍵盤 `.` 每次前進剛好 1 設計幀。Notify 在格線上時，逐格可以準確停在階段切換的那一格；不在格線上時，切換會落在兩格之間。
- **跨招比較不失真**：接招窗口、Preorder 提前量等規則以設計幀表達。小數誤差會讓 `9.64` 與 `10` 這種差距混進討論，看不出是刻意設計還是放置誤差。

拖曳放置而沒開吸附時，Notify 幾乎一定會落在格線之間；本專案 Week 08 的初版 Montage 就是這樣。

## 放置方式

### 精確輸入：右鍵 Time 欄位（建議）

1. 開啟 Montage，例如 `/Game/Fighting/Anims/AM_Attack_01`。
2. 在時間軸上**對 Notify 按右鍵**。選單上方有可直接輸入的欄位：
   - **Time**：秒數。
   - **Frame**：整數動畫幀（30 FPS）。
3. 在 **Time** 輸入 `設計幀 / 60` 的秒數。
4. Damage 這類 Notify State 另有 **Duration** 欄位，同樣輸入 `幀數 / 60` 的秒數。

只有 Time 欄位能放到**奇數設計幀**。Frame 欄位與拖曳吸附都以 30 FPS 為格，只能落在偶數設計幀。

常用換算：

| 設計幀 | 秒數 |
| ---: | ---: |
| 1 | 0.016667 |
| 4 | 0.066667 |
| 5 | 0.083333 |
| 8 | 0.133333 |
| 10 | 0.166667 |
| 20 | 0.333333 |
| 30 | 0.500000 |

### 拖曳吸附：只對齊偶數設計幀

1. 在時間軸**空白處按右鍵**，於 **Snapping** 勾選 **Frames**。此設定存在 Editor 個人偏好，所有動畫資產共用。
2. 拖曳 Notify 靠近格線時會吸上去；吸附只在一定像素範圍內生效，放開後仍要確認數值。
3. 拖曳時按住 **Ctrl** 可暫時關閉吸附。
4. 同一右鍵選單的 **Time Format > Frames** 可把刻度改成幀數顯示；顯示的是動畫幀，換算設計幀要 ×2。

## 目前的正式值

2026-09-24 Week 11 重調、片段倍率放慢後的設計幀（Montage 時間軸，0 起算）。「發生 N」是格鬥遊戲慣例的第 N 幀出判定，等於 Damage 起點 N−1：

| Montage | 長度 | Preorder | Damage | 發生 | Enable | Disable |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| `AM_Attack_01` | 30 | 2 | 7–12（5 幀） | 8 | 15 | 23 |
| `AM_Attack_02` | 40 | 3 | 10–17（7 幀） | 11 | 20 | 28 |
| `AM_Attack_03` | 70 | 6 | 14–28（14 幀） | 15 | 32 | 44 |

片段取樣與被防禦幀優勢見 [Combat](../Source/TndaFighter/Fighting/Docs/Combat.md#正式-montage-的幀表week-11-定稿)。放慢前的 Week 11 初版為 18／1／4–7／9／14、24／2／6–10／12／17、35／3／7–14／16／22（長度／Preorder／Damage／Enable／Disable）；Week 10 以前的值為 16／22–30／36／44、20／26–30／38／46、10／20–28／40／50。

調整時仍須符合 `TndaFighter.Fighting.CommandLink.NotifyTiming` 測試的規則：Preorder 至少早於 Damage 1 幀、Enable 至少晚於 Damage 結束 1 幀、接招窗口（Enable→Disable）至少 5 幀。

## 常見疑問

**用 Python 讀到 `22.006` 幀，是不是沒放準？**

不是。引擎會在 Notify 上記錄 `TriggerTimeOffset = ±0.0001` 秒，決定剛好落在邊界上的 Notify 要歸前一段或後一段；本專案三支攻擊 Montage 的 Damage 都帶有這個偏移。`GetTriggerTime()` 會加上這個偏移；右鍵選單與 `GetTime()` 顯示的是不含偏移的放置時間。本專案的階段判定讀 `GetTime()`，不受影響；連續命中檢測讀 `GetTriggerTime()`，差 0.1 ms，約 0.006 設計幀，可忽略。

**動畫只有 30 FPS，Notify 放在奇數設計幀有意義嗎？**

有。Notify 的時間是連續秒數，與動畫取樣率無關；遊戲以 60 FPS 更新時，執行期能在奇數設計幀觀察到階段切換。只是那一格的角色姿勢是兩個動畫幀之間的內插結果。
