// Copyright Ironic Studio. All Rights Reserved.


#include "RPGAISubsystem.h"
#include "FollowLocationTracker.h"
#include "Kismet/GameplayStatics.h"

#include "PartyFollow/PartyFollowFormation.h"

#include "Characters/BaseCharacter.h"
#include "CharacterSubsystem.h"
#include "Controllers/RPGPlayerController.h"

void URPGAISubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

}

void URPGAISubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);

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
	Super::Deinitialize();

}

void URPGAISubsystem::OnControlledCharacterChanged(const ABaseCharacter* NewCharacter, const ABaseCharacter* OldCharacter)
{
	const bool bIsControlledCharacterSwitch = OldCharacter && OldCharacter != NewCharacter;
	ConfigurePartyFollow(NewCharacter, bIsControlledCharacterSwitch);
}

void URPGAISubsystem::ConfigurePartyFollow(
	const ABaseCharacter* LeaderCharacter,
	bool bWaitForFormationActivation)
{
	if (!LeaderCharacter)
	{
		return;
	}

	UCharacterSubsystem* CharacterSubsystem = UGameplayStatics::GetGameInstance(this)->GetSubsystem<UCharacterSubsystem>();
	if (!CharacterSubsystem) { return; }
	TArray<AActor*> Members;
	for (ABaseCharacter* Member : CharacterSubsystem->GetPartyMemberInstances()) { Members.Add(Member); }
	UE::IronicRPG::PartyFollow::ConfigureFormation(LeaderCharacter, Members, bWaitForFormationActivation);
}
