# 動畫資料模組

## 責任

`UFightingAnimInstance` 是玩家與 CPU 共用的原生動畫資料來源。它在 `NativeInitializeAnimation()` 快取擁有角色與 `CharacterMovement`，再由 `NativeUpdateAnimation()` 更新 locomotion 資料。`ABP_Manny_Combat` 只保留 AnimGraph、狀態機、BlendSpace、Montage Slot 與動畫資產編排。

原始碼：`FightingAnimInstance.h/.cpp`

動畫藍圖：`/Game/Fighting/Anims/ABP_Manny_Combat`

## Locomotion 輸出

AnimGraph 只能讀取這些原生欄位：

- `Velocity`：動畫使用的速度。一般情況直接採用 `CharacterMovement::Velocity`。
- `Ground Speed`：`Velocity` 的水平長度，不包含垂直速度。
- `Direction`：`Velocity` 相對角色面向的 Unreal 標準動畫方向。
- `Should Move`：`Ground Speed > 3 cm/s`，而且有移動加速度或符合一般地面原地轉向條件。
- `Is Falling`：直接取自 `CharacterMovement::IsFalling()`。

`CharacterMovement::bOrientRotationToMovement` 開啟時，`Direction` 會限制在 `[-45, 45]`；關閉時保留完整方向。

## 受阻移動

角色仍有移動輸入，而且實際三維速度小於等於 `Blocked Movement Animation Speed` 時，動畫速度改用正規化加速度方向乘上門檻值。預設值是 `300 cm/s`，可在 `ABP_Manny_Combat` 的 Class Defaults 調整。

這段補償只改動畫資料，不會改角色的實際速度、碰撞或輸入。放開輸入且停止原地轉向後，`Should Move` 會變回 `false`，狀態機照原本規則回到 Idle。

## 原地轉向的步行動畫

玩家與 CPU 每幀以 Actor Yaw 的最短角差計算實際角速度。角色沒有移動輸入、水平實際速度不大於 `3 cm/s`、角速度大小超過 `1 度/秒`，且共同基底 `AFightingCharacter::IsInNormalGroundState()` 回傳 `true` 時，動畫速度改用角色水平面向乘上 `Turning Animation Speed`。預設值為 `300 cm/s`，對應既有向前 Walk sample；可在 `ABP_Manny_Combat` 的 Class Defaults 調整，設為 `0` 可停用轉向補償。

轉向期間 `Should Move` 為 `true`，因此既有 `Idle → Walk / Run` 轉換會播放步行動畫；停止轉向或角速度降至門檻後，照原本混合規則回到 Idle。這項補償只提供動畫資料，不新增移動輸入，也不改 Actor Rotation、碰撞或角色位置。移動輸入仍優先使用既有受阻補償與方向計算。

初始化、重新綁定擁有者後的第一筆角度只建立基準，不把出生面向當成轉身。空中、Montage 與 Root Motion 期間不套用轉向補償，但仍更新角度取樣，避免恢復地面狀態後補算整段角差。角速度使用最短角差，跨越正負 `180 度` 時不會跳成整圈旋轉。

這是以既有向前步行動畫呈現原地旋轉，不是專用的左右轉身動畫，沒有腳掌鎖定或步伐與旋轉角度同步。

## 生命週期與限制

預覽器、重新初始化或角色結束生命週期時，擁有者可能暫時不存在。原生類別會清除參照與輸出，等有效角色重新出現後再快取。

目前更新仍在遊戲執行緒的 `NativeUpdateAnimation()` 執行，沒有自訂 `FAnimInstanceProxy` 或 thread-safe update。若日後要把大量計算搬到動畫執行緒，必須先設計資料快照，不能直接從背景執行緒讀取 `ACharacter` 或 `UCharacterMovementComponent`。
