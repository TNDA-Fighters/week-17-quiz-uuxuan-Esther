# 需求：連段傷害遞減與破招獎勵（combo-scaling-counter）

第十七週實作測驗的基本項目「連段遞減破招」（5 分），來源為 Week 12 課後實作。測驗專案（week-17 教材）已有 Week 11 的命中分類（破招 CounterHit／截擊 Interrupt／確反 Punish）與頭頂標籤，但沒有連段遞減與破招加成。把使用者在 Week 12 作業（TndaFighterProject-week-12，ASSESSMENT 已驗收）的做法移植過來，並配合 week-17 之後新增的規則（命中推拉、挑戰模式計分）。

# 規格（沿用 Week 12 的設計與數值）

- **參數外調**：新增 `UFightingComboSettings`（Project Settings > Game > Tnda Combo Tuning），C++ 只放中性值，設計值存在 `Config/DefaultGame.ini`：遞減 Step 0.1、下限 0.3、四捨五入、破招傷害 ×1.2、破招硬直 +4 幀。每次命中才讀取，PIE 中改值下一擊生效。
- **連段計數**：受擊方被打中時仍在 Hitstun 就延續連段，否則從第一擊起算；離開 Hitstun 時歸零並記 `Combo end`。被擋與揮空不計數；玩家、CPU、雙人模式 2P 共用。
- **遞減**：第 n 擊倍率 = max(下限, 1 − 0.1 × (n − 1))；原始傷害大於 0 時至少扣 1，0 維持 0。
- **破招獎勵**：只有 CounterHit 傷害 ×1.2、受擊硬直 +4 幀；截擊與確反維持原結果。兩個倍率先相乘再做一次小數處理。
- **Log**：每次扣血記 `ComboDamage: … combo_hit= raw= combo_scale= class= counter_bonus= final= deducted= base_hitstun= hitstun=`。
- **自動測試**：移植 `ComboRule` 純規則測試。

# 與 week-17 新功能的配合（使用者已確認）

1. **挑戰模式**：遞減與破招先算，再套挑戰規則——挑戰 2 鐵壁仍把 CPU 扣血改成 0；挑戰 3 的累計傷害計入**遞減／破招後**的傷害，對手 HP 為 0 時照樣計入。
2. **命中推拉**：不受連段影響，距離照 HitPushX。
3. **展示情境**：不搬 Week 12 的 FrameScenario H1／H2（week-17 情境系統已改版）；展示時手動打連段並看 Log。
4. **命中分類頭頂標籤**：week-17 既有的命中分類標籤只畫在 Debug 面板（`tnda.Debug.Combat on` 才看得到），使用者希望**一般遊玩時**破招、截擊、確反都在受擊角色頭頂顯示標籤（加成仍只有破招）。

# 驗收目標

- X 三段連段（CPU 不防禦）：`ComboDamage` 倍率依序 1.00、0.90、0.80，扣血 10、18、8。
- 連段中斷後下一擊從 `combo_hit=1` 重新起算；被擋、揮空不計。
- 破招 X 扣 12、硬直 33 幀，頭頂顯示破招；截擊、確反不加成。
- PIE 中改 Project Settings 下一擊即生效；改回後 `DefaultGame.ini` 無殘留。
- 挑戰 2、3 與雙人模式照常；自動測試全綠。

# 現在開始

下一關（spec）：檔案切入點、HUD 標籤做法、測試與驗證清單。
