// Copyright Ironic Studio. All Rights Reserved.
#include "Objectives/QuestObjectiveDefeatEnemyGroup.h"
#include "Characters/EnemyGroup.h"

FText UQuestObjectiveDefeatEnemyGroup::GetDisplayLabel() const
{
	if (!DisplayName.IsEmpty()) { return DisplayName; }
	const AEnemyGroup* Group = EnemyGroupReference.Get();
	const FText GroupName = FText::FromString(Group ? Group->GetActorNameOrLabel() : EnemyGroupReference.ToSoftObjectPath().GetSubPathString());
	return Completion == EEnemyGroupDefeatRequirement::AllMembers
		? FText::Format(NSLOCTEXT("Quest", "DefeatAllGroupLabel", "Defeat all: {0}"), GroupName)
		: FText::Format(NSLOCTEXT("Quest", "DefeatCountGroupLabel", "Defeat {0}: {1}"), FText::AsNumber(RequiredCount), GroupName);
}

bool UQuestObjectiveDefeatEnemyGroup::ValidateDefinition(FString& Diagnostic) const
{
	Diagnostic.Reset();
	if (BindingMode != EQuestEnemyGroupBindingMode::DirectReference)
	{ Diagnostic = TEXT("Defeat Enemy Group has an unsupported binding mode."); return false; }
	if (EnemyGroupReference.IsNull()) { Diagnostic = TEXT("Defeat Enemy Group requires an Enemy Group Reference."); return false; }
	if ((SavedEncounter.ZoneId.IsValid() || !SavedEncounter.EncounterId.IsNone()) && !SavedEncounter.IsValid())
	{ Diagnostic = TEXT("The optional Saved Encounter needs both a Zone Id and an Encounter Id."); return false; }
	if (Completion != EEnemyGroupDefeatRequirement::AllMembers && Completion != EEnemyGroupDefeatRequirement::RequiredCount)
	{ Diagnostic = TEXT("Defeat Enemy Group has an invalid completion mode."); return false; }
	if (Completion == EEnemyGroupDefeatRequirement::RequiredCount && RequiredCount <= 0)
	{ Diagnostic = TEXT("Defeat Enemy Group requires a positive count."); return false; }
	return true;
}

void UQuestObjectiveDefeatEnemyGroup::OnActivated_Implementation()
{
	LastDiagnostic.Reset();
	bPreviouslyCleared = false;
	if (!ValidateDefinition(LastDiagnostic)) { FailObjective(); return; }
	UWorld* World = GetWorld();
	AEnemyGroup* Group = AEnemyGroup::ResolveReference(EnemyGroupReference, World);
	if (!Group)
	{
		const auto* Provider = SavedEncounter.IsValid() ? IEnemyEncounterProvider::Find(World) : nullptr;
		if (Provider && Provider->IsEnemyEncounterCleared(*World, SavedEncounter)) { bPreviouslyCleared = true; return; }
		LastDiagnostic = TEXT("Enemy Group Reference must point to a loaded Enemy Group in the quest world.");
		FailObjective();
		return;
	}
	if (SavedEncounter.IsValid() && !(SavedEncounter == Group->GetEncounterKey()))
	{
		LastDiagnostic = TEXT("The Saved Encounter key must match the bound Enemy Group.");
		FailObjective();
		return;
	}
	ActiveGroup = Group;
	Group->OnGroupChanged.AddUniqueDynamic(this, &UQuestObjectiveDefeatEnemyGroup::HandleGroupChanged);
}

EQuestObjectiveEvaluation UQuestObjectiveDefeatEnemyGroup::EvaluateObjective_Implementation()
{
	if (bPreviouslyCleared) { ReportProgress(1.f); return EQuestObjectiveEvaluation::Succeeded; }
	AEnemyGroup* Group = ActiveGroup.Get();
	if (!Group) { LastDiagnostic = TEXT("The bound Enemy Group is unavailable."); return EQuestObjectiveEvaluation::Failed; }
	const FEnemyGroupProgress Facts = Group->GetGroupProgress();
	if (Facts.bUnavailable) { LastDiagnostic = TEXT("The bound Enemy Group ended play."); return EQuestObjectiveEvaluation::Failed; }
	if (Facts.bCleared) { ReportProgress(1.f); return EQuestObjectiveEvaluation::Succeeded; }
	if (Completion == EEnemyGroupDefeatRequirement::RequiredCount && Facts.DefeatedCount >= RequiredCount)
	{ return EQuestObjectiveEvaluation::Succeeded; }
	if (Facts.bHasMissingMembers)
	{ LastDiagnostic = TEXT("An expected enemy disappeared or its spawn reservation failed without a recorded defeat."); return EQuestObjectiveEvaluation::Failed; }
	if (Facts.bRegistrationComplete && Facts.PlannedCount == 0)
	{ LastDiagnostic = TEXT("Enemy Group registration completed with no members."); return EQuestObjectiveEvaluation::Failed; }
	if (Completion == EEnemyGroupDefeatRequirement::AllMembers)
	{
		ReportProgress(Facts.PlannedCount > 0 ? static_cast<float>(Facts.DefeatedCount) / Facts.PlannedCount : 0.f);
		return Facts.bRegistrationComplete && Facts.PlannedCount > 0 && Facts.DefeatedCount == Facts.PlannedCount
			? EQuestObjectiveEvaluation::Succeeded : EQuestObjectiveEvaluation::Pending;
	}
	ReportProgress(static_cast<float>(Facts.DefeatedCount) / RequiredCount);
	if (Facts.bRegistrationComplete && Facts.PlannedCount < RequiredCount)
	{ LastDiagnostic = TEXT("The sealed Enemy Group has fewer planned enemies than the required count."); return EQuestObjectiveEvaluation::Failed; }
	return EQuestObjectiveEvaluation::Pending;
}

void UQuestObjectiveDefeatEnemyGroup::OnDeactivated_Implementation(EQuestObjectiveState)
{
	if (auto* Group = ActiveGroup.Get()) { Group->OnGroupChanged.RemoveDynamic(this, &UQuestObjectiveDefeatEnemyGroup::HandleGroupChanged); }
	ActiveGroup.Reset();
	bPreviouslyCleared = false;
}

void UQuestObjectiveDefeatEnemyGroup::HandleGroupChanged(AEnemyGroup*) { RefreshObjective(); }
