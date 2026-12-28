# Reattach Unreal Editor：附加成功，C++ 斷點卻不生效

VS 明明已經附加到 Unreal Editor，按下 Break All 也能暫停遊戲，但 C++ 斷點就是不會停。Output 裡一整排「Symbols loaded」，反而讓人更困惑：既然載入成功，到底還缺什麼？

VS 要讓程式停在某一行，得先知道那一行對應到哪段執行中的程式。專案編譯後，程式碼放在 DLL 裡；PDB 則保存偵錯符號，讓 VS 能把執行位置對回原始碼。因此，引擎的 DLL 顯示「Symbols loaded」，還不能證明專案自己的 DLL 也載入了符號。

接著打開 `Debug → Windows → Modules`。這個視窗會列出偵錯器辨識到的模組，以及各模組的符號載入狀態。搜尋「斷點所在的 C++ 模組名稱」，或名稱中有辨識度的部分。模組是 UE 組織 C++ 程式碼的單位，一個專案或外掛可以包含多個模組，因此應以斷點所屬的模組為準。模組名稱可從對應的 `<模組名稱>.Build.cs` 檔名確認，詳見 [Epic 的模組說明](https://dev.epicgames.com/documentation/unreal-engine/unreal-engine-modules)。

例如模組名稱是 `MyGame`，就在 Modules 搜尋 `MyGame`。以下以本次 `TndaFighter` 專案為例：搜尋模組名稱 `TndaFighter` 或其中的 `Tnda`，原本預期能找到 `UnrealEditor-TndaFighter.dll`，結果卻一列也沒有。現在連目標模組的 DLL 都沒出現在清單裡，還無從檢查它的 PDB。

Modules 查不到，不代表 UE 沒有載入。直接從 Windows 查詢同一個 UE 程序，`UnrealEditor-TndaFighter.dll` 確實在載入清單裡，磁碟上也有對應的 PDB。問題因此縮小了：專案 DLL 已經載入 UE，但 VS 沒有完整掌握這個程序載入了哪些 DLL。

再把兩份清單對照，差異就出現了。下表是本次案例的查證結果；模組總數、DLL 名稱與排序會隨專案及載入狀態而不同：

| 檢查項目 | 當時結果 |
| --- | --- |
| Windows 實際載入的模組總數 | 1,185 個 |
| VS 最後記錄的模組 | 第 500 個，`UnrealEditor-ShaderFormatD3D.dll` |
| 專案 DLL 的位置 | 第 773 個，`UnrealEditor-TndaFighter.dll` |

VS 的紀錄剛好停在第 500 個，而專案 DLL 排在後面。這個整數邊界，讓排查方向轉向附加偵錯器時的模組數量限制。

[Epic 的知識庫](https://dev.epicgames.com/community/learning/knowledge-base/l740/unreal-engine-increase-the-number-of-modules-loaded-when-attaching-the-debugger)記錄了這個限制：在 Windows 上，偵錯器附加到已經執行的程序時，預設只能收到前 500 個模組的載入通知。DLL 可以正常載入 UE，偵錯器卻可能因為沒收到通知，無法辨識它並載入符號。這次專案 DLL 排在第 773，正好落在預設範圍之外。

這個上限由 Windows 登錄值 `DebuggerMaxModuleMsgs` 控制。以系統管理員身分開啟 PowerShell，執行以下指令，將上限設成十進位的 2048：

```powershell
New-ItemProperty `
  -Path 'HKLM:\SYSTEM\CurrentControlSet\Control\Session Manager' `
  -Name 'DebuggerMaxModuleMsgs' `
  -PropertyType DWord `
  -Value 2048 `
  -Force
```

執行後儲存工作，重新啟動 Windows，讓設定生效。

重開機後，重新開啟 UE 並附加 VS。先在 Modules 搜尋斷點所在的 C++ 模組名稱，確認目標模組的 DLL 已列出且顯示 `Symbols loaded`，再確認斷點變成實心紅點，重新觸發會執行該段程式的操作，測試是否命中；若斷點位於遊戲初始化流程，就重新開始 Play。這次提高上限並重開機後，使用者確認斷點問題已解決。
