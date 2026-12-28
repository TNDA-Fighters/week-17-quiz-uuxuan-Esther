# SPEC｜挑戰 2「把鐵壁逼出場」（iron-wall）
依據：plan.md

## 1. 目標與範圍

- 目前：挑戰 2 進場只有 Log `challenge=IronWall`，CPU 照 DamageTable 扣血。
- 完成後：CPU 對 1P 拳腳免傷、受擊反應照常；勝負照一般規則，只能靠出界取勝。
- 不包含：CPU 霸體、AI 行為調整、HUD 標示、DamageTable 修改、命中推拉（第 7 張）。

## 2. 現況

- 唯一扣血點：`AFightingCharacter` 命中結算 `TargetHealth->ApplyDamage(Damage.Damage)`，接著以剩餘 HP 與 Hitstun 評估命中結果（Hitstun／DamageOnly／KnockedOut）。防禦命中不經此路徑。
- 出界：站在地面但不在 ArenaFloor 上即 KnockedOut(RingOut)，回合結果由出界方輸。
- 1P 走路撞到 CPU 時會推擠對方（`ResolveGroundPushInteraction`），可把 CPU 推向場外。

## 3. 實作設計

| 檔案 | 內容 |
|---|---|
| `FightingGameMode.h/.cpp` | `IsIronWall()`；`ResolveChallengeDamage(Target, Damage)`：挑戰 2 且目標為本局 CPU 時回傳 0 並記 Log，其他情況原值回傳 |
| `FightingCharacter.cpp` | 命中結算改為 `ApplyDamage(Mode->ResolveChallengeDamage(Target, Damage.Damage))`；Hitstun 仍取 DamageTable 原值，所以受擊反應照常 |
| `Docs/Match.md` | 挑戰 2 規則 |

## 4. 手動驗證清單（從 entry → 挑戰關卡 → 挑戰2）

| 編號 | 確認目標 | 操作 | 預期 |
|---|---|---|---|
| V01 | 建置 | VS 建置 | 成功 |
| V02 | 免傷 | 用 X、Y、6X 打中 CPU | CPU 有受擊硬直動作，血條不動；Log `Iron wall: blocked damage=…` |
| V03 | 1P 照扣 | 讓 CPU 打中 1P | 1P 扣血 |
| V04 | 逼出場 | 走路把 CPU 推出場 | 1P 贏這一回合（出界方輸） |
| V05 | 時間到 | 不推出場等時間到 | CPU 勝（1P 被打過）或平手（雙方滿血） |
| V06 | 兩勝／再來一局 | 拿兩勝 → 再來一局 | 仍為免傷規則 |
| V07 | 不殘留 | 回主選單 → 單人 | 打中 CPU 會扣血；Log 無 `Iron wall` |

## 5. 工單

| 編號 | 範圍 | 驗證 |
|---|---|---|
| T01 | 全部 | V01～V07 |

## 6. 未決事項

無
