# RPG 技能

## 在 Actor Blueprint 加入 ASC

在 **Components → Add** 搜尋 **RPG**，選擇 **RPG Ability System**。一般 Actor 上的元件會由 GAS 初始化，將該 Actor 設為 Owner 與 Avatar。繼承自 `ABaseCharacter` 的 Blueprint 已有原生 `AbilitySystemComp`，請直接使用它。

一般 Actor 可呼叫 **Learn Ability** 或 **Learn Abilities**，使用 `Allowed Characters` 為空的 Ability Asset。需要角色專用屬性、動畫或角色保存資料的技能，仍須搭配對應的角色功能。

C++ 使用 `#include "Abilities/RPGAbilitySystemComponent.h"`。

## 技能啟動輸入與 Phase 播放設定

## 查詢真正啟動技能的按鍵 Tag

在 RPGGameplayAbility Blueprint 使用 **Get Activation Input Tag**，取得本次透過 ASC `AbilityInputTagPressed` 啟動技能的確切 Tag。即使同一技能裝在多個輸入槽，也回傳真正按下的那個 Tag，不從目前裝備或最近按鍵反推。

來源在 GAS PreActivate、啟動通知與 Blueprint Activate 之前保存。整次技能與 Combo 換段保持相同值；Combo 緩存輸入仍由 PlayPhaseAndWait 的 Buffered Input Tag 傳遞。已施放時再按、Combo 消耗／阻擋的輸入、重新裝備均不改來源。GAS 拒絕啟動時不留下待用來源；同一 Spec 的重入／Per Execution 實例也不共用來源。

由直接 TryActivate、AI 或 Gameplay Event 啟動回空 Tag，不將 EventTag／InstigatorTags 當作按鍵。End 回呼中仍可讀來源，完成 End 後清空；下一次啟動重新取值。此查詢記錄輸入路由所在 ASC 的本機啟動，沒有新增 RPC 或來源 Tag 的網路同步，遠端單獨接收的 GAS 啟動不推測按鍵。

## PlayPhaseAndWait 的可選播放設定

刷新既有 **PlayPhaseAndWait** 節點並展開進階接腳：

1. **Override Playback Settings** 預設 false，保留 Chooser 的所有播放設定。
2. 設 true 後，將 **Make Character Anim Entry** 接到 **Playback Settings**，或拆分 Struct Pin。
3. 可設定 Play Rate、Start Section、Start Time Seconds、Anim Root Motion Translation Scale。

沿用現有 `FCharacterAnimEntry`，四個播放欄位現在可由 Blueprint Make／Split 編輯，不新增平行設定結構。開啟覆寫時四個欄位整組採用傳入值，並非只替換非預設欄位；動畫本身仍依 Phase Index／技能 Tag 經角色 Chooser 選取，不更換該 Montage。Start Section 與 Start Time 同時設定時沿用 GAS 的 Section 優先規則。

Stop When Ability Ends 沿用 Chooser 與原有 Phase 清理政策，不參與此播放覆寫。Phase 仍固定允許 Blend Out 後的中斷通知，避免舊問題造成 GA／Owned Tags 卡住；`bAllowInterruptAfterBlendOut` 不參與覆寫。Combo 提交與各 terminal 回呼沿用下方契約。舊節點不接新參數時行為保持不變，必要時 Refresh Node／Compile Blueprint 顯示新接腳。

# PlayPhaseAndWait：Combo 換段接線

`OnComboTransition` 提供本段緩存的有效輸入，由 Blueprint 決定是否有合法的下一段。確認下一段後，必須先提交舊段交接，再播放下一段；否則新 Montage 仍可能中斷舊段並觸發其 `OnInterrupted`。

1. 重新啟動 Editor，刷新既有 `PlayPhaseAndWait` 節點（Refresh Node），顯示 `Phase Task` 物件輸出。
2. 在該段 `OnComboTransition` 的輸入分支確認下一段後，以**該段**的 `Phase Task` 為 Target，呼叫 `Commit Combo Transition`。
3. 將回傳值接到 Branch；只有 `true` 才立即執行下一個 `PlayPhaseAndWait`。不能在 Commit 與播放之間插入 Delay 或其他 latent 節點。
4. 沒有合法下一段時不呼叫 Commit，讓本段正常播放完畢。最後一段 `OnCompleted` 接 End Ability；真正的 `OnInterrupted`／`OnCancelled` 繼續接原本的 End／Cancel Ability。

`CommitComboTransition` 只在當次 `OnComboTransition` 的同步執行鏈、GA 仍 Active 且舊 Task 未結束時成功一次；提早、延遲或重複呼叫都回傳 `false`。若回傳 `false`，不要繼續啟動下一段；它不會自行 EndAbility，終止規則仍由 BP 決定。

成功提交會先移除舊段 input listener、Gameplay Event callbacks 與內層 Montage terminal delegates，再靜默 EndTask 內外兩層。它不廣播 Completed／Interrupted／Cancelled，也不直接停止 Montage 或結束 GA；下一段會接手 Montage 播放。這不是可任意取消動畫的介面。

此 C++ 變更不會自動修改現有 GA 的 Blueprint 接線。自動回歸以原生 Montage delegate 模擬換段同步中斷，驗證同一 GA 保持 Active、新段外部中斷仍結束 GA、未接受分支保留正常完成，以及外部取消只通知一次；實際動畫銜接、Notify 時序與 PIE 仍需另行驗收。

## Resolver 的生命週期

GA 是自己啟動之 Resolver 的生命週期管理者。動畫 Notify Begin 開啟命中窗口；Notify End 提早停止對應的窗口。若動畫中斷而沒有送達 Notify End，`URPGGameplayAbility::EndAbility` 仍會停止所有進行中的 Resolver，不需在 GA Blueprint 再補一條 Resolver 清理線。

每個窗口清理前會先解除該 GA 的 `OnTargetResolved` 訂閱；重複或遲到的 Notify End 不重複清理。GA 不再接收已關閉窗口／已結束技能的結果，其他訂閱者則保留。重複 Notify Begin 會先結束舊窗口，再啟動新窗口。

`EndResolveTargets` 會先呼叫既有 Blueprint `EndResolveTargetsEvent`，再清除**綁在 Resolver 自身物件上**的 Timer 和 latent actions，最後清空 Source。自訂外部事件訂閱、其他物件持有的 Timer、子物件工作或無物件綁定的 lambda 仍由該 End event 解除／取消；不要在 End event 啟動需要繼續存活的 Delay／Timer。

結束 GA 時先清理既有 Resolver，保留 `BeforeEndAbility` 與 missed Notify fallback 在當下產生的同步結果，再清理它們啟動的 Resolver；延遲至 GA 結束後的結果不再套用。若需要技能結束後持續存在的投射物或其他工作，應交給具有獨立生命週期的物件。

此保護以 GA 確實呼叫 End Ability／Cancel Ability 為前提；單純播放其他動畫而讓 GA 繼續 Active，仍需正確處理動畫 Task 的 `OnInterrupted`。

## Blend Out 期間受擊中斷

PlayPhaseAndWait 等待完整 montage 結束，因此底層 montage Task 固定允許 Blend Out 之後的中斷通知，不再沿用 FCharacterAnimEntry.bAllowInterruptAfterBlendOut=false 的靜默結束選项。其餘播放參數預設沿 Chooser；本頁的可選播放覆寫只影響當次 Phase。其他直接使用 PlayMontageAndWait 的呼叫維持自己的參數。

正常BlendOut只發OnBlendOut、不提早結束Phase／GA；其後被受擊Montage取代仍發OnInterrupted。BP須將真實中斷接End／Cancel Ability，讓GAS自行解除ActivationOwnedTags與清理Resolver；不能只手動移除Tag。已接受Combo仍先CommitComboTransition並退休舊Task，故換段不會誤結束整個GA。依UE預設 AbilitySystem.PlayMontage.FireInterruptOnAnimEndInterrupt=1；本專案未發現關閉該CVar的設定。

驗證：PlayPhaseAndWait.LateInterruption以真正GAS activation／owned tag、正式montage factory及原生OnMontageBlendingOut(false)→OnMontageEnded(true)先紅後綠；另覆蓋正常結束、早期中斷、Combo與取消。生產GA_Test仍需PIE確認實際受擊時機及BP終止策略。
## 從 GA 取得 Avatar 與查詢其他技能

GA Blueprint 可呼叫 Get RPG Ability System Component from Actor Info 取得 URPGAbilitySystemComponent，或 Get Avatar Base Character 取得 ABaseCharacter。ASC 來自 GAS ActorInfo，不假設 Owner 就是 Avatar，也不額外搜尋元件；無 ActorInfo／類型不符回 null。非實例化技能或 CDO 無可用的每角色 ActorInfo 時，也不提供角色引用。

ById 函式的 AbilityId 使用 FRPGId 值傳遞；Find Ability Data By Id 的 OutAbilityData 為輸出參數。

ASC 的 Ability|Query 節點均為唯讀，不載入、學習或啟動技能：

- Find Ability Data By Id：查詢已學習且 GAS Spec 仍存在的 FAbilityData 副本（含 Asset、Level、SpecHandle），回 bool。失敗會清空 OutAbilityData。
- Get Ability Instances By Id：回傳該已學習 Spec 現存的 URPGGameplayAbility 實例；Only Active=true 僅回傳正在執行者。包含 Per Actor／Per Execution 實例，不回傳 CDO，也不為查詢建立實例；非實例化技能無實例可回傳。
- Is Ability Active By Id：以 GAS Spec.IsActive 判斷至少一個 execution 正在執行，適合判斷其他技能是否已啟動。實例存在不代表技能 Active，技能亦可能在查詢後結束。

查詢以本 ASC 的 LearnedAbilities 為索引：未學習、學習載入尚未完成、無效 Id 或 Spec 已移除回 false／空陣列；單純 GiveAbility 而未登記學習資料的 Spec 不提供 RPGId 查詢。這是目前本機 ASC 的狀態，不新增網路複製或全世界技能查詢。若 BP 只是阻止某技能與死亡技能同時播放，可直接用 Is Ability Active By Id 作決策；本介面不會自行中止、取消或改寫死亡流程。


## 技能保存、裝備與AI使用資格

保存規則由角色技能來源決定；裝備與 AI 資格仍獨立：

| 設定 | 位置 | 作用與預設 |
|---|---|---|
| Save To Character Data | 角色的 FAbilityData | 由來源強制：已學技能 true、永久內建技能 false。 |
| Can Be Equipped | 技能 AbilityAsset 的 Ability / Eligibility | 是否允許 ASC EquipAbilityById 配置輸入欄位，預設 true。 |
| Can Be Used By AI | 技能 AbilityAsset 的 AI / Eligibility | 是否允許 AI Task 主動施放，預設 true，保留既有AI行為。 |

死亡、受擊等系統技能建議取消 Can Be Equipped 與 Can Be Used By AI。兩者不影響學習、Gameplay Event 或明確 TryActivateAbilityById；因此不會阻止死亡／受擊事件觸發其GA。AI允許不表示一定是攻擊技能，未來選技仍須根據用途Tag與目標篩選。

ASC 提供 Can Equip Ability By Id 與 Can Use Ability By AI 純查詢，只檢查已學習且Spec存在，以及對應資產資格；不檢查冷卻、消耗、目標、射程或Token。Melee的就緒檢查已加入AI資格，進入條件與實際Task啟動都沿用此檢查。停用AI資格不會中止已執行的GA。技能設定不是角色目前裝備狀態；目前裝備仍由ASC的輸入Tag對Id映射表示。

舊 AbilityGrantType 欄位保留 deprecated 讀取相容，不再作新資料編輯入口。載入舊 tagged asset／save record 時，Equippable 轉成 Save To Character Data=true，Default／NonSavable 維持不保存；不從舊enum推斷裝備或AI資格，因為舊程式沒有施加這兩種限制。遷移後清空舊值，後續改保存開關不會被舊資料覆蓋；資產重存後使用新欄位。角色初始化再依上述來源強制保存規則；此底層舊格式遷移不會覆寫來源政策。不自動批次保存生產資產。

既有BP若使用AbilityGrantType，請改接Save To Character Data或AbilityAsset資格欄位並刷新Make／Break FAbilityData節點。獨立政策變更沒有新增選技Task、Combo推進或新模組依賴；SelectAbility入口見下節。技能等級透過 ASC 的 Set Ability Level By Id 更新，同步 GAS Spec 與角色保存紀錄；內建技能拒絕更新。


## 角色 DataAsset 的兩類技能

| 編輯位置 | 用途 | 保存與遊戲中修改 |
|---|---|---|
| Default Data → Initial Learned Abilities | 新角色起始已學技能，可設定初始 Level | Save To Character Data 強制 true，可升級與移除。 |
| Abilities → Innate Abilities | 永久內建技能，Level 是角色定義固定值 | Save To Character Data 強制 false，每次初始化授予，不可在遊戲中升級／忘卻。 |

兩個清單的保存 checkbox 都鎖定，載入、編輯、保存與 runtime getter 都會正規化。新學到的非內建技能也固定保存；目前沒有臨時技能來源。同一 Id 在兩類清單中重複、清單內重複、空 Id 或非正等級均會使角色 Data Validation 失敗，初始化也拒絕該定義。

初始已學清單只套用於新角色。讀取保存角色時，Learned Abilities 是目前技能的權威清單，絕不補齊缺項，避免忘卻的技能復活。永久內建技能每次重新授予，舊存檔同 Id 的紀錄不會改寫固定 Level，也不再寫回 Learned Abilities。

遊戲中使用 ASC 的 Set Ability Level By Id、Unlearn Ability、Unlearn All Abilities；後兩者會保留內建技能，移除也清除對應輸入槽位。角色初始化使用獨立的 private reset 完整重建。Get Character Data 同步目前 ASC 的技能與裝備映射，傳送快照因而保留主動技能與新等級。不要在一般玩法直接呼叫 GAS 的 ClearAbility／ClearAllAbilities 或直接改 Spec.Level；底層管理入口不受此玩法契約保護。

舊角色 BP DefaultAbilities 保留唯讀載入相容，不再提供新作者編輯，仍視為永久內建來源。遷移時移至對應角色 DataAsset 的 Innate Abilities；同 Id 以新 DataAsset 定義優先，不重複授予。此版本不批次重存 BP／DataAsset 或修改 slot。已經因舊 bug 從 slot 消失的可變技能不自動恢復，因為無法和玩家主動忘卻區分；請用新遊戲或仍保有紀錄的存檔驗證。

## 角色Blueprint選技策略

在BaseCharacter的Blueprint子類中，從Functions的Override清單覆寫Select Ability。它是有回傳值的BlueprintNativeEvent函數，並非Component的多播通知。輸入Context是當次唯讀快照，回傳要選擇的FRPGId；回傳空Id表示不選擇，不會再偷偷退回原生選擇。不要在此函數啟動技能、改裝備或開啟Delay／Timer。

Context提供Character、可空的Target Actor、Source，以及Candidates：每個候選的Ability Data包含Id、目前GAS等級、AbilityAsset、SpecHandle；另有Ability Tags、Is Equipped、Equipped Input Tags、Is Active與Can Activate。Ability Tags直接複製AbilityAsset.AbilityTags，是建立Context當下的值快照，不合併ASC角色狀態Tag、輸入Tag或GAS Spec動態Tag。等級取自GAS Spec，不會藉此寫回學習資料或存檔。Can Activate包含GAS自身資格／冷卻／消耗檢查，且排除已Active技能；不是命中、射程、導航、Token或目標Tag檢查的保證。

呼叫端使用Evaluate Ability Selection(Target Actor, Source, Out Ability Id)：

1. 依Source建立Context；Equipped只取ASC已裝備映射對應的已學習技能，Learned取全部已學習技能（含已裝備）。兩者都排除無效／PendingRemove Spec、無Asset與Can Be Used By AI=false。
2. 呼叫角色Select Ability一次，BP依候選進行距離、用途、權重等策略。未覆寫時，原生依Id排序選第一個Can Activate候選；此排序只有確定性，不是戰術優先序。
3. 檢查選擇來自原候選，並重建目前資格以拒絕已卸裝、移除／重學、新Active、AI資格改變或目標銷毀的結果；要求同一Spec、ASC與角色初始化世代。失敗清空Out Id，不換另一技能補救。

Target Actor可空，支援未指定目標的決策；非空時須有效且與角色同World。它只供策略評估，不改CurrentEngagementTarget，也不把TargetData／TargetTags送給GAS。角色ASC的ActorInfo必須已初始化且Avatar就是該角色，尚未完成學習的技能不會出現在快照。重入Evaluate會直接失敗，純讀Context／ASC查詢不受影響。

ASC的Get Ability Selection Candidates與角色Build Ability Selection Context供獨立查詢／預覽；一般執行流程應呼叫Evaluate，不要直接呼叫Select而略過結果驗證。未裝備技能的敵人應明確選Learned來源；預設預覽來源是Equipped。此流程不啟動GA、不申請Token、不開始ActionInterval、不寫入DataAsset或Controller，也不會自動更新既有Melee Task的固定AbilityId。

最小BP策略：For Each Candidates → 過濾Can Activate及候選Ability Tags → 選出希望的Ability Data.Ability Id → Return。只有Can Be Used By AI=true不能保證用途合適；請先將死亡、受擊等系統技能取消AI使用資格。現有ST／BP執行接線仍由作者處理；本次未新增ST選技Task或Combo功能。

## 施放時的移動鎖

AbilityAsset 的 Can Move While Casting 設定保持原用途；關閉時，RPGGameplayAbility 在成功提交啟動費用後向角色既有 RPGCharacterMovementComponent 取得鎖，End Ability／Cancel Ability 只釋放本次取得的鎖。BP 不需要增加鎖節點，動畫 Interrupted／Cancelled 仍須接原本的 End／Cancel，才能結束 GA 及其移動限制。

同時執行的技能各自持有來源與唯一 handle。只要任一鎖尚未釋放，MovementMode 就保持 None；消耗提交失敗、重複 End、其他技能 End 不會解除仍執行中技能的鎖。GA 保留取得鎖時的 MovementComponent 弱引用，即使 ASC Avatar 改變也只釋放原角色的鎖。

MovementComponent 在第一個鎖取得時保存原本 MovementMode／CustomMovementMode。鎖定期間，外部透過 SetMovementMode 或 DisableMovement 提出的最新要求會取代恢復目標，但實際模式維持 None；最後一個鎖釋放才套用該目標。故 Travel Start 的 DisableMovement 不會被技能結束解開，Travel End 的 Walking 也不會繞過尚未結束的技能。原本 Falling／Swimming／Flying／Custom／None 均保留；不強制恢復 Walking，不保存施放前速度、落地位置或模擬暫停期間的重力。

C++ 介面為 AcquireCastingMovementLock(Source, OutHandle) 與 ReleaseCastingMovementLock(Source, Handle)。OutHandle 必須原本無效，而且必須使用持有者的成員變數：取得鎖會先寫入 handle，再改 MovementMode，因此同步 MovementMode 回呼能立即釋放它。呼叫者須先記住 MovementComponent，釋放前先清自己的 handle／元件引用；相同 Source 可持有不同 handle，但必須逐一配對釋放。未知、已釋放、來源不符的 handle 不影響其他鎖。來源為弱引用，不延長持有者生命；鎖依明確 release／元件 EndPlay 清理，不透過 GC 自動解除。角色結束時清鎖但不恢復移動；不支援以直接寫入 MovementMode／CustomMovementMode 欄位繞過統一政策。

此介面沿用現有 MOVE_None 施放期間停止移動的語義，沒有新增 Root Motion、多人複製／prediction、死亡永久停機或元件熱替換政策。死亡後是否仍禁止移動，須由角色既有生命／行動規則另行決定；最後一個 GA 結束本身不代表永久死亡鎖。

