// Copyright Ironic Studio. All Rights Reserved.
#include "Characters/Components/CharacterAbilitySystemComponent.h"
#include "Abilities/RPGGameplayAbility.h"
#include "AbilitySystemBlueprintLibrary.h"
#include "Characters/CombatActorValidation.h"
#include "UObject/StrongObjectPtr.h"

bool URPGAbilitySystemComponent::TryActivateAbilityWithTarget(FRPGId AbilityId, const FAbilityTargetContext& Target, FGuid RequestId)
{
	const FAbilityData* Data = LearnedAbilities.Find(AbilityId);
	FGameplayAbilitySpec* Spec = Data ? FindAbilitySpecFromHandle(Data->AbilitySpecHandle) : nullptr;
	AActor* Avatar = AbilityActorInfo.IsValid() ? AbilityActorInfo->AvatarActor.Get() : nullptr;
	if (!Avatar || !Avatar->HasAuthority() || !CanUseAbilityByAI(AbilityId) || !Spec || !Spec->Ability || Spec->IsActive()
		|| Spec->PendingRemove || !Spec->Ability->IsA<URPGGameplayAbility>()
		|| (Spec->Ability->GetInstancingPolicy() != EGameplayAbilityInstancingPolicy::InstancedPerActor
		&& Spec->Ability->GetInstancingPolicy() != EGameplayAbilityInstancingPolicy::InstancedPerExecution)
		|| (Target.Mode != EAbilityTargetMode::Actor && Target.Mode != EAbilityTargetMode::NoExternalTarget)
		|| !UE::IronicRPG::Combat::IsActorAvailable(Avatar)
		|| (Target.Mode == EAbilityTargetMode::Actor && (!UE::IronicRPG::Combat::IsActorAvailable(Target.Actor)
			|| Target.Actor->GetWorld() != Avatar->GetWorld()))
		|| (Target.Mode == EAbilityTargetMode::NoExternalTarget && Target.Actor)) { return false; }
	TStrongObjectPtr<UAbilityActivationTargetContext> Envelope(NewObject<UAbilityActivationTargetContext>(this));
	Envelope->Target = Target;
	Envelope->RequestId = RequestId.IsValid() ? RequestId : FGuid::NewGuid();
	Envelope->Avatar = Avatar;
	Envelope->ActorInfoGeneration = GetActorInfoGeneration();
	Envelope->Spec = Spec->Handle;
	FGameplayEventData Event;
	Event.OptionalObject = Envelope.Get();
	Event.Instigator = Avatar;
	Event.Target = Target.Actor;
	GetOwnedGameplayTags(Event.InstigatorTags);
	if (auto* TargetASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(Target.Actor)) { TargetASC->GetOwnedGameplayTags(Event.TargetTags); }
	return InternalTryActivateAbility(Spec->Handle, FPredictionKey(), nullptr, nullptr, &Event);
}

bool URPGGameplayAbility::IsActivationForRequest(FGuid RequestId) const
{
	const auto* Envelope = Cast<UAbilityActivationTargetContext>(CurrentEventData.OptionalObject);
	return RequestId.IsValid() && Envelope && Envelope->RequestId == RequestId && Envelope->Spec == GetCurrentAbilitySpecHandle();
}

void URPGAbilitySystemComponent::InitAbilityActorInfo(AActor* InOwnerActor, AActor* InAvatarActor)
{
	CancelAllInputEvents();
	++ActorInfoGeneration;
	Super::InitAbilityActorInfo(InOwnerActor, InAvatarActor);
}

void URPGAbilitySystemComponent::ClearActorInfo()
{
	CancelAllInputEvents();
	++ActorInfoGeneration;
	Super::ClearActorInfo();
}
