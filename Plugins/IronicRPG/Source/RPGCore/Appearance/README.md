# 角色外觀第一版

## 建立外觀

在 `/Game/DataAssets/Appearance` 建立 `CharacterAppearanceAsset` DataAsset。沿用 RPG Id Claim 設定外觀 Id，類型為 `Appearance`、前綴為 `ap`，預設四位數字（例如 `ap0001`）。不要在檔案外直接修改 Id。

- `Whole`：Main Mesh 是完整可見角色，Material Overrides 可依 Material Slot Name 替換材質。
- `Modular`：Main Mesh 是主動畫／Leader Pose 驅動來源；Parts 各列指定唯一 Slot Tag 與 Skeletal Mesh。可關閉 Main Mesh Visible，僅顯示部件，此時主 Mesh 仍持續更新骨骼。
- `Expected Skeleton` 選配；首版要求主 Mesh、部件、角色現有 Mesh／AnimBP 使用同一 Skeleton，部件骨骼須匹配 Leader Pose 階層。不同骨架變身、Copy Pose 與 Mesh Merge 不在本版。
- `Covered Slots` 表示額外占用的精確槽位，不能與其他部件的 Slot Tag／Covered Slots 重複，也不能填自己的 Slot Tag。它提供衝突驗證，不會自動裁切身體或移除其他部件；請提供不穿模的模型。
- `Attachments` 是 Static Mesh 配件，Attachment Id 必須唯一；Parent Slot 留空表示主 Mesh，也可指定已存在的分件 Slot Tag。Socket Name 可留空或選有效 Socket／骨骼；Relative Transform 是配件相對偏移。配件和服裝部件不啟用 gameplay collision。
- `Visual Offset` 相對角色原本 Mesh 基準，不改 Capsule、移動或戰鬥射程。
- `Icon` 位於獨立 UI bundle，遊戲外觀資源位於 Appearance bundle。巢狀部件材質與配件有明確的 bundle／Runtime 載入列舉；不依賴載入 Character bundle 會自動展開所有外觀資源的假設。

Details 提供 Whole／Modular 條件顯示、列標題、相容骨架 Mesh 篩選、材質 Slot 與 Socket 選單。切換模式保留另一模式的作者資料，Runtime 只使用當前模式；請執行 Validate Assets 驗證必要模型、部件骨架、占位、材質及配件。完整外觀 Asset Editor／動畫測試 viewport 留待後續。角色資產 Capsule 預覽使用獨立 EditorPreview 角色與 Runtime AppearanceComponent 組裝整套外觀，包含主模型／分件材質與獨立 MID 參數、可見性、配件和 Visual Offset；修改角色定義或目前 Appearance（含 Undo／Redo）後延後刷新，不初始化 GAS／AI／角色存檔。

## 角色設定與 Blueprint

在 CharacterAsset 的 `Character > Default Data` 裡選擇 `Model Mode`：

- `Skeletal Mesh`：直接設定 `Skeletal Mesh`，不需要建立 AppearanceAsset，適合一般敵人。模型使用自身材質；需要材質參數、分件或配件預設時可改用 Appearance 模式。
- `Appearance`：設定 `Default Appearance`，使用限制為 Appearance 類型的 RPGId picker（例如 `ap0001`）。先在 `/Game/DataAssets/Appearance` 建立外觀並 Claim Id，AssetManager 依 Id 非同步載入外觀與其資源。空值、錯誤型別或未註冊 Id 會讓初始化失敗，不能默默當成簡易模式。

切換模式保留另一模式的作者設定；只有目前模式生效。`DefaultAppearanceId` 位於角色定義，`DefaultData.AppearanceId` 的保存選擇欄位不作第二個作者入口。新定義預設簡易模式；舊 DefaultAppearance 軟引用會保留 Appearance 模式並遷移為已 Claim 的 RPGId，舊欄位只作遷移相容，不在 Details 顯示。舊引用尚無法取得有效 Id 時仍保留，正常儲存時可載入解析，未批次改寫生產資產。首次外觀資源載入完成後才宣告角色初始化成功。

角色上有原生 `AppearanceComponent`，不需要手動安裝。呼叫角色 `Request Character Appearance(AppearanceId)`：

- 有效 Appearance Id：非同步載入並選擇該外觀。
- 空 Id：清除個人選擇，回到角色定義目前的 Model Mode；簡易模式回到直接指定的 Skeletal Mesh，Appearance 模式回到 Default Appearance RPGId。
- 回傳 true 只表示請求已接受，已載入的資源也可能立即完成。先綁定 `AppearanceComponent.OnAppearanceRequestFinished`，再發請求，以 `bSucceeded`／`Error` 判斷結果。
- Id 型別錯誤、找不到 Id、角色尚未初始化或已離開遊戲會直接回 false。Montage 播放時亦拒絕；非同步完成當下若開始播放 Montage，請求會失敗並保留原外觀。呼叫端安排安全時機重試，系統不自行排隊。
- 取消／被新請求取代也會以失敗結案；結果 Id 為已指定／解析出的外觀 Id。跟隨預設時通知可回傳該預設資產 Id，但存檔仍保存空 Id。

成功才更新 `CharacterSaveData.AppearanceId` 並清除舊 `CharacterMesh`；失敗保留原顯示與原選擇。換裝不重跑 SetCharacterData、不重授技能、不重啟 AI，也不更動角色初始化世代。A→B→C 用獨立序號阻擋遲到回呼，Actor／Component 結束時取消並釋放。

## 保存與相容

保存的是明確選擇的 `FRPGId`，不是 Runtime Mesh components。既有 SaveGame struct 使用新增欄位的 tagged serialization，保留原 CharacterMesh 名稱／型別；舊保存的非空 Mesh 優先保留原選擇，直到明確換裝成功。新角色採 Appearance 模式時不種入未啟用的簡易 Mesh；簡易模式保留原 CharacterMesh 名稱與型別作為直接模型設定。這不是重新編碼舊 slot，也未批次保存生產資產。

`Appearance` 已接入 ordinary Claim、原生身分 validator、AssetManager 類型／前綴與 AlwaysCook 規則；外觀 Id 保存沿既有 FRPGId migration 規則。外觀引用同樣受既有 reference audit／release 身分政策約束。上線後改 Id 必須走既有版本遷移流程，不可視為只改外觀檔名。

現有 CharacterSubsystem 只保存受管理角色；相同 CharacterId 的世界 NPC 仍沒有個別狀態 provider，本功能不增加世界 NPC 個別換裝存檔。Travel／換角沿既有保存和重建流程。

本版不含逐槽玩家選擇／染色存檔、獨立 Part DataAsset、劇情覆寫 stack、Chooser 選造型或專用外觀 viewport。

## Material Instance 參數

Material Overrides的Material型別是UMaterialInterface，可引用Material或MI。主模型與分件的每筆覆寫在套用時都建立獨立、Transient的UMaterialInstanceDynamic，Outer為該Mesh Component；不同角色、不同部件／材質Slot不共用MID，也不修改來源Material／MI。再次換裝會重建MID，先前數值不殘留；沒有Material Override的slot仍使用Mesh原材質。

Material Overrides 的 Parameters 現在與 DialogueTransitionStyle 統一使用 FMaterialParameterOverrides；不再各自維護參數型別或專用編輯面板。共用 struct、metadata 與 Runtime 範例見 [共用材質參數工具](../Materials/README.md)。舊平鋪參數陣列在載入時搬入 Parameters，新欄位已有相同身分時保留新值，不需立即批次重存資產。

選取來源材質後，展開該 Material Overrides 的 Parameters，即可看到來源與繼承鏈公開的參數：

- Scalar：浮點數。
- Vector：Linear Color／RGBA，使用UE原生顏色編輯器。
- Texture：貼圖軟引用，納入Appearance的非同步載入與bundle；載入成功後才提交換裝。來源有預設貼圖時亦驗證Texture型別，避免Cube誤填2D。

預設不勾選時顯示並繼承來源MI目前值；勾選後才在Appearance保存一筆獨立覆寫，初值取來源MI（含繼承鏈），不直接取母材質原始值。取消勾選或Reset會刪除該筆覆寫、恢復繼承。支援Undo／Redo，單純開啟Details不會把全部預設值寫入資產。若修改來源材質圖後需要更新參數清單，可按Refresh Parameters；更換Material欄位亦會重建清單。

參數以FMaterialParameterInfo（Name／Association／Index）識別，支援同名global／layer／blend的區分。更換來源後仍相容的明確覆寫保留；已刪除、改名或改型的參數保留為Unavailable並提供Remove按鈕，不會悄悄遺失。Validate Assets與Runtime都拒絕未知／重複／型別錯誤、非有限數值及未載入貼圖，失敗保留原外觀。母材質layer重排後應重新檢查對應，沒有GUID自動重新映射。

Static Switch／Static Component Mask需編譯材質變體，會列出但不可作MID覆寫；DoubleVector、Font、TextureCollection、RVT、SparseVolumeTexture等此版也僅列出為source-only，未實作其Appearance覆寫。需要這些值時使用適當的來源MI資產；不要把static參數當成Runtime動態開關。

以上值保存於Appearance資產，角色存檔仍只保存AppearanceId。遊戲途中直接修改某個MID只影響該角色／slot，不會寫回Appearance，也不自動保存為玩家染色資料；下次換裝／重建會重新採用外觀預設。
