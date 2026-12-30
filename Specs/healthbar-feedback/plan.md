# 需求：HealthBar 受擊震動與低血量警示（healthbar-feedback）

第十七週實作測驗的基本項目（5 分），來源為 Week 15 課堂實作。測驗頁的規格：受擊時震動，血量低於警示線時改變 UI 材質；門檻為**血量 > 15% 時震動、≤ 15% 時改 UI 材質**。課堂細節由 Claude 決定（使用者授權）。

測驗專案目前的血條（`WBP_BattleHUD`）每方兩層 ProgressBar：青綠色即時層 `PlayerHealthBar`／`CpuHealthBar`，與紅色延遲層 `PlayerDamageBar`／`CpuDamageBar`；`UFightingBattleHUD::ShowHealth` 收到新血量時即時層立刻變化、延遲層慢慢追上。沒有震動，也沒有換材質。

# 規格

- **對象**：1P 與 CPU（雙人模式為 2P）兩條血條都做。
- **受擊震動**：HP 下降（實際扣血，不含回合重設、開場設定與回血）且下降後 HP **> 15%** 時，該方的兩層血條一起左右震動 **0.25 秒**：振幅 **8 px**、約 30 Hz、線性衰減回原位；新的扣血從頭再震。只移動畫面位置（RenderTranslation），不改版面。
- **低血量警示**：HP **≤ 15%** 時，該方的即時層填色改用新的 UI 材質 **`M_HealthBarCritical`**：紅色、亮度約每秒 1.5 次脈動閃爍；這時受擊不再震動（依測驗頁門檻二擇一）。HP 回到 15% 以上（挑戰 3 回血）或下一回合補滿時換回原本的填色。
- **參數**：震動秒數、振幅、門檻比例與警示材質放在 `UFightingBattleHUD` 的 Class Defaults（WBP 可調）。
- **材質**：以 unreal-mcp 建立 `/Game/Fighting/UI/M_HealthBarCritical`（Material Domain = User Interface），在 `WBP_BattleHUD` 的 Class Defaults 指定；修改前後讀回。
- **與其他功能**：挑戰 1（1P 50%）開場不警示；挑戰 3 HP 歸零時為警示狀態，回血超過 15% 解除；殘血危機 BGM（20%）與此獨立。

# 驗收目標

- 打中對方、HP 仍 > 15%：對方血條左右晃一下回原位；1P 被打也一樣。
- 打到 ≤ 15%：該方血條變成紅色脈動，之後再被打不再震動。
- 下一回合／挑戰 3 回血超過 15%：恢復原本填色。
- 回合重設、挑戰 1 開場設定、回血都不觸發震動。

# 現在開始

使用者確認後寫 spec（`ShowHealth` 判斷、NativeTick 震動、填色切換與還原、材質節點、純函式測試與驗證清單）。
