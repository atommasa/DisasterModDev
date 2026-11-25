// Copyright Ironic Studio. All Rights Reserved.

#include "RPGReleaseSealUI.h"

#include "RPGReleaseSealWorkflow.h"
#include "Assets/RPGReleaseManifest.h"
#include "Misc/MessageDialog.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
	class SRPGReleaseSealPanel final : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SRPGReleaseSealPanel) {}
		SLATE_END_ARGS()

		void Construct(const FArguments& Args)
		{
			SAssignNew(Release, SEditableTextBox).HintText(FText::FromString(TEXT("ReleaseId, e.g. release_001")));
			SAssignNew(Version, SEditableTextBox).HintText(FText::FromString(TEXT("Optional numeric SaveDataVersion")));
			SAssignNew(Result, STextBlock).AutoWrapText(true);
			const TSharedRef<SVerticalBox> Body = SNew(SVerticalBox);
			Body->AddSlot().AutoHeight().Padding(4)[SNew(STextBlock).AutoWrapText(true).Text(FText::FromString(
				TEXT("Seal saves an immutable identity manifest and updates the release head. All content must be saved and valid. "
					"Successful Seal clears Editor Undo history. Use Preview first; Seal repeats validation.")))];
			Body->AddSlot().AutoHeight().Padding(4)[SNew(STextBlock).AutoWrapText(true)
				.Text_Lambda([this]() { return HistoryText; })];
			Body->AddSlot().AutoHeight().Padding(4)[SNew(STextBlock).AutoWrapText(true)
				.Text_Lambda([this]() { return Workflow.DescribePending(); })];
			Body->AddSlot().AutoHeight().Padding(4)[Release.ToSharedRef()];
			Body->AddSlot().AutoHeight().Padding(4)[Version.ToSharedRef()];
			for (const auto& Entry : TArray<TPair<FString, ERPGReleaseSealAction>>{
				{TEXT("Preview"), ERPGReleaseSealAction::Preview}, {TEXT("Seal"), ERPGReleaseSealAction::Seal},
				{TEXT("Resume"), ERPGReleaseSealAction::Resume}, {TEXT("Abort Prepared"), ERPGReleaseSealAction::Abort}})
			{
				Body->AddSlot().AutoHeight().Padding(4)[SNew(SButton).Text(FText::FromString(Entry.Key))
					.Visibility_Lambda([this, Action = Entry.Value]()
					{
						return Action == ERPGReleaseSealAction::Preview || Action == ERPGReleaseSealAction::Seal || bHasPrepared
							? EVisibility::Visible : EVisibility::Collapsed;
					})
					.OnClicked_Lambda([this, Action = Entry.Value]()
					{
						if (Action != ERPGReleaseSealAction::Preview)
						{
							const FString Warning = Action == ERPGReleaseSealAction::Abort
								? TEXT("Remove this prepared manifest? Committed history is preserved.")
								: TEXT("Commit this release and clear Editor Undo history?");
							if (FMessageDialog::Open(EAppMsgType::YesNo, EAppReturnType::No,
								FText::FromString(Warning)) != EAppReturnType::Yes)
							{
								return FReply::Handled();
							}
						}
						const auto Operation = Workflow.Execute(Action, Release->GetText().ToString(), Version->GetText().ToString());
						Result->SetText(Operation.Message);
						RefreshHistory();
						return FReply::Handled();
					})];
			}
			Body->AddSlot().AutoHeight().Padding(4)[SNew(SButton).Text(FText::FromString(TEXT("Refresh Release Status")))
				.OnClicked_Lambda([this]() { RefreshHistory(); return FReply::Handled(); })];
			Body->AddSlot().AutoHeight().Padding(4)[Result.ToSharedRef()];
			ChildSlot[Body];
			RefreshHistory();
		}

	private:
		void RefreshHistory()
		{
			FRPGReleaseHistory History;
			FText Error;
			bHasPrepared = false;
			if (!FRPGReleaseSealService::ReadHistory(History, Error))
			{
				HistoryText = Error;
				return;
			}
			const FString Head = GetDefault<URPGReleaseSettings>()->GetHeadManifest();
			const auto* Current = History.Entries.FindByPredicate([&Head](const auto& Entry) { return Entry.Path.ToString() == Head; });
			HistoryText = FText::FromString(Current
				? FString::Printf(TEXT("Release head: %s | SaveDataVersion: %u"), *Current->Snapshot.ReleaseId, Current->Snapshot.SaveDataVersion)
				: TEXT("No committed Release. Development renames do not require Seal."));
			bHasPrepared = History.Entries.IsValidIndex(History.PreparedIndex);
			if (bHasPrepared)
			{
				const auto& Prepared = History.Entries[History.PreparedIndex].Snapshot;
				HistoryText = FText::Format(FText::FromString(TEXT("{0}\nPrepared Release: {1}")), HistoryText,
					FText::FromString(Prepared.ReleaseId));
				Release->SetText(FText::FromString(Prepared.ReleaseId));
				Version->SetText(FText::FromString(FString::FromInt(Prepared.SaveDataVersion)));
			}
		}

	private:
		FRPGReleaseSealWorkflow Workflow;
		TSharedPtr<SEditableTextBox> Release;
		TSharedPtr<SEditableTextBox> Version;
		TSharedPtr<STextBlock> Result;
		FText HistoryText;
		bool bHasPrepared = false;
	};
}

TSharedRef<SWidget> FRPGReleaseSealUI::CreateContent()
{
	return SNew(SRPGReleaseSealPanel);
}
