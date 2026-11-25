// Copyright Ironic Studio. All Rights Reserved.
#pragma once

#include "Characters/BaseCharacter.h"
#include "Characters/Components/CharacterStandbyComponent.h"
#include "Characters/Components/CombatComponent.h"
#include "CharacterStandbyTestTypes.generated.h"

UCLASS()
class UCharacterStandbyTestComponent : public UCharacterStandbyComponent
{
	GENERATED_BODY()

public:
	void Configure(FGameplayTag Tag, float Min = 0.1f, float Max = 0.1f)
	{
		StandbyAnimTag = Tag;
		MinStandbyInterval = Min;
		MaxStandbyInterval = Max;
		StandbyBlendOutTime = 0.f;
	}
	const FGameplayTagQuery& GetRequiredRules() const { return RequiredTags; }
	const FGameplayTagQuery& GetBlockedRules() const { return BlockedTags; }
};

UCLASS()
class ACharacterStandbyTestCharacter : public ABaseCharacter
{
	GENERATED_BODY()

public:
	ACharacterStandbyTestCharacter(const FObjectInitializer& Initializer) : Super(Initializer)
	{
		CombatComponent = CreateDefaultSubobject<UCombatComponent>(TEXT("TestCombat"));
		Standby = CreateDefaultSubobject<UCharacterStandbyTestComponent>(TEXT("TestStandby"));
	}
	virtual void PreloadAnimData(TFunction<void()> Callback) override { Callback(); }

public:
	UPROPERTY()
	TObjectPtr<UCharacterStandbyTestComponent> Standby;
};
