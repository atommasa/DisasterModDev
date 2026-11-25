// Copyright Ironic Studio. All Rights Reserved.
#include "Characters/CombatActorValidation.h"
#include "Characters/Components/CombatComponent.h"
#include "AbilitySystemComponent.h"
#include "GameFramework/Actor.h"

bool UE::IronicRPG::Combat::IsActorAvailable(const AActor* Actor)
{
	if (!IsValid(Actor) || Actor->IsActorBeingDestroyed()) { return false; }
	const UCombatComponent* Combat = Actor->FindComponentByClass<UCombatComponent>();
	if (Combat && (Combat->IsDeathRequested() || Combat->IsCharacterDead())) { return false; }
	const UAbilitySystemComponent* ASC = Actor->FindComponentByClass<UAbilitySystemComponent>();
	static const FGameplayTag Dead = FGameplayTag::RequestGameplayTag(TEXT("Character.State.Dead"));
	static const FGameplayTag Dying = FGameplayTag::RequestGameplayTag(TEXT("Character.State.Dying"));
	return !ASC || (!ASC->HasMatchingGameplayTag(Dead) && !ASC->HasMatchingGameplayTag(Dying));
}
