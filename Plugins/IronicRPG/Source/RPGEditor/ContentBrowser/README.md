# Content Browser 的 RPGId 排序

資料夾情境建立功能請見 [RPG Data Asset Wizard](RPGDataAssetWizard.md)。

## 使用方式

重新啟動編輯器後，進入 `/Game/DataAssets` 或任何子資料夾，Content Browser 會切換成 Columns，預設以 `RPGId` 遞增排序。這是專案實際使用的 `Content/DataAssets`，不包含其他位置恰好也是 Data Asset 類型的資產。

在該資料夾的 Content Browser 設定／View Options 選單，可使用 `RPGId (Ascending)` 或 `RPGId (Descending)`。同一資料夾內手動改排序不會被持續覆寫；換到另一個 DataAssets 子資料夾會重新採用預設遞增排序。

離開 DataAssets 範圍會還原該 Content Browser 進入前的檢視模式，以及各優先序的排序欄位與方向。每個瀏覽器獨立處理，包含浮動子視窗；正常關閉編輯器前也會還原。分類篩選、RPGId Reference picker 與其他 Asset picker 不套用此功能。

在範圍外選擇的檢視模式會同步保存，重新開啟編輯器仍沿用該選擇。離開 DataAssets 與正常結束時也會保存還原後的模式，避免暫時的 Columns 被當成一般資料夾的偏好。

多選路徑必須全部在 DataAssets 範圍內才會套用；混合其他資料夾、Collection、虛擬組織根節點或自訂資料來源不套用。`DataAssetsBackup` 等同前綴名稱也不會被視為子資料夾。

## 排序與限制

- 沿用 `URPGPrimaryAsset::GetAssetRegistryTags` 已提供的 `RPGId` 字母排序標籤，不另建立身分欄位或改寫資產。既有固定長度編號如 `c0000`、`c0001`、`c2000` 可正確排列。
- 子資料夾仍按 UE 原生規則置前並依名稱排列；相同 Id 或沒有可比較標籤的項目沿用 UE 原生後備規則。空資料夾可先選定預設排序。
- 使用者已接受進入範圍時自動切換 Columns。UE 5.8 的 `SAssetView` 只有在 Columns 更新多數資產類型，`FAssetViewSortManager` 又依該類型取得標籤比較方式；從純 Tile／List 直接選任意標籤可能只有選項變更而沒有實際排序。
- 不修改引擎、不重建整套資產瀏覽器、不新增 module／plugin 依賴。只在既有 RPGEditor 啟停 `FRPGContentBrowserSort`。
- 以 0.25 秒 ticker 發現真正 Content Browser 的 Slate Asset View，使用弱引用追蹤；跳過 picker／Details／Outliner／Graph 子樹。只在進出範圍、換路徑或明確選單操作時修改排序，等待原生篩選與欄位更新完成後套用。
- 檢視還原必須區分 UE 5.8 新版 Columns 與 List，兩者底層都是 `SAssetListView`。因此僅在模式讀取 helper 使用已匯出的 `IsCurrentViewType`（UE 標記為 internal）；升級引擎時需重新核對此 accessor。沒有存取 private 欄位或依賴記憶體配置。
- UE 5.8 的 `SetCurrentViewType` 寫入 AssetView config，但 Content Browser 啟動的 `LoadSettings` 仍讀取 `EditorPerProjectUserSettings.ini`。因此範圍外模式變更、離開範圍與正常結束時，用 `IContentBrowserSingleton::SaveContentBrowserSettings` 同步原生 browser 設定；只在有變更／生命週期邊界保存，不每個 tick 寫入，也不直接修改 private config。
- 這是編輯器呈現政策，不變更 RPGId Claim、分類、資產儲存或 Runtime。未保存的編輯器異常中止不保證執行正常結束還原。

## 驗證入口

Automation：`IronicRPG.RPGId.ContentBrowser.FolderDefault`。

測試掛載兩個真正的 Content Browser（其中一個在 native child window）與獨立 Asset picker，透過實際 Columns list 的 item source 核對保存資產的 RPGId 順序，並驗證遞減、不同資產型別、根／空資料夾、多路徑、前綴邊界、原排序還原與設定選單範圍。用 `-RPGSortBaseline` 執行相同測試會在測試程序內停用新服務，作為預期失敗的對照；此參數只由 Automation fixture 使用。

本次建置／紅綠對照／回歸證據見專案記憶 `Work/Sessions/2026-10-27--content-browser-rpgid-sort.md`。

模式保存回歸：`IronicRPG.RPGId.ContentBrowser.OutsideViewSurvivesRestart` 的 Tile／List／Columns 三個案例。以獨立測試 browser 名稱讀寫真正的 native ini，驗證進出 DataAssets、原生暫時保存 Columns 後還原、保存值與真正重建 browser；測試後清除自身設定前綴。測試專用 `-RPGSortRestartPhase=Write`／`Read` 可將同一案例拆成兩個 Editor 程序；Read 不重新指定模式，只讀前一程序寫入的設定。執行整套重啟驗證前先備份使用者 ini，所有 Editor 程序結束後還原。完整證據見 `Work/Sessions/2026-10-27--content-browser-view-persistence.md`。
