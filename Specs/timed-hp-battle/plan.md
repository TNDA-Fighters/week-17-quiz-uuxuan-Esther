# 需求：挑戰 3「限時血量戰」（timed-hp-battle）

第十七週實作測驗第 3 張工單。主選單〈挑戰關卡 → 挑戰3 限時血量戰〉進場後套用：HP 歸零立刻回滿並續戰；時間到比較 HP；出界判平手；先取兩勝。規則與 Week 17 課前預習相同，本專案以 `match-modes` 已建立的 `GetActiveChallenge()` 為依據重新實作。

# 規格

- 只在 `GetActiveChallenge() == TimedHpBattle` 時生效；單人、雙人、其他挑戰與直接開 stage1 完全不變。
- 命中後 HP ≤ 0：不 KO、不結算，立刻回到 MaxHealth（血條回滿），照這一擊的 Hitstun 進入硬直，倒數繼續。Log `Challenge refill`。
- 時間到：沿用原規則比 HP，多者勝一回合；同 HP 平手。
- 單方或雙方出界：平手（不計分、播 DRAW、雙方都不擺勝利姿勢），回合重打。原因仍記為 RingOut。
- 先取兩勝結束整場；〈再來一局〉同一 World，挑戰規則保留。
- 自動測試 `TndaFighter.Fighting.Round.ChallengeRules` 涵蓋出界改判、KO／時間到不變、一般模式不變、回滿介面。

# 驗收目標

- HP 歸零回滿、時間到比 HP、出界平手、兩勝結束、再來一局保留。
- 回主選單改選單人或雙人：HP 歸零會 KO、出界者輸。
- 自動測試綠燈；Output Log 無新錯誤。

# 現在開始

下一關（spec）：列出命中結算、回合結果、勝利姿勢三個切入點與測試，沿用課前預習已驗收的設計。
