// Copyright Ironic Studio. All Rights Reserved.
#include "Targeting/CombatTargetingLibrary.h"
#include "Targeting/CombatTargetingProfile.h"

#include "AbilitySystemBlueprintLibrary.h"
#include "AbilitySystemComponent.h"
#include "Characters/CombatActorValidation.h"
#include "Components/CapsuleComponent.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "Misc/RPGTeamAgentInterface.h"
#include "DrawDebugHelpers.h"

bool UCombatTargetingProfile::IsConfigurationValid() const
{
	return FMath::IsFinite(AcquisitionRange) && AcquisitionRange > 0.0f
		&& FMath::IsFinite(HalfAngle) && HalfAngle >= 0.0f && HalfAngle <= 180.0f
		&& FMath::IsFinite(MaxHeightDifference) && MaxHeightDifference >= 0.0f
		&& FMath::IsFinite(DistanceWeight) && DistanceWeight >= 0.0f
		&& FMath::IsFinite(DirectionWeight) && DirectionWeight >= 0.0f
		&& FMath::IsFinite(DistanceWeight + DirectionWeight) && DistanceWeight + DirectionWeight > 0.0f
		&& FMath::IsFinite(SwitchScoreMargin) && SwitchScoreMargin >= 0.0f && SwitchScoreMargin <= 1.0f
		&& MaxResults > 0 && Relation <= ECombatTargetRelation::Any
		&& LineOfSightChannel >= ECC_WorldStatic && LineOfSightChannel < ECC_MAX;
}

namespace CombatTargetQuery
{
	bool HasLineOfSight(UWorld* World, AActor* Source, const FVector& Origin, const FVector& Destination,
		ECollisionChannel Channel, AActor* Target, int32& Traces)
	{
		++Traces;
		FHitResult Hit;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(CombatTargetLine), false, Source);
		return !World->LineTraceSingleByChannel(Hit, Origin, Destination, Channel, Params) || Hit.GetActor() == Target;
	}

	double ScreenScore(const FCombatTargetView& View, const FVector& Location)
	{
		const FVector4 Clip = View.ViewProjection.TransformFVector4(FVector4(Location, 1.0));
		if (Clip.ContainsNaN() || Clip.W <= UE_SMALL_NUMBER) { return 0.0; }
		const double Radius = FMath::Sqrt(FMath::Square(Clip.X / Clip.W * View.AspectRatio) + FMath::Square(Clip.Y / Clip.W));
		return 1.0 / (1.0 + Radius);
	}
}

static FCombatTargetingResult QueryTargetsInternal(const UCombatTargetingProfile* Profile, const FCombatTargetingContext& Context,
	bool bEligibilityOnly, bool bPreparation = false)
{
	FCombatTargetingResult Result;
	if (!IsValid(Profile) || !Profile->IsConfigurationValid())
	{
		Result.Status = ECombatTargetQueryStatus::InvalidProfile;
		return Result;
	}
	AActor* Source = Context.SourceActor;
	const bool bPlayer = Context.bUsePlayerView && !bEligibilityOnly;
	const auto& Settings = Context.PlayerSettings;
	const bool bFacing = !bPreparation && !bEligibilityOnly && (!bPlayer || Settings.bUseActorFacing);
	if (!UE::IronicRPG::Combat::IsActorAvailable(Source) || !Source->GetWorld() || Context.QueryOrigin.ContainsNaN()
		|| Source->GetActorLocation().ContainsNaN()
		|| (bFacing && (Context.AimDirection.ContainsNaN() || Context.AimDirection.GetSafeNormal2D().IsNearlyZero()))
		|| (bPlayer && !Settings.IsConfigurationValid())
		|| Context.CandidateSource > ECombatCandidateSource::NearbyOverlap || Context.PreferredPolicy > ECombatTargetPreference::Require)
	{
		Result.Status = ECombatTargetQueryStatus::InvalidContext;
		return Result;
	}
	// View and input are optional ranking signals, never eligibility gates.
	const bool bView = bPlayer && Context.View.bValid && !Context.View.Origin.ContainsNaN()
		&& !Context.View.ViewProjection.ContainsNaN() && FMath::IsFinite(Context.View.AspectRatio) && Context.View.AspectRatio > 0.0f;
	const FVector Intent = Context.MoveIntentDirection.ContainsNaN() ? FVector::ZeroVector : Context.MoveIntentDirection.GetSafeNormal();
	const bool bIntent = bPlayer && Settings.bUseMoveInputBias && !Intent.IsNearlyZero();
	UWorld* World = Source->GetWorld();
	TArray<TObjectPtr<AActor>> Actors = Context.ExplicitCandidates;
	if (Context.CandidateSource == ECombatCandidateSource::NearbyOverlap)
	{
		Actors.Reset();
		TArray<FOverlapResult> Overlaps;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(CombatTargetCandidates), false, Source);
		World->OverlapMultiByObjectType(Overlaps, Source->GetActorLocation(), FQuat::Identity,
			FCollisionObjectQueryParams(ECC_Pawn), FCollisionShape::MakeBox(FVector(Profile->AcquisitionRange, Profile->AcquisitionRange,
				FMath::Max(1.0f, Profile->MaxHeightDifference))), Params);
		for (const FOverlapResult& Overlap : Overlaps) { Actors.Add(Overlap.GetActor()); }
	}
	TSet<AActor*> Seen;
	const FVector Direction = bFacing ? Context.AimDirection.GetSafeNormal2D() : FVector::ZeroVector;
	for (AActor* Actor : Actors)
	{
		if (!Actor || Seen.Contains(Actor)) { continue; }
		Seen.Add(Actor);
		++Result.EvaluatedActors;
		ACharacter* Target = Cast<ACharacter>(Actor);
		if (!Target || Target == Source || Target->GetWorld() != World || !UE::IronicRPG::Combat::IsActorAvailable(Target)) { continue; }
		if (Context.PreferredPolicy == ECombatTargetPreference::Require && Target != Context.PreferredTarget) { continue; }
		const IRPGTeamAgentInterface* SourceTeam = Cast<IRPGTeamAgentInterface>(Source);
		const IRPGTeamAgentInterface* TargetTeam = Cast<IRPGTeamAgentInterface>(Target);
		if (Profile->Relation != ECombatTargetRelation::Any)
		{
			if (!SourceTeam || !TargetTeam || !SourceTeam->GetTeamTag().IsValid() || !TargetTeam->GetTeamTag().IsValid()) { continue; }
			const ETeamAttitude::Type Required = Profile->Relation == ECombatTargetRelation::Hostile ? ETeamAttitude::Hostile : ETeamAttitude::Friendly;
			if (SourceTeam->GetTeamAttitudeTowards(static_cast<const AActor*>(Target)) != Required) { continue; }
		}
		UAbilitySystemComponent* ASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(Target);
		if (!ASC && (Profile->bRequiresAbilitySystem || !Profile->RequiredTags.IsEmpty() || !Profile->BlockedTags.IsEmpty())) { continue; }
		if (ASC && (!ASC->HasAllMatchingGameplayTags(Profile->RequiredTags) || ASC->HasAnyMatchingGameplayTags(Profile->BlockedTags))) { continue; }
		const FVector Offset = Target->GetActorLocation() - Source->GetActorLocation();
		if (Offset.ContainsNaN()) { continue; }
		const double Distance = Offset.Size2D();
		const double Angle = !bFacing || Distance < UE_SMALL_NUMBER ? 0.0 : FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(
			FVector::DotProduct(Direction, Offset.GetSafeNormal2D()), -1.0, 1.0)));
		if (Distance > Profile->AcquisitionRange || FMath::Abs(Offset.Z) > Profile->MaxHeightDifference
			|| (!bPreparation && !bPlayer && !bEligibilityOnly && Angle > Profile->HalfAngle)) { continue; }
		FCombatTargetCandidate Candidate;
		Candidate.Actor = Target;
		Candidate.AimLocation = Target->GetCapsuleComponent()->GetComponentLocation();
		Candidate.Distance = Distance;
		Candidate.Angle = Angle;
		if (!bPreparation && Profile->bRequireLineOfSight && !CombatTargetQuery::HasLineOfSight(World, Source, Context.QueryOrigin, Candidate.AimLocation,
			Profile->LineOfSightChannel, Target, Result.LineTraces)) { continue; }
		const double DistanceScore = 1.0 - Distance / Profile->AcquisitionRange;
		if (bPlayer)
		{
			double Score = Settings.DistanceWeight * DistanceScore;
			double Weight = Settings.DistanceWeight;
			if (bView)
			{
				Score += Settings.ScreenCenterWeight * CombatTargetQuery::ScreenScore(Context.View, Candidate.AimLocation);
				Weight += Settings.ScreenCenterWeight;
				if (Settings.bPreferCameraLineOfSight && Settings.CameraVisibilityWeight > 0.0f)
				{
					Score += Settings.CameraVisibilityWeight * (CombatTargetQuery::HasLineOfSight(World, Source, Context.View.Origin,
						Candidate.AimLocation, Settings.CameraLineOfSightChannel, Target, Result.LineTraces) ? 1.0 : 0.0);
					Weight += Settings.CameraVisibilityWeight;
				}
			}
			if (bIntent)
			{
				// Distance to the forward half-line, including height; behind input is measured from its origin.
				const double Along = FMath::Max(0.0, FVector::DotProduct(Offset, Intent));
				Candidate.DirectionDistance = (Offset - Intent * Along).Size();
				Score += Settings.MoveDirectionWeight * (1.0 / (1.0 + Candidate.DirectionDistance / Settings.MoveDirectionDistanceScale));
				Weight += Settings.MoveDirectionWeight;
			}
			if (bFacing)
			{
				Score += Settings.ActorFacingWeight * (1.0 - Angle / 180.0);
				Weight += Settings.ActorFacingWeight;
			}
			Candidate.Score = Weight > 0.0 ? Score / Weight : DistanceScore;
		}
		else
		{
			Candidate.Score = (Profile->DistanceWeight * DistanceScore
				+ Profile->DirectionWeight * (1.0 - Angle / FMath::Max(UE_SMALL_NUMBER, Profile->HalfAngle)))
				/ (Profile->DistanceWeight + Profile->DirectionWeight);
		}
		Result.Candidates.Add(Candidate);
	}
	Result.Candidates.Sort([bFacing](const FCombatTargetCandidate& A, const FCombatTargetCandidate& B)
	{
		if (A.Score != B.Score) { return A.Score > B.Score; }
		if (A.Distance != B.Distance) { return A.Distance < B.Distance; }
		if (bFacing && A.Angle != B.Angle) { return A.Angle < B.Angle; }
		return A.Actor->GetUniqueID() < B.Actor->GetUniqueID();
	});
	// Player selection always takes the highest score; legacy AI/actor queries retain their hysteresis.
	if (!bPlayer && Context.PreferredPolicy == ECombatTargetPreference::Prefer && !Result.Candidates.IsEmpty())
	{
		const int32 PreferredIndex = Result.Candidates.IndexOfByPredicate([&](const FCombatTargetCandidate& C) { return C.Actor == Context.PreferredTarget; });
		if (PreferredIndex > 0 && Result.Candidates[0].Score - Result.Candidates[PreferredIndex].Score <= Profile->SwitchScoreMargin)
		{
			const FCombatTargetCandidate Preferred = Result.Candidates[PreferredIndex];
			Result.Candidates.RemoveAt(PreferredIndex);
			Result.Candidates.Insert(Preferred, 0);
		}
	}
	if (!bPreparation && Result.Candidates.Num() > Profile->MaxResults) { Result.Candidates.SetNum(Profile->MaxResults); }
	Result.Status = Result.Candidates.IsEmpty() ? ECombatTargetQueryStatus::NoTarget : ECombatTargetQueryStatus::Success;
	if (Context.bDrawDebug)
	{
		if (bFacing)
		{
			DrawDebugDirectionalArrow(World, Source->GetActorLocation(), Source->GetActorLocation() + Direction * Profile->AcquisitionRange,
				20.0f, FColor::Cyan, false, 1.0f);
		}
		if (bIntent)
		{
			DrawDebugDirectionalArrow(World, Source->GetActorLocation(), Source->GetActorLocation() + Intent * Profile->AcquisitionRange,
				20.0f, FColor::Orange, false, 1.0f);
		}
		for (const FCombatTargetCandidate& Candidate : Result.Candidates)
		{
			DrawDebugLine(World, Context.QueryOrigin, Candidate.AimLocation, FColor::Green, false, 1.0f);
			DrawDebugString(World, Candidate.AimLocation, FString::Printf(TEXT("%.3f / %.0fcm / %.0fdeg"),
				Candidate.Score, Candidate.Distance, Candidate.Angle), nullptr, FColor::Green, 1.0f);
		}
	}
	return Result;
}

bool UCombatTargetingLibrary::ValidateTarget(const UCombatTargetingProfile* Profile, const FCombatTargetingContext& Context, AActor* Target)
{
	if (!IsValid(Target) || (Context.CandidateSource == ECombatCandidateSource::ExplicitCandidates && !Context.ExplicitCandidates.Contains(Target))) { return false; }
	if (Context.PreferredPolicy == ECombatTargetPreference::Require && Context.PreferredTarget != Target) { return false; }
	FCombatTargetingContext Single = Context;
	Single.CandidateSource = ECombatCandidateSource::ExplicitCandidates;
	Single.ExplicitCandidates = { Target };
	Single.PreferredTarget = Target;
	Single.PreferredPolicy = ECombatTargetPreference::Require;
	return QueryTargets(Profile, Single).Status == ECombatTargetQueryStatus::Success;
}

FCombatTargetingResult UCombatTargetingLibrary::QueryTargets(const UCombatTargetingProfile* Profile, const FCombatTargetingContext& Context)
{
	return QueryTargetsInternal(Profile, Context, false);
}

bool UCombatTargetingLibrary::ValidateTargetEligibility(const UCombatTargetingProfile* Profile, const FCombatTargetingContext& Context, AActor* Target)
{
	if (!IsValid(Target) || (Context.CandidateSource == ECombatCandidateSource::ExplicitCandidates && !Context.ExplicitCandidates.Contains(Target))) { return false; }
	if (Context.PreferredPolicy == ECombatTargetPreference::Require && Context.PreferredTarget != Target) { return false; }
	FCombatTargetingContext Single = Context;
	Single.CandidateSource = ECombatCandidateSource::ExplicitCandidates;
	Single.ExplicitCandidates = { Target };
	Single.PreferredTarget = Target;
	Single.PreferredPolicy = ECombatTargetPreference::Require;
	return QueryTargetsInternal(Profile, Single, true).Status == ECombatTargetQueryStatus::Success;
}


FCombatTargetingResult UCombatTargetingLibrary::QueryPreparationTargets(const UCombatTargetingProfile* Profile, const FCombatTargetingContext& Context)
{
	return QueryTargetsInternal(Profile, Context, false, true);
}
