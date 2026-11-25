# 屬性保存規則

所有標記 SaveGame 的 FGameplayAttributeData 都保存 **BaseValue**，沿用既有 FCharacterSaveData.Attributes，不新增另一份屬性表或改存檔 schema。

- 攻擊、防禦、上限與永久成長：保存目前基底。
- Health／SpiritEnergy 等資源：Instant 傷害、治療、消耗已反映於 BaseValue，因此保存消耗後的狀態。
- Duration／Infinite GE 的加法、乘法、Override 等活動 modifier 不會變成永久基底。直接讀取 GetBaseValue 即可，不須移除、暫停或重套 Buff。
- Instant GE、SetNumericAttributeBase 或其他直接修改基底的行為會被保存；如果把「暫時 Buff」做成這種形式，保存層無法從一個數字反推出原值。可卸除裝備與暫時加成應使用持續 modifier。

例：Base Attack100＋持續 Buff20→Current120，保存100。Buff 期間永久增加5後，Base105／Current125，保存105；Buff 移除後105。生命100受傷30後，保存70，不會讀成初始滿血。

SaveAttributesTo 是共同擷取入口，ABaseCharacter.GetCharacterData、角色快照、存檔／離場資料沿同一規則。保存不移除 GE、不觸發屬性 setter，也不改變當前顯示值。

LoadAttributesFrom 對已註冊 ASC 的 AttributeSet 使用 SetNumericAttributeBase，讓 GAS 重新計算當前 modifier；沒有 ASC 的資料物件則直接恢復 base/current。初始化 guard 抑制本組 MaxValueChanged 的比例調整，重複 Load 不會讓同一 Buff 疊加。

CombatAttributeSet 的 Instant GE 後置 clamp 針對基底計算，不能把 GetAttack／GetHealth 等含活動加成的 getter 再寫回 BaseValue。受傷／治療通知仍使用實際當前值。

舊存檔格式仍可讀取，不自動覆寫 slot；若歷史數字已包含 Buff 或曾被錯誤固化，沒有來源資訊可可靠扣回，本次不推測修復舊數字。

裝備上限整合由 ItemSystem 的可選 EquipmentComponent 完成，操作見 `Source/ItemSystem/README.md`。ABaseCharacter 提供依初始化 generation／weak owner 的 DeferAttributeResourceRestoration completion；角色資料完成且參與者全完成後，才呼叫 ClampRestoredResources。沒有 Component 則直接依本體上限 clamp。

FRPGAttributeRestoreScope 在裝備效果替換期間抑制 MaxValueChanged 的資源比例回呼。讀檔保留已讀取的絕對資源，先套裝備再 clamp；新角色使用資產預設資料時，首次套裝與普通穿脫都按最終上限調整一次比例。Core 從原始初始化 request 保留首次預設資料狀態，套用成功後完成狀態，避免 Refresh 重複放大。IsResourceAttribute 明確標記 Combat Health／SpiritEnergy，避免把帶升級上限的 CurrentExp 當作生命資源截斷。新增 RPG 資源型別須自行覆寫此函數及上限對應。仍不保存／還原活動 Buff 清單。

Automation：IronicRPG.RPGCore.AttributePersistence，使用真實 GAS GE 驗加法／乘法、Buff 期間永久成長、生命／能量消耗、直接資源 modifier、保存不動 GE、序列化往返與活動 GE 下重複讀檔。

裝備公式透過 URPGAttributeSet.OnAttributeBaseChanged 原生通知追蹤輸入（PostAttributeBaseChange）。只在 base 數字改變時通知；EquipmentComponent 合併到下一個 World Timer tick 重算，不在 GAS 回呼中重入。Override 隱藏 current 變化時仍可觀察成長。直接 Init setter 不屬運行時成長通知入口，永久變動沿 SetNumericAttributeBase／Instant GE。
