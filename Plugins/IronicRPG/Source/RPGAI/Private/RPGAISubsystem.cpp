// Copyright Ironic Studio. All Rights Reserved.


#include "RPGAISubsystem.h"
#include "AIController.h"
#include "FollowLocationTracker.h"
#include "Kismet/GameplayStatics.h"

#include "PartyFollow/PartyCollaborationComponent.h"
#include "PartyFollow/PartyFollowCapsule.h"
#include "PartyFollow/PartyFollowFormation.h"

#include "Characters/BaseCharacter.h"
#include "Characters/CombatSignalSubsystem.h"
#include "Characters/Components/CombatComponent.h"
#include "Characters/Components/RPGCharacterMovementComponent.h"
#include "CharacterSubsystem.h"
#include "Controllers/RPGPlayerController.h"
#include "Engine/GameInstance.h"
#include "TimerManager.h"

void URPGAISubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

}

void URPGAISubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	if (auto* Signals = InWorld.GetSubsystem<UCombatSignalSubsystem>())
	{
		Signals->OnDeathRequested.AddUObject(this, &ThisClass::OnPartyMemberDeathRequested);
		Signals->OnReviveCompleted.AddUObject(this, &ThisClass::OnPartyMemberReviveCompleted);
	}

	if (UCharacterSubsystem* CharacterSubsystem = UGameplayStatics::GetGameInstance(this)->GetSubsystem<UCharacterSubsystem>())
	{
		CharacterSubsystem->OnPartyConstructed.AddWeakLambda(this, [this, CharacterSubsystem]()
			{
				ConfigurePartyFollow(CharacterSubsystem->GetPlayerCharacter(), true);
			});
	}

	if (ARPGPlayerController* PC = Cast<ARPGPlayerController>(UGameplayStatics::GetPlayerController(this, 0)))
	{
		PC->OnControlledCharacterChanged.AddUniqueDynamic(this, &URPGAISubsystem::OnControlledCharacterChanged);
	}
}

void URPGAISubsystem::Deinitialize()
{
	CancelDownedPartySwitch();
	if (auto* Signals = GetWorld()->GetSubsystem<UCombatSignalSubsystem>())
	{
		Signals->OnDeathRequested.RemoveAll(this);
		Signals->OnReviveCompleted.RemoveAll(this);
	}
	if (PlayerPassageRestoreTimer.IsValid()) { GetWorld()->GetTimerManager().ClearTimer(PlayerPassageRestoreTimer); }
	for (const FPlayerPassagePair& Pair : PlayerPassagePairs)
	{
		Pair.Restore();
	}
	PlayerPassagePairs.Reset();
	CombatPartySwitches.Reset();
	NormalSwitchCooldownEnds.Reset();
	Super::Deinitialize();
}

bool URPGAISubsystem::HasCombatPartySwitch(ARPGPlayerController& Controller) const
{
	const FCombatPartySwitchSlot* Slot = CombatPartySwitches.Find(&Controller);
	return Slot && Slot->Owner.IsValid();
}

bool URPGAISubsystem::IsNormalSwitchOnCooldown(ARPGPlayerController& Controller) const
{
	const double* End = NormalSwitchCooldownEnds.Find(&Controller);
	return End && GetWorld()->GetTimeSeconds() < *End;
}

void URPGAISubsystem::StartNormalSwitchCooldown(ARPGPlayerController& Controller)
{
	const double Now = GetWorld()->GetTimeSeconds();
	for (auto It = NormalSwitchCooldownEnds.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid() || It.Value() <= Now) { It.RemoveCurrent(); }
	}
	if (NormalSwitchCooldown > 0.0f) { NormalSwitchCooldownEnds.Add(&Controller, Now + NormalSwitchCooldown); }
}

void URPGAISubsystem::ClaimCombatPartySwitch(ARPGPlayerController& Controller, UPartyCollaborationComponent& Owner, FGuid RequestId)
{
	CombatPartySwitches.Add(&Controller, { &Owner, RequestId });
}

void URPGAISubsystem::ReleaseCombatPartySwitch(TWeakObjectPtr<ARPGPlayerController> Controller, const UPartyCollaborationComponent& Owner, FGuid RequestId)
{
	const FCombatPartySwitchSlot* Slot = CombatPartySwitches.Find(Controller);
	if (Slot && Slot->Owner.Get(true) == &Owner && Slot->RequestId == RequestId) { CombatPartySwitches.Remove(Controller); }
}

bool URPGAISubsystem::FPlayerPassagePair::Matches(const UCapsuleComponent* First, const UCapsuleComponent* Second) const
{
	return (FirstCapsule.Get() == First && SecondCapsule.Get() == Second) || (FirstCapsule.Get() == Second && SecondCapsule.Get() == First);
}

void URPGAISubsystem::FPlayerPassagePair::Restore() const
{
	UCapsuleComponent* First = FirstCapsule.Get(true);
	UCapsuleComponent* Second = SecondCapsule.Get(true);
	if (bOwnsFirstIgnore && IsValid(First) && Second) { First->IgnoreComponentWhenMoving(Second, false); }
	if (bOwnsSecondIgnore && IsValid(Second) && First) { Second->IgnoreComponentWhenMoving(First, false); }
}

bool URPGAISubsystem::SetFollowPlayerPassage(UPartyCollaborationComponent& Follow, ACharacter* Player)
{
	UCapsuleComponent* PlayerCapsule = nullptr;
	UCapsuleComponent* FollowerCapsule = nullptr;
	ABaseCharacter* PlayerCharacter = Cast<ABaseCharacter>(Player);
	ABaseCharacter* Follower = Cast<ABaseCharacter>(Follow.GetOwner());
	if (IsValid(PlayerCharacter) && IsValid(Follower) && PlayerCharacter != Follower && Cast<APlayerController>(PlayerCharacter->GetController()))
	{
		UGameInstance* GameInstance = GetWorld()->GetGameInstance();
		const UCharacterSubsystem* Characters = GameInstance ? GameInstance->GetSubsystem<UCharacterSubsystem>() : nullptr;
		if (Characters)
		{
			const TArray<ABaseCharacter*> Members = Characters->GetPartyMemberInstances();
			if (Members.Contains(PlayerCharacter) && Members.Contains(Follower))
			{
				PlayerCapsule = PlayerCharacter->GetCapsuleComponent();
				FollowerCapsule = Follower->GetCapsuleComponent();
			}
		}
	}

	FPlayerPassagePair* Current = PlayerPassagePairs.FindByPredicate([&Follow](const FPlayerPassagePair& Pair)
	{
		return Pair.Follow.Get(true) == &Follow;
	});
	const bool bPassage = PlayerCapsule && FollowerCapsule;
	if (Current && bPassage && Current->Matches(PlayerCapsule, FollowerCapsule)) { return true; }
	if (Current) { Current->Follow.Reset(); }
	if (!bPassage)
	{
		if (Current) { RestoreSeparatedPlayerPassagePairs(); }
		return false;
	}

	FPlayerPassagePair* Pair = PlayerPassagePairs.FindByPredicate([PlayerCapsule, FollowerCapsule](const FPlayerPassagePair& Entry)
	{
		return Entry.Matches(PlayerCapsule, FollowerCapsule);
	});
	if (!Pair)
	{
		Pair = &PlayerPassagePairs.AddDefaulted_GetRef();
		Pair->FirstCapsule = PlayerCapsule;
		Pair->SecondCapsule = FollowerCapsule;
		Pair->bOwnsFirstIgnore = !PlayerCapsule->GetMoveIgnoreComponents().Contains(FollowerCapsule);
		Pair->bOwnsSecondIgnore = !FollowerCapsule->GetMoveIgnoreComponents().Contains(PlayerCapsule);
		PlayerCapsule->IgnoreComponentWhenMoving(FollowerCapsule, true);
		FollowerCapsule->IgnoreComponentWhenMoving(PlayerCapsule, true);
	}

	// A possession change can reverse the same pair before either capsule has cleared it.
	Pair->Follow = &Follow;
	RestoreSeparatedPlayerPassagePairs();
	return true;
}

void URPGAISubsystem::RestoreSeparatedPlayerPassagePairs()
{
	bool bWaitForSeparation = false;
	PlayerPassagePairs.RemoveAllSwap([&bWaitForSeparation](const FPlayerPassagePair& Pair)
	{
		const UCapsuleComponent* First = Pair.FirstCapsule.Get();
		const UCapsuleComponent* Second = Pair.SecondCapsule.Get();
		if (First && Second)
		{
			if (Pair.Follow.IsValid()) { return false; }
			if (UE::IronicRPG::PartyFollow::AreCapsulesOverlapping(*First, *Second, 1.0))
			{
				bWaitForSeparation = true;
				return false;
			}
		}
		Pair.Restore();
		return true;
	}, EAllowShrinking::No);

	FTimerManager& Timers = GetWorld()->GetTimerManager();
	if (bWaitForSeparation)
	{
		if (!Timers.TimerExists(PlayerPassageRestoreTimer))
		{
			Timers.SetTimer(PlayerPassageRestoreTimer, this, &URPGAISubsystem::RestoreSeparatedPlayerPassagePairs, 0.05f, true);
		}
	}
	else
	{
		Timers.ClearTimer(PlayerPassageRestoreTimer);
	}
}

void URPGAISubsystem::OnControlledCharacterChanged(const ABaseCharacter* NewCharacter, const ABaseCharacter* OldCharacter)
{
	CancelDownedSwitchAfterOtherPossession(NewCharacter);
	const bool bIsControlledCharacterSwitch = OldCharacter && OldCharacter != NewCharacter;
	ConfigurePartyFollow(NewCharacter, bIsControlledCharacterSwitch);
}

void URPGAISubsystem::ConfigurePartyFollow(
	const ABaseCharacter* LeaderCharacter,
	bool bWaitForFormationActivation)
{
	if (!GetWorld()->GetGameInstance())
	{
		return;
	}

	UCharacterSubsystem* CharacterSubsystem = UGameplayStatics::GetGameInstance(this)->GetSubsystem<UCharacterSubsystem>();
	if (!CharacterSubsystem) { return; }
	TArray<AActor*> Members;
	for (ABaseCharacter* Member : CharacterSubsystem->GetPartyMemberInstances())
	{
		const UCombatComponent* Combat = Member->CombatComponent;
		if (!Combat || (!Combat->IsCharacterDown() && !Combat->IsCharacterReviving())) { Members.Add(Member); }
	}
	for (FPlayerPassagePair& Pair : PlayerPassagePairs)
	{
		const UPartyCollaborationComponent* Follow = Pair.Follow.Get();
		if (!LeaderCharacter || !Follow || !Members.Contains(Follow->GetOwner())) { Pair.Follow.Reset(); }
	}
	RestoreSeparatedPlayerPassagePairs();
	UE::IronicRPG::PartyFollow::ConfigureFormation(LeaderCharacter, Members, bWaitForFormationActivation);
}
