# 需求：殘血危機 BGM（crisis-bgm）

第十七週實作測驗的基本項目「殘血危機 BGM」（5 分），來源為 Week 16 課堂實作；測驗頁只列項目名稱，沒有細節。測驗專案的 BGM 時機只有 Stage／Win／Lose 三種（`EFightingBgmCue`，GameMode 發布 → Blueprint 從共用 DA `DA_FightingFeedback` 選素材 → 原生音軌管理淡入淡出），沒有殘血音樂。

# 規格（使用者決定）

- **素材**：使用者另選的新曲 `DavidKBD-Reckless - 02 - Keep Away or Die.ogg`（已放在專案根目錄）。依專案慣例移到 `RawContent/bgm/bgm_crisis.ogg`，匯入為循環 SoundWave，放進 DA 的新欄位。
- **觸發**：**1P** 的 HP ≤ 上限的 **20%** 時，場地音樂切成危機音樂（CPU／2P 殘血不觸發）。
- **淡入淡出**：要，沿用既有 BGM 的淡化秒數。
- **切回**：要。1P 的 HP 回到 20% 以上（挑戰 3 回血），或進入下一回合重設血量時，切回場地音樂。
- **不干擾既有時機**：整場結束時照舊播 Win／Lose；回合結算畫面（RoundOver）期間維持目前音樂，不來回切換。
- **挑戰 1（1P 半血開局）**：50% 不到門檻，不會一開場就危機。

# 驗收目標

- 1P 被打到 ≤ 20% 時，音樂淡出場地曲、淡入危機曲；Log 記錄切換。
- 下一回合開始切回場地曲；挑戰 3 回血超過 20% 也切回。
- CPU 殘血不切換；整場結束照常播勝利／失敗音樂。

# 現在開始

下一關（spec）：新增 Cue、DA 欄位、GameMode 監看 1P 血量、Blueprint 選材確認、資產匯入與驗證清單。
