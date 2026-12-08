// Copyright Ironic Studio. All Rights Reserved.

#include "PartyFollow/PartyCollaborationComponent.h"

#include "Abilities/RPGGameplayAbility.h"
#include "BrainComponent.h"
#include "Camera/RPGPlayerCameraManager.h"
#include "CharacterSubsystem.h"
#include "Characters/BaseCharacter.h"
#include "Characters/CharacterControlComponent.h"
#include "Characters/CombatActorValidation.h"
#include "Characters/Components/CombatComponent.h"
#include "Abilities/RPGAbilitySystemComponent.h"
#include "Characters/Components/RPGCharacterMovementComponent.h"
#include "Components/CapsuleComponent.h"
#include "Controllers/RPGAIController.h"
#include "Engine/CollisionProfile.h"
#include "Engine/GameInstance.h"
#include "PartyFollow/PartyNavigation.h"
#include "RPGAISubsystem.h"

DEFINE_LOG_CATEGORY_STATIC(LogCombatPartySwitch, Log, All);

namespace UE::IronicRPG::CombatPartySwitch
{
	using Party::FNavigationQuery;

	struct FStandPoint
	{
		FVector Center = FVector::ZeroVector;
		FVector Navigation = FVector::ZeroVector;
	};

	struct FPlacement
	{
		FStandPoint IncomingStart;
		FStandPoint OutgoingEnd;
		FStandPoint IncomingEnd;
	};

	URPGCharacterMovementComponent* GetMovement(const ABaseCharacter* Character)
	{
		return Character ? Cast<URPGCharacterMovementComponent>(Character->GetCharacterMovement()) : nullptr;
	}

	bool CanWalkForSwitch(const ABaseCharacter* Character)
	{
		if (!Combat::IsActorAvailable(Character) || !Character->IsCharacterDataInitialized()) { return false; }
		const URPGCharacterMovementComponent* Movement = GetMovement(Character);
		if (!Movement || !Movement->IsMovingOnGround() || Movement->HasRootMotionSources() || Character->IsPlayingRootMotion()) { return false; }
		const auto* AI = Cast<ARPGAIController>(Character->GetController());
		if (AI && AI->IsStoryModeRequested()) { return false; }
		static const FGameplayTag HitReact = FGameplayTag::RequestGameplayTag(TEXT("Character.State.HitReact"), false);
		return !Character->AbilitySystemComponent || !Character->AbilitySystemComponent->HasMatchingGameplayTag(HitReact);
	}

	// Snapshot the instances because GAS end callbacks may remove specs or start another ability.
	void InterruptSwitchPresentation(ABaseCharacter* Character, bool bOutgoing)
	{
		if (!Combat::IsActorAvailable(Character) || !Character->AbilitySystemComponent) { return; }
		URPGAbilitySystemComponent& ASC = *Character->AbilitySystemComponent;
		static const FGameplayTag DeathEffect = FGameplayTag::RequestGameplayTag(TEXT("Ability.Effect.Death"));
		static const FGameplayTag DeathAnimation = FGameplayTag::RequestGameplayTag(TEXT("Anim.Combat.Death"));
		TArray<TWeakObjectPtr<URPGGameplayAbility>, TInlineAllocator<4>> Presentations;
		for (const FGameplayAbilitySpec& Spec : ASC.GetActivatableAbilities())
		{
			if (!Spec.IsActive()) { continue; }
			for (UGameplayAbility* Instance : Spec.GetAbilityInstances())
			{
				auto* Ability = Cast<URPGGameplayAbility>(Instance);
				if (!Ability || !Ability->IsActive() || Ability->GetAssetTags().HasTag(DeathEffect)) { continue; }
				const UAbilityAsset* Asset = Ability->GetAbilityAsset();
				if (Asset && Asset->GetRequireAnimTagContainers().ContainsByPredicate([](const FGameplayTagContainer& Tags)
					{ return Tags.HasTag(DeathAnimation); })) { continue; }
				static const FGameplayTag HitAnimation = FGameplayTag::RequestGameplayTag(TEXT("Anim.Combat.HitReact"));
				static const FGameplayTag HitAbility = FGameplayTag::RequestGameplayTag(TEXT("Ability.HitReact"));
				if (bOutgoing && !Ability->GetAssetTags().HasTag(HitAbility)
					&& !(Asset && Asset->GetRequireAnimTagContainers().ContainsByPredicate([](const FGameplayTagContainer& Tags)
						{ return Tags.HasTag(HitAnimation); }))) { continue; }
				if (bOutgoing || ASC.GetAnimatingAbility() == Ability || Ability->GetRequiredMontageCount() > 0
					|| (Asset && (!Asset->GetbCanMoveWhileCasting() || !Asset->GetRequireAnimTagContainers().IsEmpty())))
				{
					Presentations.Add(Ability);
				}
			}
		}

		for (const auto& WeakAbility : Presentations)
		{
			if (!Combat::IsActorAvailable(Character) || Character->IsPlayerControlled() != bOutgoing) { return; }
			if (URPGGameplayAbility* Ability = WeakAbility.Get(); Ability && Ability->IsActive())
			{
				Ability->SetCanBeCanceled(true);
				Ability->CancelAbility(Ability->GetCurrentAbilitySpecHandle(), Ability->GetCurrentActorInfo(), Ability->GetCurrentActivationInfo(), true);
			}
		}
	}

	struct FSwitchPawnCollision
	{
		void Begin(UCapsuleComponent& Component)
		{
			Capsule = &Component;
			Profile = Component.GetCollisionProfileName();
			Responses = Component.GetCollisionResponseToChannels();
			ObjectType = Component.GetCollisionObjectType();
			Enabled = Component.GetCollisionEnabled();
			Component.SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
		}

		void Restore() const
		{
			UCapsuleComponent* Component = Capsule.Get();
			if (!Component || Responses.GetResponse(ECC_Pawn) == ECR_Ignore
				|| Component->GetCollisionResponseToChannel(ECC_Pawn) != ECR_Ignore
				|| Component->GetCollisionProfileName() != UCollisionProfile::CustomCollisionProfileName) { return; }

			auto Current = Component->GetCollisionResponseToChannels();
			Current.SetResponse(ECC_Pawn, Responses.GetResponse(ECC_Pawn));
			if (Profile != UCollisionProfile::CustomCollisionProfileName && Current == Responses
				&& ObjectType == Component->GetCollisionObjectType() && Enabled == Component->GetCollisionEnabled())
			{
				Component->SetCollisionProfileName(Profile);
			}
			else { Component->SetCollisionResponseToChannel(ECC_Pawn, Responses.GetResponse(ECC_Pawn)); }
		}

		TWeakObjectPtr<UCapsuleComponent> Capsule;
		FName Profile;
		FCollisionResponseContainer Responses;
		ECollisionChannel ObjectType = ECC_Pawn;
		ECollisionEnabled::Type Enabled = ECollisionEnabled::NoCollision;
	};

	bool HasClearCapsule(const ABaseCharacter& Character, const FVector& Start, const FVector& End, const AActor* VacatingActor = nullptr,
		ECollisionResponse PawnResponse = ECR_Ignore)
	{
		const UCapsuleComponent& Capsule = *Character.GetCapsuleComponent();
		FCollisionQueryParams Params(SCENE_QUERY_STAT(CombatPartySwitchCapsule), false, &Character);
		FCollisionResponseParams Response;
		Capsule.InitSweepCollisionParams(Params, Response);
		Response.CollisionResponse.SetResponse(ECC_Pawn, PawnResponse);
		if (VacatingActor) { Params.AddIgnoredActor(VacatingActor); }
		const FCollisionShape Shape = Capsule.GetCollisionShape();
		const UWorld& World = *Character.GetWorld();
		if (World.OverlapBlockingTestByChannel(End, Capsule.GetComponentQuat(), Capsule.GetCollisionObjectType(), Shape, Params, Response))
		{
			return false;
		}
		if (Start.Equals(End)) { return true; }
		FHitResult Hit;
		return !World.SweepSingleByChannel(Hit, Start, End, Capsule.GetComponentQuat(), Capsule.GetCollisionObjectType(), Shape, Params, Response);
	}

	bool ResolveStandPoint(const ABaseCharacter& Character, const FNavigationQuery& Navigation, const FVector& DesiredFeet,
		const FCombatPartySwitchSettings& Settings, double MaxAdjustment, FStandPoint& Point, const AActor* VacatingActor = nullptr)
	{
		const FVector Extent(Settings.MaxProjectionDistance, Settings.MaxProjectionDistance, Settings.MaxHeightDifference);
		if (!Navigation.Project(DesiredFeet, Extent, MaxAdjustment, Point.Navigation)) { return false; }
		const UCapsuleComponent& Capsule = *Character.GetCapsuleComponent();
		const double HalfHeight = Capsule.GetScaledCapsuleHalfHeight();
		FCollisionQueryParams Params(SCENE_QUERY_STAT(CombatPartySwitchFloor), false, &Character);
		FCollisionResponseParams Response;
		Capsule.InitSweepCollisionParams(Params, Response);
		Response.CollisionResponse.SetResponse(ECC_Pawn, ECR_Ignore);
		if (VacatingActor) { Params.AddIgnoredActor(VacatingActor); }
		const FVector Height = FVector::UpVector * Settings.MaxHeightDifference;
		FHitResult Floor;
		if (!Character.GetWorld()->LineTraceSingleByChannel(Floor, Point.Navigation + Height, Point.Navigation - Height,
			Capsule.GetCollisionObjectType(), Params, Response) || !Character.GetCharacterMovement()->IsWalkable(Floor))
		{
			return false;
		}
		constexpr double WalkingFloorClearance = 2.15;
		Point.Center = Floor.ImpactPoint + FVector::UpVector * (HalfHeight + WalkingFloorClearance);
		return FMath::Abs(Point.Center.Z - HalfHeight - DesiredFeet.Z) <= Settings.MaxHeightDifference
			&& HasClearCapsule(Character, Point.Center, Point.Center, VacatingActor);
	}

	double CapsuleClearance(const ABaseCharacter& First, const ABaseCharacter& Second)
	{
		return First.GetCapsuleComponent()->GetScaledCapsuleRadius() + Second.GetCapsuleComponent()->GetScaledCapsuleRadius() + 4.0;
	}

	double DistanceToLaneSquared(const FVector& Point, const FVector& Start, const FVector& End)
	{
		return FMath::PointDistToSegmentSquared(FVector(Point.X, Point.Y, 0.0), FVector(Start.X, Start.Y, 0.0), FVector(End.X, End.Y, 0.0));
	}

	// Movement ignores pawns, so check the occupied space independently of movement ignore lists and collision responses.
	bool IsExitClear(const ABaseCharacter& Character, const FVector& Center, double Margin, const AActor* VacatingActor = nullptr)
	{
		const UCapsuleComponent& Capsule = *Character.GetCapsuleComponent();
		FCollisionQueryParams Params(SCENE_QUERY_STAT(CombatPartyExitOccupancy), false, &Character);
		if (VacatingActor) { Params.AddIgnoredActor(VacatingActor); }
		const float Radius = Capsule.GetScaledCapsuleRadius() + Margin;
		const auto Shape = FCollisionShape::MakeCapsule(Radius, FMath::Max(Radius, Capsule.GetScaledCapsuleHalfHeight()));
		return !Character.GetWorld()->OverlapAnyTestByObjectType(Center, Capsule.GetComponentQuat(), FCollisionObjectQueryParams(ECC_Pawn), Shape, Params)
			&& HasClearCapsule(Character, Center, Center, VacatingActor, ECR_Block);
	}

	template<typename Predicate>
	bool FindCloseExit(const FVector& IdealFeet, double Radius, Predicate&& TryPoint)
	{
		if (TryPoint(IdealFeet)) { return true; }
		const double Step = FMath::Max(12.0, Radius * 0.5);
		for (int32 Ring = 1; Ring <= 8; ++Ring)
		{
			for (int32 Spoke = 0; Spoke < 12; ++Spoke)
			{
				const FVector Offset = FRotator(0.0, Spoke * 30.0, 0.0).Vector() * (Ring * Step);
				if (TryPoint(IdealFeet + Offset)) { return true; }
			}
		}
		return false;
	}

	bool FindPlacement(const ABaseCharacter& Outgoing, const ABaseCharacter& Incoming, const FVector& Anchor,
		const FRotator& Facing, const FCombatPartySwitchSettings& Settings, FPlacement& Placement)
	{
		const FNavigationQuery OutgoingNav(Outgoing);
		const FNavigationQuery IncomingNav(Incoming);
		const double Clearance = CapsuleClearance(Outgoing, Incoming);
		const double ClearanceSquared = FMath::Square(Clearance);
		const double ExitClearanceSquared = FMath::Square(Clearance + Settings.ArrivalTolerance);
		const FVector OutgoingOrigin = Outgoing.GetActorLocation();
		if (!ResolveStandPoint(Incoming, IncomingNav, Anchor, Settings, Settings.ArrivalTolerance, Placement.IncomingEnd, &Outgoing)) { return false; }

		const auto TryEntry = [&](const FVector& EntryFeet)
		{
			const FStandPoint& Entry = Placement.IncomingStart;
			const FStandPoint& Goal = Placement.IncomingEnd;
			return ResolveStandPoint(Incoming, IncomingNav, EntryFeet, Settings, Settings.MaxProjectionDistance, Placement.IncomingStart)
				&& FVector::DistSquared2D(Entry.Center, Goal.Center) >= ClearanceSquared
				&& IncomingNav.CanReach(Entry.Navigation, Goal.Navigation, true)
				&& HasClearCapsule(Incoming, Entry.Center, Goal.Center, &Outgoing);
		};
		const auto TryExit = [&](const FVector& ExitFeet)
		{
			if (!ResolveStandPoint(Outgoing, OutgoingNav, ExitFeet, Settings,
				Settings.ArrivalTolerance, Placement.OutgoingEnd, &Incoming))
			{
				return false;
			}
			const FStandPoint& Entry = Placement.IncomingStart;
			const FStandPoint& Exit = Placement.OutgoingEnd;
			const FStandPoint& Goal = Placement.IncomingEnd;
			if (DistanceToLaneSquared(Entry.Center, OutgoingOrigin, Exit.Center) >= ClearanceSquared
				&& DistanceToLaneSquared(Exit.Center, Entry.Center, Goal.Center) >= ExitClearanceSquared
				&& OutgoingNav.CanReach(Outgoing.GetNavAgentLocation(), Exit.Navigation, true)
				&& IsExitClear(Outgoing, Exit.Center, Settings.ArrivalTolerance + 4.0, &Incoming)
				&& HasClearCapsule(Outgoing, OutgoingOrigin, Exit.Center, &Incoming))
			{
				return true;
			}
			return false;
		};

		const auto WorldOffset = [&](const FVector2D& Offset) { return Anchor + Facing.RotateVector(FVector(Offset.X, Offset.Y, 0.0)); };
		const FVector PreferredEntry = WorldOffset(Settings.IncomingStartOffset);
		const FVector PreferredExit = WorldOffset(Settings.OutgoingEndOffset);
		if (TryEntry(PreferredEntry) && FindCloseExit(PreferredExit, Outgoing.GetCapsuleComponent()->GetScaledCapsuleRadius(), TryExit)) { return true; }

		for (const double BackScale : { 1.0, 0.65, 0.3, 0.0 })
		{
			for (const double Side : { 1.0, -1.0 })
			{
				const auto ToWorld = [&](const FVector2D& Offset)
				{
					return Anchor + Facing.RotateVector(FVector(Offset.X * BackScale, Offset.Y * Side, 0.0));
				};
				if (TryEntry(ToWorld(Settings.IncomingStartOffset)) && (TryExit(ToWorld(Settings.OutgoingEndOffset)) || TryExit(PreferredExit))) { return true; }
			}
		}

		// In narrow passages, stage along the open axis and vacate the anchor in the opposite direction.
		const double MinDistance = Clearance + 2.0 * Settings.ArrivalTolerance;
		for (const double Angle : { 180.0, 135.0, -135.0, 90.0, -90.0, 45.0, -45.0, 0.0 })
		{
			const FVector Axis = FRotator(0.0, Facing.Yaw + Angle, 0.0).Vector();
			if (TryEntry(Anchor + Axis * MinDistance) && (TryExit(PreferredExit) || TryExit(Anchor - Axis * MinDistance))) { return true; }
		}
		return false;
	}

	bool HasArrived(const ABaseCharacter& Character, const FStandPoint& Target, const FCombatPartySwitchSettings& Settings)
	{
		const FVector Offset = Target.Center - Character.GetActorLocation();
		return Offset.SizeSquared2D() <= FMath::Square(Settings.ArrivalTolerance) && FMath::Abs(Offset.Z) <= Settings.MaxHeightDifference;
	}

	bool CanTraverseLane(const ABaseCharacter& Character, const FNavigationQuery& Navigation, const FStandPoint& Start, const FStandPoint& End)
	{
		return Navigation.CanReach(Start.Navigation, End.Navigation, true) && HasClearCapsule(Character, Start.Center, End.Center);
	}

	bool ResolveLaneStart(const ABaseCharacter& Character, const FNavigationQuery& Navigation, const FCombatPartySwitchSettings& Settings, FStandPoint& Start)
	{
		const FVector Extent(Settings.ArrivalTolerance, Settings.ArrivalTolerance, Settings.MaxHeightDifference);
		Start.Center = Character.GetActorLocation();
		return Navigation.Project(Character.GetNavAgentLocation(), Extent, Settings.ArrivalTolerance, Start.Navigation);
	}

	bool CanFollowLane(const ABaseCharacter& Character, const FStandPoint& Target, const FCombatPartySwitchSettings& Settings)
	{
		const FNavigationQuery Navigation(Character);
		FStandPoint Start;
		return ResolveLaneStart(Character, Navigation, Settings, Start) && CanTraverseLane(Character, Navigation, Start, Target);
	}

	bool FindAnotherExit(const ABaseCharacter& Outgoing, const ABaseCharacter& Incoming, const FVector& Anchor, const FRotator& Facing,
		const FCombatPartySwitchSettings& Settings, const FStandPoint& IncomingEnd, FStandPoint& OutgoingEnd)
	{
		const FNavigationQuery Navigation(Outgoing);
		FStandPoint Start;
		if (!ResolveLaneStart(Outgoing, Navigation, Settings, Start)) { return false; }

		const FVector Direction = (OutgoingEnd.Center - Anchor).GetSafeNormal2D();
		const double Clearance = CapsuleClearance(Outgoing, Incoming) + Settings.ArrivalTolerance;
		const auto TryPoint = [&](const FVector& Desired)
		{
			FStandPoint Candidate;
			if (!ResolveStandPoint(Outgoing, Navigation, Desired, Settings, Settings.ArrivalTolerance, Candidate)
				|| Candidate.Center.Equals(OutgoingEnd.Center, Settings.ArrivalTolerance)
				|| !IsExitClear(Outgoing, Candidate.Center, Settings.ArrivalTolerance + 4.0)
				|| DistanceToLaneSquared(Candidate.Center, Incoming.GetActorLocation(), IncomingEnd.Center) < FMath::Square(Clearance)
				|| !CanTraverseLane(Outgoing, Navigation, Start, Candidate)) { return false; }
			OutgoingEnd = Candidate;
			return true;
		};
		const FVector2D Offset = Settings.OutgoingEndOffset;
		const FVector Ideal = Anchor + Facing.RotateVector(FVector(Offset.X, Offset.Y, 0.0));
		if (FindCloseExit(Ideal, Outgoing.GetCapsuleComponent()->GetScaledCapsuleRadius(), TryPoint)) { return true; }
		const double Radius = FMath::Max(Clearance + Settings.ArrivalTolerance, FVector::Dist2D(Anchor, OutgoingEnd.Center));
		for (const double Distance : { Clearance + Settings.ArrivalTolerance, Radius })
		{
			for (const double Angle : { 45.0, -45.0, 90.0, -90.0, 135.0, -135.0, 180.0, 0.0 })
			{
				const FVector Desired = Anchor + Direction.RotateAngleAxis(Angle, FVector::UpVector) * Distance;
				if (TryPoint(Desired)) { return true; }
			}
		}
		return false;
	}

	bool FindIncomingDetour(const ABaseCharacter& Incoming, const ABaseCharacter& Outgoing, const FCombatPartySwitchSettings& Settings,
		const FStandPoint& Goal, TOptional<FStandPoint>& Waypoint)
	{
		const FNavigationQuery Navigation(Incoming);
		FStandPoint Start;
		if (!ResolveLaneStart(Incoming, Navigation, Settings, Start)
			|| !HasClearCapsule(Incoming, Goal.Center, Goal.Center)) { return false; }

		const FVector Offset = Goal.Navigation - Start.Navigation;
		const FVector Side = FVector::CrossProduct(FVector::UpVector, Offset.GetSafeNormal2D());
		const double Clearance = CapsuleClearance(Outgoing, Incoming);
		for (const double Width : { 1.0, 1.5, 2.0, 2.5 })
		{
			for (const double Fraction : { 0.5, 0.25, 0.75, 0.0, 1.0 })
			{
				for (const double Sign : { 1.0, -1.0 })
				{
					const FVector Desired = Start.Navigation + Offset * Fraction + Side * (Clearance * Width * Sign);
					FStandPoint Candidate;
					if (ResolveStandPoint(Incoming, Navigation, Desired, Settings, Settings.MaxProjectionDistance, Candidate)
						&& (!Waypoint || !Candidate.Center.Equals(Waypoint->Center, Settings.ArrivalTolerance))
						&& !Candidate.Center.Equals(Start.Center, Settings.ArrivalTolerance)
						&& CanTraverseLane(Incoming, Navigation, Start, Candidate)
						&& CanTraverseLane(Incoming, Navigation, Candidate, Goal))
					{
						Waypoint = Candidate;
						return true;
					}
				}
			}
		}
		return false;
	}

	bool FindNearbyHandoff(const ABaseCharacter& Incoming, const ABaseCharacter& Outgoing, const FVector& Anchor,
		const FCombatPartySwitchSettings& Settings, FStandPoint& Goal, ECollisionResponse PawnResponse)
	{
		const FNavigationQuery Navigation(Incoming);
		FStandPoint Start;
		if (!ResolveLaneStart(Incoming, Navigation, Settings, Start)) { return false; }

		const FVector Direction = (Start.Center - Anchor).GetSafeNormal2D(UE_SMALL_NUMBER, FVector::ForwardVector);
		const double Radius = CapsuleClearance(Outgoing, Incoming) + Settings.ArrivalTolerance;
		for (const double Angle : { 0.0, 45.0, -45.0, 90.0, -90.0, 135.0, -135.0, 180.0 })
		{
			const FVector Desired = Anchor + Direction.RotateAngleAxis(Angle, FVector::UpVector) * Radius;
			FStandPoint Candidate;
			if (ResolveStandPoint(Incoming, Navigation, Desired, Settings, Settings.ArrivalTolerance, Candidate)
				&& !Candidate.Center.Equals(Goal.Center, Settings.ArrivalTolerance)
				&& HasClearCapsule(Incoming, Candidate.Center, Candidate.Center, nullptr, PawnResponse)
				&& DistanceToLaneSquared(Outgoing.GetActorLocation(), Start.Center, Candidate.Center)
					>= FMath::Square(CapsuleClearance(Outgoing, Incoming))
				&& CanTraverseLane(Incoming, Navigation, Start, Candidate))
			{
				Goal = Candidate;
				return true;
			}
		}
		return false;
	}

	bool FindPlacementBesideDownedCharacter(const ABaseCharacter& Outgoing, const ABaseCharacter& Incoming, const FVector& Anchor,
		const FRotator& Facing, const FCombatPartySwitchSettings& Settings, FPlacement& Out)
	{
		const FNavigationQuery Navigation(Incoming);
		const double Clearance = CapsuleClearance(Outgoing, Incoming);
		const double HandoffDistance = Clearance + Settings.ArrivalTolerance;
		const double EntryDistance = FMath::Max(80.0, Settings.IncomingStartOffset.Size());
		const FVector LocalDirection(Settings.IncomingStartOffset.X, Settings.IncomingStartOffset.Y, 0.0);
		const FVector Direction = Facing.RotateVector(LocalDirection.GetSafeNormal2D(UE_SMALL_NUMBER, FVector::RightVector));
		for (const double Angle : { 0.0, 45.0, -45.0, 90.0, -90.0, 135.0, -135.0, 180.0 })
		{
			const FVector Side = Direction.RotateAngleAxis(Angle, FVector::UpVector);
			FPlacement Candidate;
			if (ResolveStandPoint(Incoming, Navigation, Anchor + Side * HandoffDistance, Settings, Settings.ArrivalTolerance, Candidate.IncomingEnd)
				&& ResolveStandPoint(Incoming, Navigation, Anchor + Side * (HandoffDistance + EntryDistance), Settings, Settings.MaxProjectionDistance, Candidate.IncomingStart)
				&& DistanceToLaneSquared(Outgoing.GetActorLocation(), Candidate.IncomingStart.Center, Candidate.IncomingEnd.Center) >= FMath::Square(Clearance)
				&& HasClearCapsule(Incoming, Candidate.IncomingStart.Center, Candidate.IncomingStart.Center, nullptr, ECR_Block)
				&& HasClearCapsule(Incoming, Candidate.IncomingEnd.Center, Candidate.IncomingEnd.Center, nullptr, ECR_Block)
				&& CanTraverseLane(Incoming, Navigation, Candidate.IncomingStart, Candidate.IncomingEnd))
			{
				Candidate.OutgoingEnd.Center = Outgoing.GetActorLocation();
				Out = Candidate;
				return true;
			}
		}
		return false;
	}

	FVector DriveVelocity(const ABaseCharacter& Character, const FStandPoint& Target, float Speed, float DeltaTime)
	{
		const FVector Offset = Target.Center - Character.GetActorLocation();
		const double StepSpeed = FMath::Min(static_cast<double>(Speed), Offset.Size2D() / FMath::Max(0.004f, DeltaTime));
		return Offset.GetSafeNormal2D() * StepSpeed;
	}

	bool AreSettingsValid(const FCombatPartySwitchSettings& Settings)
	{
		return !Settings.IncomingStartOffset.ContainsNaN() && !Settings.OutgoingEndOffset.ContainsNaN()
			&& FMath::IsFinite(Settings.MaxProjectionDistance) && Settings.MaxProjectionDistance > 0.0f
			&& FMath::IsFinite(Settings.MaxHeightDifference) && Settings.MaxHeightDifference > 0.0f
			&& FMath::IsFinite(Settings.ArrivalTolerance) && Settings.ArrivalTolerance > 0.0f
			&& FMath::IsFinite(Settings.MoveSpeed) && Settings.MoveSpeed > 0.0f
			&& FMath::IsFinite(Settings.EnemyTimeScale) && Settings.EnemyTimeScale >= 0.01f && Settings.EnemyTimeScale <= 1.0f
			&& FMath::IsFinite(Settings.FadeOutDuration) && Settings.FadeOutDuration >= 0.0f
			&& FMath::IsFinite(Settings.FadeInDuration) && Settings.FadeInDuration >= 0.0f
			&& FMath::IsFinite(Settings.Timeout) && Settings.Timeout > Settings.FadeOutDuration + Settings.FadeInDuration;
	}
}

struct FActiveCombatPartySwitch
{
public:
	bool IsDownedHandoff() const { return DeathRequestId.IsValid(); }

	bool ResolvePlacement(const ABaseCharacter& From, const ABaseCharacter& To)
	{
		using namespace UE::IronicRPG::CombatPartySwitch;
		return IsDownedHandoff() ? FindPlacementBesideDownedCharacter(From, To, Anchor, Facing, Settings, Placement)
			: FindPlacement(From, To, Anchor, Facing, Settings, Placement);
	}

	void RefreshEnemyTime(const UPartyCollaborationComponent& Owner)
	{
		if (Settings.EnemyTimeScale >= 1.0f) { return; }
		TArray<AActor*> Enemies;
		Owner.GetPartyCombatCandidates(Enemies);
		const auto Members = Characters->GetPartyMemberInstances();
		Enemies.RemoveAll([&Members](AActor* Enemy) { return Members.Contains(Cast<ABaseCharacter>(Enemy)); });
		const int32 EnemyCount = Enemies.Num();
		for (int32 Index = 0; Index < EnemyCount; ++Index)
		{
			const APawn* Pawn = Cast<APawn>(Enemies[Index]);
			if (auto* EnemyAI = Pawn ? Cast<AAIController>(Pawn->GetController()) : nullptr) { Enemies.AddUnique(EnemyAI); }
		}
		for (auto It = EnemyTimeBefore.CreateIterator(); It; ++It)
		{
			AActor* Enemy = It.Key().Get();
			if (Enemy && Enemies.Contains(Enemy)) { continue; }
			RestoreEnemyTime(Enemy, It.Value());
			It.RemoveCurrent();
		}
		for (AActor* Enemy : Enemies)
		{
			if (EnemyTimeBefore.Contains(Enemy)) { continue; }
			EnemyTimeBefore.Add(Enemy, Enemy->CustomTimeDilation);
			Enemy->CustomTimeDilation *= Settings.EnemyTimeScale;
		}
	}

	void RestoreEnemyTime(AActor* Enemy, float Before) const
	{
		if (Enemy && Enemy->CustomTimeDilation == Before * Settings.EnemyTimeScale) { Enemy->CustomTimeDilation = Before; }
	}

	bool CanAdvance(const UPartyCollaborationComponent& Owner) const
	{
		using UE::IronicRPG::CombatPartySwitch::CanWalkForSwitch;
		const ARPGPlayerController* Player = Controller.Get();
		const ARPGPlayerCameraManager* CameraManager = Camera.Get();
		const UCharacterSubsystem* Party = Characters.Get();
		const ABaseCharacter* From = Outgoing.Get();
		const ABaseCharacter* To = Incoming.Get();
		if (!Player || !CameraManager || !Party || !CameraManager->OwnsCameraControl(&Owner, CameraToken) || Player->IsExclusiveControlActive() ||
			!EnumHasAnyFlags(Player->GetControlMode(), ERPGControlMode::Gameplay) || !CanWalkForSwitch(To) || To->IsPlayerControlled() ||
			Party->GetPlayerCharacter() != From || Party->GetPartyMemberInstanceById(To->GetId()) != To || !Party->CanJoinParty(To->GetId())) { return false; }
		if (!IsDownedHandoff()) { return Player->GetPawn() == From && CanWalkForSwitch(From); }
		return From && From->CombatComponent && From->CombatComponent->IsCharacterDown() && From->CombatComponent->GetDeathPresentationId() == DeathRequestId
			&& (!Player->GetPawn() || Player->GetPawn() == From) && Party->CanPossessLivingPartyMember(*Player, To);
	}

	FCombatPartySwitchContext MakeContext() const
	{
		FCombatPartySwitchContext Context;
		Context.RequestId = Id;
		Context.Outgoing = Outgoing.Get();
		Context.Incoming = Incoming.Get();
		Context.Mode = Mode;
		Context.Reason = IsDownedHandoff() ? ECombatPartySwitchReason::ControlledCharacterDown : ECombatPartySwitchReason::Manual;
		Context.Phase = Phase;
		Context.Anchor = Anchor;
		Context.IncomingStart = Placement.IncomingStart.Center;
		Context.OutgoingEnd = Placement.OutgoingEnd.Center;
		Context.IncomingEnd = Placement.IncomingEnd.Center;
		return Context;
	}

public:
	FGuid Id = FGuid::NewGuid();
	FGuid DeathRequestId;
	TWeakObjectPtr<ABaseCharacter> Outgoing;
	TWeakObjectPtr<ABaseCharacter> Incoming;
	TWeakObjectPtr<ARPGPlayerController> Controller;
	TWeakObjectPtr<ARPGPlayerCameraManager> Camera;
	TWeakObjectPtr<UCharacterControlComponent> CharacterInput;
	TWeakObjectPtr<AAIController> PausedAI;
	TWeakObjectPtr<UBrainComponent> PausedBrain;
	TWeakObjectPtr<UCharacterSubsystem> Characters;
	TWeakObjectPtr<URPGAISubsystem> AI;
	FCombatPartySwitchSettings Settings;
	TMap<TWeakObjectPtr<AActor>, float> EnemyTimeBefore;
	FDelegateHandle CombatContextHandle;
	bool bRefreshEnemyTime = false;
	UE::IronicRPG::CombatPartySwitch::FPlacement Placement;
	UE::IronicRPG::CombatPartySwitch::FSwitchPawnCollision OutgoingCollision;
	UE::IronicRPG::CombatPartySwitch::FSwitchPawnCollision IncomingCollision;
	TOptional<UE::IronicRPG::CombatPartySwitch::FStandPoint> IncomingWaypoint;
	FVector Anchor = FVector::ZeroVector;
	FRotator Facing = FRotator::ZeroRotator;
	FRotator ControlRotation = FRotator::ZeroRotator;
	uint64 CameraToken = 0;
	float Elapsed = 0.0f;
	float PhaseElapsed = 0.0f;
	float FadeInElapsed = 0.0f;
	float StalledTime = 0.0f;
	float Opacity = 1.0f;
	ECombatPartySwitchMode Mode = ECombatPartySwitchMode::Normal;
	ECombatPartySwitchPhase Phase = ECombatPartySwitchPhase::FadeOut;
	bool bInputIgnored = false;
	bool bAccepted = false;
	bool bPresentationReady = false;
	bool bCommitting = false;
	bool bFinishing = false;
};

ECombatPartySwitchRequestResult UPartyCollaborationComponent::RequestCombatPartySwitch(FRPGId TargetId, ECombatPartySwitchMode Mode, FGuid& RequestId)
{
	return RequestCombatPartySwitchInternal(TargetId, Mode, RequestId);
}

ECombatPartySwitchRequestResult UPartyCollaborationComponent::RequestCombatPartySwitchInternal(FRPGId TargetId, ECombatPartySwitchMode Mode, FGuid& RequestId,
	ARPGPlayerController* DownedController, FGuid DeathRequestId)
{
	using namespace UE::IronicRPG::CombatPartySwitch;
	using EResult = ECombatPartySwitchRequestResult;

	RequestId.Invalidate();
	const bool bDowned = DeathRequestId.IsValid();
	ABaseCharacter* Outgoing = Cast<ABaseCharacter>(GetOwner());
	auto* Controller = bDowned ? DownedController : (Outgoing ? Cast<ARPGPlayerController>(Outgoing->GetController()) : nullptr);
	UWorld* World = GetWorld();
	ABaseCharacter* Incoming = nullptr;
	const auto Reject = [&](EResult Result, const TCHAR* Gate)
	{
		const auto Describe = [](const ABaseCharacter* Character)
		{
			const auto* Move = IsValid(Character) ? GetMovement(Character) : nullptr;
			if (!Move) { return GetNameSafe(Character); }
			static const FGameplayTag HitReact = FGameplayTag::RequestGameplayTag(TEXT("Character.State.HitReact"));
			const bool bHit = Character->AbilitySystemComponent && Character->AbilitySystemComponent->HasMatchingGameplayTag(HitReact);
			return FString::Printf(TEXT("%s[%s Hit=%d RootMotion=%d Loc=%s]"), *GetNameSafe(Character),
				*Move->GetMovementName(), bHit, Move->HasRootMotionSources() || Character->IsPlayingRootMotion(), *Character->GetActorLocation().ToCompactString());
		};
		UE_LOG(LogCombatPartySwitch, Log, TEXT("Rejected %s (%s) A=%s Target=%s B=%s"), *UEnum::GetValueAsString(Result), Gate,
			*Describe(Outgoing), *TargetId.ToString(), *Describe(Incoming));
		return Result;
	};
	if (bEndingPartyCollaboration || !HasBegunPlay() || !World || !IsValid(Outgoing) || !Controller || !Controller->HasAuthority() || !Controller->IsLocalController()
		|| Controller->IsExclusiveControlActive() || (!bDowned && Controller->GetPawn() != Outgoing)
		|| !EnumHasAnyFlags(Controller->GetControlMode(), ERPGControlMode::Gameplay))
	{
		return Reject(EResult::Unavailable, TEXT("Controller"));
	}
	URPGAISubsystem* AI = World->GetSubsystem<URPGAISubsystem>();
	if (!AI) { return Reject(EResult::Unavailable, TEXT("WorldSubsystem")); }
	if (ActiveCombatPartySwitch.IsValid() || AI->HasCombatPartySwitch(*Controller)) { return Reject(EResult::Busy, TEXT("ActiveRequest")); }

	UGameInstance* Game = World->GetGameInstance();
	UCharacterSubsystem* Characters = Game ? Game->GetSubsystem<UCharacterSubsystem>() : nullptr;
	Incoming = Characters ? Characters->GetPartyMemberInstanceById(TargetId) : nullptr;
	if (!IsValid(Incoming) || Incoming == Outgoing || Incoming->IsPlayerControlled() || Characters->GetPlayerCharacter() != Outgoing
		|| !Characters->CanJoinParty(TargetId) || Incoming->GetWorld() != World)
	{
		return Reject(EResult::InvalidCharacter, TEXT("PartyMember"));
	}

	if (!bDowned)
	{
		const UCombatSignalSubsystem* Signals = World->GetSubsystem<UCombatSignalSubsystem>();
		const FCombatParticipationInfo Participation = Signals ? Signals->QueryCombatParticipation(Outgoing) : FCombatParticipationInfo();
		if (!Participation.bReady || !(Participation.bInCombatGroup || Participation.bPartyInCombat)) { return Reject(EResult::NotInCombat, TEXT("CombatParticipation")); }
		if (Mode == ECombatPartySwitchMode::Normal && AI->IsNormalSwitchOnCooldown(*Controller)) { return Reject(EResult::OnCooldown, TEXT("Cooldown")); }
		if (!CanWalkForSwitch(Outgoing)) { return Reject(EResult::Unavailable, TEXT("OutgoingWalk")); }
	}
	else if (!Outgoing->CombatComponent || !Outgoing->CombatComponent->IsCharacterDown() || Outgoing->CombatComponent->GetDeathPresentationId() != DeathRequestId ||
		(Controller->GetPawn() && Controller->GetPawn() != Outgoing) || !Characters->CanPossessLivingPartyMember(*Controller, Incoming))
	{
		return Reject(EResult::Unavailable, TEXT("DownedHandoff"));
	}
	const auto* IncomingController = Cast<ARPGAIController>(Incoming->GetController());
	if (!UE::IronicRPG::Combat::IsActorAvailable(Incoming) || !Incoming->IsCharacterDataInitialized()
		|| (IncomingController && IncomingController->IsStoryModeRequested())) { return Reject(EResult::Unavailable, TEXT("IncomingAvailability")); }
	if (!AreSettingsValid(CombatPartySwitchSettings)) { return Reject(EResult::Unavailable, TEXT("Settings")); }

	auto* Camera = Cast<ARPGPlayerCameraManager>(Controller->PlayerCameraManager);
	if (!IsValid(Camera)) { return Reject(EResult::CameraUnavailable, TEXT("CameraManager")); }

	const TSharedRef<FActiveCombatPartySwitch> Switch = MakeShared<FActiveCombatPartySwitch>();
	Switch->Outgoing = Outgoing;
	Switch->Incoming = Incoming;
	Switch->Controller = Controller;
	Switch->Camera = Camera;
	Switch->Characters = Characters;
	Switch->AI = AI;
	Switch->DeathRequestId = DeathRequestId;
	Switch->Mode = Mode;
	Switch->Settings = CombatPartySwitchSettings;
	Switch->Anchor = Outgoing->GetNavAgentLocation();
	Switch->Facing = FRotator(0.0, Outgoing->GetActorRotation().Yaw, 0.0);
	// Choose once, before the staging teleport. Revalidation and recovery use the same request-local offsets.
	const double Lateral = Switch->Facing.UnrotateVector(Incoming->GetActorLocation() - Outgoing->GetActorLocation()).Y;
	const double EntrySide = FMath::Abs(Lateral) <= 1.0
		? (Switch->Settings.IncomingStartOffset.Y > 0.0 ? 1.0 : -1.0)
		: FMath::Sign(Lateral);
	Switch->Settings.IncomingStartOffset.Y = EntrySide * FMath::Abs(Switch->Settings.IncomingStartOffset.Y);
	Switch->Settings.OutgoingEndOffset.Y = -EntrySide * FMath::Abs(Switch->Settings.OutgoingEndOffset.Y);
	Switch->ControlRotation = Controller->GetControlRotation();
	if (!Switch->ResolvePlacement(*Outgoing, *Incoming)) { return Reject(EResult::NoValidPlacement, TEXT("Placement")); }

	ActiveCombatPartySwitch = Switch;
	AI->ClaimCombatPartySwitch(*Controller, *this, Switch->Id);
	Switch->CameraToken = Camera->AcquireCameraControl(this);
	if (!Camera->HoldGameplayView(this, Switch->CameraToken))
	{
		FinishCombatPartySwitch(ECombatPartySwitchResult::Interrupted);
		return Reject(EResult::CameraUnavailable, TEXT("CameraHold"));
	}
	if (ActiveCombatPartySwitch != Switch) { return Reject(EResult::Unavailable, TEXT("CameraCallback")); }
	InterruptSwitchPresentation(Incoming, false);
	if (ActiveCombatPartySwitch != Switch) { return Reject(EResult::Unavailable, TEXT("IncomingInterruptCallback")); }
	if (!IsValid(Outgoing) || !IsValid(Incoming)
		|| !CanWalkForSwitch(Incoming)
		|| (!bDowned && (!CanWalkForSwitch(Outgoing) || !GetMovement(Outgoing)->TryBeginPartySwitchMovement(this, Switch->Id, Switch->Settings.MoveSpeed)))
		|| !GetMovement(Incoming)->TryBeginPartySwitchMovement(this, Switch->Id, Switch->Settings.MoveSpeed))
	{
		FinishCombatPartySwitch(ECombatPartySwitchResult::Interrupted);
		return Reject(EResult::Unavailable, TEXT("MovementOwnership"));
	}

	if (auto* Input = Controller->FindComponentByClass<UCharacterControlComponent>(); Input && !bDowned)
	{
		if (!Input->TrySuppressGameplayInput(this, Switch->Id))
		{
			FinishCombatPartySwitch(ECombatPartySwitchResult::Interrupted);
			return Reject(EResult::Busy, TEXT("InputSuppression"));
		}
		Switch->CharacterInput = Input;
	}
	Controller->SetIgnoreMoveInput(true);
	Controller->SetIgnoreLookInput(true);
	Switch->bInputIgnored = true;
	Controller->FlushPressedKeysForPartySwitch();
	if (ActiveCombatPartySwitch != Switch) { return Reject(EResult::Unavailable, TEXT("FlushInputCallback")); }

	if (auto* IncomingAI = Cast<AAIController>(Incoming->GetController()))
	{
		if (UBrainComponent* Brain = IncomingAI->GetBrainComponent(); Brain && !Brain->IsPaused())
		{
			Switch->PausedAI = IncomingAI;
			Switch->PausedBrain = Brain;
			Brain->PauseLogic(TEXT("Combat party switch"));
		}
		IncomingAI->StopMovement();
	}
	if (ActiveCombatPartySwitch != Switch) { return Reject(EResult::Unavailable, TEXT("AIPauseCallback")); }
	if (!Switch->CanAdvance(*this))
	{
		FinishCombatPartySwitch(ECombatPartySwitchResult::Interrupted);
		return Reject(EResult::Unavailable, TEXT("CanAdvance"));
	}

	if (!bDowned) { Switch->OutgoingCollision.Begin(*Outgoing->GetCapsuleComponent()); }
	if (ActiveCombatPartySwitch != Switch) { return Reject(EResult::Unavailable, TEXT("OutgoingCollisionCallback")); }
	Switch->IncomingCollision.Begin(*Incoming->GetCapsuleComponent());
	if (ActiveCombatPartySwitch != Switch) { return Reject(EResult::Unavailable, TEXT("IncomingCollisionCallback")); }
	RequestId = Switch->Id;
	Switch->bAccepted = true;
	UE_LOG(LogCombatPartySwitch, Log, TEXT("Accepted %s A=%s B=%s Reason=%s"), *Switch->Id.ToString(), *GetNameSafe(Outgoing),
		*GetNameSafe(Incoming), *UEnum::GetValueAsString(Switch->MakeContext().Reason));
	if (Switch->Settings.EnemyTimeScale < 1.0f)
	{
		Switch->RefreshEnemyTime(*this);
		auto* CombatSignals = World->GetSubsystem<UCombatSignalSubsystem>();
		Switch->CombatContextHandle = CombatSignals->OnCombatContextChanged.AddLambda([Switch]() { Switch->bRefreshEnemyTime = true; });
	}
	RefreshPartyTick();
	PublishCombatPartySwitchPhase(*Switch);
	if (ActiveCombatPartySwitch == Switch) { PublishCombatPartySwitchOpacity(*Switch, Switch->Opacity); }
	return EResult::Accepted;
}

void UPartyCollaborationComponent::PublishCombatPartySwitchPhase(const FActiveCombatPartySwitch& Switch)
{
	const FCombatPartySwitchContext Context = Switch.MakeContext();
	OnCombatPartySwitchPhaseChanged.Broadcast(Context);
	if (ActiveCombatPartySwitch.Get() == &Switch)
	{
		if (auto* AI = Switch.AI.Get()) { AI->PresentCombatPartySwitchPhase(Switch.Controller.Get(), Context); }
	}
}

void UPartyCollaborationComponent::PublishCombatPartySwitchOpacity(const FActiveCombatPartySwitch& Switch, float Opacity)
{
	const FCombatPartySwitchContext Context = Switch.MakeContext();
	OnCombatPartySwitchOpacityChanged.Broadcast(Context, Opacity);
	if (ActiveCombatPartySwitch.Get() == &Switch)
	{
		if (auto* AI = Switch.AI.Get()) { AI->PresentCombatPartySwitchOpacity(Switch.Controller.Get(), Context, Opacity); }
	}
}

bool UPartyCollaborationComponent::NotifyCombatPartySwitchPresentationReady(FGuid RequestId)
{
	const auto& Switch = ActiveCombatPartySwitch;
	if (!Switch || Switch->Id != RequestId || Switch->Mode != ECombatPartySwitchMode::Special || Switch->bFinishing) { return false; }
	Switch->bPresentationReady = true;
	return true;
}

bool UPartyCollaborationComponent::CancelCombatPartySwitch(FGuid RequestId)
{
	const auto& Switch = ActiveCombatPartySwitch;
	if (!Switch || Switch->Id != RequestId || Switch->bCommitting || Switch->bFinishing) { return false; }
	FinishCombatPartySwitch(ECombatPartySwitchResult::Interrupted);
	return true;
}

bool UPartyCollaborationComponent::IsCombatPartySwitchParticipant() const
{
	const auto* Movement = UE::IronicRPG::CombatPartySwitch::GetMovement(Cast<ABaseCharacter>(GetOwner()));
	return Movement && Movement->HasPartySwitchMovement();
}

void UPartyCollaborationComponent::TickCombatPartySwitch(float DeltaTime)
{
	using namespace UE::IronicRPG::CombatPartySwitch;

	const TSharedPtr<FActiveCombatPartySwitch> Switch = ActiveCombatPartySwitch;
	if (!Switch || Switch->bFinishing || Switch->bCommitting) { return; }
	const bool bDowned = Switch->IsDownedHandoff();
	if (!bDowned) { InterruptSwitchPresentation(Switch->Outgoing.Get(), true); }
	if (ActiveCombatPartySwitch != Switch) { return; }
	InterruptSwitchPresentation(Switch->Incoming.Get(), false);
	if (ActiveCombatPartySwitch != Switch) { return; }
	if (!Switch->CanAdvance(*this))
	{
		FinishCombatPartySwitch(ECombatPartySwitchResult::Interrupted);
		return;
	}

	ABaseCharacter* Outgoing = Switch->Outgoing.Get();
	ABaseCharacter* Incoming = Switch->Incoming.Get();
	const FCombatPartySwitchSettings& Settings = Switch->Settings;
	if (Switch->bRefreshEnemyTime)
	{
		Switch->bRefreshEnemyTime = false;
		Switch->RefreshEnemyTime(*this);
	}
	Switch->Elapsed += DeltaTime;
	Switch->PhaseElapsed += DeltaTime;
	if (Switch->Elapsed >= Settings.Timeout)
	{
		UE_LOG(LogCombatPartySwitch, Warning, TEXT("Switch %s timed out in %s after %.2fs. %s at %s -> %s, %s at %s -> %s."),
			*Switch->Id.ToString(), *UEnum::GetValueAsString(Switch->Phase), Switch->Elapsed,
			*GetNameSafe(Outgoing), *Outgoing->GetActorLocation().ToCompactString(), *Switch->Placement.OutgoingEnd.Center.ToCompactString(),
			*GetNameSafe(Incoming), *Incoming->GetActorLocation().ToCompactString(), *Switch->Placement.IncomingEnd.Center.ToCompactString());
		FinishCombatPartySwitch(ECombatPartySwitchResult::TimedOut);
		return;
	}

	const auto SetOpacity = [&](float Opacity)
	{
		if (Opacity != Switch->Opacity)
		{
			Switch->Opacity = Opacity;
			PublishCombatPartySwitchOpacity(*Switch, Opacity);
		}
		return ActiveCombatPartySwitch == Switch;
	};

	if (Switch->Phase == ECombatPartySwitchPhase::FadeOut)
	{
		const float Alpha = Settings.FadeOutDuration > 0.0f ? FMath::Clamp(Switch->PhaseElapsed / Settings.FadeOutDuration, 0.0f, 1.0f) : 1.0f;
		if (!SetOpacity(1.0f - Alpha) || Alpha < 1.0f) { return; }
		if (!Switch->CanAdvance(*this))
		{
			FinishCombatPartySwitch(ECombatPartySwitchResult::Interrupted);
			return;
		}
		if (FVector::Dist2D(Outgoing->GetNavAgentLocation(), Switch->Anchor) > Settings.ArrivalTolerance
			|| !Switch->ResolvePlacement(*Outgoing, *Incoming)
			|| !Incoming->TeleportTo(Switch->Placement.IncomingStart.Center, Switch->Facing, false, true))
		{
			FinishCombatPartySwitch(ECombatPartySwitchResult::Blocked);
			return;
		}
		if (ActiveCombatPartySwitch != Switch) { return; }
		if (URPGAISubsystem* AI = Switch->AI.Get()) { AI->RestoreSeparatedPlayerPassagePairs(); }
		Switch->Phase = ECombatPartySwitchPhase::Move;
		Switch->PhaseElapsed = 0.0f;
		PublishCombatPartySwitchPhase(*Switch);
		return;
	}

	FPlacement& Placement = Switch->Placement;
	const double LaneClearanceSquared = FMath::Square(CapsuleClearance(*Outgoing, *Incoming));
	const auto IsIncomingLaneClear = [&](const FStandPoint& Target)
	{
		return DistanceToLaneSquared(Outgoing->GetActorLocation(), Incoming->GetActorLocation(), Target.Center) >= LaneClearanceSquared;
	};
	if (Switch->IncomingWaypoint && (FVector::DistSquared2D(Incoming->GetActorLocation(), Switch->IncomingWaypoint->Center) <= 1.0
		|| (IsIncomingLaneClear(Placement.IncomingEnd) && CanFollowLane(*Incoming, Placement.IncomingEnd, Settings))))
	{
		Switch->IncomingWaypoint.Reset();
	}
	const FStandPoint& IncomingTarget = Switch->IncomingWaypoint ? Switch->IncomingWaypoint.GetValue() : Placement.IncomingEnd;
	const bool bOutgoingArrived = bDowned || HasArrived(*Outgoing, Placement.OutgoingEnd, Settings);
	const bool bIncomingArrived = !Switch->IncomingWaypoint && HasArrived(*Incoming, Placement.IncomingEnd, Settings);
	const ECollisionResponse IncomingResponse = Switch->IncomingCollision.Responses.GetResponse(ECC_Pawn);
	const auto CanStandAfterSwitch = [](const ABaseCharacter& Character, const FStandPoint& Goal, bool bArrived, ECollisionResponse Response)
	{
		const FVector Position = bArrived ? Character.GetActorLocation() : Goal.Center;
		return HasClearCapsule(Character, Position, Position, nullptr, Response);
	};
	const bool bExitFree = bDowned || IsExitClear(*Outgoing, bOutgoingArrived ? Outgoing->GetActorLocation() : Placement.OutgoingEnd.Center, 4.0);
	const bool bHandoffFree = CanStandAfterSwitch(*Incoming, Placement.IncomingEnd, bIncomingArrived, IncomingResponse);
	const bool bLaneClear = IsIncomingLaneClear(IncomingTarget);
	const bool bMoveOutgoing = !bOutgoingArrived && bExitFree && CanFollowLane(*Outgoing, Placement.OutgoingEnd, Settings);
	const bool bMoveIncoming = !bIncomingArrived && bHandoffFree && bLaneClear && CanFollowLane(*Incoming, IncomingTarget, Settings);

	if ((!bDowned && !GetMovement(Outgoing)->SetPartySwitchVelocity(this, Switch->Id,
			bMoveOutgoing ? DriveVelocity(*Outgoing, Placement.OutgoingEnd, Settings.MoveSpeed, DeltaTime) : FVector::ZeroVector))
		|| !GetMovement(Incoming)->SetPartySwitchVelocity(this, Switch->Id,
			bMoveIncoming ? DriveVelocity(*Incoming, IncomingTarget, Settings.MoveSpeed, DeltaTime) : FVector::ZeroVector))
	{
		FinishCombatPartySwitch(ECombatPartySwitchResult::Blocked);
		return;
	}

	// Briefly yield to passing actors, then look for another clear route if neither character can make progress.
	const bool bMoving = (bMoveOutgoing && !Outgoing->GetVelocity().IsNearlyZero())
		|| (bMoveIncoming && !Incoming->GetVelocity().IsNearlyZero());
	Switch->StalledTime = bMoving ? 0.0f : Switch->StalledTime + DeltaTime;
	constexpr float LaneRecoveryDelay = 0.25f;
	if (Switch->StalledTime >= LaneRecoveryDelay)
	{
		Switch->StalledTime = 0.0f;
		if (!bDowned && (!bOutgoingArrived || !bExitFree || (bIncomingArrived && !bLaneClear)))
		{
			if (FindAnotherExit(*Outgoing, *Incoming, Switch->Anchor, Switch->Facing, Settings, Placement.IncomingEnd, Placement.OutgoingEnd)) { return; }
		}
		else if ((!bIncomingArrived || !bHandoffFree) && !bMoveIncoming)
		{
			if (bHandoffFree && FindIncomingDetour(*Incoming, *Outgoing, Settings, Placement.IncomingEnd, Switch->IncomingWaypoint)) { return; }
			if (Switch->Mode == ECombatPartySwitchMode::Normal
				&& FindNearbyHandoff(*Incoming, *Outgoing, Switch->Anchor, Settings, Placement.IncomingEnd, IncomingResponse))
			{
				Switch->IncomingWaypoint.Reset();
				return;
			}
		}
	}


	if (bMoveIncoming || bIncomingArrived) { Switch->FadeInElapsed += DeltaTime; }
	const float Alpha = Settings.FadeInDuration > 0.0f ? FMath::Clamp(Switch->FadeInElapsed / Settings.FadeInDuration, 0.0f, 1.0f) : 1.0f;
	if (!SetOpacity(Alpha) || Alpha < 1.0f || !bOutgoingArrived || !bIncomingArrived || !bLaneClear || !bExitFree || !bHandoffFree) { return; }
	if (Switch->Mode == ECombatPartySwitchMode::Special && !Switch->bPresentationReady)
	{
		if (Switch->Phase != ECombatPartySwitchPhase::AwaitingPresentation)
		{
			Switch->Phase = ECombatPartySwitchPhase::AwaitingPresentation;
			PublishCombatPartySwitchPhase(*Switch);
		}
		return;
	}

	if (!Switch->CanAdvance(*this)
		|| !HasArrived(*Incoming, Placement.IncomingEnd, Settings)
		|| !CanStandAfterSwitch(*Incoming, Placement.IncomingEnd, true, IncomingResponse)
		|| (!bDowned && (!HasArrived(*Outgoing, Placement.OutgoingEnd, Settings) || !IsExitClear(*Outgoing, Outgoing->GetActorLocation(), 4.0))))
	{
		FinishCombatPartySwitch(ECombatPartySwitchResult::Interrupted);
		return;
	}
	bool bCommitted;
	{
		TGuardValue<bool> Committing(Switch->bCommitting, true);
		ARPGPlayerController* Controller = Switch->Controller.Get();
		TGuardValue<bool> AutoCamera(Controller->bAutoManageActiveCameraTarget, false);
		URPGAISubsystem* AI = Switch->AI.Get();
		bCommitted = bDowned ? (AI && AI->TryCommitDownedPartySwitch(*Controller, *Outgoing, *Incoming, Switch->DeathRequestId, Switch->ControlRotation))
			: Switch->Characters->TryCommitPartyPossession(*Controller, Incoming->GetInstanceId(), Switch->ControlRotation, Outgoing);
		if (bCommitted && !bDowned && Switch->Mode == ECombatPartySwitchMode::Normal && AI)
		{
			AI->StartNormalSwitchCooldown(*Controller);
		}
	}
	if (ActiveCombatPartySwitch != Switch) { return; }
	if (bCommitted)
	{
		Switch->Phase = ECombatPartySwitchPhase::Committed;
		TGuardValue<bool> PublishingCommit(Switch->bCommitting, true);
		PublishCombatPartySwitchPhase(*Switch);
	}
	FinishCombatPartySwitch(bCommitted ? ECombatPartySwitchResult::Completed : ECombatPartySwitchResult::Interrupted);
}

void UPartyCollaborationComponent::FinishCombatPartySwitch(ECombatPartySwitchResult Result)
{
	using namespace UE::IronicRPG::CombatPartySwitch;

	const TSharedPtr<FActiveCombatPartySwitch> Switch = ActiveCombatPartySwitch;
	if (!Switch || Switch->bFinishing) { return; }
	Switch->bFinishing = true;
	if (Switch->bAccepted)
	{
		UE_LOG(LogCombatPartySwitch, Log, TEXT("Finished %s Result=%s Phase=%s Elapsed=%.2f"), *Switch->Id.ToString(),
			*UEnum::GetValueAsString(Result), *UEnum::GetValueAsString(Switch->Phase), Switch->Elapsed);
	}
	if (UCombatSignalSubsystem* Signals = GetWorld() ? GetWorld()->GetSubsystem<UCombatSignalSubsystem>() : nullptr)
	{
		Signals->OnCombatContextChanged.Remove(Switch->CombatContextHandle);
	}
	for (const auto& Entry : Switch->EnemyTimeBefore) { Switch->RestoreEnemyTime(Entry.Key.Get(), Entry.Value); }
	// A cancellation or possession callback can leave a pawn inside the outgoing capsule after the last movement check.
	if (ABaseCharacter* From = Switch->Outgoing.Get(); !Switch->IsDownedHandoff() && Switch->bAccepted && From && GetWorld() && !GetWorld()->bIsTearingDown
		&& !From->IsActorBeingDestroyed() && UE::IronicRPG::Combat::IsActorAvailable(From) && !IsExitClear(*From, From->GetActorLocation(), 0.0))
	{
		const FNavigationQuery Nav(*From);
		FStandPoint Start;
		if (ResolveLaneStart(*From, Nav, Switch->Settings, Start))
		{
			FindCloseExit(From->GetNavAgentLocation(), From->GetCapsuleComponent()->GetScaledCapsuleRadius(), [&](const FVector& Feet)
			{
				FStandPoint Safe;
				return ResolveStandPoint(*From, Nav, Feet, Switch->Settings, Switch->Settings.ArrivalTolerance, Safe)
					&& IsExitClear(*From, Safe.Center, 4.0) && CanTraverseLane(*From, Nav, Start, Safe)
					&& From->TeleportTo(Safe.Center, From->GetActorRotation(), false, true);
			});
		}
	}
	Switch->OutgoingCollision.Restore();
	Switch->IncomingCollision.Restore();
	ABaseCharacter* Outgoing = Switch->Outgoing.Get();
	ABaseCharacter* Incoming = Switch->Incoming.Get();
	ARPGPlayerController* Controller = Switch->Controller.Get();

	TArray<ABaseCharacter*, TInlineAllocator<2>> ReleasedParticipants;
	for (ABaseCharacter* Participant : { Outgoing, Incoming })
	{
		if (auto* Movement = GetMovement(Participant); Movement && Movement->EndPartySwitchMovement(this, Switch->Id))
		{
			ReleasedParticipants.Add(Participant);
		}
	}
	if (auto* Camera = Switch->Camera.Get())
	{
		if (Controller) { Camera->ResumeGameplayView(this, Switch->CameraToken, Controller->GetPawnOrSpectator()); }
		Camera->ReleaseCameraControl(this, Switch->CameraToken);
	}
	if (Controller && Switch->bInputIgnored)
	{
		Controller->SetIgnoreMoveInput(false);
		Controller->SetIgnoreLookInput(false);
	}
	if (auto* Input = Switch->CharacterInput.Get()) { Input->ReleaseGameplayInputSuppression(this, Switch->Id); }

	const UWorld* World = GetWorld();
	if (World && !World->bIsTearingDown)
	{
		if (AAIController* AI = Switch->PausedAI.Get(); AI && (!AI->GetPawn() || AI->GetPawn() == Incoming))
		{
			if (UBrainComponent* Brain = Switch->PausedBrain.Get(); Brain && Brain->IsPaused()) { Brain->ResumeLogic(TEXT("Combat party switch ended")); }
		}
		for (ABaseCharacter* Participant : ReleasedParticipants)
		{
			if (UE::IronicRPG::Combat::IsActorAvailable(Participant) && !Participant->IsActorBeingDestroyed())
			{
				if (auto* AI = Cast<ARPGAIController>(Participant->GetController())) { AI->StartCharacterStateTree(); }
			}
		}
	}

	if (Switch->bAccepted && Switch->Opacity < 1.0f)
	{
		PublishCombatPartySwitchOpacity(*Switch, 1.0f);
	}
	if (URPGAISubsystem* AI = Switch->AI.Get())
	{
		AI->RestoreDownedSwitchMeshes(Switch->Id);
		AI->ReleaseCombatPartySwitch(Switch->Controller, *this, Switch->Id);
	}
	ActiveCombatPartySwitch.Reset();
	RefreshPartyTick();
	if (!bEndingPartyCollaboration && FollowRole == EPartyFollowRole::Leader && Switch->bAccepted) { ResetTrajectory(); }
	if (Switch->bAccepted)
	{
		const FCombatPartySwitchContext Context = Switch->MakeContext();
		if (auto* AI = Switch->AI.Get()) { AI->HandleDownedCombatSwitchFinished(Context); }
		OnCombatPartySwitchFinished.Broadcast(Context, Result);
		if (auto* AI = Switch->AI.Get()) { AI->PresentCombatPartySwitchFinished(Switch->Controller.Get(), Context, Result); }
	}
}
