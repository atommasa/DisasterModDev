# 角色的可選 CombatComponent

ABaseCharacter 不會自動建立 UCombatComponent。需要戰鬥的角色，請在角色 Blueprint 的 Components 面板加入一個 CombatComponent，並設定原先使用的死亡／復活／受擊 Tag、Gameplay Event Tag 與 Token 容量。

角色在 PostInitializeComponents、父類別可能自動建立 AIController 之前查找已存在的元件。原本的 CombatComponent 唯讀欄位仍可供 C++／BP 使用，現在是 Transient 快取；未安裝時為 null。角色建立 CombatAttributeSet 時，也會查找元件，只有找到已註冊的元件才綁定死亡、復活與傷害事件。

- BP 預先安裝的元件可自動接線，不需要在 BP 再重複綁定屬性委派。
- 未安裝時仍可使用 ASC／AttributeSet，但不會自動安裝元件或執行原本由它管理的死亡／復活／傷害流程。
- 每個角色預先安裝至多一個 CombatComponent。此版本不提供遊戲途中新增／替換元件後的完整自動重綁。
- 沒有元件時，戰鬥進退場 Task 會失敗；Not In Combat Condition 也不會因此自動變成 true。非戰鬥 ST 應自行處理元件缺失。

原先由 C++ 建立的 CombatComp 已移除。既有戰鬥角色 BP 必須手動加入新元件，並確認舊元件配置及關卡實例覆寫；舊設定不保證自動遷移。現有 CombatComponent Getter 保留，不需為此次改動全面換掉節點。本次程式修改不會自動保存或新增生產 BP 元件。
