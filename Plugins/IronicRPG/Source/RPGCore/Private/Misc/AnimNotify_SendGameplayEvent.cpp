// Copyright Ironic Studio. All Rights Reserved.


#include "Misc/AnimNotify_SendGameplayEvent.h"
#include "AbilitySystemBlueprintLibrary.h"
#include "Animation/ActiveMontageInstanceScope.h"
#include "Animation/AnimNotifyQueue.h"
#include "Characters/Components/CombatComponent.h"
#include "Components/SkeletalMeshComponent.h"

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_DeathPresentationReady, "Event.Combat.DeathPresentationReady");

void UAnimNotifyState_SendGameplayEvent::NotifyBegin(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, float TotalDuration, const FAnimNotifyEventReference& EventReference)
{
	if (AActor* Owner = MeshComp->GetOwner())
	{
		FGameplayEventData Payload;
		Payload.EventTag = BeginEventTag;
		Payload.OptionalObject = this;
		UAbilitySystemBlueprintLibrary::SendGameplayEventToActor(Owner, BeginEventTag, Payload);
	}
}

void UAnimNotifyState_SendGameplayEvent::NotifyEnd(USkeletalMeshComponent * MeshComp, UAnimSequenceBase * Animation, const FAnimNotifyEventReference & EventReference)
{
	if (AActor* Owner = MeshComp->GetOwner())
	{
		FGameplayEventData Payload;
		Payload.EventTag = EndEventTag;
		Payload.OptionalObject = this;
		UAbilitySystemBlueprintLibrary::SendGameplayEventToActor(Owner, EndEventTag, Payload);
	}
}

void UAnimNotify_SendGameplayEvent::Notify(USkeletalMeshComponent* MeshComp, UAnimSequenceBase* Animation, const FAnimNotifyEventReference& EventReference)
{
	if (const auto* MontageContext = EventReference.GetContextData<UE::Anim::FAnimNotifyMontageInstanceContext>())
	{
		NotifyDeathPresentation(MeshComp, MontageContext->MontageInstanceID);
	}
	if (AActor* Owner = MeshComp->GetOwner())
	{
		FGameplayEventData Payload;
		Payload.EventTag = EventTag;
		Payload.OptionalObject = this;
		UAbilitySystemBlueprintLibrary::SendGameplayEventToActor(Owner, EventTag, Payload);
	}
}

void UAnimNotify_SendGameplayEvent::BranchingPointNotify(FBranchingPointNotifyPayload& BranchingPointPayload)
{
	NotifyDeathPresentation(BranchingPointPayload.SkelMeshComponent, BranchingPointPayload.MontageInstanceID);
	Super::BranchingPointNotify(BranchingPointPayload);
}

void UAnimNotify_SendGameplayEvent::NotifyDeathPresentation(USkeletalMeshComponent* MeshComp, int32 MontageInstanceId) const
{
	AActor* Owner = MeshComp ? MeshComp->GetOwner() : nullptr;
	if (Owner && EventTag == TAG_DeathPresentationReady)
	{
		if (UCombatComponent* Combat = Owner->FindComponentByClass<UCombatComponent>())
		{
			Combat->NotifyDeathPresentationMontage(MeshComp->GetAnimInstance(), MontageInstanceId);
		}
	}
}
