# Quest 流程編輯與任務管理

Quest 使用單一 Blueprint 作者資產：`UQuest : URPGPrimaryAsset`，搭配既有 `UQuestBlueprint`／`UQuestBlueprintGeneratedClass`，編輯器沿用 `RPGGraphEditor`。不需再建立一份外層 Quest DataAsset。Graph 只呈現階段與結果分支；Objective 是 Group 內可編輯的 UObject 實例，不建立獨立目標節點或拉線。

此版本提供流程編輯、驗證、任務接取／取消、Graph 執行、Defeat Enemy Group 目標、完成獎勵與當次遊戲的任務日誌。`UQuestSubsystem` 管理任務，`UQuestInstance` 執行一筆流程並持有獨立 Objectives。NarrativeComponent 負責對話與演出。內建收集目標、任務進度存讀、換圖後恢復與多人同步仍待開發。

## 建立與編輯流程

1. 完成編譯後重開 Unreal Editor。在 Content Browser 的 **Quest Assets → Quest Asset** 建立資產。
2. 開啟 Quest 編輯器，在 `Class Defaults` 設定 `Display Name`、`Description` 和 `Quest Category`，並以 `Id` 執行 Claim。`QuestGraph` 編輯任務流程，`QuestEventGraph` 保留一般 Blueprint 編輯入口。
3. Graph 自動有不可刪除／複製的 **Quest Start**。右鍵 **Quest Flow → Objective Group** 新增一個任務階段；另有 **Play Dialogue**、**Quest End** 與共用 **Reroute**。
4. 選取 Group，在 Details 設定 `Group Name`，於 `Objectives` 新增項目、選擇具體 Objective 子類並展開設定。中央顯示群組名稱及每項 Required／Optional 目標，Notes 可另作備註。
5. 將 Start 接到 Group；Group 的 **Succeeded** 與 **Failed** 分別接下一個 Group 或 End。選取 End，在 `Result` 指定 **Succeeded／Failed**，預設成功。
6. Compile 後儲存。Details、複製貼上、刪除、Undo／Redo 沿共用編輯框架；Dialogue 的台詞、選項與演出仍在 Dialogue Graph 編輯。

## 任務日誌

遊戲中在暫停選單選 **Quest**。用 **Q／E** 切換分類，**W／S** 或上下方向鍵選擇任務，**C** 返回暫停選單。

- 任務分類在各 Quest Blueprint 的 **Class Defaults → Quest Category** 設定。未指定的任務歸入 `Quest.Category.Other`。
- 可見的分類與順序在 `/Game/UI/Quest/WB_QuestMenu` 的 **Class Defaults → Category Tags** 設定。**Category Display Names** 可覆寫顯示名稱。分類也涵蓋該 Tag 的子分類。陣列留空時顯示所有已接取的任務。
- 清單合併當前任務與同一 GameInstance 的已結束紀錄，並依 Quest ID 顯示最新一次。詳情提供資料中已有的說明、目前階段以及已經過的目標和進度。

## 完成獎勵

在 Quest Blueprint 點 **Class Defaults**，於 **Rewards** 設定獎勵，然後 Compile／Save。

- **Items** 每列選一個 **Item Id**，並填正整數 **Quantity**。一般物品可填多件。個體物品每列給一件，重複列會建立各自的 GUID。
- **Character Experience** 每列選一個 **Character Id**，並填正整數 **Experience**。例如設定角色 `c0000` 與 `1000`，該角色的 `CurrentExp` 基礎值會增加 1000。已出場的隊員立即更新，候補角色透過角色資料保留，之後進隊時套用。
- 每次接取會保存當次獎勵設定，抵達成功 End 時結算一次。失敗與取消會結束該次流程，獎勵狀態維持 `NotGranted`。重新接取後成功通關會結算新一輪。
- `OnQuestEnded` 發送前已完成發獎。Blueprint 可在事件中的 Quest 呼叫 **Get Reward Result**，檢查 `Granted`、`NotGranted` 或 `Failed`。設定錯誤會附回原因，該批物品和經驗保持原值，任務仍保留圖上指定的 End 結果。
- 已發放的物品與經驗隨既有背包與角色存檔保存。這一版直接增加經驗，升級門檻與曲線仍由角色成長設計決定。

## 擊敗指定敵人群組

1. 在關卡放置 **Enemy Group**，於 **Placed Enemies** 使用場景 Actor picker 選取實際敵人。同一敵人重複填寫只算一次；角色須具有 Combat 與 Ability System Component。
2. 於 Quest 的 Objective Group → Objectives 選 **Defeat Enemy Group**，**Binding Mode** 使用 **Direct Reference**，在必填的 **Enemy Group Reference** 選取剛才的群組。任務會固定指向這個關卡群組；不需要 Component、槽位名稱或透過 Context 尋找。
3. **All Members** 要求全數擊敗；**Required Count** 可指定擊敗其中 N 人。
4. 接妥 Start → Objective Group，以及 Group 的 Succeeded／Failed → 對應 End，Compile 並儲存。未指定群組會編譯失敗；尚未載入或屬於其他 World 的群組在目標啟用時失敗並提供診斷，不會自行載入關卡或改找其他群組。

引用是 soft Actor reference，可保存在 Quest 資產；執行時只解析當前 World 的已載入群組，PIE 自動轉向對應的遊戲世界副本。這個模式讓 Quest 綁定特定場景；目前 Binding Mode 只提供 Direct Reference，未來可再擴充其他模式。

**尚未生成的敵人**：先勾選群組 **Allow Future Enemies**。Blueprint 先呼叫 **Reserve Enemy** 取得每位未生成敵人的 Reservation；所有預定成員已登記或預留後，呼叫 **Complete Enemy Registration**。Spawn Actor 完成後，以 **Register Enemy(Actor, Reservation)** 填入對應名額；即使已完成登記，既有名額仍可填入。生成失敗呼叫 **Fail Enemy Reservation**。登記尚未關閉時，也可用不帶 Reservation 的 Register Enemy 直接加入成員。All Members 會等登記關閉才可能完成；不要在後續波次尚未預留前關閉。

**LS Spawnable**：Play Sequence 的 **Enemy Group Bindings** 可用名稱下拉選擇根 LS 的原生 Spawnable，直接設定 **Enemy Group Reference**，指向與 Objective 相同的群組。播放前先替所有選取角色預留名額；實際生成後自動填入。**Complete Registration** 預設勾選；若後面還有其他生成來源，應取消勾選並由最後一個來源關閉登記。群組需勾 Allow Future Enemies。需要敵人留在 LS 結束後戰鬥，將 Spawn Ownership 設為 **External**，並保持 Spawn Track 啟用至最後。第一版不支援巢狀 LS 配對，亦不把同一 binding 反覆重生當作多個成員。

Dialogue 內使用 **Grant Quest** 時沿用玩家 Context，與 Objective 的群組引用獨立。可在 FreeMovement 前授予戰鬥任務，對話後續節點仍能繼續播放；已接取的任務不隨 Dialogue 停止而取消。

### 一次性任務敵群

1. 在關卡的 **Enemy Group → Respawn** 勾 **Persist When Cleared** 並填 **Encounter Id**。每個區域內使用唯一的名稱。區域來自關卡的 **Game Zone Id**。
2. **Clear on Defeat All** 會在名單封口且所有成員確實被擊敗時記錄清場。若要等 Quest 成功才讓敵人退場，關閉該選項，並在 Quest Blueprint 的 **Class Defaults → Enemy Encounters → Retire Encounters on Success** 填對應的 **Zone Id** 和 **Encounter Id**。成功時也會移除仍活著的成員。
3. **Block Acceptance When Cleared** 可使用同一組識別碼阻擋重接。若允許先清場再接任務，留空這個陣列。**Defeat Enemy Group** 會承認已載入群組的清除紀錄。任務也可填 **Saved Encounter**，讓群組尚未載入時能讀取同一筆紀錄。
4. 預放於群組 **Placed Enemies** 的敵人會在啟用前套用清場狀態。若敵人可能在 World Partition 中先於群組載入，在該敵人的 **Combat Component → Placed Enemy Encounter Id** 填相同的 Encounter Id。Play Sequence 的 **Enemy Group Bindings** 在清除後會略過對應 Spawnable。自訂 Blueprint Spawner 在生成前使用群組的 **Can Spawn Enemies**。

清場在本次遊戲立即生效，普通儲存時一併寫入目前存檔。讀取時會套用該存檔的清場紀錄，尚未清場的敵群按關卡設定生成。新建群組預設每次載入可重生。

從上一版更新：移除 EnemyGroupBindingsComponent 與 Quest Enemy Group Slots；重新在每個 Defeat Enemy Group Objective、Play Sequence 的群組登記列填入 Enemy Group Reference。舊槽位不會自動遷移成關卡 Actor 引用。


擊敗以 Combat 的實際 Dying／Dead 狀態為準，RequestDeath 本身不計數；每名成員只算一次，已記錄的擊敗在角色銷毀後保留。未擊敗便消失、生成失敗或關閉後空群組會令目標失敗；Required Count 已達成時不受其他缺失成員阻擋。目標可讀取這個群組已發生的擊敗，不追溯全世界歷史擊殺，也不限制玩家最後一擊。成員的登記與個別擊敗紀錄跟隨當前群組 Actor。一次性敵群可保存整場遭遇的清除狀態。

## 在任務中播放對話

1. 在 Quest Graph 右鍵選 **Quest Flow → Play Dialogue**，在 Details 的 **Dialogue Class** 選擇 Dialogue Blueprint。
2. 設定 **Start Mode**。**Auto** 依 Dialogue 的 Priority、進入條件與重播設定選入口，沒有候選時使用 Default Start。**Default** 直接請求 Default Start。**Specific** 可從 **Dialogue Start** 下拉選擇已編譯的具名入口，播放仍會檢查條件與重播設定。新增入口後，先編譯並儲存 Dialogue。
3. **Completed** 接正常播完後的任務節點。選接 **Failed** 處理播放取消、執行失敗或啟動被拒絕，例如玩家正在播放另一段 Dialogue。若未接 Failed，任務會以 RuntimeError 失敗，可在 Quest Instance 的 **Last Diagnostic** 查看原因。

Quest 會等這次請求的播放結束，並在下一次 World 更新繼續。取消 Quest 會停止該節點啟動且仍在播放的 Dialogue。Dialogue 的完成次數沿原播放規則更新。

接取 Quest 時可把本機 PlayerController 或其 Pawn 傳入 **Context**。其他 Context 會在只有一位本機玩家時使用該玩家的 Controller，Controller 必須有 Narrative Component。若需要場景的 Speaker、Point 或 Camera 綁定，可把同一份 Dialogue 的 **Dialogue Trigger** 傳作 Context。節點使用 Trigger 的場景設定與節點自己的 Start Mode。共用 Quest 資產只引用 Dialogue Class，場景 Trigger 由接取端提供。

若 Quest 由 Dialogue 內的 **Grant Quest** 授予，會另外記住該輪的來源 **Dialogue Trigger**。Quest 後續播放同一個 Dialogue Class 時，會重新準備隊員並從原 Trigger 捕獲當下的 SpeakerActor、Points、Camera 與參與角色；**Specific／Conditional Start** 也適用。Quest 的 Context 仍是玩家，不會被來源 Trigger 取代。直接以 Context 提供的同類 Trigger 優先；播放其他 Dialogue Class 時不自動沿用原場景綁定。原 Trigger 已銷毀、離開 World 或改綁其他 Dialogue Class 時走 Failed，避免默默播放缺少場景配置的對話。來源只在當次 Quest 中以弱引用保存，不自動尋找其他 Trigger。

## 任務身分與登記

每份正式 Quest Blueprint 使用獨立 `FRPGId`，格式為小寫 **q＋四位數字**，例如 `q0000`、`q0025`；零是有效編號。Primary Asset Id 為 `Quest:q0000`。`QuestId` 識別任務定義，`InstanceId` 識別一次接取，Group／Objective 的 GUID 識別流程內資料。

在 **Class Defaults → Id** 使用既有 Claim 面板：輸入候選值或 **Suggest**，**Check → Apply**，接著 Compile／Save。Check／Suggest 不會預先占用編號；Apply 重新檢查已儲存及目前載入的正式資產，拒絕重複。既有 Quest 可先作為未 Claim 草稿儲存；以 Id 接取與正式驗證前必須完成 Claim。未批次變更既有 Quest 資產。

Id 以來源 Blueprint 為作者權威，compiler 將其複製到 GeneratedClass 與 CDO，供執行期使用。編譯及 Undo／Redo 保留正確身分；普通複製建立未 Claim 的新資產，不共用原編號；子 Blueprint 不繼承父任務編號；PIE 複製保留原身分。請用 Claim 面板配置新編號。目前 Blueprint adapter 提供初次 Claim，不提供已配置 Id 的 Change／Clear／引用與存檔遷移；不要用手動修改序列化資料繞過限制。

`DefaultGame.ini` 註冊 `Quest` 的 Blueprint-class Primary Asset 掃描，根目錄為 `/Game`，CookRule 為 AlwaysCook；`DefaultIronicRPG.ini` 登記 `q → Quest`。Runtime 載入結果是 GeneratedClass，作者工具以來源 Blueprint 作為 owner，不將 CDO 當獨立資產。普通 DataAsset 仍沿原有規則。Quest 類別從 Engine 的 soft base-class 註冊取得，不在 RPGCore 的硬類別設定中提早載入 Quest 模組。

## 玩家接取與測試

1. 建立具體 `QuestObjective` Blueprint 子類，在 **Overrides → OnActivated** 訂閱遊戲事件，或用 **EvaluateObjective** 查詢目前事實。先測流程時，也可由測試按鍵呼叫運行目標的 **CompleteObjective／FailObjective**。
2. 在 Quest Graph 的 Group 加入該目標，至少一項設為 Required；接妥 Start、Group 的兩個結果出口與 End，完成 Id Claim，Compile 並儲存。
3. 在 PlayerController、互動物件或 Dialogue 通知中使用 **Accept Quest** 非同步 Blueprint 節點（`UQuestAcceptAsyncAction`），輸入 QuestId，例如 `q0000`。先綁定需要的 Subsystem 通知，再發起接取。
4. 從 **Completed** 接續流程，檢查 **State**。**Accepted** 時 **Quest** 為接取的實例；Failed／Cancelled 時查 **Diagnostic**。Completed 表示接取流程結束，並非任務完成；同步目標可能讓 Quest 在輸出前已結束，仍應查其狀態。立即拒絕也會到 Completed，不需另外處理尚未綁定事件的時序。
5. Context 通常傳 PlayerController 或其他執行期世界物件；其 World 必須屬於相同 GameInstance。非同步節點的 Context 預設 self；低階 Request 不傳時使用 GameInstance。Objective 透過 **GetContextObject** 查詢此物件及正式 Subsystem；Context 是弱引用，須由遊戲端維持有效。
6. 以 **GetCurrentObjectives** 取得目前階段的運行目標供測試；依序 Complete，確認 OnQuestGroupChanged／OnQuestEnded 與狀態。正式遊戲由 Objective 自行監聽條件。
7. 用 Subsystem 的 **CancelQuest(QuestId)** 取消載入中或進行中的任務；**HasPendingQuest／HasActiveQuest** 分別查兩種狀態。同 Id 載入中或進行中都會阻擋重複請求，取消後可重試。Instance 自己的 **CancelQuest()** 仍可精確取消該次實例，不會誤取消之後接取的新一輪。

C++ 或需直接管理 request 的 BP 可使用 **RequestAcceptQuest(QuestId, ContextObject)**，取得 `QuestAcceptRequest`。先檢查 GetState：Pending 才綁 OnFinished；已是 Failed 則直接讀 Diagnostic。成功載入延至 World 後續 tick 解析，Request Accepted 與 Quest 完成不同。Request 持有獨立載入 handle，Context／World 清理、Shutdown 與取消後的過期回呼不會再接取。

公開管理 API 一律使用 `FRPGId`，不再提供 Class 接取／取消／查詢。`GetQuestClass` 與歷史的 `QuestClass` 欄位也已移除；查詢與歷史以 `QuestId` 為準。未 Claim 草稿可編輯與編譯，但不能接取。Class 載入與實例建立只在 Subsystem 私有實作中處理。

舊 `*ById` 名稱透過 FunctionRedirects 導向下表的統一名稱，參數仍是 Id。舊 Class 參數／Instance 參數的 Subsystem 節點不能直接當作新 Id 節點，應換成新節點再接 Id。宿主 BP_Controller 已將原 Class 接取改為非同步 Accept Quest，使用原資產已配置的 q9999；原後續執行線接 Completed，任務物件線接 Quest，沒有重新配置任務 Id。

## Blueprint 管理 API

`UQuestSubsystem` 是原生、不可由 Blueprint 繼承的 GameInstanceSubsystem，自動建立，無需在 Controller 加入 Component。

| API | 行為 |
|---|---|
| Accept Quest（非同步 BP 節點） | 輸入 Id／Context，Completed 輸出 Quest／State／Diagnostic；包含立即失敗與取消。 |
| RequestAcceptQuest(QuestId, ContextObject) | 非同步載入已登記的 Class 並接取，回傳 Request；檢查即時 State，Pending 再綁 OnFinished。 |
| CancelQuestAcceptance(Request)／Request.Cancel() | 精確取消該 Pending 請求；已接取則改取消任務。 |
| CancelQuest(QuestId) | 依 Id 取消 Pending 請求或目前運行任務。 |
| CancelAllQuests() | 取消任務及 Pending 接取並回傳接受取消請求的總數量；清理期間拒絕新接取。 |
| GetActiveQuest(QuestId)／HasActiveQuest(QuestId) | 查詢指定 Id 的運行任務／是否 Active。 |
| HasPendingQuest(QuestId) | 是否保留該 Id 的非同步接取名額。 |
| GetActiveQuests() | 所有進行中任務實例。 |
| GetLatestQuestStatus(QuestId) | Active 優先，否則最新結束狀態；從未接取或錯誤 Id 為 Inactive，Pending 請另查。 |
| GetQuestHistory(QuestId) | 依結束順序回傳 session 紀錄；空 Id 回傳全部，格式錯誤的非空 Id 回傳空陣列。 |
| GetQuestCompletionCount(QuestId) | 正常成功 End 的 session 次數；失敗／取消不計，錯誤 Id 為 0。 |
| GetLastDiagnostic() | 最近低階接取被拒絕的原因；Request／非同步節點請讀其 Diagnostic。 |

Subsystem 通知：**OnQuestAccepted(Quest)**、**OnQuestGroupChanged(Quest, GroupNodeId)**、**OnQuestObjectiveChanged(Quest, ObjectiveView)**、**OnQuestEnded(Quest, Status, Reason)**。接取事件發出時已登記，但尚未執行 Graph；Group 事件發出時所有目標已建立、綁定，尚未批次啟用。

Instance 可查詢 QuestId、InstanceId、DisplayName、QuestStatus、EndReason、CurrentNodeId／CurrentGroupId／CurrentGroupName、ContextObject、CurrentObjectives、ObjectiveViews 與 LastDiagnostic，並提供 **CancelQuest** 及 **OnGroupChanged／OnObjectiveChanged／OnFinished**。ObjectiveViews 包含已走過的階段，以 GroupNodeId／ObjectiveId 識別每項結果，不保留活的目標引用。結束後 CurrentObjectives、Group、Context 與 World 清空，CurrentNodeId 保留最後位置。

Status 為 Inactive／Active／Succeeded／Failed／Cancelled。EndReason 可區分正常 EndNode、呼叫端取消、Required 目標被取消、Context 遺失、World 結束、Subsystem 關閉或 RuntimeError。取消不會沿 Group 的 Failed 出口。

歷史先登記並釋放 Id 名額，再發出 Instance 結束通知與 Subsystem 結束通知，因此可在結束事件內重新接取。若較早的通知回呼已接取新任務，後續監聽者查詢 Active 時會看到新實例。相同實例只結算一次，過期回報無效；回呼中的 GC、取消與重入有防護。

## Graph 執行與生命週期

- 每次接取驗證並深複製 compiled graph，以私有 snapshot 執行 Start、Objective Group、Play Dialogue 與 End；不修改來源資產或 CDO。
- 同一任務一次只啟用一個 Group。Group 先建立全部 Required／Optional 運行目標與通知，再同批啟用，最後判定，避免第一個同步完成的目標讓後續目標漏啟用。取消請求會停止尚未進行的啟用。
- 至少一項 Required；全部 Required 成功才沿 Succeeded，任一 Required 失敗沿 Failed。Failed 可以接補救 Group；整體成功／失敗由抵達的 End.Result 決定。
- Optional 不阻擋成功，其失敗不讓 Group 失敗；已完成結果保留。離開 Group 時取消仍 Active 的目標。Required 被外部 CancelObjective 則取消整個任務，Optional 取消不阻擋 Required。
- 關閉 Group 前先封鎖全部目標的新增回報，再逐項清理，避免自訂 OnDeactivated 將另一個仍 Active 的 Optional 誤報為成功。
- 同一 input 多來源是替代路徑匯入，不會等待另一條未走的分支；每次任務每個節點只進入一次。暫不支援 AND Join、流程循環或平行 Group。
- Context 失效於該 World 下一次 tick 取消；World cleanup 或 Subsystem 關閉會取消並解除目標追蹤。GameInstance 存續不代表任務會自動跨地圖恢復。

歷史只保存在本次 GameInstance，包含 QuestId／InstanceId／最後節點／Status／Reason 與目標摘要，不保留 QuestInstance 或運行 Objective。它未接入 SaveSystem，重開遊戲會清空；換圖前的任務會留下取消紀錄，並不自動恢復。

## 可重用 Objective

`UQuestObjective` 是抽象、Blueprintable、EditInlineNew／DefaultToInstanced 的 UObject 基類。Group 的 `Objectives` 是 `Instanced` 陣列，每筆均持有自己的設定物件。

在 Content Browser 建立 **Blueprint Class → All Classes → QuestObjective** 的具體子類。可在子類新增參數，例如物品 Id／目標數量，將需要在 Group 覆寫的 Blueprint 變數設為 **Instance Editable**；C++ 子類以 EditAnywhere 公開設定。之後在不同 Group 選擇同一子類、建立各自的行內實例並填入不同參數，即可重用相同類型的目標定義。

共同設定包含 Display Name、Description、Requirement（Required／Optional）。未填 Display Name 時，節點摘要使用子類顯示名稱。穩定 ObjectiveId 自動產生，無需手動填寫。可覆寫下方函數實作目標邏輯；目前尚未內建收集／擊殺／到達等具體子類。

新增或複製項目產生新識別碼；排序、編譯、儲存載入及 Undo／Redo 保留識別碼。複製整個 Group 會深複製 Objectives 與其 Instanced 子物件並重新識別，來源不會被修改。Compiler 另外建立獨立 snapshot，保留型別、設定與識別碼；使用 CreateExecutionInstance 從定義建立各次任務自己的運行實例，不把計數、狀態、事件綁定寫回資產。

## Objective 自訂邏輯與執行

在 Objective Blueprint 實作以下 BlueprintNativeEvent hook，C++ 子類仍可覆寫對應的 `_Implementation`。**OnActivated／OnDeactivated** 可在 Event Graph 加入覆寫事件；EvaluateObjective／OnTick 保持函數覆寫。既有 OnActivated／OnDeactivated 函數圖可保留，不必強制改線。已有同名函數覆寫時不會同時提供另一個事件實作；要轉為事件時，先複製原邏輯並移除該函數覆寫，再在 Event Graph 新增對應事件、貼回邏輯。

| 函數 | 用途 |
|---|---|
| OnActivated | 啟用時初始化或訂閱遊戲事件；狀態已是 Active，GetContextObject／GetWorld 已可取得執行 Context。 |
| OnTick(DeltaSeconds) | Tick Enabled 開啟時，每個遊戲幀更新距離等持續量，接著自動評估一次；僅 Active、有效遊戲 World 且未暫停時執行。 |
| EvaluateObjective | 回傳 Pending（繼續等待）、Succeeded 或 Failed。啟用後自動評估一次，後續由相關遊戲事件呼叫 RefreshObjective 再評估。 |
| OnDeactivated(Result) | 成功、失敗或取消時，解除自己的訂閱、計時器或其他工作。此時狀態已結算，Context 仍可使用。 |

OnActivated 事件的直接執行結束後，Wrapper 立即評估一次，不會等待 Event Graph 的 Delay 等後續流程。長期等待可在 OnActivated 綁定遊戲事件，回呼中呼叫 RefreshObjective／CompleteObjective；OnDeactivated 應在當次執行解除自己的訂閱與計時器，結束後 Context 會清空。Wrapper 保留狀態與單次結算保護；延後回呼仍須確認目標處於 Active。

**Tick Enabled** 位於 Objective 的 **Objective → Tick**，預設關閉，可在 Objective Blueprint 的 Class Defaults 設預設，或在 Group 內的目標實例設定。開啟後在 Overrides 實作 **OnTick**；每次執行順序是 OnTick → 若仍 Active 則 RefreshObjective → EvaluateObjective。若 OnTick 已 Complete／Fail／Cancel，不會再評估。事件式 RefreshObjective 仍可同時使用。

例如步行距離目標：OnActivated 記錄角色位置；OnTick 取得本幀位置、累加與上一位置的距離、更新上一位置並 ReportProgress；EvaluateObjective 比較累計值與目標距離。若只計步行，需依角色移動狀態排除落下、搭乘或瞬移；這些由具體 Objective 決定。

Tick 使用遊戲 DeltaSeconds，暫停時停止，不在編輯器預覽世界、設定物件或未啟用目標上執行。完成／失敗／取消及物件銷毀時解除 Tick；離開 Group 的 Optional 也會停止。不設定 Tick Enabled 的既有目標維持事件驅動，不會每幀重新評估。

由 Subsystem 接取時，以下建立／綁定／啟用／收束由 QuestInstance 自動負責。若只需要獨立測試某個 Objective，可手動使用底層介面：

1. 在目標設定／compiled 定義上呼叫 **CreateExecutionInstance(Owner)**，以執行期物件持有回傳實例。Owner 使用該次任務或控制器等適當擁有者。
2. 需要通知時，先綁定實例的 **OnProgressChanged(Objective, Progress)** 與 **OnFinished(Objective, Result)**。
3. 呼叫 **ActivateObjective(ContextObject)**。未指定 Context 時使用 Owner。直接在設定物件上 Activate 會回傳 false，避免修改資產。
4. 子類在事件回呼中更新自己的計數，呼叫 **ReportProgress(0～1)**，並透過 **RefreshObjective** 重新判定；亦可明確呼叫 **CompleteObjective／FailObjective**。
5. 離開階段或取消時由呼叫端執行 **CancelObjective**；成功／失敗／取消均只觸發一次 OnDeactivated 與 OnFinished。

進度自動限制在 0～1；到達1本身不代表成功，由 EvaluateObjective 或 CompleteObjective 決定。完成時進度設為1。透過 GetObjectiveState／GetProgress 查詢；不提供直接設定狀態的 Blueprint 欄位。

每個實例只有一次啟用機會；重播建立新實例。結束後拒絕重複完成、失敗、晚到進度或評估，並清除 Context 與通知綁定。OnDeactivated 可使用 Context 做同步清理，OnFinished 發出時 Context 已清除。遊戲事件訂閱本身仍由子類在 OnDeactivated 解除，Owner 或場景結束時也應由呼叫端取消目標。

## 拉線規則

- 每個流程輸出只接一個後繼；重新接線時，會替換該輸出的舊連線，並保留目的輸入原有的其他來源。
- 同一 InputPin 可接多個來源，包含直接匯入、分支回到同一階段／End，以及 Reroute 匯入。每條來源的結果語意各自保存；這不會自動產生等待全部來源的 AND Join。
- 禁止同節點、同方向、跨 Graph／資產及循環連線；Reroute 也受相同限制。
- Compile 再次驗證實際連線，即使程式或舊資料繞過 Schema，仍拒絕輸出 fan-out、循環、錯誤 payload／pins、重複目標身分或共享外部目標物件。
- Succeeded／Failed 表示階段結果，End 的 Result 表示整體任務結果；Failed 可以接補救階段，沒有強制必須接失敗 End。

Group 執行政策見上方「Graph 執行與生命週期」。替代目標 AnyOf、巢狀群組、Branch、Join、流程循環及子 Quest 留待後續。

## 草稿與編譯資料

新圖只有 Start 也能編譯；尚未接入主線的節點可保留作編輯草稿。主線可到達的 Group 若有未選型別的項目、沒有 Required 目標或缺結果連線，Compile 會提出警告並保留草稿 snapshot。懸空 Reroute 等損壞連線屬結構錯誤，需修正後才能取得新的有效 snapshot。

`UQuestGraph::bIsFlowComplete` 只表示從 Start 可到達的基本連線與目標清單已完整。AcceptQuest 不信任此旗標，而是獨立重驗唯一入口／識別碼、DAG、有效結果路由、可達 Group 的具體 Objective 定義／獨立 Outer／唯一身分及至少一個 Required。自訂目標子類的特殊參數／遊戲條件仍由子類檢查；不能啟用的目標應明確 Fail，不能默默掛起。

Compiled graph 保存入口、節點 GUID／類型／Notes、具結果語意的 Transitions、Group 名稱／獨立 Objectives，以及 EndResult。原本 Start 的 NextNodeGuid 保留並與 Next transition 同步；Start／End enum 數值不改。舊版 End 的 Notes-only payload 在載入後升級，Compile-on-load 也接受尚未升級的原格式並視為成功結束，保留 Notes。

QuestSystemRuntime 公開依賴 Core／CoreUObject／Engine／RPGCore；QuestSystemEditor 私有依賴 RPGCore 與 AssetRegistry 以使用共用工具及整合驗證。RPGCore／RPGEditor 沒有反向依賴 Quest；未新增模組。編輯器與 Compiler 仍獨立於 Narrative，既有 Dialogue 行為不改。

## 驗證

`IronicRPG.Quest.Runtime` 覆蓋接取／重複拒絕／查詢、Required／Optional／補救路由、同步批次啟用、各階段取消、清理防護、通知重入與 GC、歷史釋放活物件、畸形 Graph 拒絕、Context／World／Shutdown／GameInstance 隔離，並透過真正 Quest Blueprint 的 authoring compiler 建立 Graph 後執行至 End。

`IronicRPG.Quest.Objective` 實際建立並編譯三個 Blueprint 覆寫，驗證啟用進度、評估成功及清理函數確實執行；另驗定義隔離、深層運行實例、Context／World、失敗／取消、同步完成、遞迴評估、重入結果及回呼內 GC。

`IronicRPG.Quest.Editor` 覆蓋實際資產建立、獨立選單／Details、Group 結果與 snapshot、Blueprint Objective 子類、深層複製、行內項目複製／排序／刪除／UndoRedo、直接／Reroute 多來源保留與循環／跨資產／輸出 fan-out 拒絕、草稿與重複身分診斷、整份 Blueprint 及 Objectives 真正卸載後冷載入、舊 End 升級，以及 Dialogue 隔離與共存。

`IronicRPG.RPGId.Quest` 驗證初次 Claim、q0000、碰撞、真正單步 Undo／Redo、重新編譯、普通複製、子類別獨立 Id、共同 Validator／Registry tags 與 owned-object 引用稽核。`IronicRPG.Quest.Runtime.PrimaryIdColdLoadCancelAndRetry` 對真正儲存後卸載的 Quest Blueprint 驗證非同步接取、取消／重試、Pending 排他、Id 歷史與成功次數。

自動化使用 Saved 內的暫存資產或 transient 物件，測試專用 Quest／Objective 類別只供 fixture 使用；正式內容請建立自己的 Blueprint 或 Runtime C++ 子類。NullRHI 測試不代表人工桌面／GPU／PIE／Cook 或多人行為已驗。


`IronicRPG.Quest.Runtime.IdOnlyManagementAndAsyncRejection` 驗公開反射介面沒有 Class、Id picker metadata、歷史不持有 Class、錯誤 Id、非同步節點立即失敗與重複 Activate；cold-load 測試也驗非同步 BP facade 的成功、Id 取消與單次通知。`IronicRPG.Quest.Editor.IdAcceptanceBlueprintNode` 以真正 Engine async node 在普通 Actor Blueprint 展開編譯，確認 Id 與 Completed／Quest／State pins。

## 任務前置條件

在 Quest Blueprint 的 **Class Defaults → Conditions → Conditions** 設定接取條件。新增一列，選 **Condition Object**，再選 RPGCondition 子類並設定行內參數；後續列可設 AND／OR、NOT 與縮排括號。空列表允許接取，未完成的條件列會拒絕接取。

每次 Accept Quest／RequestAcceptQuest 完成資產載入後，會先驗證 Graph，再評估 Prerequisites；條件通過後才登記 Active、發出 OnQuestAccepted 並啟動目標。Context 是接取 API 傳入的 ContextObject（省略時使用 GameInstance），Source 是 UQuest 定義 CDO。條件需要玩家資訊時，請傳入適當的玩家 Controller／Pawn，並在條件自行轉型與查詢系統。

條件不符時接取結果為 Failed，Diagnostic 說明前置條件未滿足，不建立運行任務、完成次數或歷史，也不發出 OnQuestAccepted。修正狀態後可重新接取；已接取的任務不會因條件稍後變為 false 自動取消。條件回呼中的同 Id 重入會被拒絕；取消正在評估的公開請求會阻止任務開始。

條件物件與 Dialogue Branch 共用 URPGCondition；重用方式與官方括號欄位說明見 `Source/RPGCore/Conditions/README.md`。本功能不新增任務存檔或持續監聽前置條件。

## 以對話完成作為任務目標

自訂 Objective 可在 **Event OnActivated** 取得 GameInstance 的 DialogueSubsystem，使用 **Bind Event to OnDialogueEnded**；事件的 Playback.DialogueClass／DialogueId 用來辨識指定對話，Reason 為 Completed 才呼叫 CompleteObjective。Cancelled／Failed 可依玩法繼續等待或判定失敗，不能當成正常完成。

在 **Event OnDeactivated** 使用同一個委派解除自己的綁定；不要解除其他 Objective 的事件。若接取前的歷史也應算完成，在綁定後先呼叫 GetDialogueCompletionCountForClass 等既有查詢，避免等待已經完成的對話。Quest 核心不因此依賴 Narrative 模組，具體目標由 Blueprint 或專案子類組裝。
