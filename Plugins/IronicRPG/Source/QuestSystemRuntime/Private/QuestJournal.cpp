// Copyright Ironic Studio. All Rights Reserved.

#include "QuestSubsystem.h"
#include "QuestInstance.h"

#define LOCTEXT_NAMESPACE "QuestJournal"

namespace QuestJournal
{
	FText StatusText(EQuestStatus Status)
	{
		switch (Status)
		{
		case EQuestStatus::Active: return LOCTEXT("InProgress", "In progress");
		case EQuestStatus::Succeeded: return LOCTEXT("Completed", "Completed");
		case EQuestStatus::Failed: return LOCTEXT("Failed", "Failed");
		case EQuestStatus::Cancelled: return LOCTEXT("Cancelled", "Cancelled");
		default: return FText::GetEmpty();
		}
	}

	FText ObjectiveStatus(const FQuestObjectiveView& View)
	{
		switch (View.State)
		{
		case EQuestObjectiveState::Active:
			return FText::Format(LOCTEXT("ObjectiveInProgress", "In progress ({0})"), FText::AsPercent(View.Progress));
		case EQuestObjectiveState::Succeeded: return LOCTEXT("ObjectiveCompleted", "Completed");
		case EQuestObjectiveState::Failed: return LOCTEXT("ObjectiveFailed", "Failed");
		case EQuestObjectiveState::Cancelled: return LOCTEXT("ObjectiveCancelled", "Cancelled");
		default: return LOCTEXT("ObjectivePending", "Pending");
		}
	}

	FText ObjectiveText(const TArray<FQuestObjectiveView>& Views)
	{
		TArray<FText> Lines;
		Lines.Reserve(Views.Num());
		for (const FQuestObjectiveView& View : Views)
		{
			const FText Title = View.DisplayName.IsEmpty() ? LOCTEXT("Objective", "Objective") : View.DisplayName;
			FText Status = ObjectiveStatus(View);
			if (View.Requirement == EQuestObjectiveRequirement::Optional)
			{
				Status = FText::Format(LOCTEXT("OptionalStatus", "{0} · Optional"), Status);
			}
			const FText Summary = FText::Format(LOCTEXT("ObjectiveSummary", "{0} · {1}"), Title, Status);
			Lines.Add(View.Description.IsEmpty() || View.Description.EqualTo(Title) ? Summary :
				FText::Format(LOCTEXT("ObjectiveWithDescription", "{0}\n{1}"), Summary, View.Description));
		}
		return FText::Join(LOCTEXT("ObjectiveSeparator", "\n\n"), Lines);
	}
}

TArray<FQuestJournalEntry> UQuestSubsystem::ReadQuestJournal() const
{
	TArray<FQuestJournalEntry> Entries;
	TSet<FRPGId> Listed;
	auto AddEntry = [&Entries, &Listed](FRPGId Id, FGameplayTag Category, const FText& Title, const FText& Description,
		EQuestStatus Status, const FText& Stage, const TArray<FQuestObjectiveView>& Objectives)
	{
		if (Listed.Contains(Id)) { return; }
		Listed.Add(Id);

		FQuestJournalEntry& Entry = Entries.AddDefaulted_GetRef();
		Entry.QuestId = Id;
		Entry.Category = Category.IsValid() ? Category : FGameplayTag(RPGQuestCategory::Other);
		Entry.Title = Title.IsEmpty() ? FText::FromName(Id.Id) : Title;
		Entry.Description = Description;
		Entry.Stage = Stage;
		Entry.Status = QuestJournal::StatusText(Status);
		Entry.Objectives = QuestJournal::ObjectiveText(Objectives);
		Entry.bCompleted = Status == EQuestStatus::Succeeded;
	};

	for (const UQuestInstance* Quest : ActiveInstances)
	{
		if (Quest->Status == EQuestStatus::Active)
		{
			AddEntry(Quest->QuestId, Quest->Category, Quest->DisplayName, Quest->Description,
				Quest->Status, Quest->CurrentGroupName, Quest->ObjectiveViews);
		}
	}
	for (int32 Index = History.Num() - 1; Index >= 0; --Index)
	{
		const FQuestHistoryEntry& Record = History[Index];
		AddEntry(Record.QuestId, Record.Category.Tag, Record.DisplayName, Record.Description, Record.Status, FText::GetEmpty(), Record.Objectives);
	}
	return Entries;
}

#undef LOCTEXT_NAMESPACE
