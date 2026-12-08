# StateTree AI 接線指南

隊伍元件已由 `UPartyFollowComponent` 改名為 **`UPartyCollaborationComponent`**（Party Collaboration Component）。Class Redirect 會將既有 BP 的舊類別引用導向新類別，無須刪除重加元件；BP 中原本的元件變數／實例名稱可以保留。跟隨 Task、EPartyFollow 類型、Party Follow／Party Combat 分類與行為不變。C++ include 改用 `PartyFollow/PartyCollaborationComponent.h`。

RPGCore 中的 `ARPGAIController` 擁有一個 StateTree 執行核心（Brain），不會建立 Blackboard，也不會執行 BehaviorTree 或以 BehaviorTree 作為備援。不需要另外建立 StateTree Controller。角色 DataAsset 的 BehaviorTree 欄位與角色 GetBehaviorTree getter 已移除；舊 BT 任務類別仍保留，此 Controller 不會執行它們。

## 設定步驟

1. 保留現有繼承自 `RPGAIController` 的 Blueprint。重新建置後，重新開啟並編譯受影響的 Controller Blueprint，移除圖表中對舊 Blackboard Key 或 BT Component 的引用。原生父類別現在會提供 StateTreeComp。
2. 將角色 Blueprint 的 **AI Controller Class** 維持為 RPGAIController 或其既有 Blueprint 子類別，並保留 PartyCollaborationComponent。所有使用此 Controller 的角色現在都需要設定 StateTree。隊伍子系統會為整個隊伍使用同一個 PlayableCharacterClass。
3. 使用 **StateTree AI Component** 結構描述（Schema）建立 StateTree。將 AIController 類別設為 RPGAIController 或其既有 Blueprint 子類別；需要綁定 Pawn 屬性時，將 Context Actor 類別設為角色類別。此 Controller 不接受通用的 Component Schema。
4. 設定角色 Data Asset 的 `AI > StateTree > State Tree Config > Root` 引用；子樹覆寫與參數編輯見本文「角色 DataAsset 的核心、子樹與參數配置」。儲存 Data Asset，以更新 Character 資產套件（Asset Bundle）中繼資料並移除舊 BT bundle 引用；Controller 會非同步補載未載入的 ST，啟動流程不使用同步載入。
5. 在同一個跟隨狀態中，依序加入 **RPG Find Follow Location** 和 **RPG Party Follow Move**，將兩者的 AIController Context 都綁定至 Schema 的 AIController，並將第一個 Task 的 `Target` 輸出綁定至第二個 Task 的 `Target` 輸入。重新編譯並儲存 StateTree；舊的單一 **RPG Party Follow** 節點不會自動加入搜尋 Task 或建立綁定。搜尋 Task 持續更新 Move／Avoid／Hold 目標，移動 Task 只管理自己的移動請求；請勿再加入另一個 Move To 任務。隊伍角色尚未指派時兩者會等待，Hold 會取消自身移動；必要 Component 缺失或領隊無效時會回報失敗；暫時沒有安全導航目標時維持 Running 並重試。
6. 為失敗的跟隨狀態設定明確的恢復路徑，例如先進入有時間限制的待機狀態，再重試。請勿在沒有延遲的情況下立即循環重試失敗狀態。正常抵達移動目標不會讓這個持續執行的跟隨動作完成。
7. 在 StateTree 中設計較高層級的模式與中斷轉移。ASC 標籤的存在狀態改變（新增／移除）時，會發出 `AI.StateTree.TagsChanged`；感知狀態改變時，會發出 `AI.StateTree.PerceptionChanged`；若敵人在 StateTree 啟動前就看見目標，啟動成功後也會補送一次此事件。事件用來要求重新評估你設定的條件，並不預先決定戰鬥或待機策略。單靠進入條件（Enter Condition）不會持續中斷正在執行的狀態。轉移至負責選擇分支的父狀態，可重新評估已設定的分支。Controller 的 `VisibleHostileActors` 保存目前 Sight 看見的存活敵對角色清單，`CurrentEngagementTarget` 保存按首次發現順序選出的目前目標；目標仍可見時保持不變，失去視線、失效或 Actor EndPlay 才切換；已看見的其他候選會立即接手，不必等待新的 Sight 事件。這兩個執行期欄位刻意保持唯讀，無法直接由 StateTree 綁定選單選取。Hearing 不會加入可見清單。這些事件不帶有額外資料（Payload）；請查詢目前的 Context／ASC 狀態。

## 跟隨到位委託（On Arrived）

`RPG Party Follow Move` 提供 StateTree Dispatcher **On Arrived**，可直接綁定 Transition 的 **On Delegate**。

1. 保留同一 Follow state 的 Find／Move Task 與原 Target 綁定。
2. 新增 Transition，Trigger 選 **On Delegate**。
3. 在 **Delegate** 綁定選單選擇 **RPG Party Follow Move → On Arrived**，設定目的 State，重新 Compile／保存 StateTree。

通知需同時滿足：有效的 Move 目標已進入 `AcceptanceRadius`（預設30 cm），或 Find 已接受既有 `Settled` 休息區；以及 Pawn 實際三維速度不大於 `ArrivalSpeedThreshold`（預設5 cm/s）。休息區仍沿用既有 idle ellipse，未改成必須精確站在理論側移點。`Target.bIsInRestArea` 只表示來源已接受休息區，尚須由 Move 確認實際停穩。

開場等待／近距讓路的 Hold、Avoid、RetryNavigation、無效目標、Falling 空中狀態及 NavLink 穿越中不發到位通知。同一段持續到位只廣播一次；離開位置或恢復移動後再次到位可重新廣播，換 leader／configuration revision、離開再進入 Task 亦重新判定。Task 本身保持 Running，不以 Succeeded 代替通知，未綁委託時沿用持續跟隨。

若 Transition 切到另一個 State，原 Move Task 的 Exit 仍會取消其移動。後續何時恢復跟隨，需由目的 State 的回程條件決定；僅靠本通知不會自動重新啟動已退出的 Find／Move。委託屬這份 StateTree 的節點輸出，不是角色 Component 的 BlueprintAssignable event，也不是 Gameplay Tag Event。

## 以 Tag 請求角色 AnimMontage

加入 **RPG Play AnimMontage By Tag**（`FStateTreePlayAnimationTask`），將 **Actor** 綁定 Schema 的角色 Actor Context，並指定 **AnimMontage Tag**。Actor 必須是 `ABaseCharacter`；請勿綁成 AIController 或交戰目標。原生 Task 型別及序列化 `AnimationTag` 欄位名稱保留，避免破壞既有 StateTree 與綁定；面板顯示名稱已更新。

Task 進入時只提交一次角色的 Montage 請求，與 BP 的 `RequestPlayAnimMontage(AnimMontageTag)` 共用同一流程。角色沿用自己的 Character DataAsset → **AnimationTable**，以 `FCharacterAnimInput.AnimTagContainer` 中的這個 Tag 評估 CT；`bIsInAir` 取目前 Falling 狀態，Direction 預設 0。CT 結果使用既有 `UAnimMontage`，可透過 `FCharacterAnimEntry` 輸出 **PlayRate**、**StartTimeSeconds**、**StartSection**。指定 Section 時，最終從該 Section 開始。不同角色可使用不同 CT，Task 本身不指定動畫或 CT 資產。

已載入且成功開始播放即 **Succeeded**；未載入時為 **Running**，Tick 只觀察該次請求，載入完成且真正開始播放才 **Succeeded**。空 Tag、非角色 Actor、缺 CT／AnimInstance、CT 無結果、載入／播放失敗、無效播放參數或請求被取消／取代時為 **Failed**。CT 若設有 Fallback，仍可由 Fallback 決定結果。這不是「動畫播完」訊號。Exit 只撤銷自己尚未完成的載入播放請求，已開始播放則保留；舊 Exit 不會取消後來同 Tag 的新請求。持續父狀態的重新選取不重播，真正離開後重進會再發請求。

直接播放 Montage，允許中斷既有動畫，不處理優先權、GAS 生命週期或播放複製。`bStopWhenAbilityEnds`、`bAllowInterruptAfterBlendOut` 與 `AnimRootMotionTranslationScale` 是既有 Ability entry 的欄位，本請求不套用。CT 本身沿用角色初始化的 Character bundle 載入；未預載的 Montage 改為非同步載入。AnimBP 仍須接上對應 Montage Slot 才會顯示動畫。

BP 使用 `RequestPlayAnimMontage` 時，回傳 true 表示「立即開始播放，或已接受載入請求」，不是非同步播放成功通知。新的有效播放請求會撤銷該角色較舊的待播放請求，避免晚到的舊載入蓋過新動畫；已開始播放的 Montage 仍沿 UE 原本的中斷規則。舊 `RequestPlayAnimation` 保留 deprecated 轉接，既有 BP 可改接新函數。

BP 使用 `CancelAnimMontageByTag(AnimMontageTag, BlendOutTime=0.2)` 停止該 Tag 從 CT 選出的 Montage，也會處理此 Tag 先前已選出的原 Montage（即使 CT 條件之後改變）。取消只針對符合的 Montage，不會因無匹配而停止所有動畫；也支援停止相同 Montage 的外部／GAS 播放，但不替呼叫者結束 GA。true 代表撤銷了待播放請求或停止了 active Montage；空／無匹配／無播放回 false。BlendOutTime 必須有限且 >=0，0 可立即停止。

載入中取消時先讓播放請求失效，再取消該請求自己的 Streamable Handle；即使完成 callback 已排隊也不會補播。同資產的其他 consumer／技能預載可繼續載入。取消不設永久黑名單，後續可重新 Request。角色 EndPlay／重新初始化會撤銷待播放請求；載入時更換 AnimInstance 也拒絕在新實例補播。

手動驗收：重新開啟新版 Editor，在角色 CT 將兩個 Tag 分別配置成不同 Montage，加入本 Task 並綁 Actor、Compile StateTree；PIE 分別進入兩個 Tag 的狀態，確認動作與 CT 參數生效，再以無匹配且無 Fallback 的 Tag 驗證 Failed 轉移。

## 敵人追逐目標接線

UE 5.8 的 StateTree 綁定選單只列出帶有可編輯旗標的來源 `UPROPERTY`。`CurrentEngagementTarget` 是 Controller 維護的執行期狀態，因此不把它改成 `EditAnywhere`。若 **Move To / Target Actor** 的選單只有 Actor／AIController Context、沒有其成員，屬於此篩選規則；Actor／AIController 根節點本身不是交戰目標。

在 Chase state 中，先放 **RPG Get Engagement Target**，再放內建 **Move To**。把前者的 `AIController` 綁到 Schema 的 AIController Context，把前者的 `TargetActor` 輸出綁到後者的 `Target Actor` 輸入。Move To 自身的 AIController 仍綁同一個 Context。若沒有有效目標，讀取 Task 會回報 Failed，Chase state 應設定失敗轉移。進入 Chase 的條件可用 Condition Blueprint 讀取 Controller 目前目標；不要把整個 AIController Context 當作 `Target Actor`。

此 Task 在 Chase 啟動期間更新輸出，但 UE 5.8 內建 Move To 不會在 Tick 重新複製已綁定的 `Target Actor`。追同一個 Actor 的位置變動可用 `Track Moving Goal`；選定目標換成另一個 Actor（包括原目標被摧毀）時，需以 `PerceptionChanged` 事件和目標變更條件離開／重進 Chase，或另做能重新導向的 Chase Move Task。不要每個感知事件都無條件重進，否則會中斷既有移動。此資產接線及 PIE 中切換目標尚未驗證。
## 最後目擊位置與 Search 接線

原生 Controller 已停用 Sight 的 **Auto Success Range from Last Seen Location**（值 -1）。這個捷徑會忽略視線與視野錐檢查，沿用舊目擊點；若 Blueprint 自行覆寫成 900 等有效範圍，搜尋可能朝過舊的位置走，失視野判斷也會延後。Sight 仍依原生排程做視線檢查，並非保證每幀更新；大量 AI 的延遲需另量測。

Perception 原生 Sight 紀錄維護連續可見期間的最後成功目擊點；Controller 在失去最後一個交戰目標時才從該紀錄保存座標、來源與失視野時間，建立固定搜尋快照。失敗刺激的原始座標不會覆寫目擊點，也不會讀取失視野後的即時 Actor 位置。切換到另一個可見目標會清除舊搜尋快照；來源死亡／銷毀、敵對關係改變、退戰、UnPossess 或超過 `LastSeenLocationMaxAge` 時，`TryGetFreshLastSeenLocation` 回傳 false。此值可在 Controller Blueprint 預設值調整，預設從失去視野起算 5 秒；設為 0 會停用調查線索。它獨立於 Sight／Damage Sense 的 MaxAge 與 SearchTarget 的搜尋時間，且世界原點是有效座標。

在 `Search` 父狀態選 **Try Select Children in Order**，將 `InvestigateLastSeen` 排第一、現有 `SearchTarget` 排第二；`SearchTarget` 不加線索進入條件。`InvestigateLastSeen` 的 Enter Condition 使用 **RPG Has Fresh Last Seen Location**，其 `AIController` 綁 AI Schema 的 AIController Context。若線索缺失或過期，會直接選 `SearchTarget`。追逐失去目標時應轉到 `Search` 父狀態重新選子狀態，不要直接轉到 `SearchTarget`。

`InvestigateLastSeen` 內先放 **RPG Get Last Seen Location**，再放內建 **Move To**。兩者的 `AIController` 綁 Context，前者 `Destination` 輸出綁後者 `Destination` 輸入；Move To 的 `Target Actor` 留空。取座標 Task 進入時會再驗一次線索並凍結目的地，避免 Condition 通過後資料失效或移動期間追著失視野的 Actor 走。把 Investigate 的 **On State Succeeded** 與 **On State Failed** 都轉到 `SearchTarget`，後者含取座標失敗、導航不可達等情況；SearchTarget 既有 Delay 完成後再進 ExitCombat。重新看見有效交戰目標時，以有條件的 `PerceptionChanged` transition 回 Chase，避免無關感知事件重啟移動。此 C++ 接口與暫態 StateTree 選分支已通過 Automation；既有 `ST_Enemy` 資產仍須在 Editor 依此接線並以 PIE 驗證實際導航。

## 戰鬥狀態接線

`CombatComponent` 是角色是否處於戰鬥中的唯一資料來源。它提供 Blueprint 節點 `Request Enter Combat`、`Request Exit Combat` 和 `Is In Combat`；進出請求只在角色 Authority 上改變狀態，重複請求不會重複通知。死亡請求會退出戰鬥；已死亡或死亡請求進行中的角色不能進戰。Controller 只維護感知／目標與事件，不因 Sight 或 Damage 自動進戰，也不因失去目標自動退戰。敵友皆由 ST 的參戰／放棄條件呼叫同一元件入口。

新增一次性原生 Task **RPG Enter Combat** 與 **RPG Exit Combat**，兩者 `Actor` 都綁 Schema 的角色 **Actor Context**，不要綁交戰目標。Task 在 EnterState 請求對應狀態，達成後立即 Succeeded；已在要求的狀態也成功且不重複通知。無效／銷毀中 Actor、非 Authority、缺少或未註冊 CombatComponent，或進戰被死亡限制拒絕，回報 Failed。Task 不 Tick、不自行選敵、不在 ExitState 反向還原戰鬥狀態。

目前只修改 C++，沒有遷移生產 ST_Enemy／BP。原樹若依賴感知自動進戰，接線完成前可能維持 Idle。建議配置：

1. Idle 收到 PerceptionChanged（或 On Tick）後，檢查有效敵對交戰目標，轉到 EnterCombat。
2. EnterCombat 放 RPG Enter Combat；On State Succeeded → Combat，Failed → 回到活動分支重選。
3. Combat 仍以 RPG Is In Combat 作狀態判斷，保留定位／Melee／搜尋；失去目標只進 Search。
4. SearchTarget 逾時且未重新發現目標 → ExitCombat；放 RPG Exit Combat，Succeeded → Root 重選 Idle／Follow。
5. Dead 保持較高優先權；死亡由元件強制退戰，無須依賴 Task 執行。CombatChanged 轉場須有狀態條件，避免進戰事件把自己的 EnterCombat 無條件重新啟動。

在 StateTree 加入 **RPG Is In Combat** Condition，將其 `Actor` 綁至 Schema 的 Actor Context。`Expected In Combat` 勾選時判斷進戰，取消勾選時判斷未進戰；Actor 無效或沒有 CombatComponent 時兩種設定都回傳 false。建議先判斷 Dead，再在一般活動分支下選 Combat／Follow／Idle。進戰分支內仍要分開判斷是否有有效 `CurrentEngagementTarget`，分別執行 Chase／Attack 或 Search，不能再把目標是否有效當作戰鬥狀態。

`AI.StateTree.CombatChanged` 在戰鬥狀態實際改變時發出，不帶 Payload；執行中的狀態需要 **On Event** transition，並以同一個 Condition 查詢最新狀態，才能即時重選 Combat／非 Combat。只放 Enter Condition 不會中斷目前狀態。玩家換角不會清除角色的戰鬥狀態，但 Controller 的目標欄位在 UnPossess 時仍會清空。`Is In Combat` 目前是 CombatComponent 的暫時執行期狀態，沒有對應 ASC Tag、存檔或網路複製；不要用 `AI.StateTree.TagsChanged` 代替這個新事件。

## 受傷感知接線

角色的 Health 受到有效的 Additive 傷害時，`CombatAttributeSet` 的 `OnTakeDamage` 由 `CombatComponent::HandleDamage` 處理：原有 HitReaction 保持，並以 Clamp 後的實際 Health 下降量對有效來源主動回報 UE Damage Sense。沒有來源、來源是自己或實際下降量為 0 時不回報；GE effect context 的 Instigator 必須正確指向攻擊者，才能提供敵對目標。若 Instigator 是 Controller，程式會轉成其 Pawn。只有受傷角色的 AI Perception listener 會收到這筆刺激，附近隊友不會自動獲通知。

`RPGAIController` 同時配置 Sight、Hearing、Damage，Sight 仍是 dominant sense。Damage 刺激保留在原生 Perception，由 ST／BP 查詢並決定是否參戰；敵對與存活檢查是參戰政策的一部分。它不加入 `VisibleHostileActors`，也不直接設定 `CurrentEngagementTarget`。因此被視野外敵人攻擊時，Combat 分支應進 Search／Investigate，而不是用 Chase 的 Move To 指向該 Actor。`AI.StateTree.PerceptionChanged` 仍為共用無 Payload 的重新評估事件，進戰狀態實際改變時另發出 `AI.StateTree.CombatChanged`。目前尚未提供 StateTree 搜尋攻擊來源位置的 Task／持久威脅快照；Search 行為和資產接線須另行設計。若 StateTree 尚未啟動，Damage 事件不會排隊保留；需要啟動時反應應查詢原生 Perception 尚未過期的紀錄。目前沒有新增 Damage 專用 ST Condition 或持久快照。
## 跟隨更新頻率與 Delay

`RPG Find Follow Location` 與 `RPG Party Follow Move` 應放在**同一個持續啟用的 Follow state**，並綁定 Target；前者的 `UpdateInterval` 控制一般取樣；領隊移動或導航重試期間，以 `MovingUpdateInterval`（預設 0.1 秒）作為最大取樣間隔。後者的 `RepathDistance`／`MinRepathInterval` 控制一般重新規劃；接近舊終點時另有提早更新分支。若將 Find 和 Move 分成兩個互相循環的 state，再用 `Delay 0.1` 使 Move state 定期完成，Move Task 每次重新進入都可能取消舊 `UAITask_MoveTo` 並建立新 UObject；不應以此迴圈作為持續跟隨的節流機制。需要額外的 0.1 秒移動判斷節流時，應在持續 Task 的 instance data 維護倒數計時，不反覆離開／進入 Follow state。

UE 5.8 的內建 Delay Task 是 `USTRUCT` 倒數計時，會註冊 scheduled tick request；看到 UObject 總數增加，不能單憑這個數字判定 Delay Task 洩漏。PIE 可比較 `obj list class=AITask_MoveTo` 在持續跟隨前後以及測試性執行 `gc` 後的數量。若 GC 後回落，屬物件建立與回收壓力；若多次 GC 後仍持續增長，需追查持有引用的物件。`gc` 可能造成停頓，只在測試時使用。
## 死亡狀態接線建議

角色的 `CombatComponent.IsCharacterDead()` 會檢查 ASC 上的 `Character.State.Dying` 或 `Character.State.Dead`；`Event.Combat.Death` 是死亡 Gameplay Event，不能拿它代替持續存在的狀態 Tag。可建立繼承 `StateTreeConditionBlueprintBase` 的 Condition Blueprint，在 `Receive Test Condition` 中讀取綁定的 Context Actor → CombatComponent → `IsCharacterDead()`，並回傳結果。將 Context Actor 設為角色類別，Condition 的角色輸入綁定 Schema 的 Actor。

建議把 Dead 分支放在一般 Follow／Combat 分支之前，Dead 的 Enter Condition 設為 `IsCharacterDead == true`，一般活動分支設為 `false`。已進入 Follow 後，必須另設 **On Event** transition：Event Tag 使用 `AI.StateTree.TagsChanged`，Transition Condition 再查 `IsCharacterDead == true`，目標為 Dead。這個事件不帶實際變更的 Tag；Condition 應讀取目前 ASC 狀態。切離 Follow 時 Move Task 的 ExitState 會取消其移動。Dead 狀態不放 Follow Task；復活時可在 Dead 加同一事件、條件反轉為 `false` 的 transition，返回一般狀態選擇。若死亡 Tag 在 StateTree 停止時改變，啟動時的 Dead Enter Condition 仍會選到死亡分支。
## 生命週期

StateTree 必須等角色初始化完成後才能啟動，這也包含動畫預載。若 StateTree 尚未載入，Controller 會補充非同步載入並在完成後自動續啟；缺失／載入失敗、尚未編譯，或 Schema 不相容則保持停止並記錄警告，不會改為執行 BT。修正設定後可透過 `StartCharacterStateTree` 重試；若正在載入不會重複請求，已在執行中也不重啟。

重新載入角色資料時，StateTree 會暫停，直到新的初始化完成。UnPossess 與 EndPlay 會停止執行、取消移動、解除初始化與標籤 Delegate 的綁定、清除感知 Context，並釋放 StateTree。再次 Possess 時，會以目前角色重新開始執行。只有具備權威端權限（Authority）的一端會執行 AI。

搜尋 Task 是唯一呼叫 `PartyCollaborationComponent::GetFollowTarget` 的地方；其更新頻率由 `UpdateInterval` 控制。移動 Task 擁有一個 AITask_MoveTo，並透過移動資源仲裁協調執行權。離開狀態（Exit）或進入 Hold 時，只會取消此 Task 擁有的移動，不會任意取消其他無關的請求。一般重新規劃仍受 `RepathDistance`／`MinRepathInterval` 限制。當新目標遠離隊友、舊路徑進入剩餘長度餘裕時，可用 `NearGoalRepathDistance`（20 cm）／`NearGoalRepathInterval`（0.1 秒）提早更新；餘裕為 AcceptanceRadius + max(60 cm, 速度 × RepathLookAheadTime)，後者預設 0.35 秒。穿越導航連結時暫緩所有重定向。完整的連結穿越、落地、不中斷移動的手感與中斷行為仍需要透過 PIE 驗收。跟隨位置的幾何計算與隊形狀態仍完全由 PartyCollaborationComponent 負責。

## 探索時讓路與通行

隊形建立時，玩家與正式隊友的移動膠囊會雙向互略。交戰、退出 Follow state 及換角收尾期間皆可通行。換角依新主控重新配對，退隊或解除跟隨後待膠囊分離再釋放原配對。探索側步由既有 Find／Move 接線啟用。

靠近玩家時使用 `MovingUpdateInterval` 限制取樣間隔。Find 依玩家移動輸入預測短距走道，優先選同側、可直達的避讓位置。已有交疊時也嘗試安全分離。兩側都無法站立時先停步讓玩家通過，走道清空後回到一般跟隨。Move 在進入 `Avoid` 時立即改目標，持續避讓時沿用 `NearGoalRepathDistance`／`NearGoalRepathInterval` 限制更新頻率。短側步使用 `AvoidanceAcceptanceRadius`，預設 5 cm。

## 換角後的左右分配

預設兩名 AI 隊友由同一次隊形設定共同分配位置：將「隊友位置－新主控角色位置」投影到新主控角色的水平 Right Vector，較左者分配 Left、較右者分配 Right；即使兩人都站在同一側，也比較相對大小。左右差在 SideSelectionTieThreshold（預設 15 cm）內，以穩定的縱向順序打破平手，較近隊友優先左位。縱向間距仍依距離排序，不因分配左右而換前後順序；超過兩名隊友保留既有左右交替政策。

正常目標更新與 Waiting／Avoiding 後的重新取得使用這次分配，不再由每名隊友各自重選最近的一側。指定側暫時無法投射時，縮到中心或 RetryNavigation。下一次換角／隊伍重建才依新主控角色與現有站位重新分配；不依鏡頭方向或每 Tick 重新排序。既有 Task 與 Target 綁定可直接沿用。

## 換角後起步的共同定案

啟用 Formation Activation 等待的換角流程中，換角當下依角色面向產生的左右只是暫定。新主控實際移動達既有 `FormationActivationMoveDistance`（預設 30 cm）時，leader 依這段實際位移方向與兩名隊友當前的相對左右，一次完成正式分配；不以起步時的角色旋轉或個別查詢順序定案。

同時將起點及等待期間累積的短軌跡左右座標改成同一基準，保留軌跡位置／長度與縱向 FollowOrder，避免軌跡長到 160／230 cm 後才突然從舊面向座標切到實際路徑座標。清除暫定 side claims 並更新兩名隊友的 configuration revision，讓遠距已開始追趕者也捨棄暫定路徑。

每次隊形只定案一次，後續停走／折返沿用連續 frame；沒有每次起步重分左右。已換 leader／停用／銷毀的待分配隊友不會被舊隊形重新指派。原 ST Task、Target 綁定與參數可沿用；直接使用 SetAsFollower／SetPreferredSide 的手動配置不會自動啟用此共同定案。

## 玩家折返與連續左右座標

固定左右分配並不代表世界中的側邊一定不變：若每次都由原始軌跡切線重新 Cross(Up, Tangent)，180 度折返會反轉整個左右軸。現在 Leader 的每段軌跡保存連續的 LateralRight；新段採與前段方向一致的左右軸，正常轉角仍隨路線旋轉。未提交尾段也使用相同規則，跟隨間距不同的隊友不會因讀到方向相反的舊／新段而被迫交換目的地。

PreferredSide 是隊形位置識別，與原始移動切線方向分開。折返不需要逐名隊友重選側，也不靠清空所有軌跡；Waiting／Avoiding、軌跡裁切後仍保留同一段的左右關係。換角則照原共同分配建立新軌跡與初始座標。

FPartyFollowTarget 的 TrajectoryTangent 保持原始移動方向，新增 TrajectoryRight 表示 AppliedLateralOffset 使用的左右軸；兩者不一定符合直接 Cross(Up, Tangent) 的符號。若 BP debug 自行重建偏移方向，請使用 TrajectoryRight；實際導航終點仍以 Location 為準。重開新版 Editor 並 Compile 跟隨 ST，原 Task／Target 綁定可保留。

## 導航暫時失敗與自動恢復

`FPartyFollowTarget.Mode` 的 `RetryNavigation` 表示有效的等待重試命令。元件先嘗試原側移／半側移／中心，再試沿已記錄軌跡前後 60／120 cm 的中心候選，優先往後退讓並保持領隊安全間距。候選使用隊友 NavAgent／Controller Filter，要求投射位移與高度有界且完整路徑可達。沒有玩家通行配對時，距離式避讓會試原方向與有限的側向替代，候選都失敗時進入 `RetryNavigation`。

Find 維持 Running 並按取樣間隔重試；Move 不提交 RetryNavigation 的位置。現有有效路徑最多保留 `NavigationGracePeriod`（0.5 秒）；無效路徑立即清除。NavLink segment 中延後清理，穿越完成後重新判定。重新指派領隊／隊形會以來源與 revision 清除舊移動。MoveTo 拒絕或非成功結束後，以至少 0.1 秒、且不小於 MinRepathInterval 的間隔重試，避免每 Tick 建立 UObject。真實 Hold／Exit 仍取消自身請求。

沒有可通行 NavMesh 時隊友可以安全停住等待；本功能不替代導航建置或 NavLink。新參數會由 struct 預設值補入既有資產，測試前建議重新開啟 Editor 並 Compile 跟隨 ST，無須更換 Task 或重新接 Target。原狀態不得以 Delay 週期性重入。

## 驗證

此功能的 Automation 測試前綴：`IronicRPG.RPGAI.StateTree`。

移除剩餘 BT 檔案與引用前，請驗證近距離／遠距離生成、領隊靜止／移動、避讓、狹窄路徑、導航失敗、向上／向下的導航連結、標籤中斷、玩家／AI 控制交接、重複 Possess、角色銷毀、世界切換（World Travel）、存檔重新載入，以及打包版本的載入。無介面的任務測試無法驗證渲染、導航幾何、遊戲操作感受，或作者設定的 Blueprint 圖表。

目前工作目錄中的 RPGGameplay／RPGEditor 存在與此功能無關的 Unity Build 符號衝突。使用 `-DisableUnity` 可讓各個編譯單元獨立建置以進行驗證；這是明確指定的驗證組態，不代表預設的 Unity Build 組態已通過。



## 搜尋期間重新發現目標

Search 的 On Tick → FindTargetToChase **不可省略目標有效條件**。無條件時每次 Tick 都會嘗試追逐，無目標失敗後重進 Search，反覆重設 Delay，導致搜尋永不逾時。2026-10-11 已在實際 ST_Enemy 補回此條件並驗證 5 秒搜尋後回 Idle；EnemySearchTimeout Automation 覆蓋此案例。

Search 父狀態不要放 RPG Get Engagement Target：該 Task 在 EnterState 與 Tick 遇到無有效目標時都回報 Failed，而搜尋本來就容許無目標。它只適合放在 FindTargetToChase／Chase，提供 Move To 的 TargetActor。Search 的轉移條件需使用 Condition Blueprint：AIController 輸入綁 Context，Receive Test Condition 中 Cast RPGAIController，Get CurrentEngagementTarget → Is Valid → 回傳 bool；不能用此 Task 輸出取代 Controller 查詢。SearchTarget 的 On State Succeeded → ExitCombat 加同一條件的反向（目標無效），不要改成 On Tick 無目標即退戰，否則會跳過 Delay。

在 Search 父狀態加入 On Tick → FindTargetToChase，條件用 Condition Blueprint 讀取 Context AIController 的 CurrentEngagementTarget，Is Valid 為 true 才轉移。條件直接讀 Controller，不要讀尚未執行的 Get Engagement Target Task 的舊輸出。此轉場會覆蓋 InvestigateLastSeen 和 SearchTarget；不要只在 SearchTarget 放 PerceptionChanged 事件轉場，否則在調查移動期間已發生的重新目視事件可能被錯過，持續可見不會再次通知。

重新目視轉場優先級應高於調查完成／搜尋逾時轉場；調查完成及搜尋逾時只在 CurrentEngagementTarget 無效時繼續，避免完成當下已有目標卻退出戰鬥。死亡轉場保持最高優先級。On Tick 在這裡只查 Controller 已維護的資料，不做額外感知掃描、追蹤不可見 Actor 位置或重發事件；只在 Search 啟用也不會反覆重入 Chase。進入 Combat／FindTargetToChase 不應要求另一個新 PerceptionChanged 事件。

若問題發生時 CurrentEngagementTarget 仍為 None，這個轉場不會解決感知問題；需另外查 Sight 成功刺激、視線／面向／範圍與目標資格。2026-10-11 已讀取並修復 ST_Enemy 的搜尋重入條件，完成無目標逾時的資產回歸；遮蔽物與重新目視的關卡 PIE 時序仍待人工驗收。

## Combat Positioning（原 Strafe Around Player）

在可見目標的 Combat 子狀態中依序放 RPG Get Engagement Target 與 RPG Combat Positioning。原生型別仍為 StateTreeStrafeAroundPlayerTask，既有資產引用不需改型別。兩者 AIController 綁 AIController Context；把前者 TargetActor 輸出綁到後者 TargetActor。Strafe 可用於任何目標 Actor，不限定玩家；不可與另一個 Move To／Follow Move 同時控制同一角色。

Task 持續回報 Running；失去目標、目標變更或 UnPossess 則 Failed。受擊／技能暫時設為 MovementMode=None 時，停止自己的移動請求、維護目的與來源 Slot 預約並暫停換位倒數，保持 Running；恢復移動後接續定位，不由 Task 強制恢復 Walking。死亡仍由高優先級轉場退出並清理；切換交戰目標則重新進入定位 state。不要用延遲 Task 反覆重入 Strafe，也不把 Strafe 完成當作攻擊許可。

| 參數 | 預設 | 說明 |
|---|---|---|
| Approach Speed | 450 | 遠距追逐與接近 Slot 的 MaxWalkSpeed，cm/s |
| Positioning Enter Distance | 600 | 小於或等於此中心距離時開始預約 Slot |
| Positioning Exit Distance | 800 | 超過此中心距離才釋放 Slot，返回遠距追逐 |
| Strafe Enter Distance | 450 | 小於或等於此中心距離改用局部 Strafe |
| Strafe Exit Distance | 550 | 大於或等於此中心距離恢復 Approach，保留 Slot |
| Strafe Speed | 180 | 局部 Strafe 的 MaxWalkSpeed，cm/s；不是角速度 |
| Min／Max Slot Change Time | 2／4 | 到達角區後可左右換位的隨機計時，秒；未到達時不強制換位 |
| Min／Max Target Distance | 220／320 | Actor 中心的水平距離，cm；未校正時區間內保留半徑，超出後校正至內縮區間 |
| Angle Correction Start | 20 | 已到位後，角度誤差超過此值才開始校正，度；不大於半個 Slot 的 22.5° |
| Angle Correction Stop | 8 | 校正到此角度內停止；須小於 Start，主動換 Slot 也用此到達角度 |
| Distance Correction Inset | 20 | 超出距離帶後，回到內縮此距離的區間才停止，cm；最多為距離帶寬度的一半 |
| Move Update Interval | 0.15 | 移動目的地與可用位置重試的最小間隔，秒 |
| Slot Padding | 20 | 加在本角色 Capsule 半徑外的預約間距，亦用於近距離避讓，cm |
| Draw Debug | false | 顯示距離內／外圈與八個方位；綠色為本 Task 目前的目標 Slot |

切換距離須符合 `Max Target Distance ≤ Strafe Enter Distance < Strafe Exit Distance ≤ Positioning Enter Distance < Positioning Exit Distance`。最小值不得大於最大值，所有數值需有限且符合欄位下限，否則 Display 提示並失敗。Task 需要 Character、權威端及有效 NavMesh；NavMesh 系統存在但無可達空位時保持等待，按間隔重試。

Strafe 到位保持與校正採獨立角度／距離遲滯：保持時小幅目標位移不要求立即追上理想 Slot，仍繼續換位倒數。以預設 220～320cm 為例，超出才啟動距離校正，回到 240～300cm 停止；只校正距離時不強制回到 Slot 方位。換 Slot 仍主動移動至 Stop 角度；近距離避讓在保持時照常執行。保持只用於 Strafe，不改 Chase／Approach。未新增隨機反應延遲，不延遲過近修正。

八個 Slot 是世界固定角度，中心跟隨目標，不隨目標轉身旋轉。內部 world-local reservations 避免同一目標同 Slot 重複占用，亦拒絕不同目標環上重疊的已預約區域。換位先預約相鄰目的 Slot，保留來源占位，到達角區才釋放來源；無空位不強制換位。目標／持有者銷毀會在下次預約時清理，世界銷毀清空，無更新預約最多保留兩秒。

遠距離用完整導航路徑接近，近距離用短角度圓弧目的地及 Capsule sweep／NavMesh projection 校驗，不直接切到遠側 Slot。移動更新重用尚未結束的 UAITask_MoveTo，受時間與目的地位移節流；角色靠太近時先嘗試退開／側移，等待 Slot 或換位計時期間也會避讓；三角色重疊使分離方向抵消時，仍判定為擁擠並嘗試向目標外側退開。脫離目的地的距離至少為本角色 Capsule 直徑加 Slot Padding，移動速度由目前 phase 的速度控制。短距離脫離可暫時超出最遠距離，脫離後回到原距離帶。候選路徑保留最近距離、NavMesh projection 與牆壁 sweep；起始接觸僅在持續向外脫離時略過該角色的預檢，實際 CharacterMovement 碰撞保持啟用。臨時局部目的地也有 world-local 共享預約，保留雙方 Capsule 所需間距，避免不同 Slot 的角色走向同一點；停止／退出／改用遠距尋路時釋放，持有者銷毀或兩秒未更新亦清理。完全沒有安全路徑時等待；持續阻塞兩秒則釋放並重新找站位。不能保證狹窄空間、任意坡度／高低差或人群密度下完全無卡位，仍需 PIE 調整及後續選擇 RVO／Crowd，第一版未自動啟用避讓。

進入時暫設速度及面向目標；退出取消自己持有的 Move Task、釋放 Slot，恢復速度／旋轉設定及原 Gameplay Focus。速度若已被其他系統改寫則不覆蓋其新值；仍不可同時由其他 ST 移動 Task 控制。敵方 TargetActor 依原生政策來自 Sight，失視野轉 Search；隊友可由 BP 政策選擇隊伍交戰候選。不直接綁玩家 Pawn 繞過選敵管線。

此版未加入 Attack Token、技能啟動或完整多角色戰術。建議 PIE：三名敵人同時進入、玩家原地轉身／平移、等待左右換位、靠牆與通道、目標銷毀／失視野／角色死亡，以及退出後原移動速度恢復。第一版實際關卡手感尚待驗證。

### 提早進入定位與 ST_Enemy 接線

同一持續 Task 內部維護三個 phase，輸出 Phase 可供 Debug 或後續條件綁定；不會因 phase 切換回報 Succeeded，也不需要重進 state。

- Chase：遠距尋路追可見目標，不占戰鬥 Slot；600cm 內開始定位。
- Approach：先預約可達 Slot，尋路到該位置，不回退全部追目標中心。無 Slot 時等待／局部避讓，按間隔重試。
- Strafe：450cm 內開始局部圓弧與距離帶修正。拉遠到550cm恢復 Approach、保留 Slot；超過800cm釋放後回 Chase。到達 Slot 才倒數換位時間。

目前保存的 ST_Enemy：FindTargetToChase 的 Get Engagement Target 供應目標，Chase 使用 Combat Positioning，AIController 綁 Context。使用者已在 Chase 子狀態 TryMelee 放 Delay，再轉至 Melee；Melee 放 Get Engagement Target 與 Melee Attack，正常完成返回 FindTargetToChase。2026-10-12 已修正 Melee 失敗轉場：STC_HasEngagementTarget 的 Invert=true 才去 Search，Invert=false 返回 FindTargetToChase，兩者均綁 AIController Context，避免前方無條件 Search 轉場遮蔽返回定位。受擊恢復前可先返回定位，Task 會暫停至移動限制解除；死亡與搜尋原接線保留。備份：Saved/Backups/MeleeHitRecovery/ST_Enemy-before-hit-recovery.uasset。state 名稱 Chase 仍沿用，內部 Phase 才區分遠距追逐、接近、側移。

勿同時放另一個 Move To，亦勿用外部近距轉場離開 Task 去另一個 Strafe Task。其他 StateTree 若沿用原生型別，重新 Compile 後即可使用新增參數，但舊的「Move To 完成才進定位」接線須同樣調整。備份：Saved/Backups/CombatPositioning/ST_Enemy-before-early-positioning.uasset。三 AI 的首次接近、玩家跑離／返回、失視野／死亡及狹窄路徑仍需 PIE。

## 第一版 Melee Attack

新增 `RPG Melee Attack` 與 `RPG Can Use Melee Ability`。前者執行一次接近與一次技能，不自行決定 ST 要回定位、搜尋或死亡；後者只查 GAS 可用性，不消耗或啟動技能。沿用既有 URPGAbilitySystemComponent 的 LearnedAbilities／AbilitySpecHandle 與 TryActivateAbilityById，不增加 Controller／CombatComponent 欄位。

### ST 接線

1. 新增攻擊 state，放 `RPG Get Engagement Target`，再放 `RPG Melee Attack`。兩者 AIController 綁 AIController Context，Melee Attack.TargetActor 綁前者 TargetActor。Tasks Completion 採 Any，或讓取目標 Task 不參與完成判定，避免持續 Running 的取目標 Task 阻止攻擊完成。
2. 從定位 state 轉入攻擊前，判斷有效 CurrentEngagementTarget，加上 `RPG Can Use Melee Ability`；Condition 的 AIController 綁 Context，AbilityId 和攻擊 Task 使用同一個已學會技能。可再加接近距離條件，避免很遠時提前退出定位。
3. 攻擊 On State Succeeded 回定位；On State Failed 先判斷無有效 EngagementTarget 才去 Search，有目標則回定位。死亡轉場優先。FailureReason 可作 Debug／更細的分流，不應把技能冷卻、取消或接近阻塞等同失視野。
4. 重試／攻擊節奏由 ST 配置 `RetryInterval`（例如0.5秒）：可加短 Recovery state 使用 Delay，再回定位，並保留失目標／死亡中斷。Task 沒有自動循環或 RetryInterval 欄位，不每 Tick 重啟技能；GA 已包含後搖時，這個 Delay 只控制 AI 的決策節奏。
5. PreferredSlotIndex 是 optional Input，預設 -1，沒有綁定也能 Compile。若希望沿用原方位，需在定位退出前把 SlotIndex 存到父 state parameter，再綁入攻擊；不能直接依賴已退出 sibling Task 的輸出。這只提供偏好，仍須重新預約，並非跨 state 自動轉移所有權。

使用者目前已在 ST_Enemy 的 Melee state 設定 AbilityId=a2000；角色仍必須透過原本 LearnAbility／CharacterAsset 機制取得指定技能，單純填寫 AbilityId 不會授予它。退出原定位 action 後才能進入攻擊，兩者不可同時控制移動。

### 參數與輸出

| 參數 | 預設 | 說明 |
|---|---|---|
| Ability Id | 空 | 必填，角色已學會的單一技能 Id |
| Attack Range | 220 | Actor 中心水平距離，cm；不改 GA 傷害 Trace 的距離 |
| Approach Speed | 450 | 接近 MaxWalkSpeed，cm/s；開始施放前恢復原速 |
| Approach Timeout | 6 | 接近／面向／等待站位的總時間上限，秒；移動限制期間亦計時 |
| Execution Timeout | 10 | GA 沒有結束的保底上限，秒；不作為正常成功計時 |
| Move Update Interval | 0.15 | 接近導航／目的地更新節流，秒 |
| Facing Tolerance | 15 | 施放前的水平面向容許角度，度 |
| Slot Padding | 20 | Capsule 預約及目標最小距離的額外間距，cm |
| Preferred Slot Index | -1 | 優先嘗試的0～7方位；-1採目前最近角區 |

數值需有限且符合欄位下限；AttackRange 必須大於自身／目標 Capsule 半徑總和＋Padding＋10cm，避免要求無法到達的距離。Phase 輸出 Approach／Execute；FailureReason 區分配置／角色／目標、技能不可用／啟動失敗、取消及兩種逾時。Destination／SlotIndex 供 Debug，沒有攻擊 Token 語義。

接近沿用八方位共享預約與 CombatSlotNavigation 的可達路徑／投影／Capsule 占位檢查；近距沿圓弧並用既有局部避讓／目的地 claim，遠距使用完整導航。不取得可用 Slot 時等待，直到 ApproachTimeout；不改追共同目標中心。NavLink 期間不重新導向。已在距離內且符合最近角區時可預約當前位置，無需額外移動或生成 NavMesh；距離外則需導航系統／可達 NavMesh。第一版仍不保證狹窄路徑或高密度下無阻塞。

### GAS 完成契約

可用性採 GAS 所使用的 PrimaryInstance（若有），因本專案的 AbilityAsset 標籤／消耗／冷卻會初始化在技能 instance；不能只查類別 CDO。已啟動或待移除的 spec 不可再次取得。角色／目標死亡或 Dying、失去控制權／有效交戰目標、換目標或 ASC Avatar 改變會失敗；接近時 MOVE_None 暫停自身移動，GAS 阻擋仍可導致 AbilityUnavailable；施放時 GA 自己的 MOVE_None 不會直接導致失敗。

啟動前先監聽 ASC activation／end，按 SpecHandle＋實際 instance 篩選本次執行，能捕捉同步 EndAbility、忽略其他技能結束，也不因稍後同 instance 重啟而取消他人的執行。正常 EndAbility 回報 Succeeded（不保證命中）；取消回報 Failed。退出清掉自己的 move、預約、delegate，恢復有所有權的速度／Focus；僅請求取消本次啟動的實際技能 instance，遵守 GA 的可取消設定，不強制結束不可取消技能。

這版沒有傳入 FGameplayEventData／TargetData：TargetActor 用於接近與面向，適用由 GA 自行做前方近戰 Trace／HitScan 的技能。需要指定 Actor 或 TargetRequiredTags 的技能，必須另建立明確的目標傳遞契約，不能假設 GA 能從此 Task 得到目標。動畫、GE、命中判定、技能後搖與正常 EndAbility 由 GA 維護；此 Task 不建立攻擊動畫或傷害。

PlayPhaseAndWait／Montage Task 的 OnInterrupted 或 OnCancelled 不等於 GA 已結束；每一段動畫的終止路徑須明確接 End Ability 或 Cancel Ability。只停止動畫會讓 Melee 等待到 ExecutionTimeout。End Ability 是正常結束，Melee 回報 Succeeded；Cancel Ability 成功取消後回報 Failed。本次 GA_Test 第一段 OnInterrupted 已補接同段既有 End Ability，沿用其原本完成語義。

## AI Attack Token（第一版）

同一被攻擊者提供共享配額；攻擊者保存借用憑證，直到該次 GAS 技能真正結束。玩家直接操作的普通技能啟動不受此 AI Task 的 Token 門檻限制。

- 技能 AbilityAsset 的 `AI > Attack Tokens`：`Requires Attack Token=true`、`Attack Token Cost=1`。成本覆蓋整個 GA／Combo；不希望參與協調的技能可明確關閉 Requires Attack Token。
- 被攻擊者 CombatComponent 的 `AI > Attack Tokens`：`Max Combat Tokens Amount=1` 表示同時只允許一個成本1的 AI 攻擊；原生預設1。容量0會阻擋所有需要 Token 的攻擊；多個目標各自獨立。
- `RPG Can Acquire Attack Token` 是只讀 Condition：AIController 綁 Context，AbilityId 與實際攻擊 Task 相同。TargetActor 可留空，由 RPGAIController.CurrentEngagementTarget 取得；自訂行動可明確綁定目標。它不扣配額。
- 既有 `RPG Can Use Melee Ability` 現在同時檢查 GAS 可用性與 Token 預覽。`RPG Melee Attack` 在 EnterState 驗證上下文與技能後即原子申請，接近／面向調整期間也持有名額，無須另加 Reserve Task，不能在 Condition 扣 Token。

已保存的 ST_Enemy：TryMelee 原 Delay 與進攻轉場保留；TryMelee→Melee 補上上述 Token Condition，AbilityId 沿用 Melee Task，AIController 綁 Context。另加低優先權 On State Completed→TryMelee 作等待重試，避免配額不足或 Melee 進入條件未通過時卡在完成的 Delay。重試只重進 TryMelee，父 Chase 的定位／Strafe 維持；原死亡、搜尋及 Melee 完成／失敗分流保留。備份 Saved/Backups/AttackTokens/ST_Enemy-before-token-gate.uasset。

TokenUnavailable 是競爭時的正常失敗理由，有有效交戰目標時回定位，不應當成失去目標轉 Search。真正申請仍會重查配額，因為 Condition 通過不代表進入 Task 時仍有名額。

尚未施放就退出、失去目標或接近逾時，以及技能啟動失敗，皆立即回收；同步結束、正常結束與成功取消也會回收一次。若 ST 退出但技能不可取消，CombatComponent 的獨立 ASC 訂閱仍持有配額，直到真實技能 End；Combo 換段不釋放。死亡／銷毀／EndPlay／元件卸載會清理；退戰只放棄未啟動的預約，既有執行中與目標端借出配額不重設。

新接口在攻擊者 CombatComponent：CanAcquireAttackTokens(Target, Cost)、TryAcquireAttackTokens(Target, Cost, OutHandle)、ReleaseAttackTokens(Handle)。C++ 自訂技能執行在啟動前 BindAttackTokenToAbility，保證同步 End 不遺漏。Release 只接受自己借用的憑證，重複／他人的憑證不會增加配額；自動回收後的舊輸出可用於下一次申請。

舊 ReserveCombatTokens／RetrunCombatTokens 保留為 deprecated 相容接口，僅操作獨立 legacy 預約計數，不能按數量歸還新憑證的配額；新 AI 流程請使用 handle 接口。Token 狀態由權威端管理，未加入網路複製、公平排隊、攻擊間隔或 AoE／全隊壓力池。

PIE 驗收：三名 AI 對同一玩家，確認一次只有一名 AI 進入 Melee（含接近），其餘仍側移／等待；受擊取消後名額回收；Combo 整段持有；死亡／換角／目標銷毀後沒有殘留預約。容量只限制重疊量，不保證兩次啟動之間有額外停頓。

## 友方隊伍參戰（第一版，C++ 已提供／BP 與 ST 待接線）

政策：友方只因自己／實際隊伍成員受到有效傷害，或目前玩家控制的隊伍角色主動攻擊而取得參戰線索。單純看見敵人不產生線索；同 Team 的 NPC 不等於隊伍成員。線索只通知與查詢，不自動呼叫 Enter Combat，也不改寫 Sight 目標。

1. 沿用 BP_PlayableCharacter 既有的 **Party Collaboration Component**，戰鬥線索已整合其中，不需要新增另一個 Awareness Component。沒有 Follow 元件的隊伍角色只需加入這一個；保留 CombatComponent。線索監聽在 BeginPlay 訂閱世界戰鬥事實，獨立於 Follow Role／Tick；Disable Party Follow、Follower 或手動關閉 Tick 都不會停止接收。原生受傷入口會自動回報有效 Health 下降與來源；玩家成功命中敵人亦提供攻擊線索。
2. 玩家攻擊 GA 在 **Commit Ability 成功、確定開始攻擊後**，對自身 CombatComponent 呼叫 **Report Attack Started**。有確定的敵對目標可填 IntendedTarget；無鎖定／揮空可留空。每次 GA／整段 Combo 起手呼叫一次即可；不要在一般技能啟動通用節點或每段 Notify 呼叫，避免治療／復活／Combo 換段誤報。未接此節點時，只有實際命中造成有效傷害才會自動通知，不能宣稱揮空也已接妥。
3. Follow → EnterCombat：On Event **AI.StateTree.PartyCombatSignalChanged**，Condition **RPG Has Party Combat Signal**，Actor 綁自身 Actor Context。也可在 Follow 的 On Tick 查此 Condition，涵蓋重啟 ST／換角後仍有效的線索。PerceptionChanged 可以喚醒重評，但不能單獨作友方開戰門檻。
4. EnterCombat 用 RPG Enter Combat；Succeeded → Combat。Combat 共用原定位／Token／Melee／搜尋，技能必須由角色先學會。所有角色共用既有團隊敵對判斷，不需要另建 Friendly AIController。
5. 有有效 CurrentEngagementTarget 才追逐；視野外的攻擊者線索不是 Sight 目標；若已屬於 Party Combat Candidates，隊友 BP 可依交戰關係選擇。這一版未提供前往傷害來源位置、強制選定玩家目標或優先保護受傷隊友的 Task。
6. 搜尋逾時／放棄後用 RPG Exit Combat，Succeeded → Root 重選 Follow；實際退戰會清掉舊線索，避免立即再次參戰。已死亡的角色不回 Follow。僅看見敵人但沒有新線索時，維持 Follow。

**Signal Max Age** 預設 5 秒，0 停用；與 SearchDuration／Damage Sense MaxAge 無關。Try Get Combat Signal 輸出 Kind、PartyMember、HostileActor；過期、退隊、敵對關係失效或敵人死亡／銷毀時回傳 false。無目標起手的 HostileActor 允許空值；原本有目標但後來銷毀不能降級成無目標線索。Clear Combat Signal 可用於 ST 拒絕此次參戰的分支。On Signal Changed 是 BP 通知；期限過期不會額外發事件，應在決策時查 Condition。

本版傳達同一 World 的同一實際隊伍，沒有距離／視線阻隔／公平選敵政策，也沒有網路複製。玩家接管時元件仍可收線索，AI Controller 停止／重啟與技能取消沿用既有契約；換角不會自動進戰。BP／ST 資產未修改，以上步驟完成後再驗 PIE。若曾自行加入舊 PartyCombatAwarenessComponent，移除它並將線索查詢／委派接至既有 PartyCollaborationComponent；ST Condition 名稱與 Actor 綁定不變。

## 死亡目標與追逐中止

Controller 會監聽目前 Sight 紀錄中的敵對角色生命狀態；死亡請求、Dying／Dead Tag 改變時立即重評候選，不等待新的 Perception 回呼或 Actor 銷毀。死亡者立即移出 VisibleHostileActors／CurrentEngagementTarget，有其他合格可見角色則沿用既有首次發現政策換選；沒有則清空並發 PerceptionChanged。仍有 Sight 紀錄的屍體保留生命狀態訂閱，復活移除死亡 Tag 後可重新成為候選；失去 Sight、UnPossess 或停止 Controller 時解除訂閱。

RPG Get Engagement Target、Combat Positioning／Strafe、Melee 及隊伍線索使用相同 Actor 可用性檢查：Actor 仍存在不代表可交戰，死亡請求或死亡 Tag 都拒絕。Positioning 的 Actor 死亡或與 Controller 最新目標不一致時 Failed 並停止自己移動、還原 Focus／速度、釋放 Slot；失敗轉場仍需按「有無有效目標」分流。此修正不自動退戰，也不改友方選敵政策或生產ST接線。不要為死亡目標產生 LastSeen 調查點。

## BP 選敵政策與 C++ Context

`RPGAIController` 新增可覆寫的純函式 **Select Engagement Target**（BlueprintNativeEvent）。未覆寫或呼叫 Parent 時，仍維持原生感知政策：保留目前合格目標，否則取首次發現的可見敵人。它不自動進戰；ST 進退戰入口不變。

在**隊友使用的 AIController Blueprint** 的 Overrides 選 Select Engagement Target，Break 輸入 Context 後回傳 Actor 或 None。敵人可繼續使用未覆寫的 Controller；若同一 Controller BP 同時供敵友使用，先依 Observer 的角色類型分流，敵方分支呼叫 Parent。本輪沒有修改生產Controller BP／CharacterAsset／ST，需使用者指定隊友Controller並接覆寫。

| Context 欄位 | 內容 |
|---|---|
| Observer | 受控角色自身 |
| Candidates | 已過濾死亡／失效／友方的當前 Sight 可見敵人，維持發現順序 |
| Party Combat Candidates | 實際隊伍成員的有效交戰敵人，不要求自身 Sight，去重 |
| Current Target | 目前仍在 Candidates 或 Party Combat Candidates 中的目標 |
| Preferred Combat Target | CombatSubsystem 保存的角色目標意圖，含換角交接；必須屬於任一有效候選陣列才能選擇 |
| In Combat | 自身 CombatComponent 的戰鬥狀態 |
| Has Combat Signal | 本次重新查詢得到的有效隊伍線索 |
| Combat Signal Kind | Damage、AttackStarted 或 EngagementStarted |
| Signal Party Member | 受傷／主動攻擊的隊伍成員 |
| Signal Hostile | 線索涉及的敵人，可在視野外；無目標揮空可為 None |

隊友 BP 建議依 Party Combat Candidates 選敵：先保持陣列內的 Current Target／合格 Preferred Combat Target，再透過 CountTargetingActors(Target,ActualPartyActors) 與距離挑選；沒有合格交戰敵人回 None。自主尋敵的敵方仍使用 Candidates／Parent。詳見下方一次性重新評估章節。

C++ 持有選擇權威：每次先建新Context再呼叫BP，回傳值必須屬於原始及提交時的有效候選（Sight 或隊伍交戰），且存活、敵對、同世界；None或不合格回傳值都清空選擇，不擅自fallback。輸入欄位唯讀；函式只做決策，不改Pawn／Tag／戰鬥狀態，也不在函式內呼叫Refresh。生命狀態／訂閱／LastSeen／目標切換與ST事件仍由C++維護，BP不直接寫CurrentEngagementTarget。

Sight變化、候選生命狀態、進退戰及隊伍線索新增／清除會重新評估。PartyFollow實作Core原生Context Provider介面，Controller取得最新線索，不逆向依賴RPGAI；沒有新ActorComponent、Controller Tick或模組依賴。自訂偏好或計時變化可由BP／ST在適當頻率呼叫 **Refresh Engagement Target**。線索期限到期本身沒有Timer事件，只有重評時才查新鮮度；Context是單次快照，勿長存供後續決策。

這是選敵策略擴充點，不是隊伍交戰集合。線索仍為一筆有期限的最近事件；失去視野後，過期線索不保證能記住所有曾參戰敵人。若需要更完整目標記憶或參戰名單，後續另設資料政策，不以任意可見敵人fallback取代。

### 查詢敵人是否正在威脅隊伍

**Is Actor Threatening Party** 是 Party Collaboration Component 的 BlueprintPure 查詢，Target 接 Observer 的元件，Candidate 接 Context.Candidates 中的 Actor。不需在 BP 取得或轉型敵方 Controller。元件 Owner 是隊伍視角，包含 Owner 自己；同 Team 的 NPC 不視為同隊成員。

回 true 需要候選存活、同世界、敵對、已註冊 CombatComponent 且 In Combat，並由 RPGAIController 的 CurrentEngagementTarget 鎖定同一真實隊伍中的存活成員。缺元件／Controller、無交戰目標、死亡請求／Dying／Dead、敵人退戰或目標退隊均回 false。查詢不檢查 Observer 是否看見候選；此查詢可用於 Sight Candidates 的局部威脅政策；隊伍交戰選敵改用 Party Combat Candidates，不強制自身 Sight。

這是當下鎖定關係，失視野後敵人進入 Search 並清空目標時會回 false；近期受傷／玩家攻擊仍由 Combat Signal 分支處理。是否保留已選目標、優先保護誰、是否進戰都由 BP／ST 決定，此查詢本身不改狀態或刷新 Controller。

Controller 沿用 raw Sight 敵對候選的訂閱管理，額外監聽候選的進退戰與原生 OnEngagementTargetChanged；敵人換目標時即重評觀察者政策，觀察者目標／候選真的改變才送 PerceptionChanged。失去 Sight 且不再是隊伍交戰候選，或 UnPossess／停止 Controller 時解除這些訂閱，不新增 Tick／Timer 或 PartyFollow 訂閱名單。候選更換 Controller 在下一次刷新時重新綁定；隊伍 membership 變化或外部偏好變化後，請從相應 BP 流程呼叫 Refresh Engagement Target，不在純選敵函式中呼叫。

## 一次性重新評估交戰目標

`RPG Evaluate Engagement Target` 將 `AIController` 綁定到 Context.AIController；進入狀態時呼叫 `RefreshEngagementTarget()`，沿用 Context 建立、`SelectEngagementTarget(Context)` BP 覆寫、後驗與提交。最終有有效目標回 Succeeded，沒有目標／Controller 不合格／控制角色死亡回 Failed。只評估一次，沒有 Tick、尋找等待、進退戰、移動或 Token 行為。`TargetActor` 是本次提交結果；後續追逐仍可使用持續 Running 的 `RPG Get Engagement Target`。

Context 新增 `PartyCombatCandidates`：PartyCollaborationComponent 按實際隊伍成員取得 CombatSubsystem 的有效交戰敵人，去重並檢查活體／敵對／同 World。不要求自身 Sight；`Candidates` 仍是自身 Sight 候選。元件沒有有效隊伍或 registry provider 時新增陣列為空。`CurrentTarget` 可來自兩者，`PreferredCombatTarget` 仍是責任意圖，不自行變成候選。

隊友 Controller BP 在既有 `SelectEngagementTarget` 中使用 `PartyCombatCandidates`，保留仍在該陣列內的 CurrentTarget／合格 PreferredCombatTarget，再按責任數量及距離挑選；回 None 表示拒絕選敵，不會自動 fallback。敵人原生預設仍只選 Sight Candidates。C++ 只接受原始快照與提交時都仍有效的任一候選，拒絕任意 Actor、死亡／友方／跨 World／中途失去資格的結果，不規定 BP 排序。

ST 可接 Evaluate Succeeded → 定位／攻擊，Failed → 由 BP／ST 判斷等待支援或退戰。Failed 僅代表這次沒有選到目標，不自動退出群組；若隊友政策是無隊伍敵人就退戰，先確認 PartyCombatCandidates 已空。不要 Failed 無延遲直接返回 Evaluate，以免每幀重入。重新評估頻率及群組／目標變更通知的 ST 接線由 BP 決定，本 Task 不新增 Controller Tick 或群組事件自動訂閱。視野外交戰目標若接 Actor MoveTo，會使用 Actor 的即時位置；需要僅使用隊伍共享線索時，BP／ST 應另外限制可選候選與移動方式。
## 敵人選敵後主動開戰

敵方流程：Sight／Evaluate選敵 → 有CurrentEngagementTarget → RPG Enter Combat（Actor綁自身）。CombatSubsystem利用Controller進戰時重報的目標，自動RegisterEngagement(Self,Target)，敵人與目標立刻具有群組關係，不等造成傷害。已在戰鬥中換目標時同樣登記新關係；失視野清目標不解除舊關係，退戰仍需明確Exit。BP選敵拒絕／未進戰／無有效目標都不宣告。

首次敵對關係會產生 EngagementStarted 的隊伍線索，沿既有 Has Party Combat Signal／PartyCombatSignalChanged即可觸發友方參戰。需要依線索種類分流的BP加入此enum值；其他隊員是否Join／Enter仍由ST决定，不自動強迫玩家或全隊改狀態。友方選敵仍用PartyCombatCandidates，避免把自主宣告用於招惹未參戰敵人。C++與指南已更新，生產BP／ST未修改。

## 角色 DataAsset 的核心、子樹與參數配置

角色 DataAsset 的 **AI → StateTree → State Tree Config** 現在包含：

- **Root**：入口 ST 的軟引用，以及該角色對入口 Parameters 的覆寫。
- **Behavior Slots**（底層仍為 LinkedOverrides）：依有效核心／子樹自動列出插槽，每列選 Inherit／Replace／Disabled。Replace 使用 Reference（子 ST 軟引用及其 Parameters）。

既有單一 StateTree 欄位在載入時移入 Root；不必立刻批次重存角色資產。第一次重新保存會寫入新格式。沒有覆寫表時仍執行核心內原本的 Linked Asset。

### 製作核心與子樹

1. 核心及子樹都使用 **StateTree AI Component** Schema，並先統一 Actor／AIController Context 的共同基底。
2. 核心把要替換的分支設為 **Linked Asset**，給它有效且固定的 State Tag，例如 `AI.Behavior.Combat`。這是狀態識別 Tag，不是 Required Event to Enter；需要先在專案註冊該 Tag。
3. Linked Asset 需可在 runtime 覆寫；不要為該連結狀態的 Parameters 建立綁定，UE 會因此禁止換資產。參數從角色的 Reference 配置提供；子樹內部仍可將根 Parameters 綁定到 Task。
4. 在角色 Root 選核心 ST；Behavior Slots 自動列出已編譯有效層級的 Tagged Linked Asset。將需要特化的列改成 Replace 並指定子樹；其餘用 Inherit。底層 Tag 仍精確匹配，作者不必逐筆手填。
5. 先編譯 ST，再保存角色 DataAsset。重複 Tag、找不到插槽、不可覆寫插槽、循環、未編譯資產及不相容 Schema／Context 都會拒絕啟動，並在 Log 說明原因。

覆寫表也能替換被選子樹內的 Linked Asset，使用同一份表。不要循環引用核心。核心保留死亡／共同進退戰編排，子樹決定戰術、搜尋或非戰鬥策略；子樹完成／失敗的意義及父層中斷需在 ST 明確接線。

### 編輯參數

先在 ST 的根 Parameters 宣告可調參數，再將 Task 欄位綁到這些 Parameters。選擇 Reference 的 ST 後，DataAsset 面板會顯示該樹的參數及逐欄覆寫選項；未覆寫的欄位繼承 ST 預設。入口與每個子樹各自保存參數，欄位同名不代表自動互傳。

改選另一個 ST 會清除該筆舊參數覆寫。重新編譯原樹時，參數依引擎 GUID／型別同步，保留仍相容的覆寫；移除或改型別的覆寫會清除並輸出 Warning。若舊配置尚未在編輯器同步，runtime 會拒絕不相容覆寫，避免默默用錯值。新增參數或未覆寫值採用當前預設。

DataAsset 是共享設定。目標 Actor、計時器、Token 與戰鬥狀態仍放在角色執行期資料，不要寫入共享定義。這版在啟動前套參數，不支援執行中熱換配置。

#### 在角色 DataAsset 設定子樹參數

1. 打開子 ST，在資產的根 **Parameters** 宣告可調數值，例如 `StrafeSpeed`，並編譯。這裡指子 ST 自己的根參數，不是核心的 Linked Asset 連結狀態參數。
2. 將子 ST 內 Task 的對應欄位綁到該參數；只有宣告參數而未綁定，不會改變 Task 的數值。
3. 在角色 DataAsset 展開 **State Tree Config → Behavior Slots**，找到對應插槽列，Mode 選 **Replace**。舊畫面或序列化名稱仍為 LinkedOverrides。
4. 在該筆 **Reference** 選擇子 ST，展開 Reference 左側箭頭，即可看到該子 ST 的參數列。
5. 勾選要覆寫的參數並填入角色值；不勾選則繼承子 ST 預設。保存角色 DataAsset，下次角色啟動時套用。

Root 與子樹即使有相同名稱的參數，也各自保存數值；修改子樹覆寫不會改動 Root 或共用子 ST 資產。直接使用核心預設子樹但仍想為角色改其參數時，也可新增該插槽的 Linked Override，Reference 選同一個子 ST，再設定覆寫。
### 保存時出現 Linked Asset 缺少子樹

引擎 ST 編譯成功不代表角色的完整配置已可執行。角色驗證會沿有效的 Linked Asset 層級檢查：Required 插槽必須有預設子 ST，或由角色提供 Replace；Optional 插槽允許缺省或 Disabled。未宣告契約的既有插槽視為 Required；有正確覆寫時，核心插槽可不指定預設資產。

如果錯誤指出某狀態 `has no effective child asset`，依訊息中的 StateTree 路徑、狀態完整路徑與 State Tag 找到該節點。補上預設 Linked Asset，或設定該狀態的 Tag 並在角色 DataAsset 填入相符覆寫；需要保留但允許缺省的插槽，可宣告 Optional 並保留有效後備狀態；Required 的空插槽仍需補齊或移除。不能只在 DataAsset 新增 Tag，核心必須真的有使用同一 Tag 的 Linked Asset 插槽。錯誤中的 Tag 指狀態自身的 Tag，不是 Required Event to Enter。

核心／子樹編譯並保存後，再驗證與保存角色資產。不會因為某個分支暫時沒有走到，就跳過該空引用檢查。
### 非同步載入與生命週期

Root 及覆寫 ST 都維持軟引用並加入 Character bundle。Controller 在角色資料初始化完成後，補充非同步載入仍未載入的核心／覆寫資產，驗證完成後建立獨立的 FStateTreeReference 與原生覆寫表，再 StartLogic。全數已載入可立即啟動；等待載入時 StartCharacterStateTree 回 false，完成後自動續啟，不需要 BP 輪詢。

重新初始化、UnPossess 或 EndPlay 取消未完成請求；序號與角色／資產檢查阻擋過期回呼。換角色先清除前一份 Linked Overrides。執行中重複 Start 不重啟。編輯器為顯示參數或 Data Validation 可以載入 ST；遊戲啟動路徑不使用同步載入。

參數若本身設定為硬物件引用，仍保有該型別的載入語義；ST 預設 Linked Asset 也是引擎原有的硬引用。這套配置保留可替換 ST 的軟引用控制，並不把所有 ST 內部資產依賴自動轉成軟引用。

## 通用行為嘗試間隔（跨狀態、子樹與 Blueprint）

`UActionIntervalSubsystem` 位於 RPGCore，使用 **Actor＋完整 Gameplay Tag** 保存遊戲時間截止點，可用於攻擊、互動、選敵、搜尋評估等用途。不需要安裝 Component，也不要求 Actor 有 CombatComponent、ASC 或 AIController。

同一 Actor、同一 Tag 共用間隔；不同 Actor 或不同 Tag 各自獨立。Tag 是精確 key，父子 Tag 不會互相封鎖。請先在專案註冊自己的用途 Tag，例如 `Action.Interval.Attack`、`Action.Interval.Interaction`。這些只是命名示例，並未自動新增為專案 Tag。

### ST 節點

- **RPG Is Action Interval Ready**：純查詢 Condition。Actor 綁定間隔擁有者，Interval Tag 指定用途；Expected Ready 預設 true，false 可判斷正在間隔中。無效 Actor／Tag 兩種模式都失敗，不消耗或重設計時。
- **RPG Try Start Action Interval**：一次性 Task。只有目前可用才寫入新的截止點，成功立即 Succeeded；尚未到期或設定無效立即 Failed。Min／Max Interval 支援隨機間隔，相同數值代表固定間隔。`Started` 與 `Remaining Time` 為進入當下的輸出快照，並非持續更新的倒數。

Task 不等待、不 Tick、不在退出時清除。切換 State、Linked Asset，甚至停止再啟動 ST 都不會重設同一 Actor 的間隔。Owner 綁角色 Pawn 時，玩家／AI 控制交接也保留該角色的時間；若綁 Controller，則時間跟隨該 Controller，請依用途選擇。

### 攻擊接線範例

1. Strafe 繼續執行原定位 Task；其前往嘗試進攻的轉場加入 **RPG Is Action Interval Ready**，並保留目標、技能、Token 的資格判斷。
2. 轉場目的先設為短暫的 **TryAttack** state，與 Chase／Strafe 放在同一父狀態下，**不要作為 Chase／Strafe 的自動進入子狀態**；只放 **RPG Try Start Action Interval**。Actor 綁自身 Pawn，Tag 與 Condition 相同，設定 Min／Max。
3. TryAttack **On State Succeeded → Melee**；**On State Failed → Strafe**。以獨立 gate state 確保尚未取得間隔時不啟動攻擊 Task，不依賴同 state 多個 Task 的執行順序。
4. Melee 照原流程進入時預約 Token、靠近及嘗試技能，完成或失敗返回 Strafe。Task 之後即使技能失敗、被打斷或更換目標，已啟動的間隔仍保留；Token 清理由原 Melee／CombatComponent 管理。


建議層級如下；箭頭是轉場，不是父子關係：

```text
FindTargetToChase
├─ Chase       [Combat Positioning]
└─ TryAbility  [Try Start Action Interval]

Melee         [Melee Attack]
```

Chase 的 **On Tick → TryAbility** 加上 Interval Ready、目標與技能／Token 資格條件；時間未到就留在 Chase。TryAbility **On State Succeeded → Melee**，**On State Failed → Chase**，明確選 Chase，不用 Parent／Root 取代。Melee 完成後按原流程回 Chase。Melee 可以維持既有位置，不必為此搬移。

父子狀態通常會共同啟用，子 state 並不代表獨立的背景計時器。若把一次性Task放Chase底下且失敗跳Parent，父層重新選子時可能又立刻進入同一個失敗Task，形成重選迴圈；應用上面的Ready條件先擋住尚未到期的進入。只有真正進入技能行為時，離開Chase才是預期結果。若希望整個技能期間定位也持續，則是另一個並行行為設計，不由這個間隔Task承擔。

Condition 只是預覽；多處同時使用相同 key 時，仍以 Try Start 的結果為準。不要只用 Condition 通過就直接施放。這管理嘗試頻率，技能自身的成本／冷卻仍由 GAS 決定；未修改既有 Melee Task 或生產 ST，作者需接上上述 gate。

首次沒有紀錄時立即可用。如果第一次進攻前也需要等待，可在進戰入口先執行一次 Try Start，再直接進入 Strafe，而不是將該次 Succeeded 接到 Melee。請勿每次進入 Strafe 都重設或重新啟動間隔。

### Blueprint 與其他行為

取得 **Get World Subsystem → ActionIntervalSubsystem**，可使用：

| 函式 | 行為 |
|---|---|
| Is Interval Ready | 只讀是否到期；不存在的有效 key 視為可用 |
| Get Interval Remaining Time | 剩餘秒數，過期／不存在／無效輸入皆為 0；不可單靠 0 判斷輸入有效 |
| Try Start Interval | 可用時才啟動；拒絕不會延長原間隔，成功後再執行受節流行為 |
| Reset Interval | 明確清除單一用途 |
| Reset All Intervals | 清除該 Actor 全部紀錄並回傳移除數量 |

例如互動 BP 呼叫 `Try Start Interval(Self, Action.Interval.Interaction, 0.5, 0.5)`，只有 true 才繼續互動；選敵評估則使用另一個 Tag。不同用途不會互相干擾。

### 時間、生命週期與限制

- 採遊戲時間，暫停時不倒數，受 World Time Dilation 影響；不是每個 Actor 的 Custom Time Dilation。
- 不建立每筆 Timer、沒有 subsystem Tick；純查詢不會改資料。到期後下次查詢即為可用，寫入時回收該 Actor 的過期 key。
- 不主動發送「到期」事件；ST 可用 On Tick 轉場查詢，事件限定流程需要自己的查詢觸發來源。
- Actor 以弱引用保存，EndPlay／Destroyed 清除，World 結束時全部清除。角色死亡 Tag、換目標、退戰或同 Actor 重新初始化不會自動 Reset；若政策要求重置，請明確呼叫。
- 最小值須非負，最大值須大於等於最小值，兩者須為有限數值；0 秒代表不限制連續嘗試。
- 支援 Game／PIE／GamePreview；跨 World Actor、空 Tag、已銷毀 Actor 均拒絕。屬遊戲執行緒上的 World-local 資料，不做網路複製、存檔或跨 World 保留。

## 近戰接觸的距離協調

待機 Strafe 間距與技能出招距離保留各自用途。不要為了處理持續後退而縮小所有角色的 MinTargetDistance，或將 StartRange 放大到動畫碰不到的位置。此功能只調整普通 Combat Positioning；命中仍由原技能／動畫／Resolver 決定。

重新開啟新版 Editor，編譯包含 RPG Combat Positioning／RPG Melee Attack 的 StateTree（目前核心與 CombatAction 子樹），在定位 Task 的 Parameter > Melee Contact 調整防守方設定。不需要額外加入 Task 或綁定攻擊者；合格近戰 Task 會在通過技能／Token 檢查後，自動登記它實際攻擊的角色。成本為零的合法技能同樣適用，等待 Token 的角色不會壓制對手。舊資產未保存這個新設定時使用 C++ 預設值；可關閉 Enabled 比較。

| 欄位 | 初始值 | 用途 |
|---|---:|---|
| Enabled | true | 該定位 Task 是否接受近戰距離協調。 |
| Pressure Distance | 350 cm | 合格攻擊者進入此角色中心平面距離且視線未被阻擋時開始協調；至少涵蓋攻擊者有效出招距離加10 cm。 |
| Max Retreat Distance | 60 cm | 從防守方首次受壓的位置起算，普通定位目的地的固定移動半徑，包含側移；追近、刷新、多人接手不會重設原點。 |
| Release Delay | 0.35 s | 最後有效壓迫消失後，暫停普通移動的短暫緩衝，允許0～2秒。 |
| Recovery Speed | 120 cm/s | 緩衝後最長2秒，以此速度上限恢復一般定位，之後回到原 Phase 速度；不改原本 Strafe 距離。 |

接近階段允許預算內的有限移動，停止自行輪換新 Slot；進入有效出招距離加10 cm或技能開始執行後，接觸保持會鎖存到本次壓迫結束，普通 Strafe 不再拉回待機外圈。保持只取消本 Task 的 MoveTo，不設 MOVE_None、不改自身攻擊／格擋／閃避或其他行為。防守方即使正在看另一名敵人，也能依實際來襲的攻擊者協調；不強制換目標。

接觸開始會釋放繞行中舊 SourceSlot 的過渡預約，避免其額外 Padding 擋住合法的短距離攻擊位置。有限移動仍檢查局部導航投射、膠囊 sweep、其他角色及目的地預約；接觸期間使用碰撞淨空取代待機 MinTargetDistance，所有避障候選與沿用中的 MoveTo 都要遵守同一預算。沒有安全位置便等待，不以避障為理由持續往後移。保持時仍有原生實體碰撞／depenetration，不強拉或推開角色。

正常結束、取消、換目標、逾時與 StateTree Exit 回收攻擊登記；死亡／Dying、銷毀及失去原 Controller 會使其失效。接近者 MOVE_None 時暫停施壓，恢復後重登記；執行中自己的施放鎖不會使攻擊登記失效。每筆登記0.75秒未刷新即過期，避免異常任務遺留。所有來襲者共用防守方同一預算，需沒有壓迫並完成緩衝及恢復期才取得新原點。導航連結穿越期間暫緩接觸干預，不主動中斷連結。

觀察定位 Task 的 bMeleeContactActive 與 bMeleeContactHolding，分別表示受協調和接觸保持。測試時保留原先不黏人的 Strafe 間距及動畫可命中的 StartRange，讓一個 AI 攻擊另一個持續定位的 AI，對照 Enabled 開關；檢查接近、接觸、命中／揮空、取消、換目標與多人包圍。這不是全場固定戰鬥範圍：外部擊退、閃避、移動中的角色和下一輪交手仍可改變戰場位置；也不保證動畫必定命中。實際關卡 NavMesh／動畫手感及網路複寫仍需另驗。


## 玩家近戰窗口共用 Melee Contact（2026-10-23）

既有防守方Melee Contact同時接受AI Task lease與RPGCore玩家phase窗口，仍只有一個世界退讓錨點／半徑；不依防守者當前選敵決定是否受壓。玩家到接觸距離後有獨立短暫保持上限，同接觸／恢復期間的Combo或其他玩家不補滿預算。玩家窗口取消／死亡／換角／過期後不繼續強制保持，距離恢復仍用原ReleaseDelay／RecoverySpeed；AI自身執行的既有保持語義保留。

防守者須開啟本Task的Melee Contact。玩家的技能設定、預設0.6秒窗口／0.3秒保持與完整窗口契約，唯一權威為RPGCore/Private/Targeting/README.md的「玩家與AI共用近戰接觸協調」。不增加技能Profile／Controller／Module依賴；明確閃避／格擋與NavLink沿既有規則。

## 共用技能執行第一版（2026-10-25）

新增 **RPG Execute Ability**（FStateTreeExecuteAbilityTask）。同一Task支援技能指定的Melee／Immediate策略；策略唯一作者為Ability DataAsset，不讀角色策略，也不由Controller改策略。既有RPG Melee Attack保留原名、參數及binding作legacy adapter，與新Task共用準備／GAS收尾實作，既有StateTree不會自動遷移。

### 技能資料

Ability DataAsset → **AI > Preparation > Preparation Settings**：

- Strategy = Melee：原近戰接近／八向Slot／Focus／面向／LOS與MeleeContact協調。ApproachSpeed、ApproachTimeout、MoveUpdateInterval、FacingTolerance、SlotPadding從本技能設定讀取。
- Strategy = Immediate：不執行導航、不借Slot／Contact、不改Focus／接近速度。Actor目標必須已符合StartRange及Profile正式條件；失敗不改走接近策略。
- ExecutionTimeout：等待實際GA結束的安全上限，不是以動畫長度推定成功。
- StartRange沿 **Ability > Targeting**，新Task對Actor目標即使沒有Profile也檢查此施放範圍，不新增第二份Task射程。Profile存在時需有效且StartRange不得大於AcquisitionRange。
- 既有 **AI > Eligibility > Can Be Used By AI** 仍須啟用。Attack Tokens需求按技能決定；原地自身增益通常應關閉Requires Attack Token，否則沒有外部Token池可預約。

無外部目標的自身增益：Strategy=Immediate、RequiresActionTarget=false、RequiresAttackToken=false，GA沿原有Self Resolver產生效果；本功能不替技能新增Resolver或效果。未知策略／無效設定明確失敗，不隱藏fallback。

### StateTree接線

1. 新增RPG Execute Ability，AIController綁Schema的AIController Context。
2. AbilityId可直接設定固定Id，或綁既有SelectAbility結果；不需更換選技策略。
3. Target不綁定時保留Mode=Auto。若顯式指定，Mode=Actor，將來源Actor輸出綁到 **Target.Actor**。不可將Level Actor直接寫進Task模板。
4. Mode=NoExternalTarget表示明確無外部目標，Actor保持空；只適用Immediate且技能不要求ActionTarget。Actor失效不能變成NoExternalTarget。
5. Task的ResolvedTarget、Phase與FailureReason供觀察／轉場。Running等待正式GAS結束，Succeeded只表示GA正常結束，沒有保證命中。
6. 由定位／Strafe轉入本State前，先離開／停止其移動Task；不要在同一並行階層讓兩者競爭MoveTo、Focus或Slot。恢復定位由StateTree成功／失敗轉場決定。

Auto：無Profile且不要求目標的Immediate直接使用NoExternalTarget；其餘以本招Profile的有界候選呼叫Controller **Select Ability Target**。沒有Profile則候選只取既有交戰目標，不自行掃描世界。預設偏好合格交戰對象，否則取第一候選；BP可覆寫或拒絕，但Native會後驗候選成員與技能資格。Auto只解析一次，途中不換技能／目標／策略。明確Actor輸入跳過Controller選擇。

Melee候選取得延後面向與LOS，讓接近／轉向有機會完成；範圍、高低差、生命、陣營與Tags仍有效。Immediate及GA正式啟動前會驗完整條件。準備查詢傳全部合格候選，不受Profile.MaxResults截斷；玩家與legacy查詢不變。

### 目標與生命週期

本次技能目標獨立於CurrentEngagementTarget，Controller選技目標不寫交戰對象。ASC透過本次GAS event envelope傳入已解析目標，GA在成本／首效果前採納；以RequestId／Spec／Avatar／ActorInfoGeneration識別，不使用共享NextTarget。沒有此envelope的玩家／legacy施放仍走原Targeting流程。同GA／Combo固定本次ActionTarget。

一般退出、死亡、失去Actor目標、普通控制遺失／ActorInfo世代改變、準備或執行逾時都會停止本請求；只取消它實際啟動的GA。正式玩家接管的例外見下段。Immediate不清理別的近戰準備資源。Melee先停止自己的準備移動才啟動GA；一般取消時先清準備，再請求取消GA，以避免同步End回呼的新行動被舊清理覆蓋。Token沿CombatComponent按真正GA End回收；不可取消GA在Task退出／逾時後可繼續，Token保留到實際結束。

第一版限定authority端、ABaseCharacter與URPGGameplayAbility；不新增插件／模組／依賴。沒有自動建立遠程保距、治療選人、復活／地面目標；生產StateTree／技能資產需作者依本節試點遷移。多人context傳輸、Cook與正式關卡PIE尚需另驗。

### 施放中切換為玩家控制（2026-10-25）

透過ARPGPlayerController.PossessCharacter／Possess接管角色時，以OnPossess的同步作用域標記正式交接；新舊施放Task若已進入Execute，只解除自己的GAS監聽並回收AI準備資源，不取消正在施放的GA。若仍在接近／轉身而尚未啟動，則取消準備並歸還Token，不自動替玩家出招。普通StateTree退出、單獨UnPossess、死亡、逾時的取消政策不變。

交接順序：先讓該角色的active RPG GA結束舊Controller綁定的Aim／Approach／Contact輔助（保留GA與Montage），再退出AI並還原準備層的Focus／轉向設定，最後完成Possess與RefreshAbilityActorInfo。GA綁定新Controller，保留原ActionTarget、phase／Combo與施放鎖，不重選目標、不重啟技能或補滿當段校正預算；後續phase仍可依原規則校正。已綁GA的Token由CombatComponent持有到真正End，不能在換角時提早釋放。

不能只略過CancelAbility：Aim可能仍保有接近階段的bUseControllerDesiredRotation=true快照，等到控制器改變才結束，會把已還原的玩家設定蓋回AI設定，造成不按方向鍵也隨鏡頭轉身。此處以先釋放內層Aim、再還原外層AI準備的順序解決，不強制覆寫角色預設旋轉設定。

## 關卡球形戰鬥領地（2026-10-25）

第一版只提供關卡球體、內外門檻與返回狀態。敵人選配安裝；隊友維持既有玩家／隊伍參戰政策，不增加玩家距離限制。沒有生成群體軟範圍、個別出生點半徑或 CombatGroup 領地合併。

### 關卡與敵人設定

1. 在關卡放置原生 `CombatTerritory` Actor。紅色 `OuterSphere` 的 Sphere Radius 是追擊極限（預設 2000 cm）；Actor 的 `InnerRadius` 是綠色內圈（預設 1500 cm），應小於外圈。球體不碰撞、不阻擋玩家與導航。使用三維角色中心距離，包含高度；均勻縮放會同時縮放兩圈。
2. 僅在需要限制的敵人 Blueprint 加入 `CombatTerritoryComponent`。隊友 Blueprint 不加入。元件於 authority BeginPlay 按初始位置尋找包含自己的最高 Priority 球體；同優先重疊或無球體會警告且保留舊行為。可在關卡角色實例明確指定 `Territory` 解決重疊，但必須同世界且包含初始位置。
3. 每名敵人綁定成功後固定球體與返回點；反覆 `BindTerritory` 不會把追擊途中位置變成新家點，也不會因走進另一球體自動換區。返回點由初始位置向內圈安全半徑收斂，讓出生於外圍的敵人亦能返回內側；不是新的個別戰鬥半徑。若該點無可達導航，返回會重試而不傳送。
4. `ReturnDelay` 預設 2 秒：戰鬥中持續無合法目標後開始返回。失去界外目標或已開始的無目標倒數會保留返回需求，即使既有 StateTree 提早退戰也不會丟失；重新取得合法目標才解除待返回。`ReturnAcceptanceRadius` 預設 80 cm。角色中心被擊退出外圈則立即返回，不等待目標逾時。返回不回血、不無敵、不改碰撞。

### 敵人 StateTree 接線

在存活分支下，讓 `ReturnToTerritory` 與 `Combat`／`NonCombat` 同層；不要把 Return 放在要求 IsInCombat=true 的 Combat 裡，因為開始返回已明確 RequestExitCombat。

- Return 分支設為高優先，Enter Condition 用 `RPG Is Returning To Territory`，Actor 綁受控角色。
- Task 用 `RPG Return To Combat Territory`，AIController 綁 schema 的 AIController。
- 在共同存活父分支加入 `On Event: AI.StateTree.TerritoryChanged` → Return，Condition 同樣為 Returning。這個事件只在返回狀態改變時發送，不需要每 Tick 自我重進。保留死亡轉場的較高優先權；初始選子狀態也讓 Return 優先，以涵蓋事件早於樹啟動的情況。
- Return `On State Succeeded` → NonCombat 或既有重新選擇入口。一般感知／傷害的 Chase 轉場放在 Combat／NonCombat 內，不要在共同父分支無條件覆蓋 Return。角色返回期間原生選敵為空且拒絕 RequestEnterCombat。
- 無導航／路徑不可達時 Task 維持 Running，每 0.5 秒重試，不會假裝到家或立即重開戰。到達返回點、位於內圈且實際速度 <=5 cm/s 才完成。

### 行為與約束

新目標必須進入內圈；既有目標可保留到外圈。越過外圈會清空交戰目標，僅回到外圍緩衝不會重新接戰，必須再進內圈。元件每 0.1 秒檢查界線穿越；只在合法候選集合改變或目前目標失格時重評，不因每次輪詢重跑 BP 排序。原始 Sight 資料仍保留感知事實，給 SelectEngagementTarget 的候選與提交後驗才套用領地政策。

角色自身接近內外圈之間時，普通定位的偏好目的地向內圈收斂，候選不再允許進一步向外。定位、近戰準備及舊 MoveTo 目的地均後驗；Controller 的 MoveTo／RequestMove 亦檢查路徑，不能以「合法終點」允許繞出球體。投影後的路徑按角色中心高度檢查；直接移動終點與地面導航點的座標來源不同，分別處理。保留或重算的路徑每次監控只檢查尚未走過的部分。

返回時僅接受到返回點的路徑；從界外開始允許不增加離球心距離地回到外圈，入圈後路徑不得再出圈。取消自身技能準備與可取消 GA，攻擊 Token 仍按真正 GA End 回收；不可取消技能沿原契約等待實際結束，不強制解鎖別人的移動鎖。

這是 AI 選敵與導航意圖的限制，不是實體牆。外力、Root Motion／自訂技能位移仍可能使角色短暫越界，元件在下一次更新進入返回；特殊 NavLink 的實際弧線也不等於路徑折線。球體半徑按角色中心，不保證整個膠囊都在球內。技能命中與飛行中的投射物不增加領地傷害資格篩選。

此版本不複製領地狀態、不保存追擊進度。移除球體會解除該約束；玩家接管時不套用敵人政策，再交回 AI 若仍越界則重新返回。生產敵人 BP／StateTree／關卡需依本節接線與放置後做 PIE 驗收。


## StateTree 插槽契約：Required／Optional

### 在核心或子 ST 定義契約

1. 選取 Linked Asset state，保留原生 State Tag 作為插槽穩定識別。
2. Details 的 **State → Requirement** 選 **Required** 或 **Optional**。此為專案 EditorDataExtension，資料存在同一 ST，編譯後的 runtime extension 亦隨資產保存。
3. 預設子樹仍使用原生 Linked Asset 欄位。Required 可留空作模板，但每角色的有效配置必須補齊；Optional 可真正沒有子樹。
4. Optional 必須有有效 State Tag，並允許 runtime override。若 Linked Asset Parameters 的 binding 使引擎禁止 override，先調整該插槽設計；不要跳過檢查。
5. Compile、Save ST，再開啟或刷新角色配置。舊樹未設定時預設 Required，既有角色 Override 預設 Replace，保留原語義。

### 在角色 DataAsset 編輯

**State Tree Config → Root** 選核心後，**Behavior Slots** 自動列出已編譯、已載入有效層級中的插槽；標題含樹／State 路徑與 Required／Optional。新列預設 Inherit。

| Mode | 行為 |
|---|---|
| Inherit | 使用該 Linked Asset 的原生預設；保留原生狀態參數。Optional 無預設時該分支不可選。 |
| Replace | 指定 Reference 子樹，展開原有 GUID 參數覆寫面板；可沿用相同預設資產只改角色參數。 |
| Disabled | 只限 Optional，該角色略過分支，即使核心有預設亦停用。保留舊 Reference 供切回，不把它當有效替換。 |

Behavior Slots 的列由 ST 插槽自動產生；介面不提供手動新增、刪除、清空、插入或複製陣列元素。既有列的 Mode、替換 ST 與參數仍可編輯。

切換到 Replace 後會顯示 Reference 資產選擇欄位；選擇子 ST 後會更新參數與其巢狀插槽，無須重開角色面板。Inherit／Disabled 隱藏 Reference，但保留先前的替換設定。

Required 的 Disabled 選項隱藏，原生不允許 runtime override 的插槽只可 Inherit；runtime 仍後驗，避免改檔繞過。角色多選時停用插槽編輯，請逐角色編輯，以免不同插槽列表按索引互相套值。未知／失效舊項保留並標記，可修正其 Tag，不提供手動刪除陣列列項；真正未知 Tag 仍報錯。父插槽停用或替換後不再使用的已知子插槽設定可保留，重新啟用後再驗。

未使用的 Reference 不在 Config.GetAssetPaths 的直接請求中，但核心原生硬引用及既有 Character bundle 仍可能包含其依賴；不是整個資產依賴圖的 lazy-load 保證。runtime 仍由原 Controller 非同步載入配置與清理過期 callback。

### 父樹選擇與後備

Disabled 以角色獨立的空 linked override 表達；Optional 無預設亦無有效 child。引擎因此選不到該 Linked Asset，父狀態可繼續選下一個合法 sibling。它不會進入一棵立即成功的假空樹，不修改共享 ST，也不建立每角色複本。

核心應使用能選擇後備 child 的流程，並保留一個可 Running 的 Idle／其他有效分支。只有空 Optional、沒有任何後備的父狀態仍可能選取失敗。直接轉場到停用插槽也無法選取，請依可用目標設計轉場，不將失敗當完成。此功能不會自動新增 RequestedBehavior／AutonomousBehavior、Idle 或對話／帶路流程。

State Tag 在專案契約中是精確 key；runtime 對 UE 階層比對建立必要的子 Tag 保護並優先更精確的 key，避免父替換誤套到子插槽。相同 Tag 若需要不同有效子樹且無法明確解析會報錯，建議每個可獨立配置的插槽使用不同 Tag。

### 多人近戰的已到位占位（2026-10-26）

八方向Slot用於規劃未來移動目的地；已在合法攻擊距離的角色，應以當前膠囊足跡登記實際占位。共用準備流程現在優先檢查當前位置，再考慮先前／偏好的移動格，避免已可出招還被要求換格繞行。

- 移動目的地預約沿原八方向互斥與CapsuleRadius＋SlotPadding，不放寬Strafe／接近規劃。
- 當前已站住的Melee位置及Execute期間，以ReserveOccupied登記當下Actor位置與實際CapsuleRadius。兩個分離的身體可同屬一個角度格，仍檢查與其他預約的空間重疊。
- 實際占位不再將雙方SlotPadding各加一次，避免已符合身體間距卻互相卡住，或正在施放的防守者把整個近戰目的地環擋住。
- 射程、面向、LOS、技能／Token、領地與一般取消資格仍需全部通過。新舊Melee Task共用此規則；技能StartRange、SlotPadding與Token名額不因修正自動改值。

區分正常等待與站位阻塞：Token不足仍需等待名額；已取得名額且已站在合法位置，不應再因同角度格而等別人GA End或站位lease過期。若名額設定為1，同一目標仍同時只允許其預算內的攻擊者；本修正不把空間分格變成另一份隱藏的攻擊名額。

## 接入 Dialogue 劇情模式

在 AI 的 StateTree 將 **AI.StateTree.StoryModeChanged** 作為 On Event 轉移。加上 **RPG Story Mode Requested** 條件，將 Actor 綁到 Context 的 **AIController**。進入劇情分支使用 **Expected Requested = true**，離開用 **false**；離開時重新選擇目前適用的自主分支。

Dialogue 在 Focused 階段會對 Speaker／參與角色自動提出請求，切至 FreeMovement 時只保留 Set Interaction Mode 的 Keep Story Mode Participants 選中者，其餘釋放本輪自動請求；切回 Focused 再全部取得。空清單沿原行為釋放全部自動請求。FreeMovement 的選項暫時 UI focus 不改變 AI 控制。自動請求同步涵蓋 Trigger 初始綁定、中途 Bind Speaker Actor 及 LS 綁定。Focused 中沒有 AI 的 Speaker 會在完成 AI 接管後補請求；玩家接管則釋放。Set Actor Story Mode 可用於額外的手動來源，其釋放不會撤銷 Speaker 的自動請求。

同一 Controller 可以有多個請求來源。事件在第一個請求與最後一個釋放時發出，重新啟動 StateTree 時也會補送仍有效的請求。Blueprint 可查 **Is Story Mode Requested**，或綁 **On Story Mode Requested Changed**。沒有配置轉移的 StateTree 仍按原作者設定運作。

最後一份請求釋放後，Controller 排程延後的感官重新評估，讓 StoryModeChanged 先完成退出分支，再刷新目前的可見敵對目標並補送 **AI.StateTree.PerceptionChanged**。持續可見的目標不會再產生新的原生 Sight 邊緣通知，因此自主分支應沿這個事件判斷目前事實。這不是直接要求進戰；視野、敵我、領地及目標政策仍適用。重新進入 StoryMode、解除控制或結束 Controller 會取消待執行的恢復，不影響其他請求持有者。
