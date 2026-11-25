# Combat Targeting 與玩家視角軟鎖

這套系統使用專案自己的 C++，不依賴 UE 的 Beta TargetingSystem 插件。它提供候選查詢與有限前搖對準；實際命中與 GE 仍經原有 AbilityTargetResolver。

## 為一個近戰技能啟用

1. 在 Content Browser 建立 Data Asset，類別選 `CombatTargetingProfile`。建議命名 `DA_MeleeTargeting`。
2. 初始可用 AcquisitionRange=350cm、HalfAngle=60度、MaxHeightDifference=150cm、Relation=Hostile、RequiresAbilitySystem=true、RequireLineOfSight=true、MaxResults=1。這些是起始值，尚未經生產動畫校準。
3. 開啟目標 `AbilityAsset` 的 `Ability > Targeting`，指定 TargetingProfile。AI 的 StartRange 可先設220cm，但必須大於雙方 capsule 半徑＋SlotPadding＋10cm，且不得大於 AcquisitionRange。
4. 開啟 AimAssistSettings.Enabled；初始角速度360度／秒、最大總修正60度、最長前搖0.2秒。沒有目標也能揮刀的技能保持 RequiresActionTarget=false。普通揮砍保持 RestrictHitsToActionTarget=false；只有單體指定技能才開啟它。
5. 使用既有 `PlayPhaseAndWait` 的 GA 會在有效 Montage 每段開始時自動開啟對準，在該段結束／中斷／Combo交接時清理。直接播放 Montage 的 GA，可在播放前呼叫 `StartActionTargetAim`，需要停止跟蹤時呼叫 `StopActionTargetAim`；GA End／Cancel 會清理。
6. 既有 TriggerEffect Notify 開啟命中窗口時會停止跟蹤。可用 AimAssistSettings.StopEventTag 指定更早的 GameplayEvent；缺少事件時由 MaxDuration 停止。
7. 重開新版 Editor，確認 Profile 與技能資產可保存／載入，再做下方 PIE 檢查。沒有 Profile 的技能維持原行為，不需批次修改死亡／受擊／復活技能。

`StopActionTargetAim` 關閉跟蹤，但面向控制會維持到該段／GA結束，避免 AI Focus 或玩家控制旋轉在揮刀中重新接管。不要將手動打開的窗口留在長期不結束的 GA。

角度輔助只支援無 Root Motion 的地面近戰；Task 發現角色正在播放 Root Motion 時停止，不與動畫根旋轉爭用。遠程預判及鎖定鏡頭尚未實作。

## 啟用前搖短距離推進

在已指定 TargetingProfile 的 AbilityAsset 中，展開 `Ability > Targeting > ApproachAssistSettings`，開啟 `Enabled`。使用既有 `PlayPhaseAndWait` 的 GA 會自動啟動；直接播放 Montage 的 GA，在前搖開始前呼叫 `StartActionTargetApproach`，必要時呼叫 `StopActionTargetApproach`。用 `GetActionApproachStatus` 查看停止原因及實際累計路程。

首輪限玩家、非 Root Motion、近似平地，且技能的 `CanMoveWhileCasting` 必須關閉。每個有效 PlayPhase 各有一次推進嘗試與獨立距離／時間預算，Combo 下一段會重新開窗；同一段內重複 Start、到位、命中或拒絕後都不補充預算。直接播放 Montage 而未使用 PlayPhase 的 GA 仍每次 activation 只嘗試一次；沒有合法目標、起始太遠或安全條件不符時仍照原流程揮擊。AI 保留原本接近與起手距離。

| 設定 | 預設值 |
|---|---|
| DesiredSurfaceGap | 50cm，角色 capsule 表面之間的目標間距 |
| MaxTravelDistance | 150cm，實際累計路程上限 |
| MaxSpeed | 1000cm/s |
| MaxDuration | 0.15秒 |
| MaxStartAngle | 起始面向左右45度 |
| TargetDriftLimit | 自窗口開始最多移動50cm |
| ArrivalTolerance | 5cm |
| StopEventTag | 選配，提早關閉推進的 GameplayEvent |

期望中心距離＝雙方縮放 capsule 半徑之和＋DesiredSurfaceGap。已在間距內不移動、不後退；起始所需推進超過總距離或速度×窗口時不啟動半程接近。間距需依實際武器 HitScan 調整，不能保證命中。

### 調大距離卻沒有推進時

MaxTravelDistance只是總路程上限，不會讓角色固定前進那段距離，也不會擴大選敵範圍。起始需要距離仍須同時小於MaxTravelDistance與MaxSpeed×MaxDuration；超出後者回傳InsufficientTime，整次不啟動。Details顯示10m/s即1000cm/s，乘0.15秒仍只有150cm，單改MaxTravelDistance=1000cm不會解除時間限制。已有足夠間距時直接Reached，不因增加上限而多走。

可先在無障礙平地，將靜止敵人放正前方、雙方中心距離300～400cm做明顯效果試驗：實際使用的TargetingProfile.AcquisitionRange=600cm；技能MaxTravelDistance=1000cm、MaxSpeed=20m/s（2000cm/s）、MaxDuration=0.2秒、DesiredSurfaceGap=50cm，其餘沿預設，CanMoveWhileCasting=false。這是未經生產PIE校準的試驗組；速度×窗口提供400cm預算，不表示整個600cm選敵範圍都能到位。雙方半徑若各42cm，400cm中心距離需移266cm，理想約0.133秒。

MaxDuration不會延長動畫前搖，命中Notify／StopEvent／phase若更早到仍會截止。避免只把速度極端調大：現版每幀最多8個20cm子步（160cm），大delta未消化完該幀預算會Expired，並不補超大步。

每次PlayPhase啟動後讀GA.GetActionApproachStatus，查看Result／TravelDistance，並確認GetActionTarget：InsufficientTime是速度×時長不足，OutOfBudget是總路程不足，TargetInvalid需查是否無目標／Profile範圍／角度／資格，Reached可能已在間距內，UnsafeGround／Blocked需查地面或阻擋，Unsupported需查玩家控制、地面模式、RootMotion與移動鎖。修改時先停止PIE，保存實際被GA使用的技能與其引用Profile，再重新PIE；不要重複呼叫Start補嘗試次數。

推進維持既有 `MOVE_None` 施放鎖，只有同一技能持有唯一 casting lock 時才允許 capsule sweep；每步最多20cm，每幀最多8步。牆、角色阻擋、懸崖、懸空、移動平台或不合適地面便停止，不繞牆、不推開角色。另一來源取得鎖、外部停用／落下、取消、死亡、換 Avatar／Controller 皆撤銷本次推進。結束推進不提前解除技能移動鎖，不保留 dash 速度。

有效 TriggerEffect 開啟命中窗口、StopEventTag、phase 收尾／Combo交接及 GA End／Cancel 都會停止推進。事件先於 movement tick 到達時不再移動，沒有等待下一幀消耗的位置命令。角度與位置可各自停止，真實傷害仍由原 Resolver 決定。

這些參數是試驗起點，尚未以生產動畫校準。重新啟動新版 Editor 後，先在單招開啟並驗證靜止／橫移目標、持續移動輸入、障礙、落差、取消與 Combo；第一版可能有腳滑，不支援階梯、空中、移動平台、Root Motion 協同及多人 prediction。

## 玩家與 AI

- 玩家使用 ARPGPlayerController 時預設走下方的視角軟鎖；普通 APlayerController 或關閉 Enable Player Soft Targeting 時維持 Actor cone。覆寫角色 BP 的 BuildAbilityTargetingContext 時應呼叫 Parent 並保留 View snapshot，或明確自行提供完整 Context。SourceActor 由 GA 強制指定為真正 Avatar。
- 玩家軟鎖每次依本招 Profile 篩選，再按目前視角／輸入排名；有效明確 pin 使用 Require 優先，失效 pin 回到軟鎖全候選。預覽與近期 CombatTarget 不會覆寫本次最高分；關閉軟鎖後的 legacy pin／Prefer 規則保留。query 與 preview 不寫 CombatSubsystem。
- legacy AI 起手只驗證當前 ARPGAIController.CurrentEngagementTarget；即使角色 BP 要求 NearbyOverlap，GA 仍強制使用該 Actor 的 explicit集合＋Require，不擴張感知。共用Execute Ability Task可傳本次獨立目標，GA在成本前採納，契約見RPGAI StateTree README。已施放技能在正式玩家Possess交接時保留原ActionTarget與GA，先關閉舊Controller的Aim／Approach／Contact輔助再還原AI準備，原phase嘗試預算不補滿；只更新Controller綁定與GAS控制器快取，後續phase可沿原目標校正。
- ST Melee 對有 Profile 的技能讀取 AbilityAsset.StartRange，無 Profile 則沿用 Task.AttackRange。起手後仍核對 GA ActionTarget 等於原本 BoundTarget，避免 Token 與出招對象不同。
- `GetActionTarget` 回傳這次 GA 的目標，不代表已命中。整次 GA／Combo 保持同一 Actor，目標失效後不自動重選。一般揮砍仍可命中其他真正被 Resolver 偵測的合格角色。

## 查詢 Interface

`CombatTargetingLibrary.QueryTargets(Profile, Context)` 是有成本的 BlueprintCallable，不是 Pure。資料回傳 Status、弱 Actor 候選、當次 AimLocation、距離、角度、Score與查詢計數。距離／高度以 Actor 中心計算，QueryOrigin 只用於 LOS；AimDirection 在 legacy／AI 模式為水平意圖方向；玩家視角模式另外讀取 View 投影資料。

- ExplicitCandidates：只查傳入集合，空集合保持空，不 fallback。
- NearbyOverlap：有界 Pawn object overlap，再按 Actor 去重；角色必須有可供 query 的 Pawn 碰撞。第一版目標限 Character，非角色道具不納入。
- Require：指定 Actor 仍需在候選內且合格，否則無結果。
- Prefer：legacy／AI 通過所有資格後，分數差在 SwitchScoreMargin 內保持偏好；玩家軟鎖忽略 Prefer，直接採最高分。
- ValidateTarget：重新驗證同一 Actor；legacy／AI 包含 cone，玩家視角不以畫面／方向作淘汰門檻。保留顯式集合與 Require 限制，不換目標。
- ValidateTargetEligibility：C++ 持續追蹤用，只驗角色資格、範圍／高度與角色 LOS，不重套取得視域／cone。玩家視角取得的 GA／Aim／Approach 採用此入口；legacy／AI 保留原驗證。

過濾包含自身、不同 World、失效／死亡、team、ASC Tags、角色中心水平距離、高度與 Profile LOS；legacy／AI 另套 HalfAngle。玩家排名不使用 cone。平手先近者，再於啟用朝向時計較角度，最後依 world-local identity 穩定排序；不保證跨程序 identity 相同。

普通 GE 命中後驗檢查生命、敵我與Tags，不要求仍在原軟鎖cone內；武器真碰到別人仍可造成傷害。Dying 不會被重新選敵、對準或推進追蹤，但真正 Resolver 命中時，若 CombatComponent.CanReceivePostDeathHitReaction() 仍允許，會保留既有死亡前額外受擊。窗口關閉／Dead 仍拒絕；敵我、Profile／技能 Tags、指定單體與每窗口去重繼續生效，不讓重複 Timer 樣本冒充新的一擊。這裡不把候選查詢當武器碰撞，也不自動放大 HitScan 範圍。

啟用Profile的技能會在每個Resolver命中窗口按Actor去重，同一Timer／Sweep重複回報不重複造成傷害；重新開啟窗口會清除該窗口紀錄。多段多hit技能須明確建立不同窗口，不能依賴同一長窗口反覆回報來連續扣血。未啟用Profile的技能保持原Resolver語意。

Context.bDrawDebug 可畫來源方向與選中候選的分數／距離／角度；EvaluatedActors與LineTraces供定位查詢成本。第一版同步執行，LOS仍會檢查所有通過cheap filters的候選；玩家預覽依 Controller.SoftTargetingSettings.UpdateInterval 節流；技能發動時立即查詢。其他角色應在攻擊／重選事件呼叫，避免大量角色每Tick查詢。

## 驗證與手動驗收

Automation：`IronicRPG.RPGCore.Targeting`。相關回歸另跑 Core 的 CastingMovement／ResolverLifecycle／Phase、CombatSystem與RPGAI Melee／Token。

唯讀資產檢查：`IronicRPG.RPGEditor.Targeting.AssetBaseline`，記錄現有 HitScan BP 的 trace／timer 呼叫與兩段攻擊Montage的Notify時間，不保存／修改生產資產。這個檢查不能取代PIE手感與武器軌跡驗證。

PIE至少檢查：玩家／AI對靜止、橫移、後退目標；多敵人重疊；牆角與不同樓層；前搖轉向後命中窗口不再追蹤；受擊取消、Combo、死亡／復活、換角與立即重施放。先記錄相同動畫／距離／速度下的成功與揮空，再調StartRange與前搖窗口。不要把來源碼或synthetic fixture通過當作已修復實際命中率。

本輪未將生產技能批次綁上Profile；啟用屬於內容調校，需要依以上步驟選定招式與窗口。

## Combo 每段的位置校正

玩家位置推進以每個有效 `PlayPhaseAndWait` Task 為窗口。下一段有效 Montage 開始前會重新嘗試推進；同一段重複啟動不會增加距離或延長時間。每段仍使用相同 ApproachAssistSettings，命中 Notify、StopEvent、換段、取消與 GA 結束會關閉該段推進。角度對準原本已逐段啟動，這次補上位置推進的相同作用範圍。

整套 Combo 保留原本捕捉的 ActionTarget；每段重新檢查校正資格，不在換段時自動換敵人。目標死亡、超出 Profile／角度／地面等限制仍可拒絕該段輔助。不同段可以分別移動，因此全套 Combo 的總路程可能超過單段 MaxTravelDistance；單段的限制與碰撞安全並未放寬。

既有 GA 若每一段皆使用 PlayPhaseAndWait，重開新版 Editor 後即可驗證，不需增加第二份 Targeting 設定。若後續段直接播放 Montage 或只跳 Section、未開始新的 PlayPhase，則不會自動建立新的位置窗口。使用 GetActionApproachStatus 判讀的是目前／最近一段，不是整套 Combo 的累計。
## 玩家視角與輸入全候選排名（2026-10-24）

流程為「技能 Profile 搜尋與資格 → 所有合格候選視角／輸入評分 → 最高分 ActionTarget → 每段 Aim／Approach」。正常玩家 Context 使用 NearbyOverlap，先從角色中心搜尋全部可查詢 Pawn；範圍是水平半徑＋高低差。畫面、輸入與玩家朝向不縮減候選集合；只要 Profile 還有合格對象，便回傳最高分，沒有資格者仍回傳 NoTarget。

### 設定位置與分層

重開 Editor，在 `BP_Controller > Class Defaults > Combat > Targeting > Soft Targeting Settings` 直接設定，不使用玩家 DataAsset。

| 欄位 | 預設 | 意義 |
|---|---|---|
| Enable Player Soft Targeting | true | Controller 總開關；關閉後沿原本 Profile cone／排序。 |
| Use Actor Facing | false | 玩家角色朝向是否加入分數；開啟仍不形成排除背後目標的 cone。 |
| Actor Facing Weight | 1 | 開啟朝向後的權重。 |
| Screen Center Weight | 4 | 實際畫面中心偏好，越高越偏鏡頭中央。 |
| Distance Weight | 1 | 越高越偏角色附近。 |
| Use Move Input Bias | true | 是否採目前移動按鍵的世界方向。 |
| Move Direction Weight | 16 | 有有效輸入時的三維射線偏好；提高以強化按鍵選敵。 |
| Move Direction Distance Scale | 100cm | 三維射線距離分數的柔和衰減尺度；此距離給半分，並非範圍上限。 |
| Input Dead Zone | 0.2 | 當幀輸入長度超過門檻才啟用方向偏好。 |
| Prefer Camera Line Of Sight | true | 鏡頭看得到者加分；看不到也能作為候選。 |
| Camera Visibility Weight／Channel | 4／Visibility | 鏡頭 LOS 偏好與 trace channel。 |
| Update Interval | 0.075秒 | 只控制預覽更新間隔；出招永遠重新查詢。 |

技能 `UCombatTargetingProfile` 統一提供 AcquisitionRange、MaxHeightDifference、Relation、ASC／RequiredTags／BlockedTags 與 RequireLineOfSight／Channel；MaxResults 在所有合格目標評分後才截取。Profile.HalfAngle／DirectionWeight／DistanceWeight／SwitchScoreMargin 為 AI／legacy 排序，玩家使用 Controller 排名設定。Profile 的角色 LOS 是硬資格；Controller 的鏡頭 LOS 是分數，兩者用途不同。

移除 Controller 中重複的搜尋範圍、高度、陣營、ASC／Tags／角色 LOS、Acquisition／Retention Screen Radius、Switch Score Margin、Release Grace Time、Max Direction Distance／Angle。原有 ScreenCenterWeight、DistanceWeight、InputDeadZone、UpdateInterval 等同名欄位可沿用；刪除欄位不再生效，新欄位用 C++ 預設，請核對 BP 客製權重。舊 UPlayerSoftTargetingProfile 僅供舊資產載入相容，完全不參與目前玩家選敵，不刪使用者資產。

### 評分規則

所有分數皆在 0～1：距離分數＝1－水平距離／Profile 半徑；畫面分數＝1／(1＋離中心投影半徑)，投影以 constrained view 的半高為單位並包含 aspect。鏡頭後方給畫面分數0；畫外仍有較低分，不會被刪除。

有效輸入由角色中心建立向前半直線，目標到半直線的距離計入高度；落在輸入背後時以到角色中心的三維距離計算。方向分數＝1／(1＋三維距離／MoveDirectionDistanceScale)，沒有夾角或垂距硬門檻。可選角色朝向分數＝1－水平夾角／180。鏡頭 LOS 分數為可見1、遮擋0。最後取目前有效訊號的加權平均；沒有輸入就不加入方向權重，沒有有效畫面就不加入畫面與鏡頭 LOS 權重。全部有效權重為0時，以角色距離排序。

最高分直接獲選，舊 Prefer／preview 不保留次佳對象。有效明確 hard pin 優先，仍須通過同一 Profile 資格；失效 pin 於玩家軟鎖模式回到一般排名。AI 繼續只能攻擊當前 CurrentEngagementTarget，不會由本次 fallback 搜尋其他角色。顯式 Context 的空集合／Require 仍遵守呼叫端明確限制，不能憑空增加成員。

### 預覽、輸入與生命週期

Controller 只提供 View／PlayerSettings／MoveIntentDirection 快照，不在 BuildPlayerTargetingContext 中另外選敵。GA 每次發動直接以本招 Profile 查詢，不先採納舊 SoftCandidate。查詢完成後記錄最近使用的技能 Profile 與候選，Controller 後續以同 Profile 定時更新 `GetSoftTargetCandidate`，可供 UI 顯示；第一次使用有 Profile 的技能之前沒有獨立的預覽候選。預覽不寫 CombatSubsystem，不代表目前 GA 的 ActionTarget。失效／被回收的 Profile 不繼續提供預覽。

重用 CharacterControlComponent 原有 MoveAction，從 EnhancedPlayerInput.GetActionValue 讀處理後當幀值，與 CharacterMove 共用 ControlRotation.Yaw 的地面方向轉換。不讀 Velocity／TargetDirection，也不依賴 Move BP override 呼叫 Parent。MOVE_None 施放鎖不阻斷讀取；松鍵／Canceled、停 Mapping、離開 Gameplay mode、換角與死亡皆拒絕殘留輸入，Flush 清預覽並拒同幀殘值。

畫面使用 ULocalPlayer 實際 perspective 投影，處理 pitch、roll、FOV、鏡頭偏移與 constrained rect。缺 viewport／有效 POV 時仍以輸入及距離選合格角色，不拿角色視線冒充鏡頭。遠端鏡頭傳輸／prediction、orthographic／VR 的投影尚未實作。

### 選中與校正是不同限制

角色朝向、最大可修正角與實際可轉角是三件事。Aim 在窗口內最多轉 DegreesPerSecond×MaxDuration；MaxCorrectionAngle=180 不代表會即時轉180度，命中 Notify 也可能提早停止窗口。

Approach.MaxStartAngle 現在可設0～180度，Details 與原生驗證一致，預設仍45度。角度相對推進啟動瞬間的角色 Forward；180度允許完整方向（包含正後方）直接開始位置校正，仍須符合選敵資格、距離／時間、地面與碰撞條件。使用新版 Editor 將 DA_AbilityTest > Approach Assist Settings > Max Start Angle 設為180即可測試；本次未改生產資產值。小於180度的值仍保留原本起始角限制。

每段 phase 會立即依序建立 Aim／Approach，兩者之後並行，不等待 Aim 轉完；若設定較小起始角而被拒絕，該段不自動重試。180度允許角色尚未轉完時先沿目標方向移動，不會增加 Aim 的角速／時間，也不會延長前搖或補充推進預算。若未來需要明確「先轉身、再推進」，仍需另做同窗口內的協調。先前90度限制診斷為歷史記錄；本次180度驗證見記憶 Session `2026-10-24--full-angle-approach`。

同 GA／整套 Combo 仍固定 ActionTarget，期間改視角／輸入只影響下一次 GA。玩家持續追蹤只重驗 Profile 資格，不重套選敵畫面或 cone。`Use Actor Facing=false` 不會解除技能 Aim.MaxCorrectionAngle／角速／時間、Approach.MaxStartAngle／距離／時間／碰撞／地面條件；側後方可選中但仍可能超過這招允許的轉身／推進。實際命中繼續由 Resolver 決定。

Automation PlayerView／MoveRay 涵蓋完整 nearby 資格篩選、畫外／鏡頭後方、反向輸入、三維柔和衰減、最高分與列舉順序、朝向開關、遮擋、缺鏡頭、預覽使用技能 Profile、GAS 真實發動與固定目標、Enhanced Input＋MOVE_None、松鍵／Mapping／UI／flush／換角。實際手感與權重需重開 Editor 做 PIE：側背敵人、左右與斜向輸入、肩視偏移、鏡頭過場、上下樓、遮擋、取消與 Combo。NullRHI 回歸不代表已驗收生產命中率。

## 玩家與AI共用近戰接觸協調（2026-10-23）

玩家的每個 PlayPhaseAndWait 可透過原生接觸窗口接入 AI 既有 MeleeContactSubsystem，與 AI 攻擊者共用防守方的固定退讓錨點／預算。推進到位（Reached）只結束位移，不提前結束本段接觸窗口，讓到位後剩餘前搖仍可短暫保持普通 Strafe。

### 使用與調整

在 AbilityAsset > Targeting > Approach Assist Settings：

| 欄位 | 預設 | 用途 |
|---|---|---|
| Enabled | 原設定 | 玩家位置輔助總開關，必須開啟才自動接入接觸協調。 |
| Coordinate Melee Contact | true | 本招是否與 AI 共用接觸協調；遠程或不需要者關閉。 |
| Contact Window Duration | 0.6秒 | 從本段開始起算的窗口硬上限，允許0～1秒內的正值。 |
| Contact Hold Duration | 0.3秒 | 首次接近到接觸距離後，普通 Strafe 保持的上限，最高0.5秒。 |

防守 AI 的 Combat Positioning Task > Melee Contact 也須 Enabled。現有已開 Approach、指定 TargetingProfile、並使用 PlayPhaseAndWait 的玩家技能在重開 Editor 後會自動接入，不需新增 BP 接線或批次保存資產。沒有目標、AI 自身技能、沒有開 Approach 或關閉 Coordinate Melee Contact 都不發玩家窗口；AI 原 StateTree lease 保持既有權威，不重複登記。

接近時仍允許原本的小幅退讓。接觸門檻從雙方 capsule 半徑＋DesiredSurfaceGap＋ArrivalTolerance 推導（不超過技能 AcquisitionRange），既有協調再使用接觸容差；不是把 StartRange 當作真實武器長度。近距離時短暫停止普通 Strafe，到保持上限後可在共享退讓半徑內走位。明確閃避／格擋、其他 Task、NavLink 與真正碰撞／命中流程維持原行為。

### 窗口與取消契約

- 本段窗口與推進 Task 分開；到位不會立即解除接觸，重複開始同一段不續期。窗口沒有每Tick心跳續租，漏Tick也受絕對截止時間保護。
- 有效命中開始時關閉角度／位移輔助，接觸窗口可繼續覆蓋命中期間；相同 NotifyState 的命中結束才提前關閉。未觀察到本段開始的舊 Notify End 不關掉新接觸窗口。單次 Notify 沒有 End 時依phase清理／硬上限收斂。
- phase結束／Combo交接、GA End／Cancel、StopEventTag、死亡、Avatar／Controller更換會釋放或立即使接觸無效；原防守方距離恢復仍沿用短暫緩衝與慢速恢復。玩家停止後不保留普通Strafe的強制保持。
- 防守方在同一接觸／恢復期間只有一筆玩家保持預算，新phase或另一名玩家不補滿已消耗的保持時間；玩家與AI也不各得一個退讓半徑。AI自身合法執行所帶的保持仍沿原政策。
- 這不是整個GA／Combo的永久凍結，也不保證武器一定命中。長前搖可能需要調整Contact窗口或另行校準推進啟動點；本次未改Reached後重追、推進預算、Montage／Notify時間、武器Trace或StartRange。

RPGCore透過CombatSignalSubsystem的原生中立生命週期事實通知RPGAI，沒有Core反向依賴、沒有新Module／Plugin，也不藉此發AttackStarted或強制進戰。只有普通AI定位消費限制，玩家移動模式不受這份防守約束控制。

Automation涵蓋玩家窗口真正接入既有query、到位後前搖、保持硬上限與Combo不補滿、混合玩家／AI錨點、命中收尾、取消／死亡／換角／Avatar／漏Tick截止。NullRHI測試不能取代實際武器命中；PIE請對照Coordinate Melee Contact開關，記錄到位與首次命中時間差、AI後退距離、普通Strafe和明確閃避，並測長前搖、取消與多攻擊者。
