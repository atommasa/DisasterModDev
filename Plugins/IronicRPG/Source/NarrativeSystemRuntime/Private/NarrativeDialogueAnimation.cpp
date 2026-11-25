// Copyright Ironic Studio. All Rights Reserved.

#include "NarrativeDialogueAnimation.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"
#include "GameFramework/Character.h"
#include "UObject/StrongObjectPtr.h"

bool UNarrativeDialogueAnimation::Start(AActor* Actor, const FDialogueAnimationSettings& Settings)
{
	Config = Settings;
	Target = Actor;
	auto Fail = [this](const FString& Message)
	{
		Diagnostic = Message;
		Result = EDialogueAnimationResult::Failed;
		return false;
	};
	if (!IsValid(Actor) || Actor->IsActorBeingDestroyed())
	{
		return Fail(TEXT("Dialogue animation has no valid target actor. Check the node's Target and the Trigger's speaker actor binding."));
	}
	if (IsValid(Actor) && !Actor->IsActorBeingDestroyed())
	{
		if (const auto* Character = Cast<ACharacter>(Actor)) { Mesh = Character->GetMesh(); }
		else
		{
			TArray<USkeletalMeshComponent*> Components;
			Actor->GetComponents(Components);
			if (Components.Num() == 1) { Mesh = Components[0]; }
		}
	}
	AnimInstance = Mesh.IsValid() ? Mesh->GetAnimInstance() : nullptr;
	if (!Mesh.IsValid())
	{
		return Fail(FString::Printf(TEXT("Dialogue animation target '%s' requires a Character main mesh or one unique SkeletalMeshComponent."),
			*Actor->GetName()));
	}
	if (!AnimInstance.IsValid())
	{
		return Fail(FString::Printf(TEXT("Dialogue animation '%s' cannot play on actor '%s', mesh '%s': no AnimInstance. ")
			TEXT("Set Animation Mode to Use Animation Blueprint and assign a compatible Anim Class with the montage's Slot."),
			*Config.Montage.ToSoftObjectPath().ToString(), *Actor->GetName(), *Mesh->GetName()));
	}
	if (Config.Montage.IsNull() || !FMath::IsFinite(Config.PlayRate) || Config.PlayRate <= 0 ||
		!FMath::IsFinite(Config.StartTime) || Config.StartTime < 0 || !FMath::IsFinite(Config.CancelBlendOut) || Config.CancelBlendOut < 0)
	{
		return Fail(TEXT("Dialogue animation requires a montage, positive finite Play Rate and non-negative finite Start Time and Cancel Blend Out."));
	}
	Ticker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UNarrativeDialogueAnimation::Tick));
	if (Config.Montage.IsValid()) { StartLoadedMontage(); }
	else
	{
		const TWeakObjectPtr<UNarrativeDialogueAnimation> WeakThis(this);
		LoadHandle = UAssetManager::GetStreamableManager().RequestAsyncLoad(Config.Montage.ToSoftObjectPath(),
			FStreamableDelegate::CreateLambda([WeakThis]() { if (auto* Self = WeakThis.Get()) { Self->StartLoadedMontage(); } }),
			FStreamableManager::DefaultAsyncLoadPriority, false, true);
		if (LoadHandle) { LoadHandle->StartStalledHandle(); }
		else { Result = EDialogueAnimationResult::Failed; Diagnostic = TEXT("Could not request the dialogue animation asset."); }
	}
	return Result != EDialogueAnimationResult::Failed;
}

void UNarrativeDialogueAnimation::StartLoadedMontage()
{
	if (Result != EDialogueAnimationResult::Running) { return; }
	TStrongObjectPtr<UNarrativeDialogueAnimation> Self(this);
	const auto Loading = MoveTemp(LoadHandle);
	UAnimInstance* Anim = AnimInstance.Get();
	UAnimMontage* Montage = Config.Montage.Get();
	TStrongObjectPtr<UAnimInstance> AnimGuard(Anim);
	TStrongObjectPtr<UAnimMontage> MontageGuard(Montage);
	if (!Target.IsValid() || Target->IsActorBeingDestroyed() || !Mesh.IsValid() || Mesh->GetAnimInstance() != Anim || !Anim || !Montage ||
		!FMath::IsFinite(Montage->GetPlayLength()) || Montage->GetPlayLength() <= 0 ||
		!FMath::IsFinite(Montage->RateScale) || Montage->RateScale <= 0 ||
		Config.StartTime >= Montage->GetPlayLength() || (!Config.StartSection.IsNone() && Montage->GetSectionIndex(Config.StartSection) == INDEX_NONE))
	{
		Result = EDialogueAnimationResult::Failed;
		Diagnostic = TEXT("Dialogue animation asset, actor, AnimInstance, start time or section became invalid.");
		return;
	}
	TSet<int32> PreviousIds;
	for (const FAnimMontageInstance* Instance : Anim->MontageInstances) { if (Instance) { PreviousIds.Add(Instance->GetInstanceID()); } }
	const bool bStarted = Anim->Montage_Play(Montage, Config.PlayRate, EMontagePlayReturnType::MontageLength, Config.StartTime) > 0;
	TArray<int32> Created;
	for (const FAnimMontageInstance* Instance : Anim->MontageInstances)
	{
		if (Instance && Instance->Montage == Montage && !PreviousIds.Contains(Instance->GetInstanceID())) { Created.Add(Instance->GetInstanceID()); }
	}
	// A callback may have replaced the same asset while Montage_Play was still on the stack.
	// Never adopt or stop a replacement whose identity cannot be attributed to this request.
	if (Created.Num() == 1) { InstanceId = Created[0]; }
	if (Result != EDialogueAnimationResult::Running) { StopOwnedInstance(); return; }
	FAnimMontageInstance* Instance = InstanceId != INDEX_NONE ? Anim->GetMontageInstanceForID(InstanceId) : nullptr;
	if (!bStarted || !Instance || !Instance->IsActive() || !Mesh.IsValid() || Mesh->GetAnimInstance() != Anim)
	{
		Result = EDialogueAnimationResult::Failed;
		Diagnostic = TEXT("Dialogue montage could not start or was replaced during its start callback.");
		StopOwnedInstance();
		return;
	}
	const FOnMontageEnded PreviousEnd = Instance->OnMontageEnded;
	const TWeakObjectPtr<UNarrativeDialogueAnimation> WeakThis(this);
	Instance->OnMontageEnded = FOnMontageEnded::CreateLambda([WeakThis, PreviousEnd](UAnimMontage* Ended, bool bInterrupted)
	{
		if (auto* Player = WeakThis.Get(); Player && Player->Result == EDialogueAnimationResult::Running)
		{
			Player->Result = bInterrupted ? EDialogueAnimationResult::Interrupted : EDialogueAnimationResult::Completed;
			if (bInterrupted) { Player->Diagnostic = TEXT("Dialogue animation was interrupted externally."); }
		}
		PreviousEnd.ExecuteIfBound(Ended, bInterrupted);
	});
	if (!Config.StartSection.IsNone()) { Anim->Montage_JumpToSection(Config.StartSection, Montage); }
}

bool UNarrativeDialogueAnimation::Tick(float)
{
	TStrongObjectPtr<UNarrativeDialogueAnimation> Self(this);
	// Uninitializing an actor's AnimInstance can also dispatch an end callback. It is not a successful action.
	if (Result != EDialogueAnimationResult::Cancelled && (!Target.IsValid() || Target->IsActorBeingDestroyed() || !Mesh.IsValid() ||
		!AnimInstance.IsValid() || Mesh->GetAnimInstance() != AnimInstance.Get()))
	{
		Result = EDialogueAnimationResult::Failed;
		Diagnostic = TEXT("Dialogue animation lost its actor or AnimInstance before completion was committed.");
		StopOwnedInstance();
	}
	if (Result == EDialogueAnimationResult::Running)
	{
		if (InstanceId != INDEX_NONE && !AnimInstance->GetMontageInstanceForID(InstanceId))
		{
			Result = EDialogueAnimationResult::Failed;
			Diagnostic = TEXT("Dialogue animation lost its actor, AnimInstance or completion notification.");
			StopOwnedInstance();
		}
		else { return true; }
	}
	Ticker.Reset();
	if (Result != EDialogueAnimationResult::Cancelled) { OnFinished.Broadcast(this); }
	return false;
}

void UNarrativeDialogueAnimation::StopOwnedInstance()
{
	UAnimInstance* Anim = AnimInstance.Get();
	FAnimMontageInstance* Instance = Anim && InstanceId != INDEX_NONE ? Anim->GetMontageInstanceForID(InstanceId) : nullptr;
	if (Instance && Instance->IsActive() && Instance->Montage == Config.Montage.Get()) { Instance->Stop(FAlphaBlend(Config.CancelBlendOut)); }
}

void UNarrativeDialogueAnimation::Cancel()
{
	Result = EDialogueAnimationResult::Cancelled;
	FTSTicker::RemoveTicker(Ticker);
	Ticker.Reset();
	OnFinished.Clear();
	if (const auto Loading = MoveTemp(LoadHandle)) { Loading->CancelHandle(); }
	StopOwnedInstance();
}

void UNarrativeDialogueAnimation::BeginDestroy()
{
	FTSTicker::RemoveTicker(Ticker);
	if (const auto Loading = MoveTemp(LoadHandle)) { Loading->CancelHandle(); }
	Super::BeginDestroy();
}
