// Copyright Ironic Studio. All Rights Reserved.

#include "NarrativeSystemComponent.h"
#include "Nodes/NarrativeMoveSpeakerNodeInfo.h"
#include "Narrative/Dialogue.h"
#include "NarrativeRuntimeGraph.h"
#include "AIController.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "Navigation/PathFollowingComponent.h"
#include "UObject/StrongObjectPtr.h"

struct FNarrativeSpeakerMove
{
	TWeakObjectPtr<APawn> Pawn;
	TWeakObjectPtr<UPathFollowingComponent> Path;
	FAIRequestID Id;
	FDelegateHandle FinishedHandle;
	FTimerHandle Timer;
	double Deadline = 0;
	TOptional<bool> bArrived;
};

bool FDialogueSpeakerMoveSettings::Validate(FString& Diagnostic) const
{
	if (!SpeakerGuid.IsValid() || PointName.IsNone())
	{
		Diagnostic = TEXT("Move Speaker requires a speaker and a point name.");
		return false;
	}
	if (!FMath::IsFinite(AcceptanceRadius) || AcceptanceRadius < 1.f || !FMath::IsFinite(Timeout) || Timeout < 0.1f)
	{
		Diagnostic = TEXT("Move Speaker requires an acceptance radius of at least 1 cm and a timeout of at least 0.1 s.");
		return false;
	}
	return true;
}

void UNarrativeSystemComponent::StartSpeakerMove(const UNarrativeMoveSpeakerNodeInfo& Info)
{
	State = ENarrativePlaybackState::MovingSpeaker;
	const FDialogueSpeakerMoveSettings& Settings = Info.Movement;
	FString Diagnostic;
	if (!Settings.Validate(Diagnostic))
	{
		ResolveSpeakerMove(false, Diagnostic);
		return;
	}

	FTransform Point;
	if (!TryGetDialoguePointTransform(Settings.PointName, Point) || Point.ContainsNaN())
	{
		ResolveSpeakerMove(false, FString::Printf(TEXT("Move Speaker could not resolve point '%s'."), *Settings.PointName.ToString()));
		return;
	}

	auto* Pawn = Cast<APawn>(GetSpeakerActor(Settings.SpeakerGuid));
	auto* Controller = Pawn ? Cast<AAIController>(Pawn->GetController()) : nullptr;
	auto* World = GetWorld();
	TStrongObjectPtr<UPathFollowingComponent> Path(Controller ? Controller->GetPathFollowingComponent() : nullptr);
	if (!World || !IsValid(Controller) || Controller->GetPawn() != Pawn || !Path.IsValid())
	{
		ResolveSpeakerMove(false, TEXT("Move Speaker requires a bound pawn with an AI Controller and path following."));
		return;
	}

	const uint64 Expected = Generation;
	TStrongObjectPtr<UNarrativeSystemComponent> Self(this);
	TStrongObjectPtr<AAIController> ControllerAlive(Controller);
	TWeakObjectPtr<APawn> MovingPawn(Pawn);
	FAIMoveRequest Move(Point.GetLocation());
	Move.SetAcceptanceRadius(Settings.AcceptanceRadius).SetReachTestIncludesAgentRadius(false);
	Move.SetUsePathfinding(true).SetProjectGoalLocation(true).SetAllowPartialPath(false);
	const FPathFollowingRequestResult Result = Controller->MoveTo(Move);
	if (Generation != Expected || State != ENarrativePlaybackState::MovingSpeaker)
	{
		if (Result.Code == EPathFollowingRequestResult::RequestSuccessful && Path.IsValid() &&
			Path->GetCurrentRequestId() == Result.MoveId)
		{
			Path->AbortMove(*this, FPathFollowingResultFlags::OwnerFinished, Result.MoveId);
		}
		return;
	}
	if (Result.Code == EPathFollowingRequestResult::AlreadyAtGoal)
	{
		ResolveSpeakerMove(true);
		return;
	}
	if (Result.Code != EPathFollowingRequestResult::RequestSuccessful || !Result.MoveId.IsValid() || !Path.IsValid())
	{
		ResolveSpeakerMove(false, TEXT("Move Speaker could not start a complete navigation path to the point."));
		return;
	}

	ActiveSpeakerMove = MakeShared<FNarrativeSpeakerMove>();
	FNarrativeSpeakerMove& Active = *ActiveSpeakerMove;
	Active.Pawn = MovingPawn;
	Active.Path = Path.Get();
	Active.Id = Result.MoveId;
	Active.Deadline = World->GetTimeSeconds() + Settings.Timeout;
	Active.FinishedHandle = Path->OnRequestFinished.AddWeakLambda(this, [this, Expected](FAIRequestID Id, const FPathFollowingResult& End)
	{
		if (Generation == Expected && ActiveSpeakerMove && ActiveSpeakerMove->Id == Id)
		{
			// The navigation delegate can run while path following is still dispatching callbacks.
			const UPathFollowingComponent* FinishedPath = ActiveSpeakerMove->Path.Get();
			ActiveSpeakerMove->bArrived = End.IsSuccess() && FinishedPath && FinishedPath->DidMoveReachGoal();
		}
	});
	World->GetTimerManager().SetTimer(Active.Timer, this, &UNarrativeSystemComponent::PollSpeakerMove, 0.05f, true);
}

void UNarrativeSystemComponent::PollSpeakerMove()
{
	if (!ActiveSpeakerMove || State != ENarrativePlaybackState::MovingSpeaker) { return; }
	const FNarrativeSpeakerMove& Move = *ActiveSpeakerMove;
	const APawn* Pawn = Move.Pawn.Get();
	const UPathFollowingComponent* Path = Move.Path.Get();
	if (!IsValid(Pawn) || Pawn->IsActorBeingDestroyed() || !IsValid(Path) || !Pawn->GetController() || Path->GetOwner() != Pawn->GetController())
	{
		ResolveSpeakerMove(false, TEXT("Move Speaker lost the speaker or its AI Controller."));
	}
	else if (Move.bArrived.IsSet())
	{
		ResolveSpeakerMove(Move.bArrived.GetValue(), TEXT("Move Speaker was interrupted or could not reach the point."));
	}
	else if (Path->GetCurrentRequestId() != Move.Id || Path->GetStatus() == EPathFollowingStatus::Idle)
	{
		ResolveSpeakerMove(false, TEXT("Move Speaker no longer owns the active navigation request."));
	}
	else if (GetWorld()->GetTimeSeconds() >= Move.Deadline)
	{
		ResolveSpeakerMove(false, TEXT("Move Speaker timed out before reaching the point."));
	}
}

void UNarrativeSystemComponent::ReleaseSpeakerMove()
{
	const TSharedPtr<FNarrativeSpeakerMove> Move = MoveTemp(ActiveSpeakerMove);
	if (!Move) { return; }
	if (UWorld* World = GetWorld()) { World->GetTimerManager().ClearTimer(Move->Timer); }
	TStrongObjectPtr<UPathFollowingComponent> Path(Move->Path.Get());
	if (Path.IsValid())
	{
		Path->OnRequestFinished.Remove(Move->FinishedHandle);
		if (Path->GetCurrentRequestId() == Move->Id && Path->GetStatus() != EPathFollowingStatus::Idle)
		{
			Path->AbortMove(*this, FPathFollowingResultFlags::OwnerFinished, Move->Id);
		}
	}
}

void UNarrativeSystemComponent::ResolveSpeakerMove(bool bArrived, const FString& Diagnostic)
{
	FScopedDialogueOperation Operation(*this);
	if (State != ENarrativePlaybackState::MovingSpeaker || bFinishing || bEndingPlay) { return; }
	TStrongObjectPtr<UNarrativeSystemComponent> Self(this);
	TStrongObjectPtr<UNarrativeRuntimeGraph> Graph(ActiveGraph);
	TStrongObjectPtr<UDialogue> Dialogue(ActiveDialogue);
	const uint64 Expected = Generation;
	const bool bWasPumping = bPumping;
	{
		TGuardValue<bool> Guard(bPumping, true);
		ReleaseSpeakerMove();
		if (Generation != Expected) { return; }
		if (!bArrived)
		{
			if (!CurrentNode->OutputPins[1]->Connection)
			{
				Finish(ENarrativeEndReason::Failed, Diagnostic);
				return;
			}
			LastDiagnostic = Diagnostic;
		}
		FollowOutput(bArrived ? 0 : 1);
	}
	if (!bWasPumping) { Pump(); }
}
