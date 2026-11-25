# RPG Data Asset Wizard

重新啟動編輯器後，在 Content Browser 的 Add／空白處右鍵選單或資料夾右鍵選單選擇 **RPG Data Asset Wizard**。全域捷徑已整合至 **Tools > RPGId Manager > Create RPG Asset**，使用 DataAssets 根目錄情境開放選擇類型；Tools 不再另列 Wizard。

## 資料夾與類型

| 啟動位置 | AssetType 選擇 | 建立目的地 |
|---|---|---|
| `/Game/DataAssets/Character` | 自動選 Character 並鎖定 | `/Game/DataAssets/Character` |
| `/Game/DataAssets/Character/Enemies` | 自動選 Character 並鎖定 | `/Game/DataAssets/Character` |
| `/Game/DataAssets` | 可選支援的類型 | `/Game/DataAssets/<AssetType>` |
| `/Game/UI` 等其他路徑 | 可選支援的類型 | `/Game/DataAssets/<AssetType>` |

依使用者決定，子資料夾啟動也一律放在類型根目錄。多選不同類型資料夾時停用入口並說明原因；混合一般資料夾與單一類型資料夾仍限制為該類型。無法辨識類型的資料夾開放選擇，但目的地仍固定為所選類型根目錄。

支援已註冊且具 Claim adapter 的原生 Item、Character、Appearance、Ability、MapMarker、Zone。SubZone 維持凍結，不能透過 Wizard 建立。類型清單核對 native class／AssetManager 註冊，不把舊設定的空 key 當類型，也不呼叫會修改設定的 `ScanRPGAssetTypes`。

## 建立行為

- 輸入資產名稱，會統一加上 `DA_`；已輸入 `DA_` 或舊 `PDA_` 時先去除該前綴。Display Name 可省略，預設取不含前綴的名稱。
- RPGId 可省略，之後在 Details 使用共同 Claim 介面。填寫時由 `FRPGIdClaimEditor` 執行正式 Claim，沿用格式、類型、號段與唯一性規則。Wizard 不直接寫 Id。
- Zone 先建立未 Claim 的草稿，再到 Details 設定 Level binding 並 Claim RPGId，避免繞過雙端綁定。Wizard 的 Zone Id 欄位停用並提示此流程。
- 同名目的地拒絕建立；Claim 失敗只丟棄本次新建且尚未保存的物件，不留下 public object／registry row，不影響原 owner。
- 成功後自動保存、同步 Content Browser 並開啟新資產編輯器。保存失敗會保留新資產並提示手動保存；只關閉自己的 Wizard，不關閉使用者其他資產分頁。

## 維護與驗證

實作位於既有 `RPGEditor/Private/RPGDataAssetWizard.*`（情境／建立服務）與 `SRPGDataAssetWizard.*`（Slate／ToolMenus）。後端建立時重新解析來源路徑，類型限制不只依靠停用下拉選單。使用 UE 的 `UDataAssetFactory`／AssetTools，沒有新增 module、Plugin 或依賴，也不修改引擎。

舊的未啟用 `RPGAssetEditor` 已於 2026-11-03 移除，包含舊 Wizard、factory、專用 Browser 與 Section 設定。有效建立入口只由 `RPGEditor` 維護，Id 寫入沿共同 Claim；勿還原舊 getter-copy Id 寫法。

Automation：`IronicRPG.RPGId.Wizard`，涵蓋實體／虛擬路徑、根目錄路由、類型限制、非法名稱／Id、Zone／SubZone 政策、真實 AssetTools 建立、共同 Claim／碰撞回滾、實際保存，以及 Slate selector／原生 Add 選單。保存測試只使用獨有 `DA_WizardTest_<GUID>`，結束時清除自身 fixture。

建置與回歸證據見專案記憶 `Work/Sessions/2026-10-27--rpg-data-asset-wizard.md`。
