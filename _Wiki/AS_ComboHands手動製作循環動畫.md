# 在 UE5 手動把 AS_ComboHands 做成循環動畫

這篇只處理一件事：把 `/Game/Characters/FreeAnimationsPack/Animations/AS_ComboHands.AS_ComboHands` 這段原本不能平順循環的動作，**用 Unreal Editor 的內建介面**做成可重複播放的新動畫。原始資產不修改；下文把新 Animation Sequence 命名為 `AS_ComboHands_Loop`，把負責重播的 Animation Montage 命名為 `AM_ComboHands_Loop`。

要完成兩件事：

1. **處理動作接點**：在動作後面加一小段「從結尾回到開頭」的姿勢變化。只勾選循環而不處理接點，角色仍會在重播瞬間跳姿勢。
2. **設定重播**：讓 Montage 播完新動畫後回到開頭。動畫編輯器預覽區的 Loop 按鈕只控制預覽，不能代替遊戲實際播放設定。

## 1. 找到原始動畫

1. 開啟 `TndaFighter.uproject`。在 Editor 按 **Ctrl+Space** 顯示底部 **Content Drawer**。
2. 在 Content Browser 左側依序展開 `Content > Characters > FreeAnimationsPack > Animations`，雙擊 `AS_ComboHands`。路徑中的 `/Game` 就是 Content Browser 的 `Content` 根資料夾。
3. 在下方時間軸分別把游標移到**最左端**和**最右端**，記住角色的起始姿勢與結尾姿勢。這段動畫是 30 FPS、長 2.2 秒，所以最右端是第 66 幀。觀察骨盆、肩膀、雙手與腳，不要只看 root；首尾姿勢不同就是直接循環會跳動的原因。

## 2. 在 Sequencer 補一段回到開頭的動作

以下先用 **18 幀／0.6 秒**作為回位段。它是方便開始調整的長度，不是所有動畫都必須用 18 幀；播放後太急或太慢，可以回來改。原動作在第 0～66 幀，目標新動畫在第 0～84 幀。

1. 在 `AS_ComboHands` 的 Animation Sequence Editor 上方工具列按 **Edit In Sequencer**。Sequencer 開啟後，將工具列的 **Frames Per Second** 設為 **30**，將播放範圍 **Start** 設為 **0**、**End** 設為 **84**。若只看到綠、紅邊界，綠色是起點、紅色是終點。
2. 在 Sequencer 左側找到角色的 **Skeletal Mesh** 軌道，對軌道名稱按右鍵，選 **Edit With FK Control Rig**。在跳出的視窗啟用 **Export Transforms**，關閉 **Reduce Keys**，按 **Create**。這會把原動畫逐幀轉成可編輯的骨骼控制 key。先在第 0～66 幀拖動游標，確認畫面仍與原動畫相同；若原動畫軌與新 FK 軌同時作用而造成姿勢重複，先將原動畫軌靜音。
3. 展開 **FK Control Rig** 軌道，把游標移到**第 0 幀**。在時間軸用框選選取第 0 幀的全部骨骼控制 key，按 **Ctrl+C**。需要把整個姿勢複製過去；只選 root 或少數手臂 key，循環接點仍可能跳。
4. 把游標移到**第 84 幀**。如果 FK Control Rig 區段的右邊界只到第 66 幀，先把**FK 區段**延長到第 84 幀；不要延長原本的 Animation 片段，否則只是把原動畫重播。按 **Ctrl+V**，把第 0 幀的整套姿勢貼到第 84 幀。檢查新 key 確實落在第 84 幀，且此時角色看起來與第 0 幀相同。
5. 保留第 66 幀原動作的最後姿勢。選取第 66 幀與第 84 幀的回位相關 key，按右鍵選 **Key Interpolation > Cubic (Auto)**，讓骨骼逐漸回到起始姿勢。從第 66 幀逐格拖到第 84 幀，尤其看骨盆、上身與手是否突然加速、轉錯方向或穿過身體；若有，就在 **Curve Editor** 調整相關骨骼的曲線或改變回位段長度。
6. 讓 Sequencer 在 0～84 幀反覆預覽至少三輪。特別看 **第 84 幀接回第 0 幀**：姿勢要相同，接點附近的動作速度也不要突然改變。若有抖動，先修第 66～84 幀的姿勢和曲線，再往下輸出。

UE 5.8 官方文件分別說明了 [FK Control Rig 的編輯與 Bake](https://dev.epicgames.com/documentation/en-us/unreal-engine/fk-control-rig-in-unreal-engine)、[Sequencer 的 key 複製貼上與曲線類型](https://dev.epicgames.com/documentation/en-us/unreal-engine/creating-animation-keyframes-in-unreal-engine)，以及 [Sequencer 播放範圍](https://dev.epicgames.com/documentation/en-us/unreal-engine/sequencer-cinematic-toolbar-in-unreal-engine)。

## 3. 輸出新的 Animation Sequence

1. 對 Sequencer 左側的 **Skeletal Mesh** 軌道名稱按右鍵，選 **Bake Animation Sequence**。
2. 輸出位置選 `/Game/Characters/FreeAnimationsPack/Animations`，名稱填 `AS_ComboHands_Loop`。確認輸出範圍為 **0～84 幀、30 FPS**，並保留 **Export Transforms**，再執行 Bake。不要把輸出名稱填成原始的 `AS_ComboHands`。
3. 回到 Content Browser，雙擊新建立的 `AS_ComboHands_Loop`。確認長度約 **2.8 秒**，手動拖動最後 0.6 秒時間軸看回位動作，並比較最左端與最右端的角色姿勢。若 Bake 後長度或接點不對，回 Sequencer 修正後再輸出。
4. 按 **Ctrl+S** 儲存新動畫。

這一步得到的是**首尾能接上的動作內容**。即使在動畫編輯器按 Loop 看起來正常，還要設定遊戲使用的循環播放方式。

## 4. 建立會反覆播放的 Montage

1. 在 Content Browser 對 `AS_ComboHands_Loop` 按**右鍵 > Create > Create AnimMontage**，把新 Montage 命名為 `AM_ComboHands_Loop`，雙擊開啟。
2. 確認下方 `DefaultGroup > DefaultSlot` 中只有 `AS_ComboHands_Loop` 一個片段。選取該片段，確認 **Loop Count = 1**；這裡不用重複塞入多份片段。
3. 打開 **Montage Sections** 面板，找到 `Default`，按它右邊的白色小方框，將 **Next Section** 選為 `Default`，讓順序成為 `Default → Default`。若面板沒顯示，從動畫編輯器的 **Window** 選單開啟 **Montage Sections**。
4. 在右側 **Asset Details** 搜尋 `Blend`，關閉 **Enable Auto Blend Out**，再按 **Ctrl+S** 儲存。用 Montage 的預覽播放至少三輪，確認每次接點都沒有明顯跳姿勢。這個 Section 自連設定是重播的關鍵；Blend In／Out 不能代替前面製作的回位動作。

Montage 的建立方式與 Section 連結位置見 [UE 5.8 官方 Animation Montage 文件](https://dev.epicgames.com/documentation/en-us/unreal-engine/animation-montage-in-unreal-engine)。之後在遊戲中要播放這個循環動作，請讓角色播放**新建的 `AM_ComboHands_Loop`**；只建立資產而沒有讓角色使用它，遊戲畫面不會自行切換。

## 完成時檢查

- 原始 `AS_ComboHands` 沒有被覆寫。
- 新 Sequence 的最後姿勢回到第一姿勢，回位途中沒有不自然的轉向；連看三輪沒有接點跳姿勢。
- 新 Montage 只有一個片段，`Default` 的 Next Section 是 `Default`，且 Auto Blend Out 關閉。
- 要在遊戲中看到結果，角色實際播放的是新 Montage。
