// Copyright Ironic Studio. All Rights Reserved.
#include "QuestNodeInfo.h"

#if WITH_EDITOR
void UQuestObjectiveGroupNodeInfo::NormalizeObjectives(bool bRegenerateIds)
{
	TSet<FGuid> Ids;
	TSet<UQuestObjective*> Objects;
	for (auto& Objective : Objectives)
	{
		if (!Objective) { continue; }
		if (Objective->GetOuter() != this || Objects.Contains(Objective))
		{
			Objective = DuplicateObject<UQuestObjective>(Objective, this,
				MakeUniqueObjectName(this, Objective->GetClass(), Objective->GetFName()));
		}
		Objective->SetFlags(RF_Transactional);
		if (bRegenerateIds || !Objective->ObjectiveId.IsValid() || Ids.Contains(Objective->ObjectiveId))
		{ Objective->Modify(); Objective->ObjectiveId = FGuid::NewGuid(); }
		Objects.Add(Objective);
		Ids.Add(Objective->ObjectiveId);
	}
}

void UQuestObjectiveGroupNodeInfo::PostEditChangeChainProperty(FPropertyChangedChainEvent& Event)
{
	NormalizeObjectives();
	Super::PostEditChangeChainProperty(Event);
}
#endif
