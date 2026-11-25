// Copyright Ironic Studio. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Inventory/InventorySubsystem.h"
#include "GameplayEffect.h"
#include "EquipmentComponent.generated.h"

class ABaseCharacter;
class UStaticMeshComponent;
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FEquipmentPresentationReady, bool, bReady, const FString&, Diagnostic);

USTRUCT()
struct FEquippedAttributeEffect
{
	GENERATED_BODY()

public:
	UPROPERTY(Transient)
	FRPGId ItemId;

	UPROPERTY(Transient)
	TArray<FItemAttributeModifier> Modifiers;

	UPROPERTY(Transient)
	TObjectPtr<UGameplayEffect> Definition;

	UPROPERTY(Transient)
	FActiveGameplayEffectHandle Handle;
};

/** Optional runtime models and removable GAS contributions for persistent equipment. */
UCLASS(ClassGroup=(RPG), meta=(BlueprintSpawnableComponent))
class ITEMSYSTEM_API UEquipmentComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UEquipmentComponent();
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

	UFUNCTION(BlueprintCallable, Category="Equipment")
	void RefreshEquipment();

	UFUNCTION(BlueprintCallable, Category="Equipment")
	FInventoryResult EquipItem(FGameplayTag Slot, UPARAM(meta=(IdType="Item")) FRPGId ItemId);

	UFUNCTION(BlueprintCallable, Category="Equipment")
	FInventoryResult UnequipItem(FGameplayTag Slot);

	UFUNCTION(BlueprintPure, Category="Equipment")
	bool IsEquipmentReady() const { return bReady; }

	UFUNCTION(BlueprintPure, Category="Equipment")
	FRPGId GetEquippedItem(FGameplayTag Slot) const;

	UFUNCTION(BlueprintPure, Category="Equipment")
	UStaticMeshComponent* GetEquipmentVisual(FGameplayTag Slot) const;

	bool ValidateItemAttributes(const UItemAsset* Item, FString& OutError) const;
	const FString& GetEquipmentDiagnostic() const { return LastDiagnostic; }

public:
	UPROPERTY(BlueprintAssignable, Category="Equipment")
	FEquipmentPresentationReady OnEquipmentReady;

private:
	void HandleCharacterInitialized(ABaseCharacter* Character);
	void HandleCharacterInitializing(ABaseCharacter* Character);
	void InvalidatePresentation();
	void ClearVisuals();
	void ClearAttributeEffects();
	void BindFormulaInputs(const FEquipmentSaveData& Data);
	void UnbindFormulaInputs();
	void HandleFormulaInputChanged(const FGameplayAttribute& Attribute);
	bool UpdateAttributeEffects(const FEquipmentSaveData& Data, FString& OutError);
	void FailPresentation(const FString& Diagnostic);
	void FinishPresentation(uint64 Revision, const FEquipmentSaveData& Data, TArray<UObject*> Assets);

	UFUNCTION()
	void HandleEquipmentChanged(FRPGId CharacterId, FGameplayTag Slot);

	UFUNCTION()
	void HandleEquipmentPrepared(const FInventoryResult& Result);

private:
	UPROPERTY(Transient)
	TMap<FGameplayTag, TObjectPtr<UStaticMeshComponent>> Visuals;

	UPROPERTY(Transient)
	TMap<FGameplayTag, FEquippedAttributeEffect> AttributeEffects;

	TWeakObjectPtr<ABaseCharacter> Character;
	TWeakObjectPtr<UAbilitySystemComponent> EffectOwner;
	TWeakObjectPtr<UInventorySubsystem> Inventory;
	FDelegateHandle InitializedHandle;
	FDelegateHandle InitializingHandle;
	FDelegateHandle InvalidatedHandle;
	uint64 PresentationRevision = 0;
	bool bReady = false;
	bool bEnded = false;
	bool bApplyingEffects = false;
	FSimpleDelegate FinishResourceRestoration;
	FString LastDiagnostic;
	TSet<FGameplayAttribute> FormulaInputs;
	TArray<TWeakObjectPtr<class URPGAttributeSet>> FormulaInputSets;
	FTimerHandle FormulaRefreshTimer;
};
