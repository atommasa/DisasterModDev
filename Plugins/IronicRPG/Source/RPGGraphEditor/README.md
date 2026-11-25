# 共用 Blueprint Graph 編輯框架

`RPGGraphEditor` 是 Editor-only 模組；完整 host、選取／Inspector、圖表指令、payload 刷新、BP 綁定及拓撲編譯共用於不同業務。`NarrativeAssetEditorApp` 與 `FQuestAssetEditor` 已使用此 host；中立 fixture 與實際 Quest adapter 驗證它不要求 Dialogue 資料。Quest 專屬編輯與資料格式見 [Quest README](../QuestSystemRuntime/README.md)。

## 新增另一種 Blueprint 流程圖

1. 定義業務自己的 Blueprint／GeneratedClass 及需要在 Cook 保留的資料；Runtime 型別放在適當 Runtime 模組，不能依賴本 Editor 模組。不要繼承 Dialogue／NarrativeNodeInfo 取得編輯器功能。
2. 圖節點繼承 `URPGGraphNodeBase`，使用 `SetNodeInfoObject` 提供任意 UObject payload。Schema 繼承 `URPGGraphSchema`，定義建立選單、預設節點，並覆寫 `SupportsNodeClass` 限制允許的節點。引擎 clipboard importer 會先檢查此政策，避免跨業務圖貼入不支援的節點。
3. 編輯器繼承 `FRPGGraphAssetEditor`，提供 `GetMainGraphName`、`GetEventGraphName`、`GetMainGraphSchema`。原生 Blueprint 文件、工具列、K2 分頁沿 FBlueprintEditor；共用 host 管理主圖與命令。`CreateWorkingGraphWidget`／`CreateGraphPropertiesWidget` 可供自訂 tab factory 使用，無需重寫圖表事件與 Details plumbing。
4. `GetNodeDetailsObject` 預設顯示節點 payload；必要時覆寫，例如 Dialogue 的 Start／Reroute 沿原生 Graph Node Details。`OnGraphNodePropertiesChanged` 可處理業務專屬動態 pins。額外文字貼上使用 `CanPasteDomainText`／`PasteDomainText`；一般複製、貼上、刪除、Undo／Redo 不需複製。
5. Slate 可衍生 `SRPGGraphNodeBase`，只建立自己的內容。共用基類依任意 payload 的 property-change／transaction 事件重建視圖；不需要 Runtime payload 依賴 Editor interface。建立與 Undo 暫時沒有 payload 是合法狀態，內容繪製應接受空值。
6. BP 事件／函式沿原有 `GetCallableBindingType`、`CreateCallableBindingName`、`GetCustomEventGraphName`、`CreateCallableBindingParameterPins` 等接點提供業務簽名。typed pins 與業務結果型別由業務擁有。

## 編譯與匯出

業務 Compiler 可繼承 `FRPGBlueprintCompilerContext`；以 `FRPGGraphCompiler::BuildTopology` 取得已驗證的 `FRPGGraphCompilationPlan`，再把 node payload／pin metadata 轉成自己的可保存資料。

`FRPGGraphCompilePolicy` 提供可執行節點及入口判斷、單入口／多入口、是否允許多 input pin、單個 output 是否可 fan-out。Plan 保留來源 node／pin 身分、順序與精確輸入端點，穿越結構性 Reroute，不建立 Runtime UObject，也不保存編輯器指標到 Cook 資料。失敗清空 Plan 並回傳診斷。

預設單入口、允許多 input、每 output 單一目標；Dialogue 明確關閉多 input，仍沿單一 Connection 的既有 Runtime 資料。循環 SCC 分析沿 `FRPGGraphTerminationValidator`，`CyclePolicy`／`OnNodeVisited` 由業務決定。Quest 平行目標／等待／join 的實際執行語意不屬於此 Editor 框架，也尚未實作。

## 編輯與相容規則

- 主圖以 adapter 的名稱／schema 查找或建立；不根據 Dialogue 白名單刪除其他圖表。
- 一般 K2 圖仍沿原生 Blueprint 編輯命令，主圖的選取與 Details 不覆蓋 K2 選取。
- payload 類別、節點類別與既有序列化欄位不因抽取而改名；Dialogue GeneratedClass 的 RuntimeGraph 與 Options 的 OptionGuid 仍由 Dialogue adapter 保存。
- clipboard export 包含 payload，貼上取得獨立資料／新 node／pin 身分；共用 host 的 Copy 完成後恢復來源 payload 的 Outer。Undo／Redo 沿原有清除選取政策，不新增背景 transaction。
- 原生與自訂分頁的 command delegate 以弱 shared ownership 綁定，避免分頁保留 command list 時呼叫已結束的 host。

## 驗證入口

`IronicRPG.RPGGraphEditor`：中立第二消費者、Details／同一 Slate 更新、獨立 clipboard payload、一次 Undo／Redo、typed BP event、拓撲政策／Reroute／入口、編譯 snapshot 冷載入，以及宿主既有 Dialogue 並存與拒絕外來 node 的 acceptance test。最後一項在缺少宿主 `/Game/DBP_DialogueBlueprint` 資產時明確警告略過。

另保留 `IronicRPG.Narrative` 全套回歸，包含編譯、Options、Details 模式往返、建立／刪除／屬性 UndoRedo、攝影機、Sequence、Fade、QTE、Show UI 與播放生命週期。fixture 是測試用途，不提供 Quest API／資產或專用編輯框架。
