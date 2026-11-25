# CombatSubsystem 第一版接線

`UCombatSubsystem` 是 CombatSystem 模組的權威端 WorldSubsystem，原本的 abstract 空框架已提供原生 implementation。從 Blueprint 的 Get World Subsystem 取得 CombatSubsystem。僅支援 Game／PIE／GamePreview，不同步到 Client，不存檔，不提供敵人位置。

## 建立與加入

- **Register Engagement(Initiator, Opponent)**：登記敵對交戰關係。兩者必須存活、同 World、authority、具已註冊 CombatComponent 與原生 RPGTeamAgentInterface。Initiator 必須視 Opponent 為 Hostile；相同／友方／中立／無效 Actor 拒絕。重複及反向登記相同關係回 true，不新增資料或重複通知。
- **Join Combat With(Supporter, Participant)**：明確加入一名 friendly Participant 已涉及的群組。Participant 沒有群組時拒絕。這不代表附近全部同陣營角色參戰；呼叫端負責真實隊伍 membership／參戰政策。
- 原生 CombatSignal 的有效 Damage／有目標 AttackStarted 自動嘗試 Register Engagement。Report Attack Started 仍需攻擊 GA 的成功起手接線；無目標揮空不建立群組。Signal 不合格仍可供其他既有線索消費者使用，不因群組拒絕而改其語意。
- 敵人先經 Select Engagement Target 提交目標，再由 ST／BP 呼叫 RPG Enter Combat／Request Enter Combat。Controller 既有進戰通知重報目標，CombatSubsystem 自動登記該已進戰 AI 與目標，不需要等傷害／攻擊起手，也不必在 BP 重複 Register。進戰後更換有效目標亦登記新關係；只選目標但未進戰仍不建立群組。此共同規則適用所有 AI，隊友的 BP 策略應只選有效隊伍交戰候選。
- 隊友因隊伍參戰決定加入支援時，呼叫 Join Combat With(Self, PartyMember)，再沿用 RPG Enter Combat。若加入失敗，自行重評，不假設已有群組。

登記群組不自動改 IsInCombat、不建立 CurrentEngagementTarget；角色自身進退戰仍由 CombatComponent，行動由 ST／BP 決定。支援關係只連接資料，不強制移動或攻擊。

## 查詢與通知

- **Get Combat Group Id(Participant)**：Invalid GUID 表示無目前群組。
- **Get Group Participants(GroupId)**：存活參與者快照。
- **Get Combat Opponents(Participant)**：該群組內、對 Participant 為 Hostile 的存活參與者；包含看不見的敵人，不包含附近未參戰者。可判斷群組是否仍有敵人，但不提供即時位置，也不能直接當作 Move To Actor 的感知資格。
- **Get Combat Team Members(Participant, Include Self=true)**：同一群組內、與 Participant 的有效 TeamTag 完全相同的存活參與者，包含玩家與 AI。預設包含自己，關閉 Include Self 可供敵人選敵時計算「其他同陣營角色」的責任數量。不同 TeamTag 即使態度為 Friendly 也不算相同陣營；不是玩家隊伍查詢。無群組／無效或死亡輸入／無 TeamTag 回空陣列。不額外要求 IsInCombat=true，群組關係本身即為此處參戰資格。
- **On Combat Groups Changed**：資料提交後通知。收到通知重新查詢，不長存 GroupId／Array；合併或拆分後 ID 可能改變。

群組是交戰／支援關係的連通集合；共享 Actor 或明確支援橋接會合併。移除橋接參與者後會拆分，僅有友方支援邊、已無敵對交戰的集合會關閉。Actor 對 Actor 的關係存在期間不因失視野而清除。

## 退出與限制

**Remove Participant(Actor)** 移除該角色所有關係，重新整理群組；重複呼叫回 false，不重複通知。CombatComponent 的明確 Request Exit Combat／OnUnregister 會通知子系統清理，即使 IsInCombat 本來就是 false 也移除群組；RequestExitCombat 原本「是否改變自身狀態」的回傳契約不變。死亡請求、Dying／Dead Tag 與 Actor EndPlay 亦立即清理。不自動復原死亡前群組，復活後需新交戰事實。

搜尋／放棄／撤退仍需要 ST／BP 明確退出；本版沒有自動逾時、感知遺忘、導航距離或群組策略計時。暫不提供單一關係解除、仇恨、群組 Token、全队自動加入、目標選擇政策、關係網路複製或存檔。團隊關係更換時由外部流程先 Remove Participant 再按新關係登記，避免沿用舊連接。

既有敵方／隊友 BP、ST 未自動重接到此框架；下一步是隊伍協作查詢與隊友 Search／Support 政策整合。其他宿主若已有 CombatSubsystem 的 Blueprint 子類，應確保只採用一個實際 implementation，不同子系統實例不共享群組。

## 角色目標與玩家／AI 換角

群組表示「誰正在交戰」，目標登記表示「角色目前準備對付誰」，不是 Token／技能執行，也不是即時感知資格。登記只保留 weak Actor，每名角色最多一個目標；玩家指定目標及尚未進戰的 AI 選敵不建立群組；已進戰 AI 提交目標會建立交戰關係。目標提交不自行進戰。角色目前沒有目標，不代表整個群組結束。

| 入口 | 用途 |
|---|---|
| Get Combat Target(Character) | 讀取该角色目前有效的目標意圖；失效／過期回 None |
| Get Combat Target Mode(Character) | Player／AI／Uncontrolled，依目前實際 Controller 判斷 |
| Set Player Combat Target(Character, Target, Pin Target=true) | 給目前玩家控制的角色設定明確鎖定目標；拒絕其他 AI 角色、友方／死亡／跨 World 目標 |
| Clear Combat Target(Character) | 清除一名角色的意圖，不解除整個交戰群組 |
| Get Targeting Actors(Target) | 全 World 目前負責對付該目標的角色；呼叫端須篩真實隊伍 |
| Count Targeting Actors(Target, Characters) | 在傳入的角色名單中計數，包含玩家、排除重複／無效／過期紀錄 |
| On Combat Targets Changed | 目標或維護模式改變／清理後通知；重查快照 |

### 自動維護

RPGAIController 每次真的變更 CurrentEngagementTarget 都透過 Core facts 更新登記，包括清空；重新進戰會重新登記仍有效的目標。AI 停止／UnPossess 的暫時清空不刪掉交接意圖，交給 Pawn 原生 ControllerChanged 通知轉換。Core 不引用 CombatSystem；CombatSystem 經 Core native provider 回傳目標給選敵 Context 的 **Preferred Combat Target**。

預設 AI 選擇順序：有效 Current Target → Candidates 中的 Preferred Combat Target → 原首次可見政策。BP 覆寫 Select Engagement Target 時可自行插入 Preferred 分支；它可能在視野外，只有出現在 Candidates 才能回傳，Core 最後仍會驗證 Sight。未加入新的 AI／移動 Task。

玩家有目標 AttackStarted 或玩家造成有效 Damage 時，推定自己正在對付该目標。被敵人打中不會把敵人自動設為玩家目標。推定紀錄受 **Player Target Hold Time** 控制，預設3秒、0／非有限值停用推定；同目標新攻擊刷新期限。Pin Target=true 的有效明確鎖定優先，推定攻擊不覆寫它。既有 GA 的 Report Attack Started hook 未接時，仍只能靠有效命中補推定；揮空無目標不猜測敵人。

換角以角色 Actor 為 key，**A 的目標不拷貝給 B**：

1. A（玩家）切走，原目標轉為 A 的 AI 意圖，不再受玩家推定期限限制；之後 AI 選擇新目標／清空或退出會更新它。
2. B（AI）切入，B 的原目標轉為 B 的玩家短期意圖，沿用 Player Target Hold Time；玩家鎖定／攻擊／命中再維護它。
3. 暫時 Uncontrolled 的交接空窗保留有期限的意圖並仍計入負責人數，不會短暫變成無人對付；若無新 Controller 接手，期限到後自動釋放。

觀察受控 Pawn 的原生 ControllerChanged，所以既有 CharacterSubsystem／RPGPlayerController 換角流程可沿用，不需要 BP 手動交換兩份目標。只用一個排程到最早推定到期的 World Timer，沒有 Controller Tick／每角色 Timer；查詢也即時拒絕到期紀錄。

### 玩家 BP 與隊友選敵接法

玩家鎖定系統在確認敵人後呼叫 Set Player Combat Target(Get Controlled Pawn, LockedActor, true)，解除鎖定呼叫 Clear Combat Target 或將 Target 留空。這只提供資料維護，沒有修改生產鎖定／技能 BP。若玩家 UI／BP 自己還保存另一份 LockedActor，請在 On Controlled Character Changed 讀 **Get Combat Target(NewCharacter)** 更新它，避免把上一個角色的目標反寫到新角色。

隊友選敵先取實際隊伍成員涉及的群組之敵人，對每個候選呼叫 Count Targeting Actors(Enemy, ActualPartyActors)，先找0人負責且合格的最近敵人；所有敵人有人負責時，再按人數／距離排序。Get Targeting Actors 本身不區分隊伍，不能拿全 World 人數代替隊伍名單。計數代表目標意圖，玩家／AI同時攻擊仍由 Token／技能處理；不要用計數作硬性攻擊許可。

先保留自己目前合理的目標及合格的交接目標，再對需要新分配的角色做排序，避免每次看到別人0人負責就丟掉現目標。名單預設包含自己；重新評估「其他隊員是否負責」時可從輸入 Characters 排除 Self。交接空窗至少保留0.05秒，所以把推定期限設為0也不會丟掉切走的明確玩家目標。

死亡請求、死亡Tag、Actor EndPlay、退出／unregister會清除該角色及指向它的目標；不復原死亡前目標。交戰群組仍按自己的關係處理，不因玩家短期意圖到期而結束。所有資料與變更均在authority World，無網路複製／存檔；BP選敵／玩家鎖定接線與PIE驗收仍需完成。


隊友共同選敵 Context 的 PartyCombatCandidates 透過 Core CombatSignalSubsystem 的原生 CombatOpponentsProvider／QueryCombatOpponents 橋接 GetCombatOpponents。PartyCollaborationComponent 彙整真實隊伍各成員的交戰敵人；群組與目標責任的資料仍由本子系統管理。這不自動 Join／進戰，也不因提供 Actor 就聲稱自身 Sight 可見。ST Task 與 BP 接線見 RPGAI/StateTree/README.md。

## 主動宣告交戰與隊伍通知

Register Engagement 首次提交敵對關係後，發布 Core CombatSignal 的 EngagementStarted（Source=發起者、Target=對手），資料先提交再通知。重複登記、Friendly Join 不發布新宣告；CombatSubsystem 不把此輸出訊號當作新的登記請求，避免遞迴及玩家短期目標推定。傷害／攻擊起手仍能建立先前沒有的交戰關係。

PartyCollaborationComponent 對敵人宣告攻擊實際隊伍成員保存參戰線索並發既有 PartyCombatSignalChanged／重評 Context。不要求己方 Sight、不自動使全隊進戰或加入；友方 ST 可沿 Has Party Combat Signal → Join Combat With(Self, SignalPartyMember) → Enter Combat → Evaluate 的流程。若 BP 分支有只接受 Damage／AttackStarted 的種類篩選，需加入 EngagementStarted。單純聽到宣告不發傷害或 AI Damage Sense。

敵人協調選敵可使用 CountTargetingActors(Candidate, GetCombatTeamMembers(Self, false)) 計算同群組同陣營的其他角色責任數。這只提供快照資料，不自行刷新選敵或新增任何角色到群組。
## Blueprint 的子系統入口

Blueprint 使用 Get Combat Subsystem 查詢戰鬥群組與角色目標。CombatSignalSubsystem 是 RPGCore 的 C++ 內部事件／查詢橋接，沒有自訂的 BP 可呼叫函式或可綁定委派；現在標記為 NotBlueprintType、NotBlueprintable，不再提供 BP 取得節點或變數型別。其 C++ WorldSubsystem 仍照常建立，角色／Controller／隊伍元件與本子系統的原生事件傳遞不變。

ECombatSignalKind 保留 BlueprintType，供選敵 Context 等資料使用；隱藏子系統類別不會移除該列舉。

## 玩家是否在戰鬥中

BP 從 Get Combat Subsystem 呼叫 **Is Player In Combat**，Player Controller 接目前玩家的 Controller（例如 Get Player Controller）。

- **Include Party = false**：只檢查該 Controller 當下控制的 Pawn 是否屬於有效戰鬥群組。
- **Include Party = true（預設）**：檢查操作角色及其真實隊伍任一成員是否屬於有效戰鬥群組。隊伍成員取自 CharacterSubsystem，不以 TeamTag 推定，也不需要安裝 PartyCollaborationComponent。

這是交戰關係查詢，不要求個別 CombatComponent.IsInCombat=true，也不代表正在出招、看得見敵人或擁有攻擊 Token。換角後即時讀取新的 Pawn／所屬隊伍，不快取舊角色；其他同陣營 NPC 不會被當成隊友。死亡、退出與群組關閉沿既有清理流程反映。

無效／跨 World Controller 或未控制 Pawn 時回 false；無隊伍資料時整隊模式仍可查操作角色本身。查詢不建立群組、不進退戰、不新增 Tick／Timer；同既有群組資料只適用 authority World，不提供 client replication。需要更新 UI 等狀態時可在 On Combat Groups Changed、換角及隊伍成員變動後重新查詢，只有群組事件不足以涵蓋換角／換隊。