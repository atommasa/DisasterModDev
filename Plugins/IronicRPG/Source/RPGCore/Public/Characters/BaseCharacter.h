// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "RPGFlow.h"
#include "GameFramework/Character.h"
#include "CharacterAsset.h"
#include "DataTypes/RPGId.h"
#include "Characters/CharacterDataTypes.h"
#include "Abilities/AbilityDataTypes.h"
#include "Abilities/AbilitySelectionTypes.h"
#include "Targeting/CombatTargetingTypes.h"

#include "Misc/RPGTeamAgentInterface.h"

#include "BaseCharacter.generated.h"

DECLARE_MULTICAST_DELEGATE_OneParam(FOnCharacterDataInitialized, ABaseCharacter* /*Character*/);

class UInputComponent;

class UCombatComponent;

class URPGAbilitySystemComponent;
class URPGAttributeSet;

class AAIController;
class UNavigationInvokerComponent;
class ABaseCharacter;

// Native request status shared with callers that need to wait for asynchronous montage loading.
struct FCharacterAnimMontageRequest
{
	TWeakObjectPtr<ABaseCharacter> Owner;
	FGameplayTag Tag;
	FCharacterAnimEntry Entry;
	TWeakObjectPtr<UAnimInstance> AnimInstance;
	TSharedPtr<FStreamableHandle> LoadHandle;
	uint32 CharacterDataGeneration = 0;
	int32 MontageInstanceId = INDEX_NONE;
	bool bFinished = false;
	bool bSucceeded = false;
	bool bCanceled = false;
	bool bPlaybackEnded = false;
	bool bInterrupted = false;
	mutable FSimpleMulticastDelegate OnSettled;
	mutable FSimpleMulticastDelegate OnPlaybackEnded;
};

UCLASS()
class RPGCORE_API ABaseCharacter : public ACharacter, public IRPGTeamAgentInterface
{
	GENERATED_BODY()

public:
	// Supplies player aim intent. The ability enforces source and AI membership afterwards.
	UFUNCTION(BlueprintNativeEvent, Category="Ability|Targeting")
	FCombatTargetingContext BuildAbilityTargetingContext() const;
	virtual FCombatTargetingContext BuildAbilityTargetingContext_Implementation() const;

public:
	// Sets default values for this character's properties
	ABaseCharacter(const FObjectInitializer& ObjectInitializer);

protected:
	// Called when the game starts or when spawned
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	virtual void PostInitializeComponents() override;
	virtual void PostActorCreated() override;
	virtual void PostLoad() override;
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void PostRegisterAllComponents() override;

	virtual void PossessedBy(AController* NewController) override;

public:	
	// Called every frame
	virtual void Tick(float DeltaTime) override;

	// Called to bind functionality to input
	virtual void SetupPlayerInputComponent(UInputComponent* PlayerInputComponent) override;

public: // Character Data
	UFUNCTION(BlueprintCallable)
	const UCharacterAsset* GetCharacterAsset() const { return CharacterAsset; }

	UFUNCTION(BlueprintCallable)
	FRPGId GetId() const { return CharacterId; }

	UFUNCTION(BlueprintCallable)
	FGuid GetInstanceId() const { return InstanceId; }

	UFUNCTION(BlueprintPure, Category = "Character Data")
	bool IsCharacterDataInitialized() const { return bCharacterDataInitialized && !bCharacterDataSetupInProgress; }

protected: // Runtime Registry Data
	UPROPERTY(EditInstanceOnly, BlueprintReadOnly, Category = "Character|Runtime", meta=(IdType = "Character"))
	FRPGId CharacterId;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "Character|Runtime")
	FGuid InstanceId;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Character|Runtime")
	bool bAutoRegister = true;

public:
	// Cross-module lifecycle seams; subscribers must filter by GameInstance.
	static FOnCharacterDataInitialized OnCharacterReady;
	static FOnCharacterDataInitialized OnCharacterEndingPlay;

public:
	bool UsesCharacterDataMap() const { return bUseCharacterDataMap; }
	bool HasCharacterEndedPlay() const { return bCharacterEndedPlay; }
	void PrepareForSubsystemSpawn(bool bInUseCharacterDataMap) { bInitializeOnBeginPlay = false; bUseCharacterDataMap = bInUseCharacterDataMap; }

	TRPGCoroutine<TRPGAsyncResult<>> InitializeCharacterAsync(FRPGId Id, FCharacterSaveData Data);
	TRPGCoroutine<TRPGAsyncResult<>> InitializeCharacterAsync(const UCharacterAsset* Asset, FCharacterSaveData Data);

public:
	FOnCharacterDataInitialized OnCharacterDataInitialized;
	FOnCharacterDataInitialized OnCharacterDataInitializing;

private:
	struct FCharacterInitializationRequest
	{
		FRPGId Id;
		FCharacterSaveData Data;
		FSimpleMulticastDelegate Completed;
		bool bAssetDataApplied = false;
		bool bFinished = false;
		bool bSucceeded = false;
	};

	TSharedRef<FCharacterInitializationRequest> BeginCharacterInitialization(const FRPGId& Id, const FCharacterSaveData& Data);
	static TRPGCoroutine<TRPGAsyncResult<>> WaitForCharacterInitialization(
		TWeakObjectPtr<ABaseCharacter> Character, TSharedRef<FCharacterInitializationRequest> Request);
	void EnsureInstanceId();
	void ApplyCharacterDimensions(const UCharacterAsset* Asset);
	void AddCharacterAttributeSet(TSubclassOf<URPGAttributeSet> AttributeClass);
	void ApplyCharacterData(const UCharacterAsset* Asset, const FCharacterSaveData& Data);
	void FinishCharacterInitialization(bool bSucceeded);
	void CancelCharacterInitialization();

private:
	TSharedPtr<FCharacterInitializationRequest> ActiveCharacterInitialization;
	bool bApplyCharacterDataForRequest = false;
	bool bCharacterEndedPlay = false;
	bool bInitializeOnBeginPlay = true;
	bool bUseCharacterDataMap = false;
	bool bNeedsInitialResourceScaling = false;
	bool bCharacterDataInitialized = false;
	bool bCharacterDataSetupInProgress = false;
	uint32 CharacterDataGeneration = 0;

protected: // Character Data
	UPROPERTY(BlueprintReadOnly, Transient, Category = "Character Data")
	TObjectPtr<const UCharacterAsset> CharacterAsset = nullptr;

	// The save data of this character, but it is not "Authority Data", so we recommend that you only use it for loading and saving
	UPROPERTY(BlueprintReadOnly, Category = "Character Data")
	mutable FCharacterSaveData CharacterSaveData;

public: // Components
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components")
	TObjectPtr<class UCharacterAppearanceComponent> AppearanceComponent;

public: // Appearance
	// Returns whether a request was accepted. Observe AppearanceComponent.OnAppearanceRequestFinished for its result.
	UFUNCTION(BlueprintCallable, Category="Character|Appearance")
	bool RequestCharacterAppearance(FRPGId AppearanceId);

private:
	void CompleteCharacterDataSetup(uint32 Generation);

public: // Components
	// Optional component supplied by the character class; resolved during component initialization.
	UPROPERTY(Transient, BlueprintReadOnly, Category = "Components")
	TObjectPtr<UCombatComponent> CombatComponent = nullptr;

public: // AnimMontage
	// Returns true when playback starts or an asynchronous load request is accepted.
	UFUNCTION(BlueprintCallable, Category = "Character|AnimMontage")
	bool RequestPlayAnimMontage(FGameplayTag AnimMontageTag);

	// Cancels matching pending requests and stops only the montage selected by this tag.
	UFUNCTION(BlueprintCallable, Category = "Character|AnimMontage")
	bool CancelAnimMontageByTag(FGameplayTag AnimMontageTag, float BlendOutTime = 0.2f);

	UFUNCTION(BlueprintCallable, Category = "Character|AnimMontage", meta=(DeprecatedFunction, DeprecationMessage="Use RequestPlayAnimMontage."))
	bool RequestPlayAnimation(FGameplayTag AnimationTag);

	TSharedPtr<const FCharacterAnimMontageRequest> RequestAnimMontageByTag(FGameplayTag AnimMontageTag);
	void CancelPendingAnimMontageRequest(const TSharedPtr<const FCharacterAnimMontageRequest>& Request);
	// Cancels only this request and its exact montage instance; never stops a replacement playing the same asset.
	bool CancelAnimMontageRequest(const TSharedPtr<const FCharacterAnimMontageRequest>& Request, float BlendOutTime = 0.2f);

	virtual void PreloadAnimData(TFunction<void()> Callback);

	virtual void GetCharacterAnimEntry(FCharacterAnimInput& InputStruct, FCharacterAnimEntry& OutEntry) const;

private: // AnimMontage requests
	void CompleteAnimMontageRequest(const TSharedPtr<FCharacterAnimMontageRequest>& Request);
	void CancelPendingAnimMontageRequests();

private: // AnimMontage request state
	TMap<FGameplayTag, TSharedPtr<FCharacterAnimMontageRequest>> AnimMontageRequests;

protected: // AnimMontage preload
	struct FAnimPreloadRequestState
	{
		int32 Generation = 0;
		int32 PendingCount = 0;

		bool bEnumerationFinished = false;
		bool bFinished = false;
		bool bCanceled = false;

		TArray<TSharedPtr<FStreamableHandle>> Handles;
		TFunction<void()> CompletionCallback;
	};

	void RecursivePreloadAnimData(
		const FInstancedStruct& ResultsStruct,
		const TSharedRef<FAnimPreloadRequestState, ESPMode::ThreadSafe>& RequestState);

	void TryFinishAnimPreload(
		const TSharedRef<FAnimPreloadRequestState, ESPMode::ThreadSafe>& RequestState);

	void CancelActiveAnimPreload();

	TSharedPtr<FAnimPreloadRequestState, ESPMode::ThreadSafe> ActiveAnimPreloadRequest;
	int32 AnimPreloadGeneration = 0;

public: // AI Control
	// True only during the player controller's synchronous possession transaction.
	bool IsPlayerControlHandoffInProgress() const { return bPlayerControlHandoff; }

	UFUNCTION(BlueprintCallable, Category = "AI|Control")
	virtual void SetAIControl(bool bEnable);

	UFUNCTION(BlueprintCallable, Category = "AI|Control")
	bool IsAIControlled() const;

	UFUNCTION(BlueprintCallable, Category = "AI|Control")
	AAIController* GetAIController() const { return AIController; }

	UFUNCTION(BlueprintCallable, Category = "AI|Control")
	AAIController* GetAIControllerSafe() const { return IsAIControlled() ? AIController : nullptr; }

private: // AI Control
	friend class ARPGPlayerController;
	bool bPlayerControlHandoff = false;

	// AI Controller for this character, but use Getter to access it instead of this directly.
	UPROPERTY()
	TObjectPtr<AAIController> AIController = nullptr;

public: // Team
	UFUNCTION(BlueprintCallable, Category = "Team")
	virtual const FGameplayTag& GetDefaultTeamTag() const override { return DefaultTeamTag; }
	
private: // Team
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Team", meta=(AllowPrivateAccess = "true", Categories = "Team"))
	FGameplayTag DefaultTeamTag;

public: // Navigation
	UPROPERTY(BlueprintReadOnly, Category = "Navigation")
	TObjectPtr<UNavigationInvokerComponent> NavigationInvoker = nullptr;

public: // Ability Selection
	// Override the policy in the character Blueprint. An invalid Id explicitly declines selection.
	UFUNCTION(BlueprintNativeEvent, BlueprintCallable, BlueprintPure=false, Category = "AI|Ability Selection")
	FRPGId SelectAbility(const FAbilitySelectionContext& Context) const;
	virtual FRPGId SelectAbility_Implementation(const FAbilitySelectionContext& Context) const;

	UFUNCTION(BlueprintPure, Category = "AI|Ability Selection")
	FAbilitySelectionContext BuildAbilitySelectionContext(
		AActor* TargetActor = nullptr, EAbilitySelectionSource Source = EAbilitySelectionSource::Equipped) const;

	// Calls the policy once and revalidates its result; it never starts the selected ability.
	UFUNCTION(BlueprintCallable, BlueprintPure=false, Category = "AI|Ability Selection")
	bool EvaluateAbilitySelection(AActor* TargetActor, EAbilitySelectionSource Source, FRPGId& OutAbilityId) const;

private:
	mutable bool bEvaluatingAbilitySelection = false;

public: // Gameplay Ability System
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Ability System")
	TObjectPtr<URPGAbilitySystemComponent> AbilitySystemComponent = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Attributes")
	TArray<TSubclassOf<URPGAttributeSet>> AttributeSets;

	UFUNCTION(BlueprintCallable, Category = "Ability System", meta=(DeprecatedFunction, DeprecationMessage="Configure InnateAbilities on the character DataAsset."))
	const TArray<FAbilityData>& GetDefaultAbilities() const { return DefaultAbilities; }

	// Combines the character definition with serialized legacy Blueprint grants.
	TArray<FAbilityData> GetInnateAbilities() const;
	TArray<FAbilityData> GetInnateAbilitiesForAsset(const UCharacterAsset* Asset) const;
	bool FindInnateAbility(FRPGId AbilityId, FAbilityData& OutData) const;

	UFUNCTION(BlueprintCallable, Category = "Ability System")
	FRPGId GetJumpAbilityId() const { return JumpAbilityId; }

protected: // Gameplay Ability System
	// The default abilities to give to this character, these abilities will not be saved.
	UPROPERTY()
	TArray<FAbilityData> DefaultAbilities;

	// The Id of the jump ability, used for input binding, this ability will not be saved.
	// Configure this Id in the character definition's InnateAbilities.
	UPROPERTY(EditDefaultsOnly, Category = "Ability System", meta=(IdType = "Ability"))
	FRPGId JumpAbilityId;

public:
	UFUNCTION(BlueprintCallable, Category = "Character Data")
	virtual void InitCharacterData(const UCharacterAsset* Asset, const FCharacterSaveData& Data);

	UFUNCTION(BlueprintCallable, Category = "Character Data")
	void InitCharacterDataById(const FRPGId& InId, const FCharacterSaveData& Data);

	UFUNCTION(BlueprintCallable, Category = "Character Data")
	void InitCharacterDataDefault(const UCharacterAsset* Asset);

	UFUNCTION(BlueprintCallable, Category = "Character Data")
	void InitCharacterDataDefaultById(const FRPGId& InId);

	UFUNCTION(BlueprintCallable, Category = "Character Data")
	virtual void InitAttributeWithGrowthCurve(const UCurveTable* CurveTable);

	// Set the character data for this character
	virtual void SetCharacterData(const FCharacterSaveData& Data);

	// Get the character data for this character
	virtual const FCharacterSaveData& GetCharacterData() const;

	// Equipment updates do not restart attributes, abilities or character initialization.
	const FEquipmentSaveData& GetEquipmentData() const { return CharacterSaveData.Equipment; }
	void SetEquipmentData(const FEquipmentSaveData& Data) { CharacterSaveData.Equipment = Data; }

	// Optional persistent modifiers can defer the final resource clamp until their limits are ready.
	FSimpleDelegate DeferAttributeResourceRestoration(UObject* Requester);
	// Authored starting resources need one proportional adjustment when persistent limits first apply.
	bool NeedsInitialResourceScaling() const { return bNeedsInitialResourceScaling; }
	void CompleteInitialResourceScaling() { bNeedsInitialResourceScaling = false; }
	void TryFinishAttributeResourceRestoration();

private:
	TSet<TWeakObjectPtr<UObject>> AttributeResourceRestoreOwners;

#if WITH_EDITOR
protected:
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
	virtual void PostDuplicate(EDuplicateMode::Type DuplicateMode) override;
	virtual void PostEditImport() override;
	virtual void PostEditUndo() override;

private:
	void UpdateCharacterPreview();

private:
	FRPGId PreviewCharacterId;
	bool bInstanceIdNeedsSave = false;
#endif

};
