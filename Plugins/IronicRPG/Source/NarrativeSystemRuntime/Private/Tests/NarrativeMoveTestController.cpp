// Copyright Ironic Studio. All Rights Reserved.

#include "Tests/NarrativeRuntimeTestTypes.h"
#include "GameFramework/Pawn.h"
#include "Navigation/PathFollowingComponent.h"
#include "NavigationData.h"

FPathFollowingRequestResult ANarrativeMoveTestController::MoveTo(const FAIMoveRequest& MoveRequest, FNavPathSharedPtr* OutPath)
{
	FPathFollowingRequestResult Result;
	const TArray<FVector> Points = { GetPawn()->GetNavAgentLocation(), MoveRequest.GetGoalLocation() };
	const FNavPathSharedPtr Path = MakeShared<FNavigationPath, ESPMode::ThreadSafe>(Points);
	Result.MoveId = GetPathFollowingComponent()->RequestMove(MoveRequest, Path);
	Result.Code = Result.MoveId.IsValid() ? EPathFollowingRequestResult::RequestSuccessful : EPathFollowingRequestResult::Failed;
	if (OutPath) { *OutPath = Path; }
	return Result;
}
