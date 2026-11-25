# 自動 DialogueWidget：Focused 第一版組裝

NarrativeComponent 已負責類別解析、建立、介面更新、重用／替換與移除。Controller 的 Dialogue 事件只作觀察，不需建立或轉送 UI。以下頁面外觀與操作仍由 Widget Blueprint 實作；本輪未修改使用者 Widget 資產。

## 最小設定

1. WBP_DialogueFocused 以 NavigationWidget 為父類，符合 Focused WidgetBase 限制；Class Settings 加入 DialogueWidgetInterface。
2. NarrativeComponent.DefaultDialogueWidgetClass 指定這個頁面，特殊外觀放 DialogueWidgetClassOverrides（精確 Tag）。
3. 同一 RPGPlayerController 具有 UIControlComponent，設好 RootLayoutClass、UI Mapping Context 與 Confirm／Cancel／Navigate Actions。
4. 測試 Dialogue 使用 Focused／Manual，Allow Replay 暫開，便於反覆測試。
5. Widget 不手動 Push／Remove／SetInputMode；舊 Controller BP 的這些接線與介面轉送應移除。沒有設定 UI 類別不會阻止播放，可查 DialogueWidgetDiagnostic。

## 頁面與內容

Focused 採全螢幕 NavigationWidget 頁面，經 UIFramework 的 DialogueWidgetLayer（預設 Modal）管理；實際對話區放在下方。Overlay → SafeZone → 底部 SizeBox／Border → VerticalBox，內含 SpeakerName、DialogueText（自動換行）、OptionsBox（初始隱藏）與繼續提示。先全文，再加入頭像、逐字與進出場視覺。

選項列 WBP_DialogueOption 繼承 InteractiveWidget，是頁面內的小元件，不另 Push。保存 OptionGuid，使用 OnWidgetClicked／OnClicked 統一滑鼠與導航入口。文字取自 Option.Line.DialogueText，可選與選過外觀分別依 bSelectable／bPreviouslySelected。

## Widget 只需實作介面

| 入口 | Widget 內容 |
|---|---|
| InitializeDialogueWidget(Component) | 保存 Component 引用。每個新實例第一次呈現前呼叫一次。 |
| PresentDialogueLine(Name, Line, Tag) | 設定名字與 Line.DialogueText，收起舊選項。 |
| PresentDialogueOptions(Options, Tag) | 重建整組選項；空陣列清空。建立完後 RebuildNavigation，聚焦第一個可選項。 |
| ClearDialogueLine | 停止本句逐字／語音、清姓名與台詞，保留選項。 |
| EndDialoguePresentation(Reason, Diagnostic) | 停止全部呈現工作，清理內容；Component 隨後移除頁面。 |

Native 在更新 UI 後才發原 Component 呈現事件。介面回呼是更新／清理階段，不在當次回呼內同步推進或換 Mode；StopDialogue 可取消且會清理已建立／建立中的 UI。

## 操作

Widget 覆寫 Confirm：逐字中先全文快顯；有選項呼叫父 NavigationWidget.Confirm；WaitingForAdvance 時 Component.AdvanceDialogue，其餘不推進。選項列呼叫 Component.SelectOption(OptionGuid)，不要以顯示索引推導出口；動態列完成後將 OptionsBox 設為 VerticalList 導航區域並 RebuildNavigation。

第一版 CanCancel=false；要支援取消時覆寫 Cancel→Component.StopDialogue。不要只 RequestClose，避免只關頁面而讓對話繼續等待。所有輸入方式均沿既有 UIControlComponent，不另綁 Gameplay Input。

## 切換與非同步

相同 Class／容器重用；Tag 或 Focused／FreeMovement 的容器改變會結束舊實例並建立新實例。目前內容會自動還原，不重新執行 Graph，也不重發台詞／選項觀察事件。還原時 IsRefreshingDialogueWidget=true，Widget 應避免重播語音及進場效果。舊 UI 的 async token 失效；若新 UI 要等待逐字／語音，使用新的 GetLinePresentationToken 宣告 BeginLinePresentation。原閱讀時間保留。

FreeMovement 使用一般 UserWidget、同一介面，Native AddToPlayerScreen 的被動疊層（預設 Z=-1），不佔 Modal、不可取焦點或攔截滑鼠；Options 會暫時切 Focused，選完自動回到被動 UI。HUDLayer 的單一 GameplayHUD 不受影響。

字幕 Section／Show Dialogue Subtitle 同樣走自動介面；可查 IsSequenceSubtitleShowing，Sequence 字幕不等待 Advance 或 presenter 完成。進入 QTE／Show UI／Sequence 時移除舊對話頁面，讓特殊 UI 的任何層級都可接手，不留下空白 Modal 頁面；之後台詞或字幕出現時再建立。連續台詞／選項仍重用同類頁面。

## 測試

先「兩句台詞 → 兩個選項 → 分支一句」，檢查無需 Controller 建頁、同類頁面重用、選項導航、結束／取消恢復控制；再測 Tag 換頁、Mode、Sequence 字幕、Show UI 覆蓋與回到對話。

此版 EndDialoguePresentation 為立即清理／移除，不等待退場動畫。Widget 仍需實作實際 SetText／生成選項／逐字／語音與 Confirm 等視覺和操作；介面不自帶美術對話框。正式生命週期通知與完成紀錄使用 Component／DialogueSubsystem 的 OnDialogueEnded。
