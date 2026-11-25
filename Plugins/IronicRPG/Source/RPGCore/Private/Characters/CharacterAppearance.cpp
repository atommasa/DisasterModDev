// Copyright Ironic Studio. All Rights Reserved.

#include "Characters/BaseCharacter.h"
#include "Characters/CharacterAsset.h"
#include "Characters/CharacterAppearanceAsset.h"
#include "Characters/Components/CharacterAppearanceComponent.h"
#include "Engine/AssetManager.h"
#include "Components/SkeletalMeshComponent.h"
#include "Animation/AnimInstance.h"

void ABaseCharacter::CompleteCharacterDataSetup(uint32 Generation)
{
	auto Complete = [WeakThis = TWeakObjectPtr<ABaseCharacter>(this), Generation](bool bSucceeded, const FString& Error)
	{
		ABaseCharacter* Character = WeakThis.Get();
		if (!Character || Character->CharacterDataGeneration != Generation || Character->bCharacterEndedPlay) { return; }
		Character->bCharacterDataInitialized = bSucceeded;
		if (!bSucceeded)
		{
			UE_LOG(LogTemp, Warning, TEXT("Character appearance initialization failed: %s"), *Error);
			Character->FinishCharacterInitialization(false);
		}
		else if (!Character->bCharacterDataSetupInProgress) { Character->FinishCharacterInitialization(true); }
	};
	TSoftObjectPtr<UCharacterAppearanceAsset> Reference;
	const FRPGId Selection = CharacterSaveData.AppearanceId;
	if (Selection.IsValid())
	{
		if (Selection.GetIdType() != UCharacterAppearanceAsset::GetAssetTypeStatic())
		{
			Complete(false, TEXT("Saved appearance has the wrong RPG Id type."));
			return;
		}
		Reference = UAssetManager::Get().GetPrimaryAssetPath(Selection.ToPrimaryAssetId());
		if (Reference.IsNull()) { Complete(false, TEXT("Saved appearance is not registered.")); return; }
	}
	else if (CharacterSaveData.CharacterMesh)
	{
		// Old saves retain their selected mesh until an explicit appearance change succeeds.
		Complete(true, FString());
		return;
	}
	else if (CharacterAsset)
	{
		Reference = CharacterAsset->GetDefaultAppearance();
		if (CharacterAsset->GetModelMode() == ECharacterModelMode::Appearance && Reference.IsNull())
		{
			Complete(false, TEXT("Default Appearance RPG Id is missing, has the wrong type or is not registered."));
			return;
		}
	}
	if (Reference.IsNull())
	{
		AppearanceComponent->RestoreLegacyAppearance(CharacterAsset ? CharacterAsset->GetDefaultData().CharacterMesh.Get() : nullptr);
		Complete(true, FString());
		return;
	}
	const FRPGId Expected = Selection.IsValid() ? Selection : (CharacterAsset ? CharacterAsset->GetDefaultAppearanceId() : FRPGId());
	AppearanceComponent->RequestAppearance(Reference, MoveTemp(Complete), Expected);
}

bool ABaseCharacter::RequestCharacterAppearance(FRPGId AppearanceId)
{
	if (!IsCharacterDataInitialized() || bCharacterEndedPlay || IsActorBeingDestroyed()) { return false; }
	if (GetMesh()->GetAnimInstance() && GetMesh()->GetAnimInstance()->IsAnyMontagePlaying()) { return false; }
	TSoftObjectPtr<UCharacterAppearanceAsset> Reference;
	if (AppearanceId.IsValid())
	{
		if (AppearanceId.GetIdType() != UCharacterAppearanceAsset::GetAssetTypeStatic()) { return false; }
		Reference = UAssetManager::Get().GetPrimaryAssetPath(AppearanceId.ToPrimaryAssetId());
		if (Reference.IsNull()) { return false; }
	}
	else if (CharacterAsset)
	{
		Reference = CharacterAsset->GetDefaultAppearance();
		if (CharacterAsset->GetModelMode() == ECharacterModelMode::Appearance && Reference.IsNull()) { return false; }
	}
	if (Reference.IsNull())
	{
		AppearanceComponent->CancelRequest();
		AppearanceComponent->RestoreLegacyAppearance(CharacterAsset ? CharacterAsset->GetDefaultData().CharacterMesh.Get() : nullptr);
		CharacterSaveData.AppearanceId = {};
		CharacterSaveData.CharacterMesh = nullptr;
		AppearanceComponent->OnAppearanceRequestFinished.Broadcast({}, true, FString());
		return true;
	}
	const uint32 Generation = CharacterDataGeneration;
	AppearanceComponent->RequestAppearance(Reference,
		[WeakThis = TWeakObjectPtr<ABaseCharacter>(this), AppearanceId, Generation](bool bSucceeded, const FString&)
		{
			ABaseCharacter* Character = WeakThis.Get();
			if (Character && bSucceeded && !Character->bCharacterEndedPlay && Character->CharacterDataGeneration == Generation)
			{
				Character->CharacterSaveData.AppearanceId = AppearanceId;
				Character->CharacterSaveData.CharacterMesh = nullptr;
			}
		}, AppearanceId.IsValid() ? AppearanceId : (CharacterAsset ? CharacterAsset->GetDefaultAppearanceId() : FRPGId()));
	return true;
}
