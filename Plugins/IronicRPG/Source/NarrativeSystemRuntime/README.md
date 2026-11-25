# Narrative 執行期

## 播放入口

開始播放前，請先編譯 Dialogue Blueprint。編譯器會將執行期圖匯出至
`UDialogueBlueprintGeneratedClass`；播放時只需要對應的
`TSubclassOf<UDialogue>`，不需要編輯器中的 Blueprint 物件。

若要監聽播放狀態，可在 `BeginDialogue` 前綁定元件事件；對話框展示不需要事件轉送。每個受理的請求都會建立新的
`UDialogue` 及獨立的圖副本。播放過程中的狀態變更不會寫入範本圖或類別預設值。
一個元件同時只能受理一個播放請求。

| 呼叫 | 行為 |
| --- | --- |
| `BeginDialogue(Class)` | 類別或圖無效，或元件忙碌時，回傳 false。驗證失敗的原因可查看 `LastDiagnostic`。回傳 true 表示請求已受理；若圖只包含立即執行的節點，播放可能已經結束。 |
| `BeginDialogueWithContext(Class, Context)` | 使用本次來源與 SpeakerGuid → Actor 綁定開始播放；既有 `BeginDialogue(Class)` 等同傳入空情境。 |
| `AdvanceDialogue()` | 提交目前的對話行，並沿其輸出繼續執行。僅在等待推進時有效。 |
| `SelectOption(OptionGuid)` | 重新驗證目前可見且可選的選項，並沿其對應的輸出繼續執行。 |
| `RefreshOptions()` | 外部條件變更後，重新建立目前的選項快照。 |
| `StopDialogue()` | 取消目前的請求、釋放其序列資源，並發出一次結束通知。可安全地重複呼叫。 |

`OnLinePresented(SpeakerName, Line, PresentationTag)` 在自動更新 UI 後通知解析後的文字與音效軟參照；Montage 由 DialogueNode 的獨立 Animation 設定直接執行。`OnOptionsPresented(Options, PresentationTag)` 提供穩定的選項 GUID、
文字、可選狀態，以及是否套用已選樣式的資訊。
`OnLinePresentationCleared()` 表示上一句已提交、離開或播放結束；台詞 Widget 已由 Component 經介面清理，BP 不需重複處理。
`OnDialogueEnded(Reason, Diagnostic)` 在清理及播放操作退出後回報正常完成、取消或失敗。仍有效的 Component 可在回呼直接接播。
若呈現層在請求開始後才接入，也可透過查詢函式取得目前的對話行、選項與播放狀態。

Widget 負責逐字顯示、語音與內部選項導航；Component 負責整頁生命週期，UIFramework 處理 Focused 頁面焦點。DialogueNode 的角色 Montage 由 Runtime 播放。
Focused 的暫時 UI 控制模式由 NarrativeComponent 透過同一 Controller 上的 UIControlComponent 取得與釋放。
一般台詞／選項／Sequence 字幕由 NarrativeComponent 自動解析、建立與更新 DialogueWidget，音效／逐字由 Widget 實作。Focused 接 UIFramework 堆疊，FreeMovement 為不取焦點的 player-screen 被動疊層；QTE 與 Show UI 保留自己的頁面，Fade 由轉場子系統建立遮罩，不自動暫停遊戲。
除非互動設計本來就要求文字顯示完畢後自動推進，否則不要在 Widget 的文字顯示完成事件中推進圖。

## Conditional Start

原本自動建立的 Start 現在顯示為 **Default Start**。右鍵 **Start → Conditional Start** 可新增具名入口，填 **Start Name** 並接出自己的演出流程。條件沿用共用 Conditions 編輯器，判定來源是本次 Dialogue，Context 是擁有 NarrativeComponent 的 Actor，通常是 PlayerController。

新入口先供指定播放。勾選 **Include in Auto** 並加入至少一個條件後，即可參與自動選擇。Priority 越高越先檢查，第一個預設 0，後續低於目前最低值 10。每個 Auto 入口的 Priority 必須不同，編譯器會指出重複的名稱及數值。

- **Auto** 依優先度找第一個條件成立且可播放的入口。若都不符合，檢查 Default Start 的重播規則。
- **Default** 直接嘗試 Default Start。
- **Specific** 指定一個具名 Start，檢查它的進入條件及重播限制。失敗時可查 NarrativeComponent.LastDiagnostic。

在 Dialogue Trigger 的 **Start Mode** 選擇模式。選 Specific 時可從 **Dialogue Start** 下拉選單挑已編譯的入口。Blueprint 也可用 `TryStartDialogueWithSelection`，或在 `BeginDialogueWithContext` 傳入 Context 的 Start Selection。具名清單可透過 `GetDialogueStarts` 取得。

每個具名 Start 有固定 ID，可繼承或覆寫 Dialogue 的重播規則。正常播完才累加當次入口的完成次數，預設 Start 沿用舊紀錄。Blueprint 可用 `GetStartCompletionCount` 和 `ResetStartCompletion` 查詢或重設，播放事件的 Playback Info 會帶實際選中的 StartId。

## Dialogue Trigger 綁定隊伍角色

在 Trigger 的 **Speaker Bindings** 為角色選擇 **Source**。**Player Pawn** 取得發起本次 Dialogue 的控制器目前所控制的 Pawn，站位由 **Player Start Point** 設定。**Party Member** 預設用 Dialogue Speaker 的 Character ID，也可用 **Party Character Id** 選另一位隊員。**Scene Actor** 使用編輯器指定的場景 Actor。

- **Leave Unbound** 允許缺少該角色，仍可開始對話。
- **Add To Party** 會填空槽或加入隊尾。滿隊時準備失敗。
- **Replace Party Slot** 以目前正式名單從 1 開始計算，包括玩家位置。受控角色的位置受保護。多個 Speaker 的設定會一起驗證，避免互相替換。

Overlap 和使用 Trigger Context 的 Quest Play Dialogue 都會先等待隊伍準備。藍圖要主動啟動並支援強制變更時，呼叫 **Request Start Dialogue**。舊 **Try Start Dialogue** 仍是同步呼叫，需要角色已在隊伍。強制加入和替換更新正式名單並沿原存檔流程保存。名單先提交，再依正常條件與重播規則嘗試播放。隊伍操作成功後，即使 Dialogue 被拒絕，名單仍會保留。準備失敗或請求在提交前失效時保留原名單。


## 中途登場與 AI 劇情模式

- Speaker 開場時還沒有 Actor 時，Trigger 的缺員設定用 **Leave Unbound**。到登場時從 Blueprint 或 Sequence 取得已建立的 Actor，呼叫 **Bind Speaker Actor**。參數是本輪 **Get Active Playback Id**、Dialogue 的 **Speaker Guid** 和 Actor。非同步操作開始前先保存 Playback Id，完成時仍使用原值。舊輪、其他世界、未知 Speaker 會被拒絕。
- 若角色已列在正式隊伍但目前沒有實例，可先呼叫 CharacterSubsystem 的 **Spawn Character Async**，完成並確認仍是本輪後，以 **Attach Party Member Instance** 補入原空槽，再綁定 Speaker。附件操作只收已註冊且已初始化的 Actor。它保留正式名單與現有 Actor，並更新隊伍行為來源。
- Actor 已存在但劇情要求晚點登場時，在該 Speaker Binding 開啟 **Stage For Entrance**。播放開始才會隱藏它、關閉碰撞、停止 AI 的移動請求並暫停運作中的 Brain。Character Movement 也會暫停，避免無碰撞時墜落。到登場點用 **Set Speaker Staged** 傳 false 還原。播放結束或取消會清理本輪尚未解除的候場。玩家控制的 Pawn 不會候場。
- Focused 階段的 Speaker 綁定到有 **RPG AI Controller** 的 Pawn 時，NarrativeComponent 會自動請求 StoryMode，包含開場捕捉、**Bind Speaker Actor** 中途加入及 LS Spawnable。傳入空 Actor 解除綁定、替換 Speaker、LS 釋放綁定或對話結束／取消／失敗時，會釋放對應的自動請求。同一 Actor 綁到多個 Speaker 時，最後一個解除才釋放。沒有 Actor 或沒有 AIController 時先保留綁定，後續 AI 完成接管會自動補請求；交給玩家控制時釋放 AI 請求。候場與 StoryMode 請求各自獨立。
- **Set Actor Story Mode** 仍可手動向隊員、Speaker 或其他 AI 發出額外的本輪請求。手動與自動請求獨立，傳 false 只撤銷手動請求。不同對話或其他系統的請求可共存，離開其中一段對話不會撤銷其他來源。
- 第一個請求與最後一個釋放時，Controller 會送出 **AI.StateTree.StoryModeChanged**，也可由 Blueprint 綁定 **On Story Mode Requested Changed**。這是模式請求，能否進入由各 StateTree 的轉移規則決定。自動請求不強制停止／替換 StateTree。StateTree 接法見 RPGAI/StateTree/README.md。

## 額外演出參與角色

Trigger 的 **Dialogue → Participants → Additional Participants** 可指定本輪參與的場景 Actor。角色不必列入 Dialogue Speakers，也不必有台詞；相同類型的多個敵人可各自加入。只使用已載入、同 World 且仍有效的 Actor，空欄與重複 Actor 自動略過，不會載入或生成角色。以 Context 開播的呼叫者亦可填入 `FDialogueStartContext.AdditionalParticipants`，Quest 使用 Trigger Context 時會帶入相同名單。

這份參與名單持續到整輪 Dialogue 結束，包含 **Sequence A → Player Options → Sequence B**，個別 LS 的結束不會解除登記。Focused 階段的 Speaker 與額外參與角色共用每個 Pawn 的自動 StoryMode 請求；其中一個來源離開時，其餘來源仍保留控制。切至 FreeMovement 釋放本輪自動控制，但保留參與名單供後續 Focused 階段重新取得。它只影響 AI 模式請求，不會改變台詞、站位、角色可見性或 LS 軌道配對。

中途參與可呼叫 **Add Dialogue Participant**，傳入原本保存的 **Playback Id** 與 Actor，保存回傳的 **Participant Handle**。每次成功呼叫會取得獨立 handle；提前退出用 **Remove Dialogue Participant** 傳入同輪 Id 與 handle。其他來源的 handle 與 Speaker 綁定不受影響。沒有 AIController 的 Pawn 可先登記，Focused 階段完成 AI 接管後自動請求；玩家接管時釋放 AI 控制。無效／跨 World Actor、過期播放與加入時同步取消會回傳無效 handle。

正常結束、取消、失敗與 Component EndPlay 會清理本輪請求；Actor EndPlay 會清理該 Actor 的登記。其他系統仍持有 StoryMode 時繼續保持。StateTree 須沿 **AI.StateTree.StoryModeChanged** 設置進出，最後釋放後依目前狀況重選自主行為。角色是否留下、是否保留 LS 最終位置與朝向，仍由 Spawn Ownership 與 Transform Completion 設定。

由 Dialogue 播放的 LS 原生 Spawnable Pawn（含子 Sequence）會在實際生成的評估完成後自動加入本輪參與名單，不必先在 Trigger 選取尚不存在的 Actor，也不需要 Speaker ID。有台詞或需要 Speaker 軌道配對時才設定 Speaker ID。自動登記持續到整輪 Dialogue 結束；需要角色跨 LS 存活時，仍須把 Spawn Ownership 設成 **External**，並讓 Spawn Track 保持到最後一格。一般場景 Pawn 不會因此自動加入，Blueprint 自行 Spawn Actor 仍使用 Add Dialogue Participant。生成當幀 BeginPlay 內的同步遊戲邏輯與自動取得整個遭遇群組不在此流程範圍。

最後一份 StoryMode 請求解除後，AI 會在退出劇情的轉移之後刷新感官目標並補送 **AI.StateTree.PerceptionChanged**。因此已持續在視野內的玩家不必先離開視野再進入；仍由 StateTree 現有的自主分支決定是否進戰。

## AI 控制階段與戰鬥中對話

需要「交談演出 → 恢復遊戲與戰鬥 → Dialogue 繼續」時，在演出後接既有 **Set Interaction Mode → FreeMovement** 節點。

- **Focused**：Speaker、Additional Participants、動態登記及 LS 生成 Pawn 自動取得本輪 StoryMode。
- **FreeMovement**：釋放未列入 **Keep Story Mode Participants** 的自動請求，角色恢復一般 AI；被列入的參與角色繼續故事模式。Dialogue 繼續執行後面的節點，參與名單與 Speaker 綁定仍保留。
- 後面再接 **Set Interaction Mode → Focused**：依當時仍有效的角色與 Controller 重新取得 StoryMode，不必重新綁 Speaker 或登記參與角色。

**Set Interaction Mode** 選 **FreeMovement** 後，Details 會顯示 **Keep Story Mode Participants** 陣列。每筆選擇：

- **Source = Speaker**：從 **Speaker** 下拉選這份 Dialogue 的角色。可先選尚未綁定的角色；之後中途綁定或換 Actor 時，保留設定跟隨 Speaker 身分。若 LS 的活 Speaker 綁定已退休，仍能選到本輪最後對應且保有參與資格的 External Pawn；明確換綁或解除 Speaker 會撤銷舊對應。
- **Source = Participant Tag**：填入角色 **Actor → Tags** 的 Tag 名稱，例如 `CinematicWitness`。只比對本輪已登記的參與角色，包含 Trigger Additional Participants、動態登記與原生 LS Spawnable Pawn；不是 Gameplay Tag，也不會把場上其他同 Tag 的 Actor 自動納入。LS 生成前可在 Actor 模板設定 Tag。

例如敵人 A 開始戰鬥、NPC B 繼續演出：設 **FreeMovement**，只把 B 加入保留清單。有台詞的 B 用 Speaker；沒有 Speaker 的 B 可在 Actor 上設 Tag，再使用 Participant Tag。相同 Tag 可選到多個本輪參與角色。

每個模式節點的清單會完整取代上一份；空清單釋放本輪全部自動請求。Focused 會重新取得全部參與角色，保留清單欄位隱藏且不套用。舊節點的新增清單預設空，沿用原行為。直接 BP 呼叫 Set Interaction Mode 也使用空清單；既有 Set Actor Story Mode 仍可作為獨立手動來源。角色 Tag 應在登記／模式切換前設定；執行中自行修改 Tag 不會觸發全域掃描，需在下次來源同步或重新執行模式設定時更新。

FreeMovement 中的 Player Options 只暫時取得 UI 焦點，不會重新鎖住戰鬥 AI。直接以 Default Interaction Mode = FreeMovement 開始，或在 FreeMovement 中補綁角色／更換 AI Controller，也不會自動取得 StoryMode。

手動 **Set Actor Story Mode** 與其他播放／系統的獨立請求仍保留；若其中仍有人持有，同一角色會繼續故事模式。作者若特別需要 FreeMovement 中某個角色保持故事模式，可使用明確的手動請求並在適當時機釋放。正常結束或取消仍清理本輪所有登記與持有。

範例流程：`Focused → 交談／LS → FreeMovement → 戰鬥中台詞 → 選項／後續節點 → 結束`。若 LS 已交棒給 Graph、仍在背景循環，切到 FreeMovement 會先退休該 LS；正在前景播放且尚未交棒的 LS 仍沿既有規則拒絕切換。進入戰鬥仍由 StateTree 的現有感官與目標條件決定。

## 是否允許重播與完成紀錄

Dialogue Blueprint 的 Class Defaults > Playback 提供 `Allow Replay`，預設關閉。
第一次正常完成後，同一存檔中的同一段 Dialogue 便不再受理；取消、執行失敗或 Component EndPlay
不會標記完成，可以重新嘗試。開啟 Allow Replay 可在完成後再次播放，但仍受 Component busy 限制。
即使允許重播，有效 DialogueId 的正常完成也會留下歷史，供任務流程查詢。

`DialogueId` 是編譯時從 Unreal 原生 Blueprint GUID 匯出的穩定識別碼（進階資訊、唯讀）。
改名／移動不改變身分；正常複製成另一份 Dialogue 會有新 GUID，不共用歷史。子 Blueprint 亦使用自己的身分。
既有 Dialogue 請重新 Compile 並保存；缺 Id 的禁止重播資產會明確拒絕，而不是無紀錄地放行。
原生 C++ Dialogue 若不允許重播，必須在自身 constructor 指定固定且唯一的 DialogueId，不能每次 NewGuid。

完成紀錄由 `UDialogueSubsystem` 保存，所有 Trigger／Controller／播放入口共用，
以 GameInstance 為單位跨地圖保留。禁止重播的同一 Id 還有進行中保留，避免兩個 Component 同時受理；
取消／失敗釋放保留，成功先累加正常完成次數，再發出 OnDialogueEnded。受理 false 不發出結束事件，
可讀 `LastDiagnostic` 分辨已完成、另一呼叫端仍在播放、缺 Id／GameInstance 或正在讀檔。

Subsystem 已實作既有 SaveSystem.ISaveable，正常 SaveGame 自動保存其 DialogueId → int64 正常完成次數；
**完成時先更新記憶體，不會自行寫入 slot，仍需沿遊戲原本的存檔流程保存。**
讀取另一 slot 採取取代，不合併；舊 slot 沒有此 module 時次數為 0，視為未完成。原本只記錄已完成的舊資料會轉為 1 次；新次數欄位優先，重新載入不重複累加。
Load／重設全部紀錄會先取消舊播放，防止舊請求寫入新存檔；provider 載入尚未聚合完成時拒絕新播放，
不依賴 GameZone／Character provider 的處理順序。Trigger 仍維持每次進入只嘗試一次，不新增讀檔後自動重試或 queue。

在 BP 使用 Get Game Instance Subsystem，Class 選擇 Dialogue Subsystem（UDialogueSubsystem），可使用：

- `GetDialogueCompletionCountForClass(DialogueClass)`：直接選擇 Dialogue Class，取得目前存檔的正常完成次數；空類別或缺少 Id 時為 0。
- `HasCompletedDialogueForClass(DialogueClass)`：直接查詢該 Dialogue 是否曾正常完成，等同次數 > 0。
- `GetDialogueCompletionCount(DialogueId)`：已持有 Id 時查詢正常完成次數；沒有紀錄時回傳 0。
- `HasCompletedDialogue(DialogueId)`：等同正常完成次數 > 0。
- `ResetDialogueCompletion(DialogueId)`：明確清除一段的完成紀錄；不取消其他正在播放的對話。
- `ResetAllDialogueCompletions()`：清除本次 GameInstance 的全部紀錄並取消舊播放，供新遊戲／測試流程使用。

以上 API 位於 Narrative > Dialogue 分類。舊 UDialogueProgressSubsystem 的藍圖 class 引用由 CoreRedirects 轉向新類別；C++ include 改用 `Narrative/DialogueSubsystem.h`。
存檔沿用 FDialogueProgressSaveData 與原 module key，不因 Subsystem 改名而重設次數。

Id 可從 Dialogue Class Defaults 或播放中的 Dialogue 讀取；完成事件發出前 ActiveDialogue 已清空，
需要在結束後查詢時請保留原 Dialogue class／Id。重設同樣只更新目前記憶體，需正常存檔才改變 slot。
每次正常完成累加 1（包含允許重播的對話），取消／失敗不增加；上限為 int64 最大值，不會溢位。
每個存檔／每份 Dialogue 共用一個計數，不按 Trigger、NPC 或任務步驟再細分，不保存播放到一半的進度。
沒有 GameInstance 的編輯器預覽可明確使用 Allow Replay；禁止重播的請求不提供 Component 私有歷史後備。

## UI 類別與呈現 Tag

在 PlayerController 的 NarrativeComponent 上集中設定：

- `DefaultDialogueWidgetClass`：Focused 模式的預設對話框，限制 `UWidgetBase`，Dialogue 與 Options 共用。
- `DialogueWidgetClassOverrides`：Focused 模式的 `GameplayTag → UWidgetBase Class` 對應表。
- `DefaultFreeMovementDialogueWidgetClass`：FreeMovement 模式的預設被動字幕／對話框。
- `FreeMovementDialogueWidgetClassOverrides`：FreeMovement 模式的 `GameplayTag → WidgetClass` 對應表。

Focused 的兩個欄位分別由舊 `UIWidgetClass`、`SpecializedUIWidgetClasses` 改名；
`ResolveDialogueWidgetClass` 原名為 `ResolveUIWidgetClass`。專案已加入屬性與函數重新導向，
供既有 Blueprint 設定及引用載入使用；重新開啟 Editor 後請重新整理相關節點並編譯。

Dialogue 與 Options 節點各自提供 `PresentationTag`，編輯後須重新編譯 Dialogue Blueprint。
兩個呈現事件皆帶有節點自己的 Tag；選項重新整理或因條件改變而拒絕選取時，也會保留該 Tag。
`GetCurrentPresentationTag()` 可查詢目前節點的 Tag；非呈現節點、播放結束或取消後回傳空 Tag。

Component 將實際呈現資料的 Tag 傳入 `ResolveDialogueWidgetClass(PresentationTag)`，自動取得目前模式的類別。
查詢採精確匹配，不會沿父 Tag 搜尋。Tag 未設定、找不到對應項目，或對應類別為空／抽象類別時，
回退至目前有效模式的預設類別；該預設亦未設定或為抽象類別時，回傳空類別，播放流程仍可繼續。
解析先讀取 `GetInteractionMode()`，兩個模式的設定互相獨立；FreeMovement 缺設定不會回退到 Focused 對話框。
Options 暫時聚焦時使用 Focused 設定，選完恢復原模式後重新解析；播放外使用 Focused 設定。
模式變更由 Component 自動替換容器與類別、還原目前內容；不重新執行 Graph 或重發 OnLinePresented／OnOptionsPresented。Widget 可查 IsRefreshingDialogueWidget，避免重播語音與進場效果。替換舊 UI 時，presentation token 會更新並清除舊 UI 的等待，原閱讀時間保留；新 UI 若需等待，使用新 token 宣告。

上述類別需實作 DialogueWidgetInterface。Component 在第一個台詞／選項／字幕出現時建立並初始化，同類別與容器重用，Tag 或 Mode 改變時替換，結束／取消／失敗／EndPlay 自動移除自己的實例；沒有獨立的 Options Widget 欄位。
Focused 使用 DialogueWidgetLayer（預設 Modal）；FreeMovement 用 AddToPlayerScreen 的被動疊層，FreeMovementDialogueZOrder 預設 -1，低於預設 Root Layout，不加入 HUDLayer 的單一 GameplayHUD 插槽，也不建立另一個可互動頁面。
Options 出現時是否保留上一句文字，也仍由呈現層決定。
既有 Blueprint 的呈現事件新增了 `PresentationTag` 接腳，升級後請重新整理相關事件與綁定並編譯。

## Focused 控制模式與 Widget 類型

Focused 的兩個欄位只接受 `UWidgetBase`；既有一般 UserWidget 必須在 Blueprint Reparent 為 WidgetBase，或改選相容類別。FreeMovement 的兩個欄位仍接受一般 `UUserWidget`。本次不自動修改或保存使用者 Widget Blueprint。

一般呈現可沿 `ResolveDialogueWidgetClass(Tag)` 取得目前模式的 UUserWidget Class；`ResolveFocusedDialogueWidgetClass(Tag)` 回傳 UWidgetBase Class，供查詢使用；實際 Push／更新／Remove 已由 Component 負責，不需 BP 轉送。

Controller 需為 `ARPGPlayerController`，並具備同一 Actor 上的 `UUIControlComponent`。Focused 在首個呈現事件前自動呼叫 UIComponent.RequestUIControl(NarrativeComponent)，記錄先前的 ERPGControlMode，再切為 UI；Options 暫時聚焦也沿此入口。沒有 UIComponent 或不相容的 Controller 時不自動建立替代元件，原圖仍可播放。

切回 FreeMovement、正常完成、取消、失敗及 NarrativeComponent EndPlay 會釋放自己的請求；最後一個請求釋放時，只有 Controller 的模式與 revision 仍屬本次 UI 請求才恢復原本模式，包含 Gameplay／Mixed／UI。其他流程之後明確 SetControlMode（即使再次設定 UI）視為接管，不被舊對話的還原覆蓋。其他會重疊的 UI 流程可共用 RequestUIControl／ReleaseUIControl，以自己的穩定 Source 配對，同一 Source 重複 Request 不累加；Source 結束時必須 Release，UIComponent EndPlay 亦會清理。

這裡的 UI Mode 指插件 `ERPGControlMode::UI`，用以停用 Gameplay IMC、保留 UI IMC；Engine viewport 沿 UIComponent 原有 GameAndUI 路由，讓 UI Enhanced Input 仍能接收操作。不是直接改成會改變這套路由的 FInputModeUIOnly。請移除敘事 BP 中重複的 SetControlMode 接線，改讓 Component 管理本次請求；Widget push／pop 不代表敘事結束，也不會自動關閉對話。

## DialogueTrigger：場景參與角色配置

第一版 `ADialogueTrigger` 可放置在關卡中，集中保存 Dialogue 類別及編輯者指定的參與 Actor。
Details 上方的原生 `Dialogue` 分區按鈕可篩選全部對話設定（含 Points／Trigger／Camera）；`All` 恢復所有分類。若未顯示分區列，請在 Details 設定啟用 Sections。

1. 在 Dialogue Blueprint 的 Class Defaults 設定既有 `Speakers` 清單。
2. 在關卡放置 DialogueTrigger，將 `DialogueClass` 指定為該 Dialogue Blueprint 類別。
3. `SpeakerBindings` 自動列出參與者；展開對應列，使用 `Actor` 欄位的場景選擇器／滴管指定 Actor。
4. 各列都可以留空，不要求全部指定，也不會依 CharacterId、Tag、距離或來源 SpeakerActor 自動搜尋。
5. 保存 Dialogue Blueprint 與關卡。既有 Speakers 首次配置時會補上 `SpeakerGuid` 並將 Dialogue 標為待保存；請先保存定義，再保存使用它的場景綁定。

清單結構由 Dialogue 決定，編輯者只需指定每列 Actor。角色重新排序或改名時，綁定會依穩定 GUID 保留；
複製出的新角色會取得新 GUID，不會共用原角色的綁定。移除角色會移除對應列，清空 DialogueClass 會清空清單。
修改來源 Speakers 或重新編譯 Blueprint 後，已載入的 Editor Trigger 與 Details 面板會更新；亦可按 `Refresh Speaker Bindings` 手動同步。

`GetBoundSpeakerActor(SpeakerGuid)` 查詢本 Trigger 已指定且目前已載入的同 World Actor；未指定、未載入、已銷毀或未知角色回傳空值，
不會強制載入 Actor。綁定保存在 Trigger，不寫回共用 Dialogue 定義。

## 播放情境與說話者身分

Trigger 的 `TryStartDialogue`（含碰撞啟動）會自動將自身與已指定角色，透過
`FDialogueStartContext` 傳入 `BeginDialogueWithContext`。不經 Trigger 時，也可在 BP 建立
Context，設定 `SourceActor` 與 `SpeakerActors`（GUID → Actor 軟參照）。Controller 由元件擁有者決定，
玩家角色仍透過既有 `UDialogue.GetPlayerActor()` 查詢。

情境在第一個節點與同步呈現回呼前就緒；只快照已載入、有效且同 World 的 Actor，
播放期間以弱引用保存，不載入角色，也不延長角色生命週期。修改原 Context／Trigger 不會改變本次綁定，
忙碌拒絕的新請求不覆寫既有情境。未指定、未知 GUID、已銷毀或不同 World 角色回傳空值，對話仍可繼續。

可在 NarrativeComponent 查詢 `GetDialogueSource()`、`GetSpeakerActor(Guid)`、
`GetCurrentSpeakerGuid()`、`GetCurrentSpeakerActor()`；目前說話者只在 Dialogue 節點有值。
UDialogue 亦提供來源／指定角色／目前角色查詢，保留的舊 Dialogue 實例不能讀取後續播放的情境。
取消、正常結束、失敗與 EndPlay 後清空情境；若對話同步完成，Begin 返回前就已清空。
這些是單次播放資料，不寫入共用資產或 SaveSystem。

Dialogue 節點標題選單現在同時保存 `SpeakerGuid` 與顯示名稱；選 `None` 可清除。
`OverriddenName` 只覆寫顯示，不改角色身分。重新 Compile Dialogue 時，舊節點名稱僅在能確認唯一對應時補 GUID；
同名、無法確認或 Character 名稱資產尚未載入時保持原文字，請從標題選單明確重選角色。
編譯不為名稱遷移強制載入角色資產。已有 GUID 的節點按身分保留，刪除角色後不依同名自動重綁。
修改後需 Compile 並保存 Dialogue／關卡；本次程式更新不批次保存既有生產資產。

對話攝影機接線見下方「對話攝影機」章節。

## DialogueTrigger：可選碰撞啟動

Trigger 內建 `TriggerVolume`（BoxComponent），可在 Components 面板調整 Box Extent、位置與旋轉。
編輯模式中的碰撞箱預覽跟隨 `Enable Overlap Trigger`，關閉時隱藏，啟用時顯示。
勾選 `Enable Overlap Trigger` 後，玩家進入會呼叫該玩家 Controller 上 NarrativeSystemComponent 的
`BeginDialogueWithContext(DialogueClass, Context)`。此開關預設關閉，不會改變既有場景 Trigger 的啟動方式。
玩家的碰撞元件需啟用 overlap events，並允許與 Trigger 的 WorldDynamic／Pawn query 設定重疊。

- 只接受本機 PlayerController 當前操控的 Pawn；NPC／AI／非 Pawn 不會自動啟動。
- 每位玩家每次進入只嘗試一次，多個碰撞元件重疊不會重複播放；全部離開後再進入可以重試。
- 元件忙碌、缺少元件或未設定 Dialogue 時不替換現有播放、不排隊，也不在原地自動重試。
- 離開體積或關閉碰撞不會中斷已開始的對話。啟用時若已有玩家重疊，會嘗試啟動一次。
- 執行期切換請用 `SetOverlapTriggerEnabled`。`TryStartDialogue(PlayerController)` 也可明確要求播放，不受碰撞開關限制。

本版不加入進入 Condition、一次性存檔旗標、多人 RPC、角色控制切換或新的 UI 建立邏輯。
呈現沿既有 NarrativeComponent 事件接線；參與角色綁定仍可部分留空。

## Grant Quest

Grant Quest 沿用玩家 Context；Defeat Enemy Group Objective 直接設定必填的 **Enemy Group Reference**，不依賴 Source Actor 或額外 Component。任務接取後獨立執行，不需要等 Dialogue 結束才開始計算。建立步驟及限制見 [Quest README](../QuestSystemRuntime/README.md#擊敗指定敵人群組)。

Grant Quest 也會為這次任務保留原 **Dialogue Trigger** 的來源身分，與玩家 Context 分開。Quest 要求同一份 Dialogue 的 Conditional Start 時，會從原 Trigger 重新捕獲場景角色及隊員，沿用當下的場景配置，不複製前一輪暫存的 SpeakerActor。來源失效會走 Play Dialogue 的 Failed。操作與來源優先順序見 [Quest README](../QuestSystemRuntime/README.md#在任務中播放對話)。

Play Sequence 的 **Enemy Group Bindings** 每列直接設定 **Enemy Group Reference**，再從 **Spawnable** 下拉選根 LS 的原生角色軌道。群組需開啟 Allow Future Enemies。播放前預留、生成後自動登記，不需 ActorTag／GameplayTag。Complete Registration 預設勾選，會在預留完成後關閉後續新增名額；有其他波次時取消勾選，最後再關閉。未生成的名額會在 LS 釋放時標記失敗。跨 LS 留存仍使用 External Spawn Ownership；第一版限根 LS 原生 Spawnable，每列對應一名成員。引用只解析當前 World 的已載入群組，並處理 PIE 副本。

在 Dialogue Graph 右鍵選 **Game Logic Nodes → Grant Quest**，從 Details 的 **Quest ID** 選已配置 ID 且已儲存的 Quest Blueprint。

- **Accepted** 在 QuestSubsystem 接取成功後繼續，可接授予任務後的台詞。
- **Failed** 可接前置條件不符、任務已在進行或找不到 ID 時的台詞。若此端未接，Dialogue 以 Failed 結束。

節點等候的是接取結果。對話中止時會取消尚未提交的接取，已接取的任務由 QuestSubsystem 管理。若任務第一步也要播放 Dialogue，請將該演出安排在目前對話結束之後。

## 跨地圖進場演出

在目的地關卡放置 `DialogueTrigger`，設定 Dialogue 與 Speaker 綁定，並將該 Trigger 的 `Enable Overlap Trigger` 關閉。目的地的 Level Blueprint 負責決定這次進場要使用哪個 Trigger。

1. 在目的地 Level Blueprint 的 `BeginPlay` 取得 `Game Zone Subsystem`，接 `Bind Event to On Arrival Ready`。
2. 在事件中拆開 `Arrival`。開場只在 `Reason == New Game` 時播放。傳送演出可比對 `Reason == Travel` 與 `Context → Entry Id → Entry Guid`，同一張地圖有多個入口時也能各自指定演出。
3. 以場景中 `DialogueTrigger` 的參考呼叫 `Request Start Dialogue`，將事件的 `Player Controller` 接進去。重播依 Dialogue 資產的 `Allow Replay` 與完成紀錄判定。

若綁定可能晚於 Level `BeginPlay`，先綁事件，再呼叫 `Try Get Ready Arrival`。將回傳值為真的結果交給同一個事件處理流程，以 `Arrival Id` 過濾重複請求。

事件會等目的地、隊伍、玩家接管及 LoadingScreen 的載入工作完成。新遊戲與讀檔也會等本輪所有存檔提供者完成。若只希望新遊戲播放開場，讓 `Load Save` 分支直接結束即可。

進場交接期間，LoadingScreen 遮罩會保留到 `On Arrival Ready` 的處理完成；在事件中直接呼叫 `Request Start Dialogue`，Trigger 會自動接手保留遮罩，等候補建必要的隊伍 Speaker，再交給 NarrativeComponent 準備對話。對話框已建立，或開場 Play Sequence 已完成首次評估後，才撤下遮罩，避免先露出可操作的場景再跳進演出。保留期間透過 UIComponent 阻擋遊戲輸入，Focused 對話接手後維持 UI Mode，結束後恢復原模式。

不需要另加 Delay 或呼叫 Stop Loading Screen。請讓對話請求直接接在進場事件後；若 BP 自行經過 Delay、Timer 或額外的非同步流程才送出請求，該段等待不在自動保留範圍內。播放被拒絕、角色準備失敗或對話取消時，保留也會釋放，不會為了等候對話而永久遮住畫面。

## 對話攝影機

在 PlayerController 的 NarrativeComponent 勾選 `Enable Dialogue Camera`，預設關閉。
不需要實作 BP Director：`CameraDirectorClass` 留空即使用原生 `UNarrativeCameraDirector`。
可選擇建立 `DialogueCameraProfile` Data Asset，指定為 `DefaultCameraProfile`，統一設定預設鏡位與
Blend In／Blend Out 時間；Dialogue Class Defaults 的 `CameraProfileOverride` 可覆寫整段對話的 profile。
未指定 profile 時預設保留畫面，節點仍可直接指定鏡位，混合時間預設 0.25 秒。

Dialogue／Options 節點 Details 的 `Camera Shot` 有四種模式：

| Mode | 設定與行為 |
| --- | --- |
| Default | 採用本次 profile 的 Default Shot；profile 亦為 Default 時視為 Keep Current，不遞迴解析。 |
| Keep Current | 延續上一鏡；若上一鏡跟拍角色，繼續跟拍已解析的同一角色。Options 預設採此模式。 |
| Scene Camera | 用 Camera Tag 查 Trigger 的 Camera Bindings；Actor 必須有啟用的 CameraComponent，可使用 CameraActor 或 CineCameraActor。 |
| Actor | 自動建立執行期 CameraActor，拍攝 Current Speaker、Player 或指定 Speaker；不必在場景放攝影機。 |

一般 Dialogue 節點預設 Default。Scene Camera 範例：在 Trigger 的 `Camera Bindings` 設
`Dialogue.Camera.Guide → Camera_Guide`，節點選 Scene Camera 並指定同一 Tag。
攝影機綁定會和角色情境一起傳入；不經 Trigger 時，可設定 `FDialogueStartContext.CameraActors`。
查詢只快照已載入、有效且同 World 的 Actor，不強載入關卡攝影機。

Actor 模式範例：節點先選說話者，Camera Shot 選 Actor／Current Speaker，Camera Offset 設
`(180, 60, 20)`、Field Of View 設 `60`。Offset 以角色水平朝向為準，相對於注視點：
X 正值在角色前方、Y 正值在右側、Z 正值向上。Look At Offset 調整注視點。
Look At Socket 有效時使用該 SkeletalMesh socket，未指定／不存在時使用角色碰撞 Bounds 上方。
Track Actor 開啟時持續更新位置與朝向，關閉則定格在切鏡當下。
Player 固定使用 owning Controller 當前有效 Pawn，不再提供 PlayerActorClass 類別限制；Speaker 模式在 Dialogue 節點 Details
可直接選參與角色。Profile 資產本身沒有綁定特定 Dialogue，建議其預設鏡位使用 Current Speaker／Player。

`Camera Shot.Use Blend` 預設關閉：關閉時直接切鏡，且不顯示 Override Blend Time 與 Blend Time。
啟用後才顯示 Override Blend Time；勾選覆寫才顯示時間，否則使用 Profile 的 Blend In Time。
Keep Current／Default 不顯示本地 Blend 設定；Default 沿用 Profile.DefaultShot 的完整設定（包含 Use Blend）。
關閉只隱藏設定，不清除已填的覆寫值，重新啟用可沿用。最後一個實際採用的鏡位未啟用 Blend 時，
對話結束也直接還原；啟用時才使用 Profile.Blend Out Time。Profile 時間本身不會自動開啟混合。
先前保存的鏡位沒有 Use Blend 欄位時亦預設關閉，需要混合時請明確開啟。

相同場景鏡位不重新啟動混合；不同角色取景使用
獨立的入鏡／出鏡 Actor，出鏡 Camera 在混合期間保留，之後自動清理。
自然結束、取消、執行失敗均還原本次接管前的有效視角；原視角失效時以當前 Pawn 後備。
元件 EndPlay／World teardown 亦清理自有資源。場景 CameraActor 不會被銷毀。

攝影機失配不會使對話失敗：未綁定時保留上一鏡；跟拍目標消失時停在最後有效位置。
可用 `GetCameraDirector().LastDiagnostic` 查詢原因。攝影機設定在第一句呈現回呼前套用，
同步結束也會完成還原；對話結束後 Director 查詢回空。

Cutscene 期間暫停對話鏡位控制，Camera Cuts 交由 Sequencer，沒有 Camera Cuts 時保持原鏡。
Sequence Actor 指定 owning Controller，使 Camera Cuts 不會固定找第零個玩家。
自然結束／取消後，僅在視角與玩家仍符合預期時恢復對話鏡頭。
既有 RPGPlayerCameraManager 以暫時控制 token 協調：換角過渡優先、保留原 possession callback；
過渡中無法取得鏡頭時繼續播放，後續節點可再嘗試。外部 SetViewTarget／換角接管後，
舊 Director 不再切鏡或於結束時搶回畫面。一般 PlayerCameraManager 也可使用，以目前 view target 偵測交接；
RPGPlayerCameraManager 另可辨識相同 view target 的控制權變更。

特殊需求可建立 Director Blueprint 子類覆寫 `Calculate Actor Shot`，輸入 Target／Shot，輸出世界
Transform／Field Of View 與成功布林；控制權與清理由 C++ 處理。輸出失敗會保留原鏡。
本版不含攝影機遮擋／穿牆修正、雙人自動構圖／完整過肩預設、景深或 Editor 分鏡預覽。
角色移動／轉身仍由既有遊戲流程負責；Focused暫時UI控制沿本文的UIComponent流程。

## 編輯欄位分類

UDialogue Class Defaults 提供 Playback（Allow Replay／唯讀 DialogueId）、Speakers 與 CameraProfileOverride；舊 PlayerActorClass 欄位與類別限制已移除。
節點 Details 分類統一為 Dialogue／Speaker、Options／Display、Condition、Variables、Cutscene，
並以共用 Camera／UI 放置鏡位與呈現 Tag。SpeakerGuid 收到 Speaker 的進階資訊，正常選角仍使用節點標題選單。
Dialogue Line 內以 Content／Audio 區分文字與語音；角色 Montage 在節點獨立的 Animation 設定，不要求台詞。選項內以 History／Display 區分紀錄與顯示策略。
音訊預覽按鈕位於 Audio Preview；SetVariables 的內部 GetOptions getter 不再顯示為 CallInEditor 按鈕。
既有資料名稱不變，只有已確認移除的 PlayerActorClass 例外；調整類別後需重開 Editor 及 Compile Dialogue。

## 節點執行規則

- **Dialogue：** 透過本次播放的 `UDialogue::GetDialogueVariable` 解析文字中的
  `{variable}`。若有設定對話行事件，會在呈現前以 `Starts` 呼叫，並在推進時依序以
  `Commits`、`Finishes` 呼叫。取消播放不會提交對話行，也不會發出自然結束事件。
- **Options：** 未設定條件判斷函式時，視為可選。設定的函式必須符合
  `IsOptionSelectable(NodeInfo, OptionIndex)`。個別選項的策略會覆寫節點策略，
  除非其值為 `None`。選取紀錄只存在於本次播放，以節點 ID 與選項 ID 共同識別；
  複製出的節點不會共用選取紀錄。隱藏的選項不會出現在快照中。
  若節點沒有任何可見且可選的選項，播放會失敗並提供診斷訊息。
  選取時會再次判斷條件；若選項因條件已改變而被拒絕，會重新整理選項快照。
- **Branch：** 評估複製後的條件物件，並套用 `bInverse`；或呼叫本次播放的
  Dialogue 上所設定的 `IsConditionMet_<NodeGuid>` 函式。
  缺少條件或函式不相容時，會明確回報失敗。
- **SetVariables：** 寫入本次播放的實例前，先驗證所有非空白賦值項目的屬性與型別。
  任一賦值無效時，整批都不會寫入，避免只完成部分變更。
  類別預設物件與原型物件不能作為賦值目標。
- **Fade Out／In：** 遮住／揭露畫面，支援純色、UI材質與Widget動畫；詳見下方轉場章節。
- **Set Camera：** 套用明確鏡位後立即繼續；設定與模式限制見下方「Set Camera 獨立鏡位節點」。
- **Cutscene：** 在元件所屬的 World 中建立並持有 LevelSequence Actor 與播放器，
  等待自然播放完成後，才沿輸出繼續執行。外部停止會在下一次核心 Tick 取消請求。
  Unreal 在自然完成時也會先廣播 `OnStop`，再廣播 `OnFinished`；延後取消可讓自然完成
  優先處理，並透過節點執行世代與播放器身分檢查，避免舊回呼影響下一個節點。
  明確取消或元件 EndPlay 時，會解除播放器回呼綁定、停止播放，並銷毀自行建立的序列 Actor。
  此功能不包含跳過播放，也不會覆寫攝影機或說話者的綁定。

未連接的輸出會使圖執行完成。入口必須明確指定，不會根據陣列順序推斷。
Branch 的輸出依序為 `True`、`False`；每個選項輸出都帶有自己的 OptionGuid。
編輯器中的重新導向節點會在匯出時解析。無效的圖結構會在執行前遭到拒絕。
若連續執行超過 1024 個立即節點而未進入等待，請求會失敗，避免遊戲執行緒卡住。

同步的呈現回呼可以推進、選取選項或取消播放。執行流程仍採迭代方式，
並會檢查回呼是否屬於目前的執行世代。在執行中的回呼或結束回呼內直接啟動替代請求，
會遭到拒絕；請安排在目前呼叫返回後再啟動。
讀取或修改本次播放的 Blueprint 變數時，請取得目前播放中的 Dialogue 實例，而非其 CDO。

條件物件與節點資訊提供 `GetDialogue()` 及 World 上下文。
Dialogue 提供所屬元件、擁有它的 PlayerController，以及目前的玩家 Pawn。
`PlayerActorClass` 已移除，玩家始終取 owning Controller 當前有效 Pawn，不搜尋整個 World。

## 驗證

執行 `IronicRPG.Narrative` Automation 測試，並建置 Editor 與 Game 兩種目標。
測試涵蓋實際的 Blueprint 編譯、匯出與條件判斷路徑，以及執行期介面，
包括重入、變數隔離、無效輸入、迴圈上限與序列生命週期。
UI 版面、語音呈現、實際製作的動畫資產／AnimBP Slot、地圖切換、存檔持久化，
以及經過 Cook 的封裝版本，仍需另外進行遊戲整合驗證。


## DialogueTrigger：共用點位與開場瞬移

1. 選取關卡 Trigger，在 Dialogue > Points 的 Points 新增元素。新增／複製會自動命名，也可先改成 Player、Guide、TableCenter。
2. 在視窗選取該點位的菱形操控點，以移動／旋轉工具調整 RelativeTransform。座標相對 Trigger，移動整個 Trigger 時會一起移動。
3. PlayerStartPoint 選玩家站位；SpeakerBindings 每列的 StartPoint 選明確角色站位。
4. PartyStartPoints 選其餘隊友的站位順序。沿 CharacterSubsystem 目前隊伍順序，排除玩家、明確綁定角色與重複 Actor。點位不足者保留原位。

名稱是本 Trigger 的邏輯 key，不按 Points 陣列索引綁定；排序安全，手動改名後須重選原綁定。None 表示不配置。玩家／明確角色優先，同角色與站位不重複安排；無效點位不會被當成世界原點，明確綁定缺失會輸出診斷。

只有播放通過 busy／圖／重播／讀檔等驗證、受理後才瞬移，在第一句及相機取景前完成。瞬移不 sweep、不做地面或碰撞修正；**點位高度對應 Actor 根元件，Character 通常為膠囊中心，並非腳底**。點位新增 RotationMode：YawOnly 僅套用世界 Yaw（預設、保持角色直立）；FullRotation 套用世界 Pitch／Yaw／Roll。兩者皆不改角色縮放，所屬 Controller 的 ControlRotation 同步對應朝向。停止當下速度與 Controller移動請求；點位本身不凍結 AI或改控制模式；Focused會另經UIComponent切換，AI仍沿原系統。結束／取消不搬回原位。

Trigger.TryGetPointTransform 查目前世界座標；播放中的 Component.TryGetDialoguePointTransform 查本次開始時快照，結束即清除。未來生成節點可按 TableCenter 等邏輯名查點，不同 Trigger 可提供同名位置；本版沒有物件生成或清理功能。


點位旋轉先將 RelativeTransform 與 Trigger Transform 合成世界朝向，再依 RotationMode 套用；在視窗使用旋轉工具即可編輯。FullRotation 只保證進入當下套用完整朝向，角色移動或 AI 之後仍可能依既有規則更新旋轉。舊 CompanionStartPoints 已改為 PartyStartPoints，CoreRedirects 保留關卡／藍圖欄位引用，無需清除原站位設定。


## Move Speaker

在 Dialogue Graph 右鍵選 **Presentation Nodes → Move Speaker**。在 Details 展開 **Movement**，從 Dialogue 的 Speakers 選擇角色。於場景的 Dialogue Trigger 綁定該角色，並在共用 Points 加入具名點位。節點的 **Point Name** 填同一個名稱，例如 `Door`。從 Blueprint 啟動時，也可透過 BeginDialogueWithContext 傳入 SpeakerActors 和 Points。

Speaker 必須是由 AI Controller 控制的 Pawn，起點和目的地需有可通行的 NavMesh。節點使用點位的位置，接受半徑預設 50 cm，逾時預設 15 秒遊戲時間。Focused 與 FreeMovement 都可使用。

抵達或原本已在目的地時走 **Arrived**。找不到角色或點位、路徑被拒絕、移動被其他 AI 請求取代或逾時，則走 **Failed**。未接 Failed 時，該次 Dialogue 以 Failed 結束並提供 Diagnostic。StopDialogue 或 Component EndPlay 只會取消本節點發出的移動。

## FreeMovement 與共用 Auto

Dialogue Class Defaults > Playback 設定 DefaultInteractionMode（Focused／FreeMovement）及 DefaultAdvanceMode（Manual／Auto）。Focused可手動或自動；FreeMovement的有效推進方式固定Auto，返回Focused保留原本的推進偏好。角色控制器不新增FreeMovement旗標。

FreeMovement不執行StartContext的Placements，不停止速度／移動或改ControlRotation，也不建立對話CameraDirector。點位與角色context仍可查詢。Presentation Nodes右鍵選單的 Set Interaction Mode 可在流程切換，節點中央即時顯示目標Mode及說明；切換本身不搬動角色、不重播當句。Options暫時Focused並等待SelectOption，選完恢復原模式，不自動選第一項。FreeMovement中的Cutscene會明確失敗，作者須先放Focused切換節點，避免Sequence暗中接管相機。

Component 自動依 GetInteractionMode 選用 Focused／FreeMovement UI，FreeMovement 強制不取焦點並設定 HitTestInvisible；Focused／Options 暫時 UI 控制沿 UIComponent 取得與釋放。BP 的 OnInteractionModeChanged／OnLinePresented／OnOptionsPresented／OnDialogueEnded 保留為觀察通知，不再負責 UI 建立、資料轉送、清理或 SetControlMode。Widget 的初始化／呈現／清理回呼中不受理 Begin／Advance／Select／RefreshOptions／SetInteractionMode 的同步重入；StopDialogue 仍可取消。

Auto由Component的單一world timer管理，遊戲暫停時一同暫停；不在Widget各自Delay→Advance。每句按解析後文字長度／CharactersPerSecond與MinimumLineDuration估算，再加AutoAdvanceDelay；FDialogueLine.AutoAdvanceDuration >=0可覆寫閱讀時間。正值會被限制在0.1～120秒，尾停留0～30秒，以避免無效作者值造成無限或立即循環。

在 Widget 的 PresentDialogueLine 介面事件中，從初始化的 Component 取得 GetLinePresentationToken：
- 若有非同步逐字／語音，先呼叫BeginLinePresentation(Token, WaitText, WaitVoice)，再啟動載入／播放。
- 文字顯示完呼叫ReportLineTextCompleted(Token)；語音自然完成、載入失敗或被中斷時呼叫ReportLineVoiceCompleted(Token)。
- 所需訊號完成且閱讀時間滿後，等待尾停留，再沿同一AdvanceDialogue提交與前進。
- 未設 Widget 仍可按文字估算前進；漏回報有界後備為max(60秒,該句閱讀時間)，不永久等待。不是語音播放器，完整語音播放仍由呈現層提供。
- 換句／手動Advance／取消／重播會使舊token失效，舊完成回呼不能推新句。文字快顯只回報文字完成，不等同Advance。
- SetAdvanceMode可切換Focused的Manual／Auto；FreeMovement仍有效Auto。Options與Cutscene不受行Timer跨越。

模式變更通知在首句前，結束清空本次Auto／模式狀態。正常完成次數與SaveSystem規則維持不變。沒有本次Trigger模式覆寫、距離／戰鬥取消政策、UI美術、語音播放器或演出站位鎖定。


## 編輯器節點預覽

可執行節點的 Details → Editor Preview 都有 Enabled（預設開啟），也可用節點右鍵 → Editor Preview → Enabled 切換。停用後節點標題變灰，並顯示 DISABLED (EDITOR ONLY)。選單支援 Undo／Redo，原本資料與連線不會被刪除。

停用節點會略過本身所有執行內容與 OnNodeStarted／OnNodeFinished：不呈現對話或選項、不觸發該行事件、不改變變數或互動模式、不建立 Cutscene。流程固定沿原始第 0 個輸出繼續；Branch 是 True，Options 是第一個選項對應的輸出，不執行選項條件、不新增選擇紀錄。第 0 個輸出未連線就正常結束，不改走其他已連線的輸出。Graph 結構與選項識別碼仍須有效。

Branch 額外提供 Branch Result：

- Use Condition：執行原有 BP Function／Narrative Condition 與 Inverse 設定。
- Force True／Force False：直接指定最後結果，不呼叫原條件，也不再套用 Inverse。
- Enabled 關閉時優先走停用規則，即使保存 Force False 也會走第 0 個輸出。

Start 與 Reroute 不可停用，不提供 Enabled 選單或 Details 欄位，也不顯示停用標示。兩者只負責導流，Reroute 維持純連線、不加入可執行 Runtime Graph；舊 Start 的停用預覽值在載入／重新 Compile 時會忽略。

以上是 Editor／PIE 的預覽工具。設定會保存在編輯用資產並隨 Editor 編譯快照傳入播放，但不會改寫已開始的對話副本；修改後請 Compile Dialogue，再重新播放。打包資料會移除這些欄位，Game target 不執行停用或強制結果，正式內容仍走所有原節點與原條件。

## Set Camera 獨立鏡位節點

在 Graph 右鍵 → Presentation Nodes → Set Camera 建立。Controller 上的 NarrativeComponent 須開啟 Enable Dialogue Camera，鏡位由既有 CameraDirector 管理，不必另外建立 BP Director。

Camera Shot 提供兩種模式：

- Scene Camera：指定 Camera Tag，對應本次 DialogueTrigger 的 Camera Bindings。
- Actor：Target 選 Player，或選 Speaker 並從目前 Dialogue 的角色選單指定參與角色。沿既有 Camera Offset、Look At Offset／Socket、Field Of View、Track Actor 計算取景；不必在場景先放攝影機。

此獨立節點不使用 Current Speaker，因為當下沒有對應的對話行；也不提供 Default／KeepCurrent 模式。節點中央會顯示目前的 Tag／目標。Use Blend 預設關閉，開啟後才顯示時間覆寫設定，未覆寫時沿 Profile 的 Blend In Time。

第一版只允許 Focused。若從 FreeMovement 進入，請先放 Set Interaction Mode → Focused；節點不會自行改變互動模式。執行後立即沿唯一輸出繼續，不等待混合完成，也不建立對話框。停用的 Editor 預覽節點沿既有略過規則處理。

後續 Dialogue／Options 的 Camera Shot 請設 KeepCurrent，才會保留這個鏡位。Default 仍沿原 Profile 的 Default Shot，明確的其他 Camera Shot 也可覆蓋前鏡；Set Camera 不修改 Profile 或建立另一份 session 預設鏡位。

相機功能關閉時直接繼續；缺少／已卸載的攝影機或參與角色時保留前鏡並繼續，可讀 CameraDirector.LastDiagnostic。外部系統接管後本次對話不再搶回鏡位。正常完成、取消、失敗與離開 Focused 沿原本的權限與清理機制還原，場景相機不會被銷毀。

## 編輯器節點分類配色

同一個右鍵建立分類共用標題列顏色，內文維持原本深色底。重開 Editor 後，既有節點即可套用，不需重新 Compile 或保存 Dialogue。

| 分類 | 節點 | 基礎色（sRGB） |
| --- | --- | --- |
| Dialogue Nodes | Dialogue、Player Options | 中彩度藍 #2F78AC |
| Presentation Nodes | Cutscene、Set Camera、Set Interaction Mode、Fade Out／In | 中彩度紫 #8754A8 |
| Flow Nodes | Branch／Condition | 琥珀 #9B6D25 |
| Game Logic Nodes | Set Variables | 翠綠 #2F8060 |
| Start | 對話入口 | 磚紅 #AD574B |
| Disabled | 可執行節點停用時的共用外觀 | 深灰 #44484D |

Reroute 維持中性灰的連線外觀。停用時優先顯示深灰及 DISABLED (EDITOR ONLY)，重新啟用／Undo 後恢復分類色；條件缺失等原有警告文字顏色維持不變。Narrative 標題不再額外去飽和，避免分類色在縮小 Graph 後偏灰；標題材質仍有原本的明暗效果，因此實際畫面會與純色票稍有差異。

## Fade Out／Fade In 轉場節點

Graph 右鍵 → Presentation Nodes 提供 Fade Out（遮住畫面）與 Fade In（揭露畫面），同分類使用灰紫標題色。兩者都可在 Focused／FreeMovement 使用，Fade 本身不改輸入模式、游標或暫停狀態。編輯後請 Compile Dialogue。

最簡單的接線是 Fade Out → Set Camera → Fade In → Dialogue。兩個 Fade 的 Wait For Completion 預設開啟：先完全遮蔽才換鏡，再完全揭露才呈現下一句。Set Camera 仍須 Focused，後續 Dialogue 的 Camera Shot 可設 KeepCurrent。

預設無須建立任何資產：Controller 的 NarrativeComponent → Narrative | Transition → Default Transition Style 留空，即可用黑色遮罩。對話開始後會由 GameInstance 的 ScreenTransitionSubsystem 建立非互動全螢幕層，ZOrder=9000，高於一般 Root Layout、低於目前 LoadingScreen 的10000；不需要修改 Root Layout Blueprint。

### 設定轉場外觀

建立 Data Asset，類別選 DialogueTransitionStyle（UDialogueTransitionStyle），於 Appearance 設定 Mode，再指定為 Component 的 Default Transition Style。節點 Style Override 可替換特殊需求的外觀；同一次持有中的 Fade In 會沿用目前外觀與參數，忽略新的 Style Override／Parameter Overrides，避免揭露時換成另一張遮罩。

| Mode | 設定 | 播放時間 |
| --- | --- | --- |
| Material，Material 留空 | Color 指定純色，Alpha 由流程控制 | Playback.Duration 秒，0立即到端點；Curve 可選 |
| Material，指定材質／MI | UI Domain 材質／MI 及參數覆寫 | Playback.Duration／Curve |
| Widget | Widget Class 選 UDialogueTransitionWidget 的具體 BP 子類 | 動畫原始長度 ÷ Playback.PlaybackSpeed |

轉場使用 UI real time，可在遊戲暫停時完成，時間不綁定舊 World Timer；它不會自行暫停或恢復遊戲。Curve 的輸入是0～1正規化時間，輸出亦限制在0～1，完成時強制套正確端點。Widget 模式不使用 Duration／Curve。

### Material 模式

材質的 Material Domain 必須為 User Interface，建議使用 Translucent 等能表達透明度的 Blend Mode。Fade 以呈現層的整體透明度執行：Fade Out 將 Opacity 由0推至1，Fade In由1推至0，不再要求、保留或推進任何名為 Coverage 的材質參數，也不再提供 Coverage Parameter 設定。

材質需自行輸出正確內容及常態透明度；若既有材質的 Opacity 仍接到 Coverage，請在來源 MI 或一般參數覆寫中設定所需值，流程不再修改它。這版提供整層淡入淡出，沒有自動將進度傳給材質作溶解／擦拭的功能。

Style 的 Parameters 與節點的 Parameter Overrides 和 AppearanceAsset 統一使用 RPGCore 的 FMaterialParameterOverrides，共用 RPGEditor 的自動參數面板。新增同類欄位的 C++ 範例見 [共用材質參數工具](../RPGCore/Materials/README.md)。

- 選好來源 Material／MI 後，自動列出 Scalar、Vector、Texture 參數及目前繼承值。勾選才保存獨立覆寫，初值來自目前繼承層；取消勾選或 Reset 刪除該筆覆寫並恢復繼承。單純開啟面板不會複製所有預設值，勾選與數值編輯支援 Undo／Redo。
- 優先順序為「節點明確覆寫 → Style 明確覆寫 → 來源 Material／MI」。節點勾選時先取 Style 的值；Style 沒覆寫才取來源 MI 的值。Runtime 為本次轉場建立專用 Transient MID，不修改來源資產。
- 節點要自動列出參數，需指定 Style Override。留空時 Graph 無法得知執行時 Controller 的 Default Transition Style，因此提供 Scalar Parameters／Vector Parameters／Texture Parameters 手動設定完整 Parameter 身分；播放時仍會驗證並套至 Component 預設 Style。
- 以 FMaterialParameterInfo 的 Name／Association／Index 區分參數，支援同名 Global／Layer／Blend。更換材質後相容覆寫保留；刪除、改名或改型者顯示 Unavailable，可按 Remove unavailable override 清除。修改來源材質圖後可按 Refresh Parameters 更新清單。
- Coverage 若存在，會像其他 Scalar 一樣顯示並可勾選覆寫。未知、重複、型別錯誤、非有限數值或貼圖維度不符會使播放明確失敗；先驗證 Style 與節點兩層，再合併，避免高優先值掩蓋失效設定。
- Static Switch／Static Component Mask 需使用來源 MI 變體，不提供 Runtime 覆寫。其他未支援的參數類型會列為 source-only。純色與 Widget 模式不使用材質參數。Texture 使用共用軟引用，在建立轉場前載入並交給 MID 持有；不新增 Appearance 的資源 bundle 或角色保存機制。

原 ScreenTransitionStyle 類別已改名為 DialogueTransitionStyle，Core Redirect 保留既有資產／Blueprint 引用；舊 Scalars／Vectors／Textures Map 於載入時轉為完整身分的覆寫陣列。新陣列已存在相同 Global 參數時以新值優先。舊 Blueprint Map 輸入保留 deprecated 相容，執行時以副本轉換；建議改用新陣列。

### Widget 模式

建立 Widget Blueprint，父類別選 DialogueTransitionWidget（UDialogueTransitionWidget，繼承一般 UUserWidget），製作全螢幕內容並新增兩段固定同名動畫：

| 動畫名稱 | 起點 | 終點 |
| --- | --- | --- |
| TransitionInAnimation | 畫面完全揭露 | Widget完全進場並遮住畫面 |
| TransitionOutAnimation | 完全遮蔽，與前一動畫終點一致 | Widget完全退場並揭露畫面 |

兩段動畫都必須提供，透過 Transient／BindWidgetAnim 自動綁定，且需有有效長度（至少兩個動畫評估刻度）。Widget本身不具互動焦點，原生轉場層也不接受hit test。作者不必在Controller手動回報完成。

播放依實際動畫完成通知推進，非固定Delay；Duration=0不會略過Widget動畫，可用PlaybackSpeed調速。原生播放不恢復動畫前狀態，Fade Out完成後保持終點，Fade In完成後才移除。動畫自身的各軌結束設定及實際遮蔽範圍仍應由作者確認。

建立外觀及重新掛載時，會先實際求值 TransitionInAnimation 的起／終點，再呈現，因此獨立 Fade In 也能從完整遮蔽開始。支援動畫時間軸起點不為0。外部Stop、缺動畫或逾期未完成會明確失敗，與自然完成分開處理。

Widget動畫尚未結束時，不接受另一段Fade取代；請維持Wait For Completion，或確保外部流程等它完成後才進下一個Fade。不自動把任意兩段動畫無縫銜接或反播。Material可從當前呈現透明度反向接續；重複Fade Out不會將已遮蔽的畫面重設為透明。

### 保持、取消與跨地圖交接

Fade Out完成後保持遮罩，直到Fade In，或本次Dialogue正常結束／取消／失敗／Component EndPlay。Fade Out若是最後一個節點，Dialogue會立即結束並釋放遮罩；非等待Fade若後面立刻結束，也會被清理。若要維持黑幕，應保留後續流程或明確交接持有權。

Component 的 TransferDialogueTransition(NewOwner) 只接受已完成且全遮蔽的轉場，成功回傳新的 ScreenTransitionHandle。舊Dialogue的收尾無法清掉新owner的遮罩。外部可透過 ScreenTransitionSubsystem 的 ReattachCoveredTransition／PlayTransition／ReleaseTransition 使用此handle；PlayTransition需先產生本次唯一PlaybackId（New Guid），結果由OnTransitionFinished回報，藉此區分舊回呼。其他owner持有時新Acquire會被拒絕，不會搶走或排隊。

GameInstance同時管理一個全螢幕轉場，不提供分割畫面的各玩家獨立遮罩。owner失效或GameInstance結束會清理。本次沒有新增換圖節點，也沒有自動修改GameZone／LoadingScreen收尾：實際跨World須由既有流程接管、在LoadingScreen仍顯示時重新掛上已遮蔽呈現，確認目的地與UI就緒、travelling收斂及Loading真的停止後才揭露。交接介面已提供，完整Travel／失敗恢復與無閃幀整合仍需另外接線驗收。

## DialogueNode：可選台詞與角色動畫

DialogueNode 同時承載對話與角色動畫，不另外新增 PlayAnimation 節點。可只填 Dialogue Line、只設定 Animation，或兩者一起使用。

- Graph 右鍵 → Dialogue Nodes → Dialogue / Animation (No Speaker) 可在沒有任何 Speaker 定義時建立同一種節點；原本依 Speaker 建立的選項仍保留。
- Dialogue Line 不提供啟用開關。文字與語音都為空時視為沒有台詞，不發 OnLinePresented、不建立文字等待或 Auto 閱讀計時。動畫也留空的節點會執行自己的節點事件後直接往輸出繼續。
- Animation.Montage 可選 UAnimMontage 軟引用，和 Dialogue Line 無關。第一版支援 Montage，不直接播放 AnimSequence、AnimBlueprint 狀態或 Chooser Tag。
- Target 可選 Current Speaker（本節點 SpeakerGuid 綁定 Actor）、Player（Controller 當前 Pawn）或 Speaker（明確選取參與角色）。支援 ACharacter 的主 Mesh；一般 Actor 需有唯一一個 SkeletalMeshComponent。目標需有可播放的 AnimInstance，AnimBP 仍須接好 Montage 的 Slot 才能看見姿勢。
- Play Rate、Start Time、Start Section 可獨立設定；指定 Section 時以該 Section 起點為準。Cancel Blend Out 控制取消時的淡出時間。無效資產／數值／Section、缺角色或 AnimInstance 會明確失敗。

### Speaker一播放動畫就退出的排查

Skeletal Mesh有模型不代表已經有AnimInstance。角色Mesh的Animation Mode應為Use Animation Blueprint，並在Anim Class指定與Skeleton相容、包含Montage Slot的AnimBP；Anim Class=None無法執行本功能。Trigger綁Actor與CharacterAsset設定模型並不會自動補上AnimBP。

必要動畫啟動失敗會以Failed結束本次Dialogue，不計正常完成；不是把失敗當成已播完或略過。可從Component.LastDiagnostic、OnDialogueEnded的Diagnostic，以及Output Log的LogNarrativePlayback查看原因；缺AnimInstance會列出目標Actor、Mesh、Montage與應檢查的Anim Class設定。設定完成後可重新觸發。

### 等待與推進

Animation 的 Wait For Completion 預設關閉；需要等動畫結束再離開節點時可自行開啟，依真正的 Montage 完成通知，不用固定 Delay 猜時長：

| 台詞 | 等待動畫 | 行為 |
| --- | --- | --- |
| 無 | 開 | 只播放動畫，狀態 PlayingAnimation；自然結束後繼續，不能用 AdvanceDialogue 跳過 |
| 有 | 開 | 台詞與動畫同時開始；手動／Auto 提交台詞與動畫完成兩者都達成才離開節點，完成順序不限 |
| 無 | 關 | 發出動畫請求後立即繼續；後續節點可與動畫同時進行 |
| 有 | 關 | 台詞沿手動／Auto 推進，動畫繼續播放，不阻擋後續節點 |

Starts 事件先於台詞／動畫；Commits 在台詞提交時觸發，沒有台詞則在動畫請求受理後立即觸發；Finishes 在節點所有必要等待完成後觸發。未等待的動畫可跨節點，但仍屬本次 Dialogue session；若後面立刻結束，會隨 session 收尾被取消，與 non-wait Fade 相同。

Waiting 動畫被外部中斷時對話以 Cancelled 結束；目標銷毀、AnimInstance 更換或必要資源失效則 Failed，不計正常完成。未等待的舊動畫被新動作中斷不會取消後續節點，非同步載入失敗會留下 LastDiagnostic。播放使用 Skeletal Animation 的遊戲時間，遊戲 Pause 時也會暫停；循環 Section 請使用不等待，或由外部明確取消。

### UI、清理與舊資料

BP Controller 的 OnLinePresented 繼續負責建立／更新文字及語音 UI；另綁 OnLinePresentationCleared 隱藏或清空上一句，避免進入純動畫節點時仍留著文字。這個台詞呈現流程不直接建立或關閉 Widget。Focused／FreeMovement、輸入與相機沿原設定，動畫不強制切模式。

停止、失敗、正常結束與 Component EndPlay 會取消尚未完成的載入並停止本次啟動的精確 Montage instance；其他流程後來重播同一個 Montage 不會被舊清理誤停。Montage_Play 仍採引擎正常的同 Group 接管規則，不對其他 Montage 做額外的 StopAll。

原 DialogueLine.DialogueMontage 保留為隱藏的 deprecated 資料，載入 NodeInfo 時搬到 Animation.Montage；新欄位已設定則優先使用新值。原生／未經 PostLoad 的資料也有 Runtime fallback。送給 Widget 與觀察事件的 Line 不再含此 Montage，避免舊 BP 接線重複播放；角色動畫改由 Runtime 統一負責，舊手動 Play Montage 接線請移除。

Graph 中央會依資料顯示 DIALOGUE／ANIMATION ONLY／NO CONTENT，並列出動畫資產、目標及等待政策。編輯後請 Compile Dialogue；既有 Enable／Disable、Undo／Redo 與分類顏色保持共用流程。

## Sequence：Mark 起點、跳轉與 Dialogue 交棒

### Replaceable 缺員生成與跨輪重用

需要跨 LS／Dialogue 存活的角色，使用根 LS 的 **Replaceable** binding 並設定 Local Speaker ID；在 Play Sequence 配對 Dialogue Speaker。不要再用同一角色的原生 Spawnable 軌道生成它。

在來源 **Dialogue Trigger → Speaker Bindings** 選 **Scene Actor**：

1. **Missing Scene Actor = Require Existing** 維持原有行為，不生成；需要的 Replaceable 沒有 Actor 時播放失敗。
2. **Spawn If Missing**：Actor 留空，設定 **Spawn Character Id** 及 **Spawn Character Class**（敵人使用具備正式 AI 配置的角色 BP Class）。有有效 Actor 則直接使用；沒有來源時才走 CharacterSubsystem 的正式非同步生成／初始化，不加入玩家隊伍。
3. **Start Point** 可指定生成位置，未填則使用 Trigger Transform。既有點位放置及 LS Transform 軌規則仍生效。
4. 使用 **Request Start Dialogue**／Overlap 啟動，或由 Quest 重用來源 Trigger；這些入口會等待角色準備完成，再開始 Dialogue／首次 LS 定位。同步 **Try Start Dialogue** 不會自行執行非同步生成；C++ 手動使用者須先呼叫 PrepareDialogueParty；Blueprint 使用 Request Start Dialogue。

生成結果依 Trigger＋Speaker GUID 保存弱引用。LS 結束、從另一個 Mark 重播、Quest 接播同 Dialogue 的 Conditional Start，都可重新捕獲同一實例；binding override 在首次評估前安裝並關閉預設資產綁定，因此不會另生成預覽角色。所有 Spawn If Missing 角色在 Dialogue 準備階段生成，不由 Spawn Track 決定出場時間；需要晚出場可沿用 Stage／Unstage。

已指定但未載入／失效的 Actor，或先前生成後被銷毀的實例，不視為可生成的空缺；死亡角色不能用於 Replaceable，不會意外復活。角色不隨 LS／Trigger 結束自動銷毀，遊戲流程須自行清理；沒有存檔／跨圖重建或任意世界搜尋。舊 Spawnable 不會自動轉換。擊敗任務需要時，使用 Register Enemy 將生成實例登記到 EnemyGroup；原 LS Enemy Group Bindings 的原生 Spawnable 登記流程不會自動套用此來源。

### Mark 起播與跳轉

Mark 是時間軸上的一個點，採類似 Anim Montage 具名入口的使用方式；沒有範圍，也沒有「播完這一段」的隱含行為。
位置與 ID 直接使用 root Level Sequence 原生 **Marked Frames**，Label 就是 Mark ID。跳轉與通知規則另存於同一份 LS 的 Narrative Mark Rules。
只有由 NarrativeComponent 播放時會執行這些規則；Sequencer 的一般播放／scrub 不會推進 Dialogue。

### 在 LS 設定 Mark

1. 將播放游標移到需要的位置，選 **＋Track → Add Narrative Mark**。也可使用 Sequencer 原生新增 Mark 功能。
2. 在原生時間尺重新命名 Label（Mark ID）並拖曳調整位置。每個 ID 必須唯一，每個時間點只放一個具名 Mark。
3. 選取一個已命名的 Mark，右鍵 **Properties**，展開原生 **Marked Frame → Narrative** 子分類，即可編輯 **Jump To Mark ID** 與 **Advance Dialogue on Reach**。UE 5.8 Toolable Timeline 的原生 **Marks** 屬性面板也使用同一子分類。
   也可用 **＋Track → Narrative Mark Rules...** 集中編輯全部規則；此方式新增一列後，**Mark ID** 從同一 LS 的標記中選擇。
4. **Jump To Mark ID** 選目標：到達來源 Mark 時立即跳到目標；選 None 就繼續沿時間軸播放。
5. 可勾 **Advance Dialogue on Reach**：到達這個 Mark 時讓原 Sequence Node 往下走；預設關閉。
6. 保存 LS。沒有跳轉或通知需求的 Mark 不必建立規則列。單純開啟 Mark 屬性不會建立資料；首次修改才加入規則，跳轉／通知各自可一次 Undo／Redo，兩個入口共用同一份規則。唯讀 LS／鎖定的 Mark 無法修改；未命名的點不顯示敘事子分類；各個原生 Mark Details 依實際點位解析自己的規則。收合 Marked Frame 會一起收合敘事設定，不再於外側顯示獨立區塊。

在 Sequence Node 指定 LS，**Start Mark ID** 下拉選播放起點；選 None 便從 LS 的 Playback Start 開始，之後遇到 Mark 仍執行規則。
明確選定的 Start Mark 首次只作起播定位，不觸發該點的 **Advance Dialogue on Reach**；之後真的播放抵達或繞回同一 Mark 時，仍可正常推進。起點的 Jump 規則仍執行，跳轉目的點也沿原規則處理通知及跳轉鏈。Start Mark 選 None 時維持原 Playback Start 規則。沒有跳轉時會一路正常播放。

例如 A 演出後持續待機，Graph 同時顯示選項：

| Mark ID | 位置範例 | Jump To Mark ID | Advance Dialogue on Reach |
| --- | --- | --- | --- |
| Intro | 0 秒 | None | 關 |
| LoopStart | 3 秒 | None | 開 |
| LoopEnd | 5 秒 | LoopStart | 關 |

Node 的 Start Mark ID 選 Intro（或 None），Output 接 PlayerOptions。播放到 3 秒交棒，繼續播到 5 秒時跳回 3 秒。
選項接下一個 Sequence Node，可選另一個入口 Mark；新 Sequence 會接替舊背景演出。
**循環必須以 LoopEnd 跳回不同的 LoopStart**；讓同一點跳自己沒有可播放的時間，會作為零時間循環拒絕。
多點全部立即互跳同樣拒絕；迴圈中至少要有一段正常沿時間軸前進的路徑。

### 交棒、跳轉與清理

- 每個播放請求最多推進 Graph 一次；多個 Mark 勾通知或重複繞圈，不會跳過目前選項／台詞。
- 未提前交棒時，Sequence 自然播到 Playback End 才完成 Node；已交棒的背景演出自然結束只釋放，不會再推進前景 Node。
- 循環卻沒有可到達的通知時，Compile 會警告此 Node 持續等待直到取消。
- 抵達有動作的 Mark 後，在當次評估完成後執行跳轉，沿用同一 player；不逐點 Stop／重建。前跳直接 seek 目標，不正常播放中間的時間。
- 跳轉目標的原生音訊／事件／動畫仍受各軌道的 seek／jump 規則控制；循環內容需適合重播，作者需安排鏡頭與姿勢銜接。
- 取消、外部 Stop、失敗及 EndPlay 清理本次演出；舊 player 與延後回呼不能重新播放或交棒。

### 鏡頭、字幕與查詢

DialogueNode／PlayerOptionsNode 的 KeepCurrent 保留背景演出；SceneCamera／Actor 釋放後由新鏡位接手。
Default 沿本次 Camera Profile，無 Profile 等同 KeepCurrent；對話相機需啟用且有 CameraDirector 才會套鏡。
下一個 Sequence／獨立 Set Camera／FreeMovement／整段 Dialogue 結束會沿原政策釋放背景，釋放後不會自動恢復。

交棒時清除 Sequence 字幕，之後背景字幕不能覆寫前景 UI；未交棒的循環仍能顯示字幕。
字幕仍使用有時長的 Dialogue Subtitles Section，這次只取代播放路由的 Narrative Sections，兩者用途不同。

| 查詢 | 用途 |
| --- | --- |
| GetActiveSequencePlayer | 取得目前本次演出的 player，含背景階段。 |
| GetActiveSequenceMark | 取得目前時間點或之前最近的具名 Mark；尚未到任何 Mark 或無 player 時為 None。 |
| IsSequencePlayingInBackground | 此演出是否已交棒給 Graph。 |
| IsSequenceIdleLooping | 目前已進入的 Mark 是否屬於可重複播放的循環；不代表已交棒。 |

### 驗證與舊資料

Mark ID 使用 FName 身分；重複／保留名 None、同時間多個具名點、失效起點／跳轉引用與零時間循環會在 Compile／Runtime 明確拒絕。
路由只讀 root LS；子 Sequence 同名 Mark 不列入。規則引用的點必須在 Playback Range 內（允許在末端設跳轉點）。
在 Sequencer 刪除原生 Mark 時，會一併移除該 Mark 的 Narrative 規則，並將其他規則指向它的 Jump 清成 None。Undo／Redo 一起處理。舊資產若還有已刪除 Mark 的規則，播放時會略過舊規則，指向它的 Jump 會沿時間軸繼續。若 Play Sequence 明確選了已刪除的 Start Mark，請重選有效 Mark 或 None。QTE 明確指定的區間端點仍須存在。拖曳點位在下一次播放生效，本次使用開始時的快照。
一般序列保留 Tick Resolution 精度；Frame Locked 要求具名點與播放邊界對齊 Display Frame。讀時間時依 player Rate 或 AsSeconds 換算。

舊 **Narrative Sections** 範圍軌道／片段類別與相容 renderer 已完整移除；Node 的 StartSection／PlaybackSection／IdleLoopSection／CompletionBehavior／Frame 舊欄位與舊 enum 也已移除。
`GetActiveSequenceSection` 已移除，改用 `GetActiveSequenceMark`。此處不影響動畫 Montage 的 Start Section，或有時長的 Dialogue Subtitles Sections。
本專案的 NewLevelSequence 舊軌道與 DBP_DialogueBlueprint 舊設定已先清理再移除型別，原資產備份位於 Saved/Backups/RetireNarrativeSections/Assets。
其他舊版資產若仍含該類別，需先在保有舊類別的版本清理後再帶入；不會把舊範圍自動轉換成 Mark。
QTE 與 Speaker ID 見下方章節。Skip、條件式 Mark 跳轉和跨段動畫混合仍未實作。

## Sequence Speaker ID

1. 在根 Level Sequence 把演出 Actor 設為 **Spawnable**。使用原生 Spawn Track 設定出場區間，Transform Track 設定出場位置、方向與走位。
2. 在 Sequencer 右鍵 Actor binding，點 **Dialogue → Edit Speaker ID…**。在獨立視窗輸入例如 **Messenger**，或從箭頭選擇同一份 LS 的現有 ID，再按 **Apply**。一個 ID 最多綁一個 Spawnable 或 Replaceable。選 **None** 後套用可解除 Actor 綁定，字幕仍可使用原 ID。
3. 在 Dialogue Graph 選 **Play Sequence**，指定 LS。Details 的 **Sequence Speakers** 列出有綁 Actor 或被字幕引用的 ID。每列從這份 Dialogue 的 Speakers 選一位。若剛改完 LS，可按 **Refresh Speaker Slots**。漏選或配對無效會在編譯時提示。

執行期在 LS 評估後使用實際生成的 Actor。從 Mark 開始或跳轉、以及 Graph 交棒後仍在運作的 Idle Loop，都沿同一套綁定。Spawnable 消失或 Sequence 釋放時只移除該 Sequence 建立的 Actor 綁定。Trigger 或 Blueprint 已提供的有效綁定優先。

關卡預覽使用 Level Sequence Actor 打開同一份 LS，拖動時間軸看 Spawn、Transform 和鏡頭。從 PIE 驗證 NodeInfo 配對及實際 Dialogue Graph。Local Speaker ID 適用於根 Sequence，執行期 Transform Origin 另行處理。現有的 `Speaker.<名稱>` Tag 在建立 ID 表前仍可播放。第一次編輯 ID 時，會將有效的舊配對帶入 LS ID 表，既有 Dialogue 配對也仍可使用。

### 讓 Sequencer 控制正式玩家或隊員

1. 在根 Level Sequence 使用 UE 原生 **Replaceable Actor**，用相容的預覽 Actor 編排軌道。動畫元件等子綁定需能在正式角色上解析。對 Replaceable Actor 填入 **Speaker ID**。
2. 在 **Play Sequence → Sequence Speakers** 為該 ID 選 Dialogue Speaker。Actor 由 **Dialogue Trigger → Speaker Bindings** 捕捉，也可在啟動 Dialogue 時提供 Start Context，或在 LS 開播前呼叫 **Bind Speaker Actor**。舊版在 Play Sequence 內選的 **Player Pawn** 或 **Party Member** 需改在 Trigger 的同一 Speaker 列設定。既有 Speaker ID 配對仍可使用。
3. 必要角色要在開播前就緒。缺少角色、同一 Actor 用於多個 Replaceable 軌道，或 Speaker 仍在候場時，播放會失敗並指出 ID。

C++ 在首次評估前，將本輪 Dialogue 已綁定的 Actor 用於本次 Level Sequence 的 Binding Override。Mark 跳轉及 Idle Loop 沿用本次綁定，直到 Sequence 停止或被替換才釋放。Trigger 或其他捕捉方式提供的 Actor 綁定繼續由本輪 Dialogue 持有。指定 Mark 的中途生成與重綁另行處理。

### 播完後保留站位或 Spawnable

- **保留站位**。在 Sequencer 右鍵玩家或隊員的 **Actor Transform Section**，將 **Properties → When Finished** 設為 **Keep State**。讓最後一段 Transform 涵蓋演出結尾，並在該段設好 Location 與 Rotation。要交回遊戲動畫時，Skeletal Animation Section 可維持 **Restore State**。
- **保留新生的 Spawnable**。將該 Actor Binding 的 **Spawn Ownership**（舊式選單為 **Spawned Object Owner**）設為 **External**，並讓 Spawn Track 保持啟用到最後一格。若也要保留它最後的站位，同樣對它的 Transform Section 設 **Keep State**。

Play Sequence 使用原生 Section 的結束模式。External Actor 在本世界留存，後續清理由演出或 Gameplay 流程負責。正式隊伍實例的登記仍由 CharacterSubsystem 處理。

### 播完後交接鏡頭

在 **Play Sequence → Camera Handoff → Exit Camera Target** 選擇目標。

- **Sequencer Default** 沿用 LS 的 Camera Cut 與原生 Blend Out。
- **Gameplay Camera** 交回目前玩家 Pawn。鏡頭朝向依角色朝向與 RPG Spring Arm 的預設旋轉重置，距離回到 Spring Arm 的預設長度。
- **Pre-Sequence Camera** 回到 LS 開始時的 View Target。原鏡頭已不存在時使用玩家 Pawn。
- **Dialogue Camera Shot** 使用 Dialogue Camera Director 的場景攝影機或角色構圖。需啟用 Dialogue Camera。

對於指定目標的交接，在該 LS 的 Sequencer **+ Track → Dialogue Camera Blend Out…** 設定 **Duration**（秒）、**Blend Curve**，以及 Ease 曲線可用的 **Blend Exponent**，然後儲存 LS。Duration 為 `0` 或 LS 尚無設定時會直接切換。舊節點的 Blend 時間需填入對應的 LS，交接目標仍在節點。

**Gameplay Camera** 若由 Camera Cut 的原生 Blend Out 交回同一個玩家 Pawn，會在原生過渡開始時重置視角，並以原生的時間與曲線完成交接。Sequence 完成時便可繼續 Graph。

**Dialogue Camera Blend Out** 在自然播完後從最後一顆有效 Camera Cut 開始，Graph 可以同時往下走。下一個節點可接手鏡頭。將最後一段 Camera Cut 保持到播放結尾，讓交接使用同一個尾鏡。**Sequencer Default** 使用原生 Camera Cut 的 Blend Out 設定。

## Sequence：字幕 Section 片段

在Sequencer直接使用Dialogue Subtitles專用軌道與字幕區段。每段包含說話者、FText、Presentation Tag及顯示時間，拖曳片段移動、拉邊緣調整長度，不需建立Show／Clear事件或Director Blueprint接線。原Event Track請求介面保留相容，但新演出建議使用字幕片段。

### 編輯字幕片段

1. 開啟Level Sequence，按＋Track → Dialogue Subtitles，建立軌道及第一個片段。
2. 打開片段屬性，在 **Speaker ID** 輸入新 ID 並按 Enter，或從下拉選現有 ID。再設定 Text、選填的 Speaker Name 及 Presentation Tag。
3. 拖動片段決定顯示位置、拉動兩側決定時間。新片段預設3秒；軌道旁＋可新增片段，會從游標位置尋找下一個空位。
4. 使用既有Narrative Cutscene節點播放該Sequence。正常進入片段／直接跳播進入都可顯示；離開片段範圍自動清除，結束時間採exclusive上界。

字幕和 Spawnable 共用 LS 的 ID 表。也可只在字幕建立 ID，例如 **Radio**，再到 Play Sequence 選對應 Dialogue Speaker。Speaker Name 可覆寫顯示名，Speaker ID 留空時可當作旁白名稱。舊片段的 Character ID／Speaker Guid 在改選 Local ID 之前仍可播放，舊 Event API 保留原欄位。Subtitle Id 是舊 Event API 的選填 key，Section 的顯示權使用每次評估實例的獨立 handle。

刪掉最後一個使用某 ID 的字幕片段與 Actor Binding 後，該 ID 會從 Play Sequence 的必要配對移除。若另一個片段仍使用該 ID，它會繼續列出。已開啟的 NodeInfo 可按 **Refresh Speaker Slots** 更新顯示。

Text使用FText，可接StringTable並沿既有Dialogue變數解析；變數在片段取得顯示權時求值，不是每影格更新。需要重新開始或由其他片段恢復時才再次呈現。文字、音訊及翻譯時長的美術安排仍由作者在Sequence編排；片段不播放語音／Montage。

### 區段狀態、重疊與UI

同一片段持續有效或暫停時保持原字幕，不每frame重送OnLinePresented／重置逐字顯示。向前／向後seek進入片段會重建當下狀態，seek離開／空白區間清掉字幕。相鄰片段與同一子Sequence重用都使用獨立handle，舊片段結束不會清掉新片段。

一個Component同時顯示一份字幕。片段重疊時，Advanced的Priority較高者優先；優先片段離開後，仍在範圍內的低優先片段恢復。相同Priority以穩定section key及Sequence instance id決定，請為有意重疊的片段明確設不同Priority，不依編輯器顯示列或新增順序猜結果。單個Sequence編輯器只提供一個字幕lane，子Sequence亦共用本次Narrative字幕呈現。

Scene所有區段完成評估後才統一選擇顯示者，避免同一frame多片段交替Show。無效說話者或空內容的片段會被拒絕、留下LastDiagnostic，其他有效片段仍可顯示；不因單個字幕配置錯誤結束Sequence。Stop／取消／正常結束／EndPlay沿既有收尾清理。

UI仍沿OnLinePresented／OnLinePresentationCleared，IsSequenceSubtitleShowing為true時只更新字幕，不註冊普通台詞的Auto／語音等待，不因BeginLinePresentation回傳false拒絕顯示。字幕不推進Graph、不影響InteractionMode／鏡頭控制。只有Narrative正在播放的精確Sequence player能呈現；本版不在Editor單獨scrub時建立遊戲字幕UI，也不新增角色動畫軌Actor binding。

舊Event Track與Section若出現在同一Sequence，片段有效期間由Section持有顯示權，手動Show／Clear不能覆蓋它。建議將原成對字幕key改成片段；不自動修改或刪除使用者既有Sequence資產。

## 舊版相容：Sequence Event Track字幕請求

Level Sequence可用原生Event Track的Trigger key（notify）向本次Narrative播放請求顯示／清除字幕。以下介面作舊Event Track相容使用；新字幕建議使用上方專用Section，不需Director接線。角色動畫軌的Actor binding仍不在本功能範圍。Sequence仍沿現有Cutscene節點播放，字幕事件不推進Graph、不開始另一段Dialogue、不改InteractionMode、不啟動Auto閱讀計時。

### 在軌道設定notify

1. 在Level Sequence新增Event Track → Trigger，於要顯示字幕的位置新增key。
2. 對key選Properties → Unbound → Create New Endpoint，開啟Sequence Director Blueprint。
3. 在endpoint新增輸入參數Subtitle，型別選Dialogue Sequence Subtitle（FDialogueSequenceSubtitle）。
4. 在Director內呼叫Show Dialogue Subtitle，將事件exec與Subtitle參數接入。Sequence Context預設使用此Director的Self；若手動接線，請接Self，不要接PlayerController或World。
5. 回Sequencer的key Properties／Payload，展開Subtitle並填Text、Speaker與Presentation Tag。不同key可重用同一endpoint，填不同payload。
6. 要隱藏字幕時建立另一個Trigger key／endpoint，呼叫Clear Dialogue Subtitle；可加Subtitle Id（Name）事件參數並接入，以便每個key填對應值。

實際播放時，必須由此Controller的NarrativeComponent播放該Cutscene；單獨在Editor預覽Sequence、任意World context或外部自行建立的player，不會隨機找到玩家並改字幕。Event的Call In Editor維持關閉；本版不提供編輯器字幕預覽。

### Payload欄位

- Text：FText，可本地化並使用既有Dialogue變數格式，如{Score}；變數由目前Dialogue instance解析。
- Speaker Id：選目前Dialogue的Character參與者，沿既有Character RPG Id picker。要求唯一匹配，不用陣列索引或世界Actor名稱搜尋。
- Speaker Guid：進階欄位，指定目前Dialogue的參與者身分，優先於Speaker Id；可用於非Character ID角色或同Character ID多個參與者。
- Speaker Name：選填顯示覆寫；未指定兩種Id時直接當旁白／自訂說話者名稱。指定Id但找不到參與者會拒絕，不偷偷降級成同名角色。顯示字幕不要求該參與者已綁場景Actor。
- Presentation Tag：沿Component既有Focused對話框class／Tag override解析。
- Subtitle Id：可選，如Line01、Line02。Clear使用相同Id只清該句，避免舊句的clear key誤清新句；空Id明確表示清目前字幕。

一個Component同時只顯示一份字幕；新的Show會先送出上一句的清除通知，再呈現新句。不支援多個角色字幕同時疊加。Text為空的Show會拒絕，請用Clear。

### BP UI接線與生命週期

Sequence 字幕由 Component 自動經 DialogueWidgetInterface 顯示／清理，原 OnLinePresented／OnLinePresentationCleared 保留為觀察通知。Line 只有文字，DialogueSound／DialogueMontage 皆空，語音與動畫由 Sequence 自己安排；Widget 不要再次播放 Sequence 的音訊。

新增IsSequenceSubtitleShowing可區分來源，GetSequenceSubtitleId查目前key；GetCurrentLine、GetCurrentSpeakerGuid／Actor及GetCurrentPresentationTag可讀目前Sequence字幕。未指定參與者時SpeakerGuid／Actor為空；已指定但未捕捉到場景Actor仍可顯示文字。GetActiveSequencePlayer提供本次player查詢，呼叫端不能藉外部player冒用。

若 Widget 把 BeginLinePresentation 回傳 false 當成『不顯示 UI』，請先依 IsSequenceSubtitleShowing 分流：Sequence 字幕在呈現介面直接更新內容，不註冊逐字／語音等待。此時狀態仍為PlayingCutscene，AdvanceDialogue、BeginLinePresentation及文字／語音完成回報不會推進或卡住Sequence。Sequence時間軸決定換句與清除時間，不能由字幕完成事件推進Graph。

Show／Clear回傳false代表來源不符、已結束、沒有可清內容、Id不符或payload無效；無效speaker／空文字可讀Component.LastDiagnostic。無效請求不停止Sequence、不清掉原有效字幕。正常完成、取消、失敗及Component EndPlay會收掉本次字幕；過期Director／player的通知不能污染下一個播放。字幕回呼同步取消時，舊Graph亦不會繼續往下。

自然播完仍沿原Cutscene完成／取消契約及CameraDirector交接；Subtitle事件本身不更動攝影機或角色動畫綁定。FreeMovement仍沿Cutscene既有限制，需要作者先切Focused。本版沒有加入Skip、音訊播放或自動本地化Sequence時長；字幕專用Track／Section請見上方。


## QTE（Focused／Press・Mash・Hold）

Graph 右鍵 → Presentation Nodes → **Wait for QTE Input**。需在 Focused 模式進入；FreeMovement 不會自動切換，請先用 Set Interaction Mode 節點切為 Focused。玩家當前 Pawn 必須有已初始化、Avatar 指向自己的 `URPGAbilitySystemComponent`，Controller 必須是具有 `UIControlComponent` 的本機 `ARPGPlayerController`。

### 一次性設定

在 Blueprint PlayerController 的 NarrativeComponent → Narrative → QTE 設定：

1. `QTEInputSettings.MappingContext`：建立 QTE 專用 Input Mapping Context；不要重用 Gameplay 或一般選單的 IMC。
2. `QTEInputSettings.Bindings`：填入 InputTag → InputAction，例如 `Input.NormalAttack` → `IA_QTE_Attack`。Tag 可沿用遊戲語意，但 **InputAction 使用獨立資產**；Value Type 為 Boolean，不設 Trigger／Modifier。在 QTE IMC 中替每個 Action 指定數位按鍵。不要使用一般 Confirm／Cancel 的 Action，也不要再由 BP／Character 呼叫 AbilityInputTagPressed 處理這組 QTE Action。
3. `DefaultQTEWidgetClass`：可指定 `UWidgetBase` 子類 BP；留空使用內建 `UNarrativeQTEWidget`，顯示按鍵提示與剩餘時間條；Mash／Hold 另有完成度條。`QTEWidgetClassOverrides` 依 PresentationTag 精確選擇特殊頁面。`QTEWidgetLayer` 預設 Modal。
4. UIControlComponent 的 RootLayout／MenuStack／ModalStack／SystemStack 沿既有 UIFramework 設定；內建 QTE Widget 不會代建 RootLayout。

同一個實體鍵不能對應兩個 QTE Tag。只支援無 Trigger／Modifier 的 Boolean 數位輸入；類比軸、Chord 與按鍵序列尚未支援；Mash／Hold 由共用判定工具處理，不需 Enhanced Input Trigger。鍵盤、滑鼠按鈕與遊戲手把數位按鈕由 Slate 輸入橋接擷取；實體裝置／遠端輸入仍需在遊戲 PIE 驗收。不要把專用 IMC 預先加到 Enhanced Input，播放期間由 UIComponent 擁有及移除。

### NodeInfo

| 欄位 | 用法 |
| --- | --- |
| RequiredInputTag | 必填，選 Component QTEInputSettings 中的一個 Tag。 |
| Input.InputMode | 預設 Press（單按）；Mash（連按）、Hold（長按）。舊資產未設此欄位時仍為 Press。 |
| Input.Mash.InitialProgress | 初始集氣0～1，預設0。 |
| Input.Mash.GainPerPress | 每次有效新按下增加量，範圍(0,1]，預設0.2。 |
| Input.Mash.bEnableOpposition | 預設關閉，開啟後顯示扣值間隔及扣除量。 |
| Input.Mash.DecayInterval／DecayAmount | 預設每0.2秒扣0.05；間隔>0、扣值0～1，僅對抗啟用時驗證。 |
| Input.Mash.bSucceedOnThreshold | 預設true，達成功門檻立即成功；false在有限期限結束才判最終值。 |
| Input.Mash.SuccessThreshold | 成功最低標準，預設1、範圍(0,1]，不隨立即成功開關隱藏。 |
| Input.Mash.bFailOnZero | 預設false；true耗盡即失敗，且初始集氣必須>0。 |
| Input.RequiredHoldTime | Hold 需要按住的秒數，預設 1 秒，必須為有限正數。 |
| Input.HoldReleasePolicy | 預設 Reset：放開／取消／暫停清空未完成的長按；Retain：保留已累積時間，但須放開再按才能繼續。 |
| WindowMode（顯示為 End Mode） | 預設 TimeLimit；Sequence Mark Window 使用目前 LS 的有限窗口；Until Resolved 不設截止點，等待輸入結果。 |
| TimeLimit | TimeLimit 模式預設 2 秒，必須為有限正數；Mark／Until Resolved 模式隱藏並忽略此值。 |
| SequenceAsset | Mark 模式必填，需與目前 PlaySequence 保留的 LS 相同。 |
| StartMarkID／EndMarkID | 從 SequenceAsset 原生 Mark 下拉選擇；起點包含、終點不包含，結束須晚於開始。 |
| WrongInputPolicy | 預設 Ignore；Fail 代表按下 QTE 設定中另一個 Tag 對應的鍵即走 Failed。未列入這組 Bindings 的鍵不算錯鍵。 |
| PresentationTag | 選 QTE Widget override，不改變所需輸入。 |
| CameraShot | 預設 KeepCurrent，保留背景 Sequence；有效 SceneCamera／Actor 覆寫沿既有攝影機功能接手。Actor 需明確選 Player 或 Speaker，沒有隱含 CurrentSpeaker。 |

Success 為 output 0，Failed 為 output 1。完成指定輸入模式走 Success，逾時、集氣耗盡或 WrongInputPolicy=Fail 的錯鍵走 Failed；兩者都是正常 Graph 流程。若最後整段 Dialogue 正常結束，沿既有 SaveSystem 完成次數紀錄，不另存 QTE 臨時狀態。Editor 停用節點時直接走 output 0，不需建立 UI 或輸入設定。

### 輸入、計時與 UI

UI 頁面放入堆疊且可見後，下一次 Runtime 更新發出 `OnQTEPresented(View)`。TimeLimit 模式此時開始接受輸入／倒數，使用 World 遊戲時間，會受時間倍率影響；World Pause 或其他頁面蓋住 QTE 時暫停，恢復需重新按鍵。頁面就緒前的按鍵、已按住的鍵及 Repeat 不預存；按住成功鍵不能直接通過下一個 QTE。若頁面始終不可見，前景未暫停的準備時間累計 5 秒後會明確失敗。Sequence Mark Window 的輸入區間與期限仍依 LS，規則見下方新模式章節。

UIComponent 以帶 owner／handle 的 capture 擷取本機玩家聚焦頁面的數位輸入，將共用 `FTaggedInputEvent`（Pressed／Released／Cancelled）送至本次 Pawn 的 `ASC.RouteInputEvent`。QTE listener priority 為 1000，高於 Combo 預設 100；結果先暫存，回呼結束後再收掉本次 capture／listener／頁面並單次推進 Graph。QTE 不啟動 GA，也不讀取 Combo Task 的 Buffer。 原有 Combo 的 Tag-only listener 維持只接收 Pressed；完整介面與來源配對規則見 `Source/RPGCore/Public/Input/README.md`。若專案自行註冊更高 priority 的 listener，仍須維持 QTE 優先權。

播放中不接受 AdvanceDialogue／SelectOption 跳過 QTE；Auto 模式仍須輸入。UIComponent 的一般 Confirm／Cancel／導航不會同時操控前景 QTE。QTE 結束後，最後一次仍按住的鍵會封鎖至放開，避免恢復 Gameplay 時順便觸發技能。擷取僅在對應玩家的 UI／遊戲視窗焦點內消耗；不攔截其他 Editor 視窗的按鍵。

QTE Widget **由 Runtime 自動 Push／Remove**，一般 DialogueWidget 亦由 Component 自動管理；BP 收到事件時不要重複建立頁面。自訂 UWidgetBase 可用 owning Controller 取得 NarrativeComponent，呼叫 `GetQTEView()` 讀取 RequestID、RequiredInputTag、PresentationTag、InputKeys、TimeLimit、RemainingTime、WindowMode、bReady、bWindowOpen、bSuspended。`OnQTEEnded(RequestID, Result)` 提供 Success／Timeout／WrongInput／Cancelled／Error／Depleted；Widget 只顯示，不自行提交成功。要讓後續節點繼續由既有對話 UI 顯示即可。

StopDialogue、Component EndPlay、換 Pawn／ASC、外部切換控制模式、QTE 頁面或 RootLayout 被移除，都會取消本次 QTE 與整段 Dialogue，不走 Failed 分支。缺 ASC／輸入設定、無法建立頁面等配置錯誤則使整段 Dialogue Failed；查看 LastDiagnostic 與 OnDialogueEnded。

### 接在 Sequence 待機後

`Play Sequence A → LoopStart Mark 通知 → QTE → Success／Failed → Play Sequence B／C`。

A 的 LoopEnd Mark 設 JumpToMarkID=LoopStart，QTE CameraShot 保持 KeepCurrent 即可讓 A 持續待機。Mark 回繞不會重新發出 QTE 或重設它的倒數；B／C 可指定各自的 StartMarkID，也可重用同一 LS 的其他起點。QTE 若明確改鏡位且 Component 啟用 Dialogue Camera，會停止並釋放 A，再交由新鏡位接手。沒有新增 QTE Track，也不需要 Montage Notify。


### Mash／Hold 完成度與時計

在 NodeInfo → QTE → Input 選擇模式；Details 只顯示該模式的設定，Graph 會顯示集氣初值／增量／門檻／扣值／結算政策，或長按時間／放開政策。輸入設定仍沿用上述專用 Boolean Action，不需新增 Trigger 或修改 Controller 綁定。

Mash 排除 Repeat；同 Tag 綁定多個鍵時視為一個邏輯操作，必須全部放開後再按才加一次，不因同時按住兩鍵加倍。UI被覆蓋或取消按住狀態會保留Mash集氣與剩餘扣值間隔，整個QTE request結束才清理；暫停時間不追扣。

Hold 的有效時間與期限使用同一時計：TimeLimit 使用有效 World 遊戲時間；SequenceMarks 使用該精確 LS player 的時間軸秒數。LS 正向改速會改變現實等待時間，正向跳播也會推進時間軸與長按；回跳仍取消 QTE。World Pause、UI 覆蓋或 LS 外部 Pause 不累積；恢復後需重新按下，Reset／Retain 決定已累積進度是否保留。選用 Hold 時應留足窗口，完成必須早於排他的期限；剛好同時到達期限視為 Timeout。低幀率一次跨過長按目標與期限時，依兩者實際先後判定。

`GetQTEView().InputProgress` 提供 InputMode、Progress（0～1）、PressCount／RequiredPressCount（無扣值最少敲擊估算）、HeldTime／RequiredHoldTime、SuccessThreshold、對抗／結算政策、Result與bInputHeld。內建 Widget 分別顯示完成度與剩餘時間；自訂 BP Widget 可直接查詢這份結構。完成度只屬於當次 request，不寫入存檔。原 Success／Failed 輸出、QTE BP 通知與取消政策沿用。


## QTE：三種結束方式

NodeInfo → QTE → Window → **End Mode** 提供三種選擇。序列化屬性仍叫WindowMode，原TimeLimit／SequenceMarks數值保留，不會自動改舊資產。

| 模式 | 截止與時計 | 編輯欄位 |
| --- | --- | --- |
| Time Limit | 有限有效World遊戲秒數；未完成到期Timeout；延後結算Mash依最終集氣判定。可搭配背景LS Mark循環。 | TimeLimit |
| Sequence Mark Window | 同一保留LS player的有限[start,end)窗口；抵達End結算；延後Mash達標可Success，否則Timeout。 | SequenceAsset、明確Start／End Mark |
| Until Resolved | 沒有期限；Press／Hold完成或Mash達標即Success，耗盡可Depleted，設定的錯鍵可WrongInput。 | 不需TimeLimit或QTE Start／End Mark |

Until Resolved也能獨立使用，不要求先播LS。啟動當下如有本Component已交棒並保留的PlaySequence，會綁定該精確player／request／asset／rate；不另建或搜尋播放器。維持CameraShot=KeepCurrent即可保留它，原有效新鏡位接手政策不變。

### 搭配背景循環

在LS用原生Mark設定LoopEnd→LoopStart，並在要進入QTE的Mark勾Advance Dialogue on Reach。Graph接`PlaySequence → QTE(Until Resolved) → Success／Failed → 後續Sequence`。Graph交棒與QTE頁面各只有一次；每圈不重建request、不清累積次數或按住狀態，LoopEnd只負責演出跳轉。

此模式使用有效World遊戲時間，和LS反覆回跳的位置分開；LS正向改速不改變Hold所需遊戲秒數。Hold可以跨多圈完成，不受單圈長度限制。原生PlayTo在Mark的短暫pause屬於跳轉續播，仍保持同一次長按；外部Pause則停止時計並依原Reset／Retain政策清理按住，恢復後需放開再按。World Pause／UI覆蓋也停計；有綁來源時UI覆蓋會暫停來源，恢復只釋放自己持有的pause並保留Mark路由。

綁定來源自然結束、外停、替換、失效、反向或非正速時，QTE沿取消政策結束，不偽裝成玩家Failed或Timeout；來源失效仍優先於同幀尚未提交的輸入。其他player即使用相同LS也不影響本次請求。沒有來源的Until Resolved仍由輸入或既有StopDialogue／owner生命週期結束。

### 自訂UI

`GetQTEView().bHasDeadline`用來判斷是否有倒數。Until Resolved時為false，TimeLimit／RemainingTime固定0，這個0表示無期限，不能當成已逾時。`ElapsedTime`提供有效經過秒數（Mark模式由窗口Start起算），`InputProgress`沿原Press／Mash／Hold進度結構。原生Widget在無期限時隱藏倒數條，改顯示經過時間與適用的完成度條；自訂BP Widget應先依bHasDeadline分流。

Mash集氣、週期扣值、耗盡與門檻／延後結算已提供，詳見下方。Mark缺省回退及Hold有限窗口時長檢查仍待後續；沒有外部強制成功／結算入口。

## 節點專屬 BP 通知事件

下列節點沿用 DialogueNode 的既有共通介面：在 Dialogue Graph **滑鼠左鍵雙擊節點**，會在同一 Dialogue Blueprint 的 DialogueEventGraph 建立／聚焦對應的 Custom Event。重複雙擊會聚焦原事件並補齊既定接腳，不另外建立第二份事件。事件名稱仍由節點類別及 NodeGuid 產生，以下名稱用來說明各事件的用途與接腳，不需手動輸入名稱或另行 Bind Delegate。

| 節點 | 通知內容 | 參數 | 時機 |
| --- | --- | --- | --- |
| QTE | QTE Resolved | bSuccess、Result（ENarrativeQTEResult） | 清理本次輸入／頁面後、走結果輸出前。僅 Success、Timeout、WrongInput；bSuccess 由 Result==Success 推導。 |
| SetVariables | Variables Applied | 無 | 整批變數成功寫入後、走下一節點前；事件中可直接讀 Dialogue 的新值。 |
| SetCamera | Camera Applied | 無 | 有效鏡位真正套用後；不等待 Blend 完成。未啟用 Dialogue Camera 或鏡位套用失敗時不發此成功通知，保留原本可繼續 Graph 的政策。 |
| SetInteractionMode | Interaction Mode Applied | PreviousMode、NewMode | 模式套用後、走下一節點前。傳實際模式；設定相同模式時兩者可相同。 |
| FadeIn／FadeOut | Fade Finished | Result（EScreenTransitionResult） | 真正完成、取消或失敗時；非等待 Fade 也在實際完成時通知原 Fade 節點，不在 Graph 離開時提早通知。 |
| PlaySequence／Cutscene | Sequence Event | EventType（ENarrativeSequenceEventType）、MarkID | 依播放生命週期通知，詳見下方。 |

Options／Branch 維持原有可選判斷與條件函數／Condition 物件，沒有新增選取或結果通知。DialogueNode 保持原本 DialogueEventType 的 Starts／Commits／Finishes。Start／Reroute 不新增通知。Editor 停用節點只走 output0，完全略過行為與新通知，不把略過 QTE 當成成功。

### QTE 結果與 Sequence 階段

QTE Resolved的Success=true走Success輸出；Timeout／WrongInput／Depleted=false走Failed輸出。取消與配置錯誤不會偽裝成玩家失敗，不發這個節點結果事件；既有 Component OnQTEEnded／OnDialogueEnded 仍回報各自原因。Component OnQTEEnded 先送出，若其回呼取消播放，就不再執行舊節點的結果事件／Graph 輸出。

Sequence Event 的 EventType：

- Started：本次 player／callbacks 已建立，初次時間軸求值之前。MarkID=None。
- GraphYielded：抵達要求 Advance Dialogue on Reach 的 Mark，即將沿 Graph 輸出繼續；MarkID 是這次真正觸發交棒的 Mark。每次播放至多一次，不隨背景循環反覆通知。
- Completed：真正自然播完；不等同 GraphYielded。MarkID=None。
- Cancelled：外部停止、StopDialogue、背景演出被新 Sequence 或鏡位接手等取消清理。MarkID=None。
- Failed：播放／配置失敗，或整段 Dialogue 執行失敗而清理演出。MarkID=None；開始前配置失敗可以只有 Failed，不會先偽造 Started。

背景 Sequence 的事件仍回呼自己的原節點；即使 Graph 已經在 QTE、選項或台詞等待，也不會改成通知當前節點。一般 Stop／替換會回報有效來源的終止通知；Component EndPlay 靜默清理新節點事件，避免在擁有者銷毀中執行 BP。已退休 player 或過期 Fade handle 不會再次通知新的播放。

### 事件執行規則

事件可留空或完全不建立，不影響 Graph 原本流程；不需新增另一套事件欄位。新事件沿既有 CallableBindingName 匯出至 Runtime Graph，參數由同一組具型別的反射定義產生與驗證。Runtime 檢查參數名稱、型別及方向；手動損壞簽名會提供明確診斷並停止播放，請修正接腳或重建事件，再 Compile Dialogue Blueprint。

通知本身沒有回傳值，也不等待 BP 的 Delay／非同步工作；不能藉此覆寫 QTE 結果或阻擋既有 Graph 推進。通知執行中不接受 AdvanceDialogue／SelectOption／RefreshOptions，以免非同步 Fade／Sequence 回呼誤提交另一個前景節點；可呼叫 StopDialogue，Runtime 會重新檢查播放身分並停止舊 Graph。語音、動畫或 UI 的等待仍沿原本對應流程。

實作僅延伸 Narrative 現有共通 Editor 綁定與 Runtime 派送，沒有增加模組依賴，也未自動修改或保存既有 Dialogue／Sequence 資產。重新開啟 Editor，在需要的節點雙擊建立事件並接上 BP 邏輯，再 Compile 即可。


## QTE：Sequence Mark Window 模式

此模式直接使用目前 PlaySequence 建立的 **同一個 LS 播放器實例**。SequenceAsset 提供編輯器 Mark 選單及來源驗證，不會再建立／播放一份 LS；相同資產的其他播放器不會控制這次 QTE。原有 TimeLimit 模式保留為預設，既有節點不會自動改模式。

### 編輯與接線

1. 在 LS 根資產的時間尺建立原生 Mark，例如 QTE_Start 在第 1 秒、QTE_End 在第 3 秒。兩者 Label 必須唯一，並位於 Playback Range 內。
2. 在 QTE_Start 的 Marked Frame → Narrative 勾選 **Advance Dialogue on Reach**；窗口內的 Mark 不設定 JumpTo，End Mark 可以設定跳轉（例如跳回開始作背景循環）。
3. Graph 接成 `PlaySequence → QTE → Success／Failed 各自後續節點`，PlaySequence 指定此 LS。播放可從頭或較早的 Mark 開始。
4. QTENode 的 WindowMode 選 **Sequence Mark Window**，SequenceAsset 指定同一 LS；從下拉選 StartMarkID=QTE_Start、EndMarkID=QTE_End。CameraShot 必須使用 **KeepCurrent**，保留來源播放器。
5. 沿原本設定 RequiredInputTag、PresentationTag 及 Component 的 QTE 專用 Input Settings／Widget，重新 Compile Dialogue Blueprint。

開始點也可早於 QTE 真正啟動前已經過去；只要仍在窗口內，就以剩餘的 LS 時間接受輸入。若 Graph 提早進入 QTE，UI 可先顯示準備狀態，抵達 Start Mark 才開放輸入。尚未開始窗口的按鍵不預存，按住仍需放開後重新按。

例如窗口為第 1～3 秒：`1秒 ≤ LS時間 < 3秒` 內完成指定輸入模式即 Success（Press 為單按）；抵達或跳過第 3 秒仍未成功則 Timeout，走 Failed。結束影格不再收成功輸入。正確輸入已在窗口內受理時，即使同一個 Runtime 更新前 LS 接著自然播完，仍保留這次 Success；Source 被外部停止／反向播放／往回移動則沿取消政策處理。

如果只想逾時失敗，WrongInputPolicy 保持 **Ignore**；Fail 仍會在窗口內收到其他已配置的 Tag 時立即 WrongInput。結果通知沿原本的節點專屬 QTE 事件與 Component OnQTEEnded，不另建一套 BP 事件。

### 時鐘、暫停與 UI

- 期限來自 LS 播放位置，TimeLimit 欄位在此模式不參與判定。正向 SetPlayRate 改速會自然改變窗口的實際經過時間；RemainingTime／TimeLimit 顯示的是 LS 時間軸秒數，而非換算後的現實秒數。
- `bReady` 表示 UI 已就緒；`bWindowOpen` 才表示這次窗口目前可接受輸入。自訂 Widget 可用 WindowMode／bWindowOpen 顯示準備、進行或暫停；原生 Widget 已提供準備提示。
- LS 外部 Pause 時窗口停留原位置且不接受輸入，QTE不自行恢復外部已暫停的來源。
- 已就緒的 QTE 被其他 UI 覆蓋或 World Pause 時，由 Runtime 更新暫停其精確來源播放器；恢復後只釋放 QTE 自己取得的暫停，保留原 Mark 的 PlayTo／跳轉路由。持鍵不會在恢復時直接成功。
- UI 尚未就緒時不暫停 LS 來延長窗口；若終點先到，仍會 Timeout。無法建立 UI／來源設定無效仍屬配置錯誤。

### 跳轉與來源限制

Start／End 必須從同一根 LS 的原生 Mark 選擇，不支援用子 Sequence 同名 Mark 猜來源。窗口 `[Start, End)` 內的 authored JumpTo 會被驗證拒絕，End Mark 的跳轉可保留；第一次抵達截止點就會關窗，之後回跳不會延長或重新開同一 QTE。

外部向前 Seek 到終點或更後方且尚未完成時會 Timeout；Hold 依時間軸前進量判定，目標早於截止點時仍可先成功。往回 Seek、PlayReverse、非正播放速率、修改播放器的幀率或來源資產、外停／替換來源會取消 QTE，不當成玩家 Failed。Frame Locked 資產的 Mark 須依既有規則對齊 Display Frame，Runtime 依正確幀率換算窗口。

來源需是同一 NarrativeComponent 目前已交棒 Graph 並保留的 PlaySequence 實例。只有填 LS 資產、不先播放來源，會提供明確 Failed 診斷；不搜尋世界裡另一個同名播放器，也不自動開第二份演出。既有 SaveSystem 與 Dialogue 完成次數規則維持不變。


## Mash：集氣、對抗與結算

在QTENode→Input Mode選Mash，展開Mash設定。一般連按可用InitialProgress=0、GainPerPress=0.2、SuccessThreshold=1、立即成功開啟、對抗關閉，相當於5次有效敲擊。對抗範例：初始0.5、每下+0.1、每0.2秒扣0.05、歸零失敗開啟；集滿成功，耗盡則走Failed。

進度限制[0,1]；同Tag多鍵及Repeat仍按原fresh press規則。開啟立即成功會在達門檻後鎖定Success；關閉時即使集滿也繼續扣值，到TimeLimit或End Mark才看最終值是否>=門檻，達標Success、不足Timeout。初始值已達門檻時，也只在UI就緒且實際窗口開放後才能成功；提前顯示UI或隱藏頁面不能免費成功。

Until Resolved沒有到期點，必須開啟Succeed On Threshold；目前不提供外部結算入口，無期限＋延後成功的配置會被Compile／Runtime驗證拒絕。Fail On Zero要求初始值>0；耗盡新增ENarrativeQTEResult::Depleted（附加值5），既有BP節點事件帶bSuccess=false及詳細原因，Failed仍是output1。WrongInput、Cancelled與Error政策保留。

扣值採與所選模式相同的有效時計：固定秒數及Until Resolved為有效World遊戲秒數，Mark窗口為精確LS時間軸秒數。UI／World暫停不扣，Until綁定來源的外部Pause也停計；循環不清集氣／扣值相位。Mark正向seek視為時間軸前進，補算經過的扣值；往回仍按有限窗口取消。低幀率只計到期限，不把超出的時間也扣掉；每次輸入前先補到該時點已到期的扣值，因此耗盡後的晚按無法救回。同時到期的扣值先做，再結算最終值。原Hold的排他截止規則不變。

原生Widget顯示目前百分比／成功門檻及對抗、到期結算提示。自訂Widget讀InputProgress.Progress、SuccessThreshold、bOppositionEnabled、bSucceedOnThreshold與Result；只作呈現，不自行遞減或提交結果。舊RequiredPressCount在持久化載入時以版本轉成每下1/原次數，保留既有手感；不自動保存資產。舊次數欄位已從作者Details移除，新資產使用Mash設定。


## Show UI：教學、動畫提示與確認頁面

在 Dialogue Graph 右鍵 → **Presentation Nodes → Show UI** 新增。此節點會自動建立一個互動頁面，等待該頁明確回報完成後才執行下一個節點；Focused、FreeMovement 皆可使用。它與 Dialogue／Options 的對話框 Class 設定獨立，也不使用 QTE／ASC 輸入。

### 建立與設定

1. 建立 Widget Blueprint，父類選 **NarrativePresentationWidget**（繼承插件 `UWidgetBase`）。在 Designer 製作教學、蓋章等內容及所需動畫。
2. 在 Show UI NodeInfo 設定 `WidgetClass`；`PresentationTag` 與 `ContextData` 可不填。ContextData 可指定內容 Data Asset，Widget 透過 `GetPresentationContext` 讀取並轉為自己的型別；Tag 透過 `GetPresentationTag` 讀取。既有 `GetOpenArgs` 也會收到相同 ContextObject／ContextTag。
3. `Layer` 預設 **Modal**；`Allow Cancel` 預設 **false**。第一版固定等待完成，不提供背景顯示／立即往下執行。
4. 頁面透過同一 Controller 的 `UIControlComponent` stack 建立／移除；需要已設定且在 viewport 的 Root Layout 與對應 stack。確認與取消沿原有 UIComponent 的 ConfirmAction／CancelAction，不需另外建立 IMC。

### Blueprint 動畫接線

- **On Presentation Started**：僅在頁面首次成為最上層互動頁後呼叫一次，可開始進場／內容動畫。此時 Runtime 的 ownership 與完成回報已備妥，允許同步完成。不要在 Construct／OnWidgetInitialized 提交完成。
- 確認預設鎖住。內容動畫完成後呼叫 **Set Can Confirm(true)**。
- **On Presentation Confirmed**：覆寫此事件播放退出動畫，退出動畫完成後呼叫 **Complete Presentation**。同一頁只接受一次確認；未覆寫時，確認會直接完成。
- 純動畫頁不需要確認，動畫完成時直接呼叫 **Complete Presentation**；重複呼叫不會重複推 Graph。
- **On Presentation Active Changed**：通知暫時覆蓋與恢復。Runtime 會暫停／恢復本頁反射欄位中的 UMG 動畫，只恢復自己暫停的同一份 animation state；自訂 timer／影片／其他非 UMG 工作由 BP 依此事件自行處理。頁面恢復不會重播 Started。不要在此事件重播進場。
- 顯示／恢復的同一個引擎 frame 不接受確認；原有 UIComponent 使用 Started 輸入事件，避免同次輸入穿透新頁。

範例：`On Presentation Started → 播放蓋章 → 動畫完成 Set Can Confirm(true) → On Presentation Confirmed → 播放退場 → 動畫完成 Complete Presentation`。

### 完成與收尾

正常完成先解除回報、停止動畫、移除本次精確頁面並釋放本次暫時 UI control source，再通知原節點及沿單一正常輸出繼續。背景 Sequence 不因 Show UI 被釋放；敘事 InteractionMode 保留原值，等待期間 Advance／Options／Auto 不能跳過本頁。頁面本身不自動暫停 World。

啟用 Allow Cancel 時，玩家取消會結束本次 Dialogue，原因為 Cancelled；外部移除頁面／Root、失去 UI 控制亦取消。缺少配置或建立失敗為 Failed，不當作已讀／正常完成。Stop／EndPlay 清理頁面與控制來源；舊 Widget 的回呼不能影響後續對話。頁面只是被其他 Modal／System 蓋住時保留等待，完成訊號延後至恢復前景才交付。

雙擊 Show UI 可沿既有共通介面建立節點 BP 通知，參數 `Result` 為 `ENarrativeUIResult`：Completed／Cancelled／Failed。通知在本次頁面清理後執行；EndPlay 不執行這個業務通知。通知用於觀察結果，延遲通知不會延遲 Graph；需要等待退場動畫時應使用 Complete Presentation。

UIComponent 的來源式控制會保留其他 UI 流程的控制要求，並在最後一個來源釋放且控制模式仍由它持有時恢復原值。Widget 不應自行 SetInputMode 或 AddToViewport／RemoveFromParent；正常結束請使用 Complete Presentation。

Fade Out／In 可安排在 Show UI 前後處理全螢幕轉場。頁面自身進場／退出動畫由 Widget 管理，不需挪用 UDialogueTransitionWidget。

## 與 Quest 共用的條件物件

Branch 的 Condition 現在接受 **URPGCondition**，與 Quest 的前置條件使用相同基類。建立 RPGCondition Blueprint，覆寫 ExecuteCondition 與選用的 GetConditionText；評估時 GetSourceObject 是播放中的 UDialogue，GetContextObject 是 NarrativeComponent 的 Owner（一般是 PlayerController）。每次判定在獨立暫時實例執行，避免設定物件保留上次的狀態。

既有 **UNarractiveCondition** 保留為相容父類，繼承 URPGCondition；原 ExecuteCondition、GetDialogue、GetBranchNodeText Blueprint 接法仍可使用，舊摘要會轉接到新的 GetConditionText。本次不要求批次重設舊 Blueprint 父類。Branch 的單一條件／反轉與 BP Function 模式維持原流程，未改成 Quest 的條件列表；需要可重用 AND／OR 組合的其他欄位可使用 FRPGConditionQuery。

共用條件與官方運算式作者指南見 `Source/RPGCore/Conditions/README.md`。

## GameInstance 的對話開始／結束通知

以 **Get Game Instance Subsystem → DialogueSubsystem** 取得服務，使用 Bind／Assign 監聽：

- **OnDialogueStarted(Playback)**：播放已成功受理、Context／角色綁定／點位快照已建立；角色移位、輸入模式切換與第一個 Graph 節點之前通知。
- **OnDialogueEnded(Playback, Reason, Diagnostic)**：該次播放清理完成後通知一次；正常完成次數已更新，可在通知內查詢。

Playback 是 FDialoguePlaybackInfo，包含 **PlaybackId**（每次播放唯一，同一輪開始／結束相同）、**DialogueId**（定義的穩定 Id）、**DialogueClass** 及 **Component**。同一 GameInstance 的所有 NarrativeComponent 都會通知此服務；可依 Class／Id 篩選對話，或從 Component.Owner 辨識玩家。Allow Replay 同時多個呼叫端播放時，以 PlaybackId 區分每一輪。另一 GameInstance 不共用事件。

Reason 沿用 ENarrativeEndReason：**Completed** 表示正常走完；**Cancelled** 包含 StopDialogue、Owner EndPlay、存檔進度取代／重設等中斷；**Failed** 表示執行錯誤，Diagnostic 提供原因。設定不完整、忙碌或禁止重播而被拒絕的 BeginDialogue 不發開始或結束通知；true 只表示受理，可能在返回前就已結束。

結束通知使用上一輪的 PlaybackId 快照。清理與完成計數更新後，等原生播放操作退出 Graph、互動模式、Widget 與收尾保護，再依序發出 Subsystem 和 Component 的 OnDialogueEnded。仍有效的 Component 可在回呼直接呼叫 BeginDialogue。入口條件、重播、存檔載入及既有播放佔用仍會影響受理。EndPlay 仍回報取消。

較早的監聽者若已開始下一段，後面的監聽者可能看到新播放，應用 Subsystem 的 Playback 快照辨認剛結束的對話。若新對話也立刻結束，其兩個結束通知會排在上一輪通知之後。開始通知中呼叫 StopDialogue 仍會收到同一 PlaybackId 的取消通知。

Focused 對話框的第一版 Blueprint 組裝與測試順序見 [FocusedDialogueUI.md](FocusedDialogueUI.md)（組裝建議，尚未建立對應 Widget 資產）。

## 共用 Dialogue Widget Interface

`Narrative/DialogueWidgetInterface.h` 提供 **UDialogueWidgetInterface／IDialogueWidgetInterface**。Widget Blueprint 在 **Class Settings → Implemented Interfaces** 加入 **DialogueWidgetInterface**，再於 Event Graph 實作下列事件。Focused 的 NavigationWidget／WidgetBase 子類與 FreeMovement 的一般 UserWidget 均可使用相同入口，外觀、動畫與選項佈局由各 Widget 決定。

| 介面入口 | 參數與責任 |
|---|---|
| InitializeDialogueWidget | 接收 NarrativeComponent；每個新頁面在第一次呈現前初始化，Widget 自行保存 Component 引用。 |
| PresentDialogueLine | 接收已解析的 SpeakerName、完整 FDialogueLine 與 PresentationTag；更新說話者／台詞，取代前一行並收起舊選項。 |
| PresentDialogueOptions | 接收完整 FNarrativeOptionView 陣列與 PresentationTag；取代目前選項。空陣列表示清空選項，保留 OptionGuid／bSelectable／bPreviouslySelected。 |
| ClearDialogueLine | 停止本句逐字／語音並清除說話者與台詞；保留頁面及選項。 |
| EndDialoguePresentation | 接收 Completed／Cancelled／Failed 與 Diagnostic；停止全部呈現工作、清理文字與選項。頁面移除由呼叫端負責。 |

以上皆為 BlueprintCallable／BlueprintNativeEvent，可在 Widget Event Graph 覆寫，C++ 子類覆寫對應 `_Implementation`。原生預設實作不做任何操作；Widget 必須實作它需要的視覺更新。這個介面不保存 Context 或繪製預設 UI。

Native Component 自動呼叫介面：新頁面先 InitializeDialogueWidget，再轉交台詞／選項；換句送 ClearDialogueLine，離開選項送空陣列，釋放頁面前送 EndDialoguePresentation。相同 Class 與容器只初始化一次。Widget 的介面只負責視覺、語音、逐字與清理，不自行建立或移除整頁。C++ 使用 `IDialogueWidgetInterface::Execute_*`，支援 Blueprint-only 實作。

UI 已更新後才發原有 OnLinePresented／OnOptionsPresented 觀察事件，結束清理後 GetDialogueWidget 為空；可透過 GetDialogueWidget 查目前實例。沒有配置類別、缺本機 Controller／UIControlComponent、建立失敗或類別未實作介面時，DialogueWidgetDiagnostic 提供原因，播放與觀察事件仍可繼續；不提供臨時原生對話框。
傳入的是現有呈現事件資料：不再額外重算台詞變數、選項篩選或說話者名稱。需要 Speaker Actor／Guid 時，可從初始化取得的 Component 查 GetCurrentSpeakerActor／GetCurrentSpeakerGuid。要播放語音時使用 Line.DialogueSound；逐字／語音完成仍沿既有 token 回報。

介面本身不推進 Graph；Widget 的確認與選擇仍呼叫 Component.AdvanceDialogue／SelectOption。建立、替換、更新、模式與刪除已由 Component 處理，Controller 不需要 BP Presenter。舊 Widget 需加入介面並實作顯示內容；請移除舊 BP 的 Create／Push／Remove／介面轉送接線，避免重複顯示，原事件可保留單純監聽。

EndDialoguePresentation 用於當次清理；頁面被 Tag／Mode 替換時舊 UI 收到 Cancelled，這不代表 Dialogue 被取消。實際對話結果以 Component／Subsystem.OnDialogueEnded 為準。此版立即移除頁面，不等待退場動畫。

進入 QTE／Show UI／PlaySequence 時，Component 會釋放上一個對話頁面，避免空白的 Focused Modal 頁阻擋其他互動；之後出現台詞、選項或 Sequence 字幕會再自動建立。連續使用相同 Class／模式／層的台詞與選項則重用頁面。UI Stack 遮蔽的頁面更新內容時仍保持隱藏，交由 Stack 恢復。

Initialize／Present／Clear／End 介面回呼期間可 StopDialogue，但不接受同步 Advance／Select／RefreshOptions／切換模式；確認按鍵應於介面返回後處理。原 Component 觀察事件在資料更新後發出，仍可綁遊戲邏輯。
