// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Characters/CharacterAppearanceAsset.h"
#include "CharacterAppearanceComponent.generated.h"

struct FStreamableHandle;
class USkeletalMeshComponent;
class USceneComponent;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FCharacterAppearanceResult, FRPGId, AppearanceId, bool, bSucceeded, const FString&, Error);

// Owns visual requests only. Persistent selection belongs to the character save record.
UCLASS(NotBlueprintable)
class RPGCORE_API UCharacterAppearanceComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UCharacterAppearanceComponent();
	void RequestAppearance(TSoftObjectPtr<UCharacterAppearanceAsset> Preset, TFunction<void(bool, const FString&)> Completion, FRPGId ExpectedId = {});
	void CancelRequest();
	void SetVisualBaseTransform(const FTransform& Transform);
	void RestoreLegacyAppearance(USkeletalMesh* Mesh);
	bool ApplyLoadedAppearance(const UCharacterAppearanceAsset* Preset, FString& OutError);

public:
	UPROPERTY(BlueprintAssignable, Category="Character|Appearance")
	FCharacterAppearanceResult OnAppearanceRequestFinished;

	UPROPERTY(Transient, BlueprintReadOnly, Category="Character|Appearance")
	TObjectPtr<const UCharacterAppearanceAsset> CurrentAppearance;

protected:
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void OnComponentDestroyed(bool bDestroyingHierarchy) override;

private:
	void LoadResources(uint32 Serial);
	void FinishRequest(uint32 Serial);
	void SettleRequest(bool bSucceeded, const FString& Error);
	void ClearGeneratedComponents();
	USkeletalMeshComponent* GetMainMesh() const;

private:
	UPROPERTY(Transient)
	TObjectPtr<UCharacterAppearanceAsset> PendingAppearance;

	UPROPERTY(Transient)
	TArray<TObjectPtr<USceneComponent>> GeneratedComponents;

	TSharedPtr<FStreamableHandle> LoadHandle;
	TFunction<void(bool, const FString&)> RequestCompletion;
	TSoftObjectPtr<UCharacterAppearanceAsset> PendingReference;
	FRPGId PendingId;
	FTransform VisualBaseTransform;
	uint32 RequestSerial = 0;
	bool bHasVisualBase = false;
	bool bEndedPlay = false;
};
