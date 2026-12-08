# Content Browser 的 RPGId 排序

資料夾情境建立功能請見 [RPG Data Asset Wizard](RPGDataAssetWizard.md)。

## 使用方式

重新啟動編輯器後，進入 `/Game/DataAssets` 或任何子資料夾，Content Browser 預設以 `RPGId` 遞增排序。縮圖、列表及欄位三種檢視都可排序，並沿用當下選擇的展示模式。範圍為專案的 `Content/DataAssets` 資料夾。

在該資料夾的 Content Browser 設定／View Options 選單，可使用 `RPGId (Ascending)` 或 `RPGId (Descending)`。同一資料夾內手動改排序不會被持續覆寫；換到另一個 DataAssets 子資料夾會重新採用預設遞增排序。

離開 DataAssets 時還原進入前的排序欄位與方向，展示模式沿用當下的選擇。每個 Content Browser 各自處理，包含浮動子視窗。範圍內外的展示模式變更都會同步到原生設定。RPGId Reference picker 與其他 Asset picker 沿用自己的排序。

多選路徑必須全部在 DataAssets 範圍內才會套用；混合其他資料夾、Collection、虛擬組織根節點或自訂資料來源不套用。`DataAssetsBackup` 等同前綴名稱也不會被視為子資料夾。

## 排序與限制

- 沿用 `URPGPrimaryAsset::GetAssetRegistryTags` 已提供的 `RPGId` 字母排序標籤，不另建立身分欄位或改寫資產。既有固定長度編號如 `c0000`、`c0001`、`c2000` 可正確排列。
- 子資料夾置前並依名稱排列。資產依 RPGId 排序，未設定 RPGId 的資產排在後面。同 ID 或皆無 ID 時用顯示名稱和路徑決定順序。空資料夾也可選擇排序。
- 三種檢視共用 `SAssetView` 的資產清單。RPGEditor 使用 UE 5.8 的實驗性每檢視 `SetAssetSearchOverride`，在 DataAssets 中依所選原生排序欄位接管 RPGId 的比較。原生搜尋和篩選結果會照常發布。若另一套功能已註冊 Content Browser 的搜尋覆寫，RPGEditor 將讓出此入口。
- 以 0.25 秒 ticker 發現原生 Content Browser，弱引用追蹤其 Asset View。進出範圍、換路徑或使用選單時設定排序。Columns 因搜尋結果暫時失去 RPGId 欄位而重設成預設名稱排序時，篩選完成後會恢復 RPGId。
- UE 5.8 新版 Columns 與 List 都可由 `SAssetListView` 顯示，因此用 `IsCurrentViewType` 判斷何時需保存。變更展示模式與正常結束時以 `IContentBrowserSingleton::SaveContentBrowserSettings` 同步原生設定。升級引擎時需核對該 accessor 與實驗性搜尋覆寫介面。
- 這是編輯器呈現政策，不變更 RPGId Claim、分類、資產儲存或 Runtime。未保存的編輯器異常中止不保證執行正常結束還原。

## 驗證入口

Automation：`IronicRPG.RPGId.ContentBrowser.FolderDefault`。

測試掛載兩個原生 Content Browser（其中一個在浮動子視窗）與獨立 Asset Picker，直接讀取 Tile、List、Columns 使用的項目清單。案例涵蓋 RPGId 升降冪、原生搜尋、檢視切換、不同資產類型、根目錄、空資料夾、混合路徑、前綴邊界及範圍外排序還原。

建置與回歸證據見專案記憶 `Work/Sessions/2026-11-27--dataassets-sort-all-views.md`。

`IronicRPG.RPGId.ContentBrowser.OutsideViewSurvivesRestart` 的 Tile、List、Columns 三個案例驗證 DataAssets 的實際順序、選擇的模式、原生 ini 及重建瀏覽器。測試專用 `-RPGSortRestartPhase=Write`／`Read` 可把驗證分成兩個 Editor 程序。Write 在 DataAssets 內保存，Read 直接從相同的隔離 ini 讀回。使用測試專用 ini 與 `UserDir` 保護正式偏好。
