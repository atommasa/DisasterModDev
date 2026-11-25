// Copyright Ironic Studio. All Rights Reserved.
#pragma once
#include "Characters/BaseCharacter.h"
#include "Characters/Components/CombatComponent.h"
#include "AbilitySystemComponent.h"
#include "CombatGroupTestTypes.generated.h"

UCLASS()
class ACombatGroupTestCharacter : public ABaseCharacter
{
	GENERATED_BODY()
public:
	ACombatGroupTestCharacter(const FObjectInitializer& ObjectInitializer) : Super(ObjectInitializer)
	{
		CombatComponent = CreateDefaultSubobject<UCombatComponent>(TEXT("TestCombatComp"));
		AutoPossessAI = EAutoPossessAI::Disabled;
	}
	void SetPartyTestIdentity(FRPGId Id)
	{
		CharacterId = Id;
		PrepareForSubsystemSpawn(false);
		SetCharacterData(FCharacterSaveData());
	}
	virtual void PreloadAnimData(TFunction<void()> Callback) override { Callback(); }
	virtual const FGameplayTag& GetDefaultTeamTag() const override { return TestDefaultTeamTag; }
public:
	FGameplayTag TestDefaultTeamTag;
};

UCLASS()
class UCombatGroupTestListener : public UObject
{
	GENERATED_BODY()
public:
	UFUNCTION()
	void HandleChanged() { ++Notifications; }
public:
	int32 Notifications = 0;
};
