// Copyright Ironic Studio. All Rights Reserved.
#include "QuestAcceptRequest.h"
#include "QuestSubsystem.h"

bool UQuestAcceptRequest::Cancel()
{
	auto* Service = GetTypedOuter<UQuestSubsystem>();
	return Service && Service->CancelQuestAcceptance(this);
}
