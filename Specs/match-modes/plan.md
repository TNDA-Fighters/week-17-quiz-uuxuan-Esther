# 需求：主選單四項與對戰模式架構（match-modes）

第十七週實作測驗第 1 張工單。主選單改為〈單人對戰〉〈雙人對戰〉〈挑戰關卡〉〈離開遊戲〉四項；〈挑戰關卡〉進入挑戰頁，依展示順序列出挑戰 1～3 與〈返回〉。每次從主選單開始都帶一份「對戰請求」（是否雙人＋挑戰種類），跨過 loading 進入 stage1，由戰鬥 GameMode 讀取。之後的雙人對戰與各挑戰關卡都掛在這個架構上。

# 規格

- 主頁四項依序：單人對戰、雙人對戰、挑戰關卡、離開遊戲。初始選取單人對戰。
- 挑戰頁依序：挑戰 1「倒數加倍・半血開局」、挑戰 2「把鐵壁逼出場」、挑戰 3「限時血量戰」、返回。額外挑戰之後加在返回上方。
- 方向鍵／Tab 只在目前頁循環，Enter 確認，滑鼠移入即選取；切頁播選項切換音效。不新增 Esc 返回（沿用原本「不新增 Space／Esc」規則）。返回主頁時停在〈挑戰關卡〉。
- 對戰請求 `FTndaMatchRequest`：`bVersus`（雙人）與 `Challenge`（挑戰種類，None＝一般）。單人＝{false, None}；雙人＝{true, None}；挑戰＝{false, 對應挑戰}。
- 請求成立才由 GameFlow 保存；取消、準備失敗、GameInstance 結束時清回預設，新請求一定覆寫舊值。
- stage1 的戰鬥 GameMode 在 `InitGame`（比任何玩家登入、CPU 生成都早）讀取一次並保存，整個 World 不變；〈再來一局〉沿用。直接開 stage1 PIE 一律為單人一般對戰。
- Log：`Game flow: entry -> loading request=… versus=… challenge=…`；`Match mode applied: versus=… challenge=… source=menu|direct`。
- 範圍外：2P 實際操作（第 2 張）、各挑戰規則（第 3～5 張）。本張完成後選雙人或挑戰，戰鬥規則仍是一般對戰，只有 Log 顯示正確模式。

# 驗收目標

- 主選單鍵鼠操作：四項主頁、挑戰頁四項、返回停在挑戰關卡。
- 七種進場（單人、雙人、挑戰 1～3）Log 的 `versus`／`challenge` 正確。
- 不殘留：挑戰 3 進場 → 暫停回主選單 → 單人對戰，Log 為 `versus=0 challenge=None`；載入中取消後再開始也一樣。
- 再來一局沿用模式。
- 舊功能：載入、暫停、結算、離開遊戲正常，Output Log 無新錯誤。

# 現在開始

下一關（spec）：核對新專案的主選單 C++、GameFlow、戰鬥 GameMode 與 `WBP_EntryMenu`（unreal-mcp 讀取），確定新增檔案、BindWidget 名稱與清除時機，寫成 spec.md 並列出手動驗證清單。
