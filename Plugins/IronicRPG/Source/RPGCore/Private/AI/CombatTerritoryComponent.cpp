// Copyright Ironic Studio. All Rights Reserved.
#include "AI/CombatTerritoryComponent.h"
#include "AI/CombatTerritory.h"
#include "Characters/CombatActorValidation.h"
#include "Characters/Components/CombatComponent.h"
#include "Controllers/RPGAIController.h"
#include "Components/StateTreeAIComponent.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "NativeGameplayTags.h"
#include "NavigationPath.h"
#include "AbstractNavData.h"
#include "Navigation/PathFollowingComponent.h"

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_TerritoryChanged, "AI.StateTree.TerritoryChanged");

UCombatTerritoryComponent::UCombatTerritoryComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickInterval = 0.1f;
}

void UCombatTerritoryComponent::BeginPlay()
{
	Super::BeginPlay();
	if (GetOwner()->HasAuthority()) { BindTerritory(); }
}

ARPGAIController* UCombatTerritoryComponent::GetAIController() const
{
	const APawn* Pawn = Cast<APawn>(GetOwner());
	return Pawn && Pawn->HasAuthority() ? Cast<ARPGAIController>(Pawn->GetController()) : nullptr;
}

bool UCombatTerritoryComponent::BindTerritory()
{
	if (!GetOwner() || !GetOwner()->HasAuthority() || bReturning) { return false; }
	if (BoundTerritory.IsValid()) { return true; }
	ACombatTerritory* Selected = Territory;
	bool bAmbiguous = false;
	if (!Selected)
	{
		for (TActorIterator<ACombatTerritory> It(GetWorld()); It; ++It)
		{
			if (!It->Contains(GetOwner()->GetActorLocation())) { continue; }
			if (!Selected || It->Priority > Selected->Priority) { Selected = *It; bAmbiguous = false; }
			else if (It->Priority == Selected->Priority) { bAmbiguous = true; }
		}
	}
	if (bAmbiguous || !IsValid(Selected) || Selected->GetWorld() != GetWorld() || !Selected->Contains(GetOwner()->GetActorLocation()))
	{
		UE_LOG(LogTemp, Warning, TEXT("Combat territory binding failed for %s. Assign a containing sphere; resolve overlaps with Priority or Territory."),
			*GetNameSafe(GetOwner()));
		BoundTerritory.Reset();
		return false;
	}
	BoundTerritory = Selected;
	ReturnLocation = Selected->Constrain(GetOwner()->GetActorLocation(), FMath::Max(0.0f, Selected->GetInnerRadius() - ReturnAcceptanceRadius));
	NoTargetTime = 0.0f;
	return true;
}

UCombatTerritoryComponent* UCombatTerritoryComponent::Find(const AActor* Actor)
{
	UCombatTerritoryComponent* Result = IsValid(Actor) ? Actor->FindComponentByClass<UCombatTerritoryComponent>() : nullptr;
	return Result && Result->IsRegistered() && Result->BoundTerritory.IsValid() && Result->GetAIController() ? Result : nullptr;
}

bool UCombatTerritoryComponent::IsReturning() const
{
	return bReturning && BoundTerritory.IsValid() && GetAIController();
}

bool UCombatTerritoryComponent::AllowsTarget(const AActor* Target) const
{
	if (!GetAIController() || !BoundTerritory.IsValid()) { return true; }
	if (bReturning || !IsValid(Target)) { return false; }
	const ARPGAIController* Controller = GetAIController();
	// Existing engagement may use the outer band; acquiring a new target requires the inner sphere.
	return BoundTerritory->Contains(Target->GetActorLocation(), Controller->CurrentEngagementTarget != Target);
}

bool UCombatTerritoryComponent::CanSelect(const AActor* Actor, const AActor* Target)
{
	const UCombatTerritoryComponent* Policy = Find(Actor);
	return !Policy || Policy->AllowsTarget(Target);
}

bool UCombatTerritoryComponent::AllowsGoal(const FVector& Goal) const
{
	if (!BoundTerritory.IsValid() || !GetAIController()) { return true; }
	if (Goal.ContainsNaN()) { return false; }
	if (bReturning)
	{
		return BoundTerritory->Contains(Goal, true) && FVector::DistSquared(Goal, ReturnLocation) <= FMath::Square(ReturnAcceptanceRadius);
	}
	if (!BoundTerritory->Contains(Goal)) { return false; }
	const float CurrentRadius = FVector::Distance(GetOwner()->GetActorLocation(), BoundTerritory->GetActorLocation());
	return CurrentRadius < BoundTerritory->GetInnerRadius()
		|| FVector::Distance(Goal, BoundTerritory->GetActorLocation()) <= CurrentRadius + 1.0f;
}

bool UCombatTerritoryComponent::CanMoveTo(const AActor* Actor, const FVector& Goal)
{
	const UCombatTerritoryComponent* Policy = Find(Actor);
	return !Policy || Policy->AllowsGoal(Goal);
}

FVector UCombatTerritoryComponent::ConstrainGoal(const FVector& Goal) const
{
	if (!BoundTerritory.IsValid() || bReturning) { return Goal; }
	const FVector Origin = BoundTerritory->GetActorLocation();
	const float CurrentRadius = FVector::Distance(GetOwner()->GetActorLocation(), Origin);
	const float Radius = CurrentRadius >= BoundTerritory->GetInnerRadius() ? BoundTerritory->GetInnerRadius() : BoundTerritory->GetOuterRadius();
	return BoundTerritory->Constrain(Goal, FMath::Max(0.0f, Radius - 1.0f));
}

FVector UCombatTerritoryComponent::LimitGoal(const AActor* Actor, const FVector& Goal)
{
	const UCombatTerritoryComponent* Policy = Find(Actor);
	return Policy ? Policy->ConstrainGoal(Goal) : Goal;
}

bool UCombatTerritoryComponent::AllowsPath(const FNavigationPath& Path, int32 StartIndex) const
{
	if (!BoundTerritory.IsValid() || !GetAIController()) { return true; }
	const APawn* Pawn = CastChecked<APawn>(GetOwner());
	const FVector CenterOffset = Pawn->GetActorLocation() - Pawn->GetNavAgentLocation();
	const bool bDirectCenterGoal = Path.CastPath<FAbstractNavigationPath>() && !Path.GetGoalActorAsNavAgent();
	float Limit = BoundTerritory->GetOuterRadius();
	if (bReturning) { Limit = FMath::Max(Limit, FVector::Distance(Pawn->GetActorLocation(), BoundTerritory->GetActorLocation())); }
	for (int32 Index = FMath::Max(0, StartIndex); Index < Path.GetPathPoints().Num(); ++Index)
	{
		const FNavPathPoint& Point = Path.GetPathPoints()[Index];
		const FVector Center = Point.Location + (bDirectCenterGoal && Index > 0 ? FVector::ZeroVector : CenterOffset);
		const float Distance = FVector::Distance(Center, BoundTerritory->GetActorLocation());
		if (Center.ContainsNaN() || Distance > Limit + 1.0f) { return false; }
		if (bReturning) { Limit = FMath::Max(BoundTerritory->GetOuterRadius(), Distance); }
	}
	if (bReturning)
	{
		if (Path.GetPathPoints().IsEmpty()) { return false; }
		const FVector End = Path.GetPathPoints().Last().Location + (bDirectCenterGoal ? FVector::ZeroVector : CenterOffset);
		return AllowsGoal(End);
	}
	return true;
}

void UCombatTerritoryComponent::NotifyChanged()
{
	if (ARPGAIController* Controller = GetAIController())
	{
		Controller->RefreshEngagementTarget();
		if (Controller->StateTreeComponent->IsRunning()) { Controller->StateTreeComponent->SendStateTreeEvent(TAG_TerritoryChanged); }
	}
}

void UCombatTerritoryComponent::StartReturn()
{
	if (bReturning) { return; }
	bReturning = true;
	bReturnPending = false;
	if (ARPGAIController* Controller = GetAIController()) { Controller->StopMovement(); }
	if (UCombatComponent* Combat = GetOwner()->FindComponentByClass<UCombatComponent>()) { Combat->RequestExitCombat(); }
	NotifyChanged();
}

void UCombatTerritoryComponent::HandleEngagementChanged(const AActor* Previous, const AActor* Target)
{
	const UCombatComponent* Combat = GetOwner()->FindComponentByClass<UCombatComponent>();
	if (!bReturning && BoundTerritory.IsValid() && Combat && Combat->IsInCombat()
		&& !Target && IsValid(Previous) && !BoundTerritory->Contains(Previous->GetActorLocation()))
	{
		bReturnPending = true;
	}
}

bool UCombatTerritoryComponent::CompleteReturn()
{
	if (!IsReturning() || !BoundTerritory->Contains(GetOwner()->GetActorLocation(), true)
		|| FVector::DistSquared(GetOwner()->GetActorLocation(), ReturnLocation) > FMath::Square(ReturnAcceptanceRadius)) { return false; }
	bReturning = false;
	bReturnPending = false;
	NoTargetTime = 0.0f;
	NotifyChanged();
	return true;
}

void UCombatTerritoryComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	ARPGAIController* Controller = GetAIController();
	if (!Controller || !BoundTerritory.IsValid() || !UE::IronicRPG::Combat::IsActorAvailable(GetOwner()))
	{
		bReturning = false;
		bReturnPending = false;
		NoTargetTime = 0.0f;
		return;
	}
	if (!bReturning && !BoundTerritory->Contains(GetOwner()->GetActorLocation())) { StartReturn(); }
	// Also validate retained and asynchronously updated paths, including actor-goal tracking.
	const FNavPathSharedPtr Path = Controller->GetPathFollowingComponent()->GetPath();
	if (Path.IsValid() && !AllowsPath(*Path, Controller->GetPathFollowingComponent()->GetNextPathIndex())) { Controller->StopMovement(); }
	if (bReturning) { return; }
	TArray<TWeakObjectPtr<AActor>> EligibleTargets;
	for (AActor* Actor : Controller->VisibleHostileActors)
	{
		if (AllowsTarget(Actor)) { EligibleTargets.Add(Actor); }
	}
	if (EligibleTargets != LastEligibleTargets || (Controller->CurrentEngagementTarget && !AllowsTarget(Controller->CurrentEngagementTarget)))
	{
		LastEligibleTargets = MoveTemp(EligibleTargets);
		Controller->RefreshEngagementTarget();
	}
	const UCombatComponent* Combat = GetOwner()->FindComponentByClass<UCombatComponent>();
	if (((Combat && Combat->IsInCombat()) || bReturnPending) && !Controller->CurrentEngagementTarget)
	{
		bReturnPending = true;
		NoTargetTime += FMath::Max(0.0f, DeltaTime);
		if (NoTargetTime >= ReturnDelay) { StartReturn(); }
	}
	else { NoTargetTime = 0.0f; bReturnPending = false; }
}
