# 共用 Tag 輸入事件

`FTaggedInputEvent` 是 Gameplay 與 Focused UI capture 共用的本機數位輸入資料。`InputTag` 表示操作語意，`Phase` 為 `Pressed`、`Released` 或 `Cancelled`；同一次實體按下與其終止事件必須使用相同的 `SourceID`、`PressID`。不同按鍵即使共用 Tag，也使用不同 PressID。這些 GUID 是本機生命週期識別，不是網路授權或存檔資料。

## 輸入 Tag 命名

正式輸入操作使用中立的 `Input.*`，例如 `Input.NormalAttack`、`Input.NormalAttack_Heavy`、`Input.Ability_1`～`Input.Ability_4`。同一個操作可由技能或 QTE 消費；Tag 不再隸屬 `Ability`。

C++ 可包含 `Input/NativeInputTags.h`，以共用原生父 Tag `Input_Root` 比對整個輸入命名空間。技能裝備／卸載的 Tag 清理與相關編輯器選單也使用此父樹。共用路由本身仍可接收其他有效的自訂 Gameplay Tag。

`Config/DefaultGameplayTags.ini` 保留原 `Ability.Input` 與六個子 Tag 的逐筆 `GameplayTagRedirects`，供尚未重存的資產與舊存檔載入；新版作者設定使用新名稱。此對映須繼續保留，不能因目前資產已重存就刪除。`AbilityInputTagPressed／Released` 等技能入口名稱與既有 Blueprint 接線維持原樣。

## Gameplay／Blueprint 接線

既有 `AbilityInputTagPressed`、`AbilityInputTagReleased` 繼續可用；新增 `AbilityInputTagCancelled` 與 `CancelGameplayInput`。

| Enhanced Input 事件 | ASC 呼叫 |
|---|---|
| Started | `AbilityInputTagPressed(InputTag)` |
| Completed | `AbilityInputTagReleased(InputTag)` |
| Canceled | `AbilityInputTagCancelled(InputTag)` |

不要逐幀從 Triggered 重送 Pressed。Gameplay wrapper 會忽略同一 Tag 尚未放開時的重複按下。一次正常放開或取消之後才接受新的 Pressed；初始化／清除 ActorInfo、Controller flush／控制模式切換／換 Pawn 及 ASC EndPlay 也會終止相應輸入。這不自動替任意自訂輸入來源管理生命週期；自訂來源須自行配對及取消。

Gameplay Pressed 先走 ASC listener 路由；僅 `PassThrough` 才沿既有裝備映射啟動或通知技能。Released 清理的是按下時實際接收的 GAS spec／instance，不因放開時改了裝備或新增高優先 listener 而轉送到另一招。不同 Tag 按住同一招時，最後一份有效按住結束才清理技能的按住狀態。技能已結束後重用同一 spec，不接收舊按鍵的 release。

對舊 GAS 行為，取消也會清除 `InputPressed` 並發出必要的原生 InputReleased 清理；它不等於 `CancelAbility`。新 phase-aware listener 仍可透過 `Cancelled` 區分取消與正常放開。原生 generic InputReleased 的網路政策維持原樣；完整 Tag 事件本身不新增 replication。

## C++ 訂閱

使用 `ASC.RegisterInputEventListener(Owner, FTaggedInputEventListener, Priority)` 接收完整事件，結束時以 `UnregisterInputEventListener(Handle)` 解除。callback 回傳既有 `EInputRouteResult`：

- `PassThrough`：允許下一個 listener 處理這次 Pressed。
- `Consumed`／`Blocked`：停止本次 Pressed 的後續路由與 Gameplay fallback。

新舊 listener 共用同一個優先權序列；同優先權依註冊順序。終止事件僅配對送至實際看過 Pressed 且仍註冊的完整事件 listener，不重新依目前優先權爭奪。終止 callback 的回傳值不攔截其他已配對 observer 的清理。解除註冊會先移除 listener，再向它尚未結束的按下發 `Cancelled`；新的 listener 不會繼承舊按下。

原 `RegisterInputTagListener`／`UnregisterInputTagListener` 保留；舊 Combo 仍只收到 Pressed 的 Tag。原 `RouteInputTag` 是一次性 pulse：內部送 Pressed，返回前以 Cancelled 關閉這次暫存事件；原 Tag-only callback 不收到 Cancelled。需要維持按住狀態時必須改用完整事件介面。

## 自訂來源與 UI capture

`ASC.RouteInputEvent(Event)` 只派送 listener，**不啟動 fallback 技能**。呼叫端對每個新按下產生獨立 PressID，並於放開、失焦、暫停、來源移除或停止時派送相同身份的 Released／Cancelled。亦可用 `CancelInputEvents(SourceID)` 結束該來源全部按下，其他來源不受影響；`CancelAllInputEvents()` 用於整個 ASC 的本機輸入失效。

重複送同一筆仍有效的 Pressed 不會重複通知；來源／Tag 不符的終止事件及過期終止事件都不會關閉其他輸入。取消期間同一來源不能在 callback 中重新開啟按下。SourceID／PressID 不可跨實際操作重複使用。

UIFramework 的 `AcquireTaggedInputCapture` 新增 `FOnCapturedInputEvent` overload，使用同一個 `FTaggedInputEvent`；capture handle 即 SourceID，每個實體鍵各有 PressID。原 `FOnCapturedInputTag` overload 保留，只轉送 fresh Pressed。

UI modal 覆蓋、World pause、焦點移離、capture release 會取消尚未結束的按下；仍按住的鍵必須放開後再按。聚焦狀態由本機 Slate processor 每幀檢查，不需等待下一個按鍵才發現失焦。UIFramework 不依賴 Narrative，也不決定 QTE 成功或失敗。

QTE 使用完整 listener 與 capture overload，仍驗證本次有效 capture 的來源。直接從 Gameplay 或任意 `RouteInputEvent` 不能繞過這個 gate。現有單按 QTE 僅由有效 Pressed 判定；Released／Cancelled 不會覆寫已排定的 Success 或當成 WrongInput。

## 本階段範圍

共用事件資料、路由、配對與生命週期清理，以及下方 Press／Mash／Hold 判定皆已提供。QTE 有作者欄位與獨立完成度；Controller 共用 InputProfile／採集器的重構仍延後，現有 Gameplay／Narrative 綁定設定維持。

## 共用 Press／Mash／Hold 判定

包含 `Input/TaggedInputChallenge.h`，每個消費者各自持有 `FTaggedInputChallenge`。`Configure(Settings, InputTag, Diagnostic)` 驗證並清空狀態；將已授權、同來源配對的事件交給 `HandleEvent`，以 `Advance(ActiveSeconds)` 提供有效時間增量，`Suspend()` 清除按住狀態，`GetProgress()` 取得 BP 可讀的進度結構。技能／AbilityTask 可註冊現有 ASC 完整事件 listener 後使用相同工具；不共用其他消費者的完成度、Buffer 或輸入歷史。此功能不自動建立 GA Task 或修改技能綁定。

- Press：預設，第一次有效按下完成。
- Mash：使用下方0～1集氣設定；重複PressID與重疊按鍵不多計，所有同Tag按鍵結束後才接受下一次邏輯按下。
- Hold：RequiredHoldTime 預設 1 秒；按住時累積呼叫端提供的有效秒數。HoldReleasePolicy=Reset 預設在放開／取消／Suspend 歸零，Retain 保留已累積進度。多鍵重疊不乘算時間，最後一鍵結束才套用政策。

錯 Tag、無效 ID、錯來源 terminal、非有限或負時間增量皆不改變進度；完成結果鎖定直到重新 Configure。工具不選擇時鐘、不管理期限、不認證來源、不持有 UObject／Ticker。呼叫端須於生命週期終止清理 listener，保證事件身分配對，並自行決定逾時、暫停與完成前後順序；QTE request 以其 World／LS 時計實作這些政策。

## Mash集氣與對抗

`Settings.Mash`為FTaggedInputMashSettings：InitialProgress預設0、GainPerPress預設0.2、bEnableOpposition預設false、DecayInterval預設0.2秒、DecayAmount預設0.05、bSucceedOnThreshold預設true、SuccessThreshold預設1、bFailOnZero預設false。InitialProgress／DecayAmount限制[0,1]，GainPerPress／SuccessThreshold為(0,1]，啟用對抗時Interval必須有限且>0；FailOnZero要求InitialProgress>0。

進度限制[0,1]。呼叫端先把事件之前的有效時間交給Advance，再送HandleEvent，讓已到期的扣值先於本次按下。初始目標在第一次有效Advance(0)或有效按下才評估，Configure本身不開始窗口。bSucceedOnThreshold=true達標就鎖Success；false維持Pending，可從滿格扣回，截止時呼叫Finish，以最終值決定Success／Incomplete。歸零失敗為Depleted，結果鎖定，之後輸入不能救回已耗盡的請求。

Advance使用封閉計算補算跨過的扣值次數，不逐一迴圈；Suspend保留Mash進度與剩餘扣值間隔。暫停期間呼叫端不提供時間，恢復不追扣暫停時間。舊bool HandleEvent／Advance與IsComplete仍表示成功；呼叫端須另外讀GetResult／IsResolved處理Depleted，不能只看bool。Finish由呼叫端在期限實際到達時呼叫，工具不自行建立期限或Ticker。

GetProgress新增SuccessThreshold、bOppositionEnabled、bSucceedOnThreshold與Result，Progress為實際集氣值，不因較低成功門檻而強制顯示1。PressCount保留實際有效敲擊數；RequiredPressCount只作無扣值下由初值到門檻的最少敲擊估算，相容舊顯示用途，正式UI應讀Progress及SuccessThreshold。

舊Settings.RequiredPressCount只保留為隱藏序列化欄位。以自訂版本區分舊持久化資料，載入時轉GainPerPress=1/原次數、初始0、門檻1、立即成功、對抗關閉；原無效次數不靜默修好。新存檔／資產註記版本，UndoRedo／Compiler duplication不重轉；不需要批次重存生產資產。新C++／BP作者設定使用Mash欄位，不再寫舊次數。
