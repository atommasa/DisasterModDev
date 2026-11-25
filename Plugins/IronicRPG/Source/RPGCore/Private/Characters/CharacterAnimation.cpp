// Copyright Ironic Studio. All Rights Reserved.

#include "Characters/BaseCharacter.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"
#include "GameFramework/CharacterMovementComponent.h"

bool ABaseCharacter::RequestPlayAnimMontage(FGameplayTag AnimMontageTag)
{
	const auto Request = RequestAnimMontageByTag(AnimMontageTag);
	return Request && (!Request->bFinished || Request->bSucceeded);
}

bool ABaseCharacter::RequestPlayAnimation(FGameplayTag AnimationTag)
{
	return RequestPlayAnimMontage(AnimationTag);
}

TSharedPtr<const FCharacterAnimMontageRequest> ABaseCharacter::RequestAnimMontageByTag(FGameplayTag AnimMontageTag)
{
	UAnimInstance* AnimInstance = GetMesh() ? GetMesh()->GetAnimInstance() : nullptr;
	if (!AnimMontageTag.IsValid() || IsActorBeingDestroyed() || HasCharacterEndedPlay() || !AnimInstance)
	{
		return nullptr;
	}

	FCharacterAnimInput Input;
	Input.AnimTagContainer.AddTag(AnimMontageTag);
	Input.bIsInAir = GetCharacterMovement() && GetCharacterMovement()->IsFalling();
	FCharacterAnimEntry Entry;
	GetCharacterAnimEntry(Input, Entry);
	if (Entry.Montage.IsNull() || !FMath::IsFinite(Entry.PlayRate) || Entry.PlayRate <= 0.f
		|| !FMath::IsFinite(Entry.StartTimeSeconds) || Entry.StartTimeSeconds < 0.f)
	{
		return nullptr;
	}

	// A newer accepted play request supersedes earlier loads, so load order cannot reverse play order.
	CancelPendingAnimMontageRequests();
	const auto Request = MakeShared<FCharacterAnimMontageRequest>();
	Request->Owner = this;
	Request->Tag = AnimMontageTag;
	Request->Entry = Entry;
	Request->AnimInstance = AnimInstance;
	Request->CharacterDataGeneration = CharacterDataGeneration;
	AnimMontageRequests.Add(AnimMontageTag, Request);
	if (Entry.Montage.IsValid())
	{
		CompleteAnimMontageRequest(Request);
		return Request;
	}

	const TWeakObjectPtr<ABaseCharacter> WeakThis(this);
	const TWeakPtr<FCharacterAnimMontageRequest> WeakRequest(Request);
	// Register the request and handle before starting IO or allowing a completion callback.
	Request->LoadHandle = UAssetManager::GetStreamableManager().RequestAsyncLoad(Entry.Montage.ToSoftObjectPath(),
		FStreamableDelegate::CreateLambda([WeakThis, WeakRequest]()
		{
			if (ABaseCharacter* Character = WeakThis.Get())
			{
				if (const auto ActiveRequest = WeakRequest.Pin()) { Character->CompleteAnimMontageRequest(ActiveRequest); }
			}
		}), FStreamableManager::DefaultAsyncLoadPriority, false, true);
	if (Request->LoadHandle)
	{
		Request->LoadHandle->StartStalledHandle();
	}
	else
	{
		Request->bFinished = true;
		AnimMontageRequests.Remove(AnimMontageTag);
		Request->OnSettled.Broadcast();
	}
	return Request;
}

void ABaseCharacter::CompleteAnimMontageRequest(const TSharedPtr<FCharacterAnimMontageRequest>& Request)
{
	if (Request->bFinished || Request->bCanceled || AnimMontageRequests.FindRef(Request->Tag) != Request) { return; }
	// Keep the asset resident until Montage_Play has taken ownership.
	const auto LoadHandle = MoveTemp(Request->LoadHandle);
	UAnimInstance* AnimInstance = Request->AnimInstance.Get();
	UAnimMontage* Montage = Request->Entry.Montage.Get();
	const FCharacterAnimEntry& Entry = Request->Entry;
	if (IsActorBeingDestroyed() || HasCharacterEndedPlay() || CharacterDataGeneration != Request->CharacterDataGeneration
		|| !AnimInstance || !GetMesh() || GetMesh()->GetAnimInstance() != AnimInstance || !Montage
		|| Entry.StartTimeSeconds >= Montage->GetPlayLength()
		|| (!Entry.StartSection.IsNone() && Montage->GetSectionIndex(Entry.StartSection) == INDEX_NONE))
	{
		Request->bFinished = true;
		AnimMontageRequests.Remove(Request->Tag);
		Request->OnSettled.Broadcast();
		return;
	}

	const bool bStarted = AnimInstance->Montage_Play(Montage, Entry.PlayRate,
		EMontagePlayReturnType::MontageLength, Entry.StartTimeSeconds) > 0.f;
	FAnimMontageInstance* Instance = bStarted ? AnimInstance->GetActiveInstanceForMontage(Montage) : nullptr;
	Request->MontageInstanceId = Instance ? Instance->GetInstanceID() : INDEX_NONE;
	if (Request->bCanceled || AnimMontageRequests.FindRef(Request->Tag) != Request)
	{
		// Montage interruption callbacks may synchronously cancel or replace this request.
		bool bHasReplacement = false;
		for (const auto& Pair : AnimMontageRequests)
		{
			bHasReplacement |= Pair.Value != Request && Pair.Value->MontageInstanceId == Request->MontageInstanceId;
		}
		if (bStarted && !bHasReplacement) { AnimInstance->Montage_Stop(0.f, Montage); }
		return;
	}
	Request->bFinished = true;
	Request->bSucceeded = bStarted && Instance;
	if (!Request->bSucceeded)
	{
		AnimMontageRequests.Remove(Request->Tag);
		Request->OnSettled.Broadcast();
		return;
	}
	const TWeakObjectPtr<ABaseCharacter> WeakThis(this);
	const TWeakPtr<FCharacterAnimMontageRequest> WeakRequest(Request);
	const FOnMontageEnded PreviousEnd = Instance->OnMontageEnded;
	Instance->OnMontageEnded = FOnMontageEnded::CreateLambda([WeakThis, WeakRequest, PreviousEnd](UAnimMontage* EndedMontage, bool bInterrupted)
	{
		const auto EndedRequest = WeakRequest.Pin();
		if (EndedRequest && EndedRequest->bPlaybackEnded) { return; }
		if (EndedRequest)
		{
			EndedRequest->bPlaybackEnded = true;
			EndedRequest->bInterrupted = bInterrupted;
			if (ABaseCharacter* Character = WeakThis.Get())
			{
				if (Character->AnimMontageRequests.FindRef(EndedRequest->Tag) == EndedRequest)
				{
					Character->AnimMontageRequests.Remove(EndedRequest->Tag);
				}
			}
		}
		PreviousEnd.ExecuteIfBound(EndedMontage, bInterrupted);
		if (EndedRequest) { EndedRequest->OnPlaybackEnded.Broadcast(); }
	});
	if (!Entry.StartSection.IsNone()) { AnimInstance->Montage_JumpToSection(Entry.StartSection, Montage); }
	Request->OnSettled.Broadcast();
}

void ABaseCharacter::CancelPendingAnimMontageRequest(const TSharedPtr<const FCharacterAnimMontageRequest>& Request)
{
	if (!Request || Request->bFinished) { return; }
	const auto Active = AnimMontageRequests.FindRef(Request->Tag);
	if (Active.Get() != Request.Get()) { return; }
	AnimMontageRequests.Remove(Request->Tag);
	Active->bCanceled = true;
	Active->bFinished = true;
	if (const auto Handle = MoveTemp(Active->LoadHandle)) { Handle->CancelHandle(); }
	Active->OnSettled.Broadcast();
}

bool ABaseCharacter::CancelAnimMontageRequest(const TSharedPtr<const FCharacterAnimMontageRequest>& Request, float BlendOutTime)
{
	if (!Request || Request->Owner.Get() != this || !FMath::IsFinite(BlendOutTime) || BlendOutTime < 0.f) { return false; }
	if (!Request->bFinished)
	{
		CancelPendingAnimMontageRequest(Request);
		return Request->bCanceled;
	}
	UAnimInstance* AnimInstance = Request->AnimInstance.Get();
	FAnimMontageInstance* Instance = AnimInstance ? AnimInstance->GetMontageInstanceForID(Request->MontageInstanceId) : nullptr;
	if (!Instance || !Instance->IsActive() || Instance->Montage != Request->Entry.Montage.Get()) { return false; }
	Instance->Stop(FAlphaBlend(BlendOutTime));
	return true;
}

void ABaseCharacter::CancelPendingAnimMontageRequests()
{
	TArray<TSharedPtr<FCharacterAnimMontageRequest>> Requests;
	AnimMontageRequests.GenerateValueArray(Requests);
	for (const auto& Request : Requests) { CancelPendingAnimMontageRequest(Request); }
}

bool ABaseCharacter::CancelAnimMontageByTag(FGameplayTag AnimMontageTag, float BlendOutTime)
{
	if (!AnimMontageTag.IsValid() || !FMath::IsFinite(BlendOutTime) || BlendOutTime < 0.f) { return false; }
	TSet<FSoftObjectPath> MontagePaths;
	FCharacterAnimInput Input;
	Input.AnimTagContainer.AddTag(AnimMontageTag);
	Input.bIsInAir = GetCharacterMovement() && GetCharacterMovement()->IsFalling();
	FCharacterAnimEntry Entry;
	GetCharacterAnimEntry(Input, Entry);
	if (!Entry.Montage.IsNull()) { MontagePaths.Add(Entry.Montage.ToSoftObjectPath()); }
	if (const auto Request = AnimMontageRequests.FindRef(AnimMontageTag))
	{
		// Also cancel the original selection if the chooser context changed after the play request.
		MontagePaths.Add(Request->Entry.Montage.ToSoftObjectPath());
	}

	bool bCanceled = false;
	TArray<TSharedPtr<FCharacterAnimMontageRequest>> Requests;
	AnimMontageRequests.GenerateValueArray(Requests);
	for (const auto& Request : Requests)
	{
		if (Request->Tag != AnimMontageTag && !MontagePaths.Contains(Request->Entry.Montage.ToSoftObjectPath())) { continue; }
		bCanceled |= !Request->bFinished;
		const bool bWasPending = !Request->bFinished;
		AnimMontageRequests.Remove(Request->Tag);
		Request->bCanceled = true;
		Request->bFinished = true;
		if (const auto Handle = MoveTemp(Request->LoadHandle)) { Handle->CancelHandle(); }
		if (bWasPending) { Request->OnSettled.Broadcast(); }
	}

	UAnimInstance* AnimInstance = GetMesh() ? GetMesh()->GetAnimInstance() : nullptr;
	if (AnimInstance)
	{
		for (const FSoftObjectPath& Path : MontagePaths)
		{
			// Cancellation must never load an asset or pass nullptr (which would stop every montage).
			if (UAnimMontage* Montage = Cast<UAnimMontage>(Path.ResolveObject()))
			{
				if (AnimInstance->Montage_IsActive(Montage))
				{
					bCanceled = true;
					AnimInstance->Montage_Stop(BlendOutTime, Montage);
				}
			}
		}
	}
	return bCanceled;
}
