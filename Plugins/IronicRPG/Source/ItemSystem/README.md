# ItemSystem 物品系統

物品專屬執行邏輯與測試位於 ItemSystem；RPGCore 保留 Asset／Fragment／UseAction、裝備純資料等共用基礎型別。C++ 使用端須依賴 ItemSystem，公開標頭路徑為 Inventory/ 與 Equipment/。ItemSystem 私有依賴 CharacterSystem，後者不反向依賴 ItemSystem。

操作結果僅 Success／Failed／Cancelled；具體失敗原因由 Diagnostic 說明。舊 RPGGameplay 反射型別與舊失敗 enum 值透過 CoreRedirects 對應新型別／Failed。庫存 SaveModules key 與 schema 不變。

取得 Game Instance Subsystem → Inventory Subsystem。這是玩家／隊伍共用庫存，Counted 物品及普通裝備保存 Item RPGId → 數量，Instanced 物品逐件保存 GUID、Item RPGId 與配對 Tag。

## 編輯物品

沿用現有 UItemAsset／Item RPGId Claim。設定 Category Tags、Storage Mode 與 Fragments。Counted 的 Stackable 供 UI 決定是否合併列，Instanced 固定不可堆疊。Fragment 可行內新增 Item World Visual、Item Use、Item Equippable；重複功能、空項與缺失的使用 Action Class 會被 Data Validation 與執行時拒絕。

World Visual 的 Mesh 是軟引用；庫存不自動生成拾取 Actor 或 UI，也不因獲得物品載入所有模型。UI 可利用既有 RPGAssetLibrary 載入定義，再使用 Find Fragment By Class。

## 獲得、移除與使用

- 一般 BP 建議使用 **Request Item Operation**：Inventory、Operation（Add／Remove／Use）、ItemId、Quantity、Context；Completed 提供 Code／Diagnostic／QuantityChanged。Use 的 Quantity 必須為 1。
- AddItem／UseItem 為已載入定義的同步入口；未載入定義時回 Failed，Diagnostic 提示改用上述非同步節點。RemoveItem 不需要定義已載入，允許移除存檔中已不再存在定義的物品。
- GetItemCount、GetAvailableItemCount、GetInventorySnapshot 為查詢；Snapshot 是副本。Owned 包含已裝備份額，Available 扣除所有 CharacterDataMap 角色的槽位占用，包含未上場及不在隊伍的角色。Remove／Use 只使用 Available。
- 只接受正數，移除不足整筆失敗、零數量 key 刪除、加法溢位拒絕。查無定義不能獲得或使用。
- Cancel 只取消該請求，不取消其他消費者共用的資產載入。資產等待不保留數量、不承諾成功；實際提交前重驗。讀檔或 Deinitialize 後的舊回呼不能更改新狀態。

## 使用效果

建立 UItemUseAction 的 Blueprint 子類，覆寫 Execute，從參數取得 Item、Context.User 與 Context.Target，執行效果後回傳成功。再將此 BP 類別填到 Item Use Fragment 的 Action Class。

每次使用都建立獨立 Action，Fragment 只讀定義；例如治療行為可在 BP 查目標 ASC／生命值，不能使用時直接 false，成功施加效果後 true。User／Target 必須明確提供且屬同一 GameInstance；自用時兩者填同一角色。

bConsumeOnSuccess 開啟時只在 Execute 成功後扣一份；關閉可建立重複使用道具。失敗前不能留下外部副作用。Execute 為同步函式，不支援 Latent／等待動畫／多效果自動回滾，也不得在函式內觸發存讀檔、切換世界或銷毀執行中的系統。需要這些流程時另設具明確 commit 點的操作。

## 事件與存檔

OnItemCountChanged 帶 Id、OldCount、NewCount、Reason；OnItemUsed 只發成功使用。提交後通知，通知及同步效果執行期間的重入 mutation 回 Failed 並以 Diagnostic 說明忙碌原因；需要接續操作時排到下一個遊戲迴圈。UI 查詢仍可讀完整快照。

ISaveable 自動加入現有 SaveGameSubsystem；FInventorySaveData 寫入 schema 2，保存 ItemCounts 及 ItemInstances，並讀取 schema 1 的純數量資料。未識別但格式有效的 ItemId 原樣保留，不自動載入定義。讀檔替換全部狀態，缺少 module 的舊檔清空；不發獲得／使用事件，只發 OnInventoryRestored 與 provider completion。Restored 回呼可重讀快照；所有 providers 完成後才可開始玩法 mutation。

負數／零數量、錯類型 Id、錯資料型別與不支援 schema 拒絕提交，保留舊快照並封鎖操作，透過現有 ReportProviderLoadFailed 回報；下次有效 Load 可恢復。存檔主 envelope 版本與 RPGId 遷移流程未改。

## 驗收

Automation：IronicRPG.Inventory、IronicRPG.Equipment。人工 BP／PIE：編輯物品與角色槽位、掛上 Component，驗證 Socket／模型、獲得→穿脫→Save／換 slot／Load；再驗 Use Fragment 成功／拒絕與行內 Fragment 重開。是否完成人工驗收以交付紀錄為準。

## 裝備作者設定

1. 在 Project Settings → Ironic → Equipment 的 Slot Types 集中登錄槽位 Tag 與顯示名稱，例如 `Equipment.Slot.MainWeapon`。Tag 是穩定引用，顯示名稱可單獨調整。
2. CharacterAsset 的 Equipment 依 Settings 自動列出所有 Slot；勾選角色支援的位置後設定 Socket Name、Visual Transform 及 Default Equipment。Socket 空白掛角色主 SkeletalMesh 根部；具名 Socket 必須存在。角色不能自行新增槽位類型，未勾選的位置不可裝備。
3. ItemAsset 加入 Item Equippable Fragment。用 Allowed Slots 勾選物品支援的槽位，並用 Equipment Tags 標示武器類型或特性。Allowed Slots 採精確匹配。
4. 需要模型時加入 Item World Visual Fragment 並設定 Static Mesh；無模型的裝備仍可占用槽位。屬性加成使用 Item Attributes Fragment，見下節；尚不支援 SkeletalMesh 裝備、換材質、裝備授予技能或將個體裝入裝備槽。
5. 新角色預設裝備只在 CharacterAsset 各 Slot 的 Default Equipment 設定。角色 Blueprint 可選裝 EquipmentComponent；無 Component 仍能保存配置與占用庫存，不會自動補上 Component。

Details 開啟時不新增角色資料；勾選、預設裝備及物品允許槽位支援 Undo／Redo。角色取消槽位支援會一起清除該角色資產的預設配置，不改既有玩家存檔。多角色同時選取時請分別編輯裝備配置。

在已啟用的角色槽位設定 **Required Item Tags** 及 **Tag Match Mode**。Any 需要命中任一 Tag，All 需要命中每一項且為預設值。空條件只比對槽位。物品的子 Tag 可滿足較廣的父 Tag 條件。武器類型與特性可在 **Project Settings → Gameplay Tags** 登錄為 `Equipment.Compatibility` 的子 Tag。

Default Equipment 選取時驗證該物品為符合槽位條件的 Counted ItemAsset。改動槽位條件後可用 Character Asset 的 Data Validation 再查核現有預設裝備。

若 Settings 移除仍被引用的 Slot，角色顯示 Unregistered 列、物品保留該選擇供取消；驗證及 Runtime 拒絕不合法引用，不自動刪除資產或存檔資料。可恢復登錄或明確清除舊配置；已有 Slot Tag 不應任意改名。第一版已作者設定的 Slot 也須先在 Settings 登錄，原資產與保存格式未改。

玩家新角色的預設裝備會一次性加入 Owned 並占用，無須另外把同一份裝備寫進初始背包。場景 NPC 沿角色預設套用模型，不取得玩家背包物品；世界 NPC 的個體存檔尚未實作。Component 沒有第二套 Default Equipment。

## 穿脫與準備

- 玩家角色建議 BP 使用 **Request Equip Item**：Inventory、CharacterId、Slot、ItemId；會非同步載入角色／物品定義及模型，再提交穿戴，Completed 沿用 Success／Failed／Cancelled。Cancel 只影響該請求，等待載入時不預留物品。
- Inventory.EquipItem 為已載入資產的同步入口，支援未生成的受管理角色；Inventory.UnequipItem 同步卸下。Component 提供同名便捷入口；場景 NPC 的同步穿脫只改自己的配置，不消耗玩家庫存。冷資產應先載入再呼叫 NPC 入口。
- 穿戴成功不改 Owned，替換會釋放原份額、占用新份額；失敗保留原配置。卸下不銷毀物品。Pawn EndPlay 清該 Component 的模型及屬性效果，不卸除持久裝備。
- OnEquipmentChanged(CharacterId, Slot) 是一般穿脫提交事件。UI 重讀 GetCharacterEquipment 與 Available；OnInventoryRestored／OnEquipmentPrepared 用於重建快照，不偽裝成獲得或普通穿脫事件。
- 先等待角色 IsCharacterDataInitialized，再等待 Inventory.IsEquipmentReady／OnEquipmentPrepared；有 Component 的 Actor 另等其 IsEquipmentReady／OnEquipmentReady。這版不會自動阻擋戰鬥或延長 Loading Screen，呼叫端按需要接這些訊號。

SaveGame providers 全數完成後自動 PrepareEquipment，驗證全角色配置與持有量並準備資產。原生程式若直接加入 CharacterDataMap，需呼叫 PrepareEquipment；正常新遊戲與角色 ready 已接上。重複請求、讀檔及 EndPlay 使用 revision 隔離過期回呼。

## 裝備保存與失敗處理

FCharacterSaveData.Equipment 保存 Slot Tag → Item RPGId，由 CharacterSaveModule 持久化；InventorySaveData 仍只保存總持有數。模型不保存，由可選 Component 重建。裝備操作經狹窄 SetCharacterEquipment 同步目前 Actor，不重新初始化屬性或技能；角色快照保留資料層的權威配置，防止讀檔時舊 Pawn 退休覆蓋新配置。

只有新 CharacterAsset.GetDefaultData 建立 bPendingInitialGrant；全部配置及數量通過驗證後，一次提交授予並清除標記。準備前保存會保留該待授予狀態。舊檔缺 Equipment 時保持空白，不依現在的預設補發；玩家卸空後重載也保持空白。

引用失效、槽位不合法或持有數不足時，OnEquipmentPrepared 回 Failed／Diagnostic，封鎖一般庫存操作，保留原資料，避免靜默刪裝備或憑空補物品。已完成初始授予的非法配置可用 UnequipItem 移除引用後重新驗證。具名 Socket 若只有離線角色尚無 Actor 可驗，會在 Component 準備時回報失敗。

讀取舊存檔時依目前資產條件驗證，錯配診斷包含角色、槽位和物品 ID。替正式角色啟用條件前，先為相容物品補 Tag 並驗證預設裝備及既有配置。

## 裝備屬性加成

ItemAsset 加入 **Item Attributes** Fragment，在 **Modifier Formulas** 設定 Modified Attribute、Modifier Op 與 Formula，與技能共用 FAbilityModifierFormula。裝備第一版僅接受 Add (Base)／Additive；此 GAS 名稱不代表改角色 BaseValue，效果仍是可卸除的 Infinite modifier。

- 固定攻擊加20：選 Attack，Terms 留空，Base Bonus 填20。
- 攻擊基底的10%再加5：Terms 加 Attack、Coefficient填0.1，Base Bonus填5（基底100時結果15）。
- 公式為 SUM(屬性 × Coefficient + FlatBonus) × BaseCoefficient + BaseBonus。Coefficient／BaseCoefficient 支援 CurveTable，裝備固定以等級1取值。

裝備 Source／Target 均為穿戴者，讀 BaseValue，排除裝備或 Buff 的 CurrentValue。Effect Type Tag 本版不套技能傷害／治療的 rounding 政策，結果保留浮點。空清單或結果0不產生 GE。

角色必須事先具備對應的 RPGAttributeSet；沿原有角色預設屬性或角色 BP 的 AttributeSets 初始化即可。穿戴不會把物品的 AttributeSet 移植到角色，也不建立同類型的重複 AttributeSet。缺少目標 AttributeSet 時回 Failed 並保留原裝備；離線角色等產生實際 Actor 後才驗套用條件。

Modifier Formulas 拒絕無效屬性、非 RPGAttributeSet 欄位、重複輸出、非加法及非有限係數／結果；Terms 輸入也須存在。Health／SpiritEnergy 等已有 MaxClamp 映射的當前狀態不作裝備加成，改設定 MaxHealth／MaxSpiritEnergy；治療、消耗及經驗取得沿 Item Use Action／Instant GE。

Component 每槽位建立自己的 Infinite、非 Periodic、非堆疊 GE Spec；定義在建立時配置完成，之後不改動、不修改共享 GE 資產或 CDO，作者不必另建 GE 資產。相同 ItemId 裝兩個槽位獨立計算與移除；相同配置的 Refresh 保留既有 handle。卸裝／初始化取消／EndPlay 只清自己的效果，其他 Buff 留存。普通穿脫仍按既有政策保留生命／能量百分比，但以更換完成後的最終上限只計算一次。

角色保存仍讀 BaseValue：Base Attack100＋裝備20＋Buff10＝Current130，存100；永久成長5後存105。固定裝備加成從 ItemAsset 重建，不保存 GE 或加成後統計；耐久／強化／詞綴與 bIsSaveable 的個體保存語意留給未來 ItemInstance。本輪沿既有庫存單機範圍，未擴多人同步。

舊 Modifiers 保留隱藏序列化欄位，PostLoad 自動轉為空 Terms＋BaseBonus 的 Modifier Formulas，不自動存資產；原型 AttributeSet 欄位仍已移除。bIsSaveable 保留原始序列化／BP讀取，不會啟用尚未實作的物品個體保存。

## 資源恢復與準備完成

讀檔／角色重建時，先恢復角色基底及已保存的生命／能量，Component 延後資源最終 clamp，直到裝備上限套用完成。此過程抑制上限變化的比例調整：保存 HP130、基底 MaxHP100、裝備後150，載入仍是130／150，不會先被夾成100或再被放大。新角色使用角色資產預設資料初始化時，首次套裝會保留資源比例：50／100 加成後上限150則成75／150，滿血100／100則成150／150。生命與能量都按全部裝備生效後的最終上限調整一次，Refresh 不重複放大；讀檔仍保留已保存的實際值。沒有 Component 則依角色自己的上限完成限制。

Core 的 DeferAttributeResourceRestoration 回傳帶世代檢查的完成 delegate，供可選持久修飾等待資源；舊回呼不能完成新一次角色還原。自訂 AttributeSet 可用 IsResourceAttribute 明確指定資源欄位，GetMaxClampAttribute 提供其上限。內建僅將 Health／SpiritEnergy 列為資源，不會把尚未結算的經驗值當生命值截斷。

OnEquipmentReady 成功表示模型、屬性效果與該 Component 的恢復流程已完成；沒有自動接戰鬥或 Loading Screen gate。GAS 屬性變更回呼可能發生在更換途中，存檔及接續穿脫請等操作返回或 OnEquipmentReady，不要在屬性回呼中重入存讀檔。型別驗證、失敗替換、角色／Component 結束均保留既有資料責任。


## 公式重算

穿脫／Refresh 時計算公式，結果相同保留 handle。URPGAttributeSet.PostAttributeBaseChange 原生通知合併為下一個 World Timer tick 重算，只監聽實際輸入；Buff current 變化不重算，Override 掩蓋的永久 base 成長仍會通知。可在成長操作返回後呼叫 RefreshEquipment 同步更新。暫停期間須等待 World Timer 恢復，沒有同幀更新保證。輸入只允許無 MaxClamp 的 RPG 屬性，不允許 Health／Energy／CurrentExp 等狀態，避免資源比例回授。

初始化／讀檔仍按既有流程重建與恢復資源；EndPlay／失效解除監聽及 timer。普通裝備不保存公式結果，仍保存角色本體 BaseValue、庫存與槽位引用。


## 個體獎勵與互動

1. 在共用 ItemAsset 將 **Storage Mode** 設為 **Instanced**，配置既有 Use Fragment 的 Action Class 與 Consume On Success。UI 讀 Stackable 時會取得有效值。個體列使用 **Get Item Instances**，以 GUID 選取，普通數量列仍使用 Get Inventory Snapshot。
2. 戰利品／任務獎勵使用 **Loot Data**，選 ItemId 與 Interaction Tag，例如鐵鑰匙與 `Item.Interaction.WestGate`。先在 Gameplay Tags 登錄配對 Tag。每個個體條目表示一件，純數值個體可留空 Tag。Counted 條目填 Amount。切換模式後若還有舊 Tag 或非 1 數量，Details 會保留該欄位供清理。
3. 獎勵來源選定實際發放條目後呼叫 **Request Grant Loot**。Completed.Result.InstanceId 可用來讀回新個體。Loot Rate 由獎勵來源在呼叫前結算。地面掉落可在載入定義後呼叫 **Create Loot Instance** 並保存結果，拾取呼叫 **Receive Item Instance** 移入同一 GUID 與 Tag。
4. 在門既有的 **InteractableComponent → Interaction → Item Requirement** 填 ItemId 與 Interaction Tag。兩欄留空表示普通互動，填寫任一欄時須一併設定另一欄。門的 OnInteractionRequested 可作為鑰匙使用入口。可用 **Find Matching Item Instances** 找可用鑰匙。呼叫 **Request Use Item Instance**，帶選好的 GUID 及 User／Target。系統確認同一持有個體的兩欄精確相符，才將 Inventory 填入的 Context.Instance 交給 Use Action。Use Action 依門的邏輯嘗試開門，成功回 true 才會依消耗設定移除該件。
5. 一次性來源持久保存領取或未拾取掉落的狀態，成功交付後才提交領取，並在提交後觸發存檔。現有 FLootData 提供資料配置，本版由寶箱／戰利品／任務 BP 呼叫上述入口。Inventory 拒收仍在持有的重複 GUID，已消耗掉落的重入由來源領取狀態擋下。

如需在焦點提示及互動開始前檢查是否持有鑰匙，在 **InteractableComponent → Interaction → Conditions** 加一列 **Condition Object → Has Matching Item Instance**，填同一組 ItemId 與 Interaction Tag。**Conditions Unavailable Text** 可設定鎖門提示，並以 **Unavailable Presentation** 選擇隱藏或顯示停用。條件只檢查持有，可與其他共享條件組成 AND／OR／NOT。需要用鑰匙的分支照第 4 步設定 Item Requirement 並使用選定 GUID，成功後才消耗。

兩件同 ItemId 同 Tag 的個體均能滿足同一要求，GUID 各自保存。Inventory.OnItemInstanceChanged 提供新增、移除或消耗事件；讀檔沿用 OnInventoryRestored。已發行物品如要在 Counted 與 Instanced 之間切換，需遷移舊持有及裝備資料。普通數量 API 與個體 API 分開，裝備槽第一版使用 Counted 物品。
