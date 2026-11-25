# 共用條件與官方運算式編輯

`URPGCondition` 是 Dialogue 與 Quest 共用的條件 UObject 基類，可由 Blueprint 或 C++ 實作，支援行內實例參數。`FRPGConditionQuery` 是可放在其他系統 UPROPERTY 的可重用工具結構；AND／OR、NOT、括號與縮排編輯直接使用引擎內建 WorldConditions，未複製 StateTree 私有編輯器。

## 建立條件

1. 建立以 **RPGCondition** 為父類別的 Blueprint。
2. 覆寫 **ExecuteCondition**，同步回傳 bool。使用 **GetContextObject** 取得本次呼叫端、**GetSourceObject** 取得來源定義；GetWorld 在評估時由 Context 提供。
3. 需要可讀摘要時覆寫 **GetConditionText(bInverse)**。此函數也會用於編輯器，不能依賴遊戲中的 Context。
4. 將可覆寫參數設為 Instance Editable，讓每一列的行內 Condition 設定自己的需求。

ExecuteCondition 應只讀取事實，例如背包數量、任務紀錄或角色狀態，不啟動 latent 工作或保留執行狀態。每次判定會建立獨立的暫時實例；GetContextObject／GetSourceObject 只在評估時有效，不會回寫資產。查詢不保留快取或訂閱，因此每次重新接取任務都會重新檢查。

## 編輯條件組合

在 Query 的 **Conditions** 加入列，選擇 **Condition Object**，再於 Condition 選擇具體條件子類與行內參數。第一列為 IF，後續列選 AND 或 OR；NOT 反轉該列，縮排選項建立括號群組。混合 AND／OR 時明確使用括號表達優先順序。

WorldConditions 會評估全部條件列，不提供短路承諾。空列表視為 true；已新增但未選條件、遺失物件、不支援的類型、無效運算子或縮排皆拒絕判定，不能因為另一列 OR true 而略過設定錯誤。支援最多 255 列，官方縮排深度為 0～3。

C++ 使用 `FRPGConditionQuery::Evaluate(Source, Context, Diagnostic)`；Blueprint 使用 **Evaluate Condition Query**。false 可能是條件不符或設定錯誤，後者提供 Diagnostic。Evaluate 不修改作者定義；同步回呼中的 GC 與遞迴深度有保護。

## Blueprint 與 Cook

結構內的隱藏 InstancedConditions 只用於讓 Blueprint 重建發現官方 FInstancedStruct 內的行內 UObject，會在序列化時從官方列同步，不能手動維護第二份條件。官方資料仍是唯一作者來源。保存時建立官方執行定義；Cook 移除作者列後仍保留判定資料，並保存原始列數／有效狀態，避免引擎略過空列後誤判成功。

RPGCore 公開依賴 WorldConditions，外掛需啟用引擎內建 WorldConditions；它的 WorldConditionsEditor 提供原生 Details 編輯介面，不需要在各消費模組重寫 customization。

行內顯示 Query 時，外層 UPROPERTY 使用平面 Category 搭配 ShowOnlyInnerProperties（Quest 使用 Conditions）；避免搭配階層分類，否則 UE Details 可能同時顯示 wrapper 與展開後的條件欄位。內部 InstancedConditions 不公開編輯。
