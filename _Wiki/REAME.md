# TndaFighter Wiki

本目錄收錄 TndaFighter 專案的操作筆記與疑難排解文件。

## 動畫

- [AS_ComboHands 手動製作循環動畫](AS_ComboHands手動製作循環動畫.md)：在 Unreal Editor 補回位段、輸出新動畫並設定循環播放。
- [建立防禦與挨打 Animation Montage](建立防禦與挨打動畫蒙太奇.md)：手動建立 `AM_Def` 與 `AM_Hitted` 的來源動作、影格範圍與反向播放設定。
- [Notify 對齊設計幀](Notify對齊設計幀.md)：攻擊 Montage 的 Notify 為何要落在 60 FPS 設計幀格線上，以及在 Montage Editor 精確放置的方法。

## 除錯

- [開發除錯指令與熱鍵手冊](開發除錯指令與熱鍵手冊.md)：完整 `tnda.*` 指令與 CVar、遊戲及除錯熱鍵、組態限制、情境展示、故障注入與還原流程。
- [Combat Debug 判讀指南](CombatDebug判讀指南.md)：右 Ctrl + F12 的 Frame Bar、1P／CPU 面板每個欄位的意義，以及量幀數、查接招與防禦失敗的判讀方式。
- [FrameScenario 情境設計與擴充](FrameScenario情境設計與擴充.md)：先用劇本卡寫觸發條件、動作與觀察，再看 E 的逐拍範例；另有程式流程、復原規則與新增案例的驗收重點。

## 開發環境

- [Reattach Unreal Editor：附加成功，C++ 斷點卻不生效](ReattchToUnrealEditor.md)：Visual Studio 附加 Unreal Editor 後無法命中 C++ 斷點的排查方式。
