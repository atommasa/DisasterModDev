// Copyright Ironic Studio. All Rights Reserved.

#include "Player/RPGPlayerState.h"

#include "Abilities/RPGAbilitySystemComponent.h"
#include "Characters/Attributes/RPGAttributeSet.h"
#include "Engine/World.h"

UAbilitySystemComponent* ARPGPlayerState::GetAbilitySystemComponent() const
{
	return SharedAbilitySystemComponent ? SharedAbilitySystemComponent.Get() : FindComponentByClass<URPGAbilitySystemComponent>();
}

void ARPGPlayerState::PreInitializeComponents()
{
	Super::PreInitializeComponents();

	SharedAbilitySystemComponent = FindComponentByClass<URPGAbilitySystemComponent>();
	if (!SharedAbilitySystemComponent && GetWorld()->IsGameWorld())
	{
		SharedAbilitySystemComponent = NewObject<URPGAbilitySystemComponent>(this, TEXT("AbilitySystemComp"));
		AddInstanceComponent(SharedAbilitySystemComponent);
		SharedAbilitySystemComponent->RegisterComponent();
	}
}

void ARPGPlayerState::PostInitializeComponents()
{
	// Register the configured sets before APlayerState makes this instance available through GameState.
	if (HasAuthority() && GetWorld()->IsGameWorld() && SharedAbilitySystemComponent)
	{
		for (const TSubclassOf<URPGAttributeSet>& AttributeClass : AttributeSets)
		{
			if (!AttributeClass || AttributeClass->HasAnyClassFlags(CLASS_Abstract) || SharedAbilitySystemComponent->GetAttributeSet(AttributeClass))
			{
				continue;
			}

			URPGAttributeSet* Attributes = NewObject<URPGAttributeSet>(this, AttributeClass);
			SharedAbilitySystemComponent->AddSpawnedAttribute(Attributes);
			Attributes->BindAttributeChangedDelegates(SharedAbilitySystemComponent);
		}
	}

	Super::PostInitializeComponents();
}
