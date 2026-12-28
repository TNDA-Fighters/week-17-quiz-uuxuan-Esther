# 需求：挑戰 1「倒數加倍・半血開局」（fast-timer-half-hp）

第十七週實作測驗第 4 張工單。測驗定義：回合時限減半，戰鬥速度照常，1P 初始 HP 為 CPU 的一半。主選單〈挑戰關卡 → 挑戰1〉進場後套用，其他模式不變。

# 規格

- 只在 `GetActiveChallenge() == FastTimerHalfHp` 時生效；不修改任何資產（Class Defaults、角色藍圖）。
- 時限減半：本局有效時限＝Class Defaults 的 `RoundDurationSeconds` × 0.5（60 → 30 秒）；遊戲速度（TimeDilation）不變，HUD 開場即顯示 30。
- 半血開局（使用者選定 A 案）：1P 的 MaxHealth 不變，每回合開始時 1P 的 HP 設為「CPU MaxHealth 的一半」（100 → 50），血條一開場就只有一半；CPU 滿血。
- KO、出界、時間到比 HP、兩勝、再來一局都照一般規則；再來一局仍套用挑戰 1。
- Log：`Challenge applied: mode=FastTimerHalfHp duration=… playerHp=…/… cpuMax=…`。

# 驗收目標

- 挑戰 1：HUD 開場 30 秒、1P 血條一半、CPU 滿血；每個新回合都重新套用；戰鬥速度與單人相同。
- 回主選單選單人：60 秒、雙方滿血。

# 現在開始

下一關（spec）：列出時限取值的兩個位置、回合初始化與回合重設的套用點、生命值設定介面，以及驗證清單。
