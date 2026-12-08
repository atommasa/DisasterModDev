// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "AbilitySystemInterface.h"
#include "GameFramework/PlayerState.h"
#include "RPGPlayerState.generated.h"

class URPGAbilitySystemComponent;
class URPGAttributeSet;

/** Owns the ability state shared across a player's pawns. */
UCLASS(Blueprintable)
class RPGCORE_API ARPGPlayerState : public APlayerState, public IAbilitySystemInterface
{
	GENERATED_BODY()

public:
	virtual UAbilitySystemComponent* GetAbilitySystemComponent() const override;

public:
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Attributes")
	TArray<TSubclassOf<URPGAttributeSet>> AttributeSets;

protected:
	virtual void PreInitializeComponents() override;
	virtual void PostInitializeComponents() override;

private:
	UPROPERTY(Transient)
	TObjectPtr<URPGAbilitySystemComponent> SharedAbilitySystemComponent;
};
