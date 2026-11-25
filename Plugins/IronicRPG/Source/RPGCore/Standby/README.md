# 角色閒置小動作

`UCharacterStandbyComponent` 負責資格、等待計時與自己發出的 Montage 請求。不 Tick；既有事件只喚起統一重評估，並以完整快照反映目前狀態。

## 角色 Blueprint 設定

1. 在角色加入 CharacterStandbyComponent；保留原有元件時不需重加。
2. 設定 `StandbyAnimTag`，讓角色 CharacterAsset 的 AnimationTable／ChooserTable 以該 Tag 選出 Montage。CT 設定與播放入口見 `RPGAI/StateTree/README.md`「以 Tag 請求角色 AnimMontage」。
3. 設定 `MinStandbyInterval`／`MaxStandbyInterval`（秒）；Min 必須大於 0、Max 不小於 Min。預設為 20～40 秒。
4. `bStartStandbyWhenBeginPlay` 預設 true。初始化就緒且規則符合後，自動開始完整等待；到期會重新驗證資格才請求動畫。
5. 依遊戲政策編輯 `RequiredTags`／`BlockedTags`。可用 `SetStandbyTagQueries` 在執行中替換整份規則。

移動、落地、ASC Tags、個別戰鬥旗標、交戰群組、隊伍名單、控制權及角色資料初始化已有原生接線。移除舊 BP 中因上述狀態呼叫 StartStandby／EndStandby 的接線：這兩個函數現在代表整體啟用／停用，狀態事件不會自行撤銷明確停用。

## 規則與暫時 Tags

每次評估複製 ASC OwnedGameplayTags，再映射以下原生事實；這些 `Standby.Fact.*` Tags 不寫回 ASC，不需要套 GE。保留此命名空間給映射器，ASC／外部 suppression 傳入同命名空間也不會覆蓋它。

| Tag | 來源與含義 |
| --- | --- |
| `Standby.Fact.Ready` | 角色資料完成、已註冊 movement／ASC、戰鬥 provider 已就緒，且不在換資料期間 |
| `Standby.Fact.HasMovementInput` | MovementComponent 的輸入快照，玩家／AI 均適用；不查速度 |
| `Standby.Fact.Grounded` | MovementMode 為地面移動 |
| `Standby.Fact.Airborne` | MovementMode 為 Falling |
| `Standby.Fact.InCombat` | 自身已在交戰群組，或 registered CombatComponent 明確進戰 |
| `Standby.Fact.PartyInCombat` | 包含此角色的真實 CharacterSubsystem 隊伍有成員加入交戰群組，包含自己 |
| `Standby.Fact.PlayerControlled` | 目前 Controller 是 PlayerController，不要求 PlayerState 已建立 |
| `Standby.Fact.Suppressed` | 至少一個有效來源持有 suppression handle |

預設 Required 為 Ready **且** Grounded；Blocked 為任一 HasMovementInput、InCombat、Suppressed，或 ASC 的 `Character.State.Dying`／`Dead`／`Reviving`／`HitReact`／`ActivatingSkill`。

預設只阻擋自身參戰。若隊友參戰也不能待機，在 Blocked 的 Any Tags 加入 `Standby.Fact.PartyInCombat`。若僅玩家應執行，在 Required 的 All Tags 加入 `Standby.Fact.PlayerControlled`。保留原有其他條件；`SetStandbyTagQueries` 是替換，不是附加。

空 Required 視為無需求，空 Blocked 視為無阻擋；清空 Required 也會移除 Ready／Grounded 保護。Query 使用 UE GameplayTagQuery 的階層匹配，例如要求父 Tag 可匹配子 Tag。動畫 Tag、有限且有效的等待間隔與 BlendOutTime 為固定設定檢查，不受空 query 取消。

## 擴充情境

- **已是 ASC Tag 的狀態**：把 Tag 加入規則即可，既有 generic tag event 會自動評估。
- **尚無 Tag 的可查原生狀態**：在來源映射／訂閱處加入事實與可靠變更通知。資格評估器及計時流程不用增加此情境的 if／switch。
- **對話／選單等暫時占用**：開始時 `AcquireStandbySuppression(Source, Reason)`，保存回傳 FGuid；結束時用相同 Source 與 handle 呼叫 `ReleaseStandbySuppression`。多來源或同來源多 handle 可以重疊；最後一個釋放才恢復。Reason 可為空，或額外加入快照的自訂 Tag。
- **一次性有意義操作**：呼叫 `NotifyActivity`，中止自己的動畫／待載入並重新等待。它不建立持續 blocker；不適合拿來代表持續移動或戰鬥。

Actor suppressor 在 EndPlay／Destroyed 自動清理；其他 UObject 在 GC 後清理失效 weak source。Component 停用不等於 UObject 被回收，正常結束仍應顯式 release。不要以短命暫存 UObject 當持續狀態的所有者。

## 計時與播放生命週期

狀態為 Disabled、Blocked、Waiting、Loading、Playing。禁止→允許才抽完整新間隔；允許→禁止會取消等待與自己的請求。無關事件與資格持續為 true 的重評估不重置等待。`NotifyActivity` 例外，明確重新開始完整等待。

Loading／Playing 不排下一輪；載入失敗、播放失敗、自己的動畫自然結束或被中斷後，重新評估並等待完整間隔。不要把通用「任意 Montage 正在播放」加入阻擋，否則自己的小動作也會阻擋自己。

Standby 保留 native request 與真正 Montage instance ID；取消只處理自己的待載入或播放 instance，避免停止後來使用相同資產的技能。計時與回呼均受 generation 保護；停用、EndPlay、換角色資料後，舊完成通知不會補播／重新啟用。載入取消只撤銷自身 Streamable handle，不中止其他 consumer 的共享載入。

Native Montage request 新增 `OnSettled`（載入／啟播成功、失敗或 pending 取消）與 `OnPlaybackEnded`（自己的播放結束）。同步載入的 request 可能在回傳前已 settled，呼叫端需先訂閱再檢查 `bFinished`。播放完成是 instance 的單播 delegate 包裝；不要用 `Montage_SetEndDelegate` 覆寫此 request 管理的結束通知，使用 request 事件訂閱。BP 的 `CancelAnimMontageByTag` 仍是以選中資產取消的較廣操作，不用來做 Standby 所有權清理。

## 除錯與範圍

在 BP 查看 `GetStandbyState`、`IsStandbyEligible`、`GetStandbyContextTags`、`GetRemainingStandbyTime`。Blocked 時比對快照與 Required／Blocked Queries；Ready 缺失時先檢查初始化與戰鬥來源，不要反覆重啟 Timer。

本版沿既有 authority-local CombatSystem；未新增網路複製。Client 戰鬥來源不 ready，預設規則不會啟動。尚未支援生產系統遊戲途中任意拔換必要 Component 後的完整自動接線；明確重新初始化或 ReevaluateStandby 會刷新現有來源。

重開 Editor 後在 PIE 驗證：停止移動後完整等待、撞牆持續輸入不待機、戰鬥＋跳躍重疊最後一項解除才計時、被敵人宣戰的玩家中止、換控制與可選隊友規則、載入中取消及 Montage Slot 視覺。NullRHI Automation 不取代這些視覺驗收，也不代表已完成 Cook／多人同步。
