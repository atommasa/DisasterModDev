// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

#include "RPGFlow.h"

#include "Subsystems/RPGGameInstanceSubsystem.h"
#include "Characters/BaseCharacter.h"
#include "Controllers/RPGPlayerController.h"
#include "Characters/CharacterAsset.h"
#include "SaveGame/Saveable.h"
#include "Characters/CharacterDataTypes.h"
#include "CharacterAbilityLoadout.h"
#include "CharacterSaveModule.h"
#include "DataTypes/RPGId.h"
#include "CharacterSubsystem.generated.h"

DECLARE_LOG_CATEGORY_EXTERN(LogCharacterSubsystem, Log, All);

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnPartyReady);
DECLARE_MULTICAST_DELEGATE(FOnPartyConstructed);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnCharacterRosterChanged);

class URPGPrimaryAsset;
class URPGAbilitySystemComponent;
class UCharacterAsset;
struct FCharacterStatSnapshot;
struct FCharacterExperienceReward;

UENUM(BlueprintType)
enum class EPartyOperationResult : uint8
{
	Success UMETA(DisplayName = "Success"),
	InvalidOperation UMETA(DisplayName = "Invalid Operation"),
	CharacterNotFound UMETA(DisplayName = "Character Not Found"),
	CharacterUnavailable UMETA(DisplayName = "Character Unavailable"),
	PartyFull UMETA(DisplayName = "Party Full"),
	AlreadyInParty UMETA(DisplayName = "Already In Party"),
	NotInParty UMETA(DisplayName = "Not In Party"),
	RequiredPartyMember UMETA(DisplayName = "Required Party Member"),
	NoPlayablePartyMember UMETA(DisplayName = "No Playable Party Member"),
	PlayerActionBlocked UMETA(DisplayName = "Player Action Blocked")
};

// UI projection of roster eligibility and party requirements.
UENUM(BlueprintType)
enum class ECharacterRosterPresentation : uint8
{
	Locked,
	TemporarilyAway,
	Recruitable,
	RequiredInParty
};

UENUM(BlueprintType)
enum class ESwitchCharacterPolicy : uint8
{
	ToNext,
	ToPrevious,
};

UENUM(BlueprintType)
enum class ESpawnPartyMode : uint8
{
	KeepControlSameCharacter UMETA(DisplayName = "Keep Control Same Character"),
	ByPlayerPartyIndex UMETA(DisplayName = "By Player Party Index")
};

/**
 * Character Subsystem to manage character data and instances.
 */
UCLASS(Blueprintable)
class CHARACTERSYSTEM_API UCharacterSubsystem : public URPGGameInstanceSubsystem, public ISaveable
{
	GENERATED_BODY()

protected: // Subsystem Interface
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	// ============
	//  Data Layer
	// ============

public:
	// Map of character data, keyed by character Id, but only stores CHARACTER DATA YOU WANT TO SAVE
	// And it is not "Authority Data", so we recommend that you only use it for loading and saving
	// The actual runtime data is owned by the character itself
	// Or you should call SavePartyMembersDataToMap() to sync the data with all character assets in the game
	// Equipment is the exception: its persistent configuration is authoritative here.
	UPROPERTY(BlueprintReadWrite, Category = "Character")
	TMap<FRPGId, FCharacterSaveData> CharacterDataMap;

	FSimpleMulticastDelegate OnCharacterDataRestored;

public:
	// Save a single character's data to CharacterDataMap
	UFUNCTION(BlueprintCallable)
	virtual void SaveCharacterDataToMap(ABaseCharacter* Instance);

	// Save all party members' data to CharacterDataMap
	UFUNCTION(BlueprintCallable)
	virtual void SavePartyMembersDataToMap();

	// These narrow data operations never reinitialize a character.
	bool SetCharacterEquipment(FRPGId CharacterId, const FEquipmentSaveData& Equipment);

	// Applies persistent experience to configured characters, including roster members without a Pawn.
	bool GrantExperienceRewards(TConstArrayView<FCharacterExperienceReward> Rewards, FString& Diagnostic);

public:
	// Reads the four player skill slots and the character's known skills, including roster members without a Pawn.
	UFUNCTION(BlueprintCallable, Category="RPG|Character|Abilities", meta=(Latent, LatentInfo="LatentInfo", InternalUseParam="ReturnValue"))
	FRPGVoidCoroutine ReadCharacterAbilityLoadout(UPARAM(meta=(IdType="Character")) FRPGId CharacterId,
		FCharacterAbilityLoadout& Loadout, FLatentActionInfo LatentInfo);

	UFUNCTION(BlueprintCallable, Category="RPG|Character|Abilities", meta=(Latent, LatentInfo="LatentInfo", InternalUseParam="ReturnValue"))
	FRPGVoidCoroutine EquipCharacterAbility(UPARAM(meta=(IdType="Character")) FRPGId CharacterId,
		UPARAM(meta=(Categories="Input")) FGameplayTag Slot, UPARAM(meta=(IdType="Ability")) FRPGId AbilityId,
		EAbilitySlotResult& Result, FLatentActionInfo LatentInfo);

	UFUNCTION(BlueprintCallable, Category="RPG|Character|Abilities")
	EAbilitySlotResult UnequipCharacterAbility(UPARAM(meta=(IdType="Character")) FRPGId CharacterId, UPARAM(meta=(Categories="Input")) FGameplayTag Slot);

	TRPGCoroutine<FCharacterAbilityLoadout> ReadCharacterAbilityLoadoutAsync(FRPGId CharacterId);
	TRPGCoroutine<EAbilitySlotResult> EquipCharacterAbilityAsync(FRPGId CharacterId, FGameplayTag Slot, FRPGId AbilityId, TFunction<bool()> CanCommit = {});

	// Modify the character data of multiple characters by applying a gameplay effect
	// Only modifies the data in CharacterDataMap, does not affect the actual character instances
	// If you want to modify the actual character instances, you should apply the effect to them directly
	UFUNCTION(BlueprintCallable)
	virtual void ModifyCharactersData(const TArray<FRPGId>& Ids, UGameplayEffect* Effect, const float Level = 1.0f);

	// =================
	//  Instance Layer
	// =================

protected:
	// Instances of characters currently in the game
	mutable TMap<FGuid, TWeakObjectPtr<ABaseCharacter>> InstanceCharacters;

public:
	UFUNCTION(BlueprintCallable)
	void AddInstanceCharacter(ABaseCharacter* Character);

	UFUNCTION(BlueprintCallable, Category = "RPG|Character")
	bool RegisterCharacter(ABaseCharacter* Character);

	UFUNCTION(BlueprintCallable, Category = "RPG|Character")
	void UnregisterCharacter(ABaseCharacter* Character);

	UFUNCTION(BlueprintPure, Category = "RPG|Character")
	ABaseCharacter* FindCharacterByInstanceId(const FGuid& InstanceId) const;

	UFUNCTION(BlueprintPure, Category = "RPG|Character")
	TArray<ABaseCharacter*> FindCharactersById(UPARAM(meta=(IdType="Character")) FRPGId Id) const;

	/**
	 * Use a RPGId to spawn a character
	 *
	 * @param Id The RPGId of a character that you want to spawn.
	 * @param CharacterClass The character class of the character instance. If it is nullptr, use ABaseCharacter as default.
	 * @param Location Location to spawn.
	 * @param Rotation Rotation to spawn.
	 * @param bAsync Whether to load the character asset asynchronously. If true, the character will spawn synchronously, but data will be loaded asynchronously.
	 */
	UFUNCTION(BlueprintCallable, Category = "RPG|Character", meta = (Latent, LatentInfo = "LatentInfo", InternalUseParam = "ReturnValue",
		DeterminesOutputType = "CharacterClass", DynamicOutputParam = "OutCharacter"))
	FRPGVoidCoroutine SpawnCharacterAsync(
		UPARAM(meta=(IdType="Character")) FRPGId Id,
		TSubclassOf<ABaseCharacter> CharacterClass,
		FVector Location,
		FRotator Rotation,
		ABaseCharacter*& OutCharacter,
		FLatentActionInfo LatentInfo
	);

public:
	// C++ scene spawning entry point. Does not add the actor to the player party.
	TRPGCoroutine<TRPGAsyncResult<ABaseCharacter*>> SpawnSceneCharacterAsync(
		FRPGId Id, TSubclassOf<ABaseCharacter> CharacterClass, FVector Location, FRotator Rotation);

private:
	// C++ core coroutine. Returns only after the actor has been fully initialized.
	TRPGCoroutine<TRPGAsyncResult<ABaseCharacter*>> SpawnCharacterCoreAsync(
		FRPGId Id,
		TSubclassOf<ABaseCharacter> CharacterClass,
		FVector Location,
		FRotator Rotation
	);

public:
	/**
	 * Use a character asset to spawn a character
	 *
	 * @param Asset The asset of a character that you want to spawn.
	 * @param CharacterClass The character class of the character instance. If it is nullptr, use ABaseCharacter as default.
	 * @param Location Location to spawn.
	 * @param Rotation Rotation to spawn.
	 */
	UFUNCTION(BlueprintCallable)
	ABaseCharacter* SpawnCharacterByAsset(
		UCharacterAsset* Asset,
		const TSubclassOf<ABaseCharacter> CharacterClass = nullptr,
		const FVector Location = FVector::ZeroVector,
		const FRotator Rotation = FRotator::ZeroRotator
	);

	UFUNCTION(BlueprintCallable)
	void DespawnCharacter(const FGuid& Guid);

	// On party ready, broadcast when all party members are spawned and ready, and the player character is possessed
	UPROPERTY(BlueprintAssignable)
	FOnPartyReady OnPartyReady;

	// On party constructed, for C++ use, broadcast when all party members are spawned
	FOnPartyConstructed OnPartyConstructed;

public:
	virtual void PartyTravelStart();
	virtual void PartyTravelEnd();
	bool IsPartyUpdateInProgress() const { return bIsSpawningPartyMembers || bRestoringCharacterData; }
	bool IsCommittedPartyInstance(const ABaseCharacter* Character) const;

private:
	void HandleCharacterReady(ABaseCharacter* Character);
	void PruneInvalidCharacters() const;
	void DespawnCharacterInstance(const FGuid& Guid);
	bool IsCurrentManagedCharacter(const ABaseCharacter* Character) const;
	URPGAbilitySystemComponent* FindPartyAbilitySystem(FRPGId CharacterId) const;
	EAbilitySlotResult CheckAbilityLoadoutAccess(FRPGId CharacterId, bool bEditing) const;
	TMap<FRPGId, FAbilityData> ReadStoredAbilities(const FCharacterSaveData& Data, const UCharacterAsset* Definition) const;
	void RestoreSavedAbilitySlots(uint32 LoadSerial);
	void CompleteCharacterDataLoad(uint32 LoadSerial);

private:
	FDelegateHandle CharacterReadyHandle;
	FDelegateHandle CharacterEndingPlayHandle;

	bool bIsSpawningPartyMembers = false;

	bool bPartyTeleportDone = false;

	TMap<FRPGId, FCharacterRosterState> CharacterRoster;
	TSet<FRPGId> RequiredPartyMemberIds;
	// The player's edits remain separate from the live party until confirmation.
	TOptional<TArray<FRPGId>> PendingPartyMembers;

	// Reject delayed preload callbacks from an older LoadGame request.
	uint32 LoadRequestSerial = 0;
	bool bRestoringCharacterData = false;
	TMap<TWeakObjectPtr<const ABaseCharacter>, uint32> ManagedCharacterLoads;

protected:
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Character|Party")
	TSubclassOf<ABaseCharacter> PlayableCharacterClass = ABaseCharacter::StaticClass();

	// Offset distance between spawned party members.
	UPROPERTY(EditDefaultsOnly, Category = "Character|Party")
	float SpawnLocationOffset = 200.0f;

	// Offset angle between spawned party members.
	UPROPERTY(EditDefaultsOnly, Category = "Character|Party")
	float SpawnRotationOffset = 60.0f;

protected:
	UPROPERTY(BlueprintReadOnly, Category = "Character|Party")
	int32 PlayerPartyIndex;

	UPROPERTY(BlueprintReadOnly, Category = "Character|Party")
	TArray<FRPGId> PartyMemberIds;

	UPROPERTY(BlueprintReadOnly, Category = "Character|Party")
	TArray<FGuid> PartyMemberGuids;

	UPROPERTY(BlueprintReadOnly, Category = "Character|Party")
	int32 MaxPartyMembers;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Character|Party", meta = (ClampMin = 0.0f))
	float SwitchCharacterDuration = 1.f;

public: // Party Functions
	UFUNCTION(BlueprintPure, Category="RPG|Character|Roster")
	FCharacterRosterState GetCharacterRosterState(UPARAM(meta=(IdType="Character")) FRPGId Id) const;

	UFUNCTION(BlueprintPure, Category="RPG|Character|Roster")
	ECharacterRosterPresentation GetCharacterRosterPresentation(UPARAM(meta=(IdType="Character")) FRPGId Id) const;

	/** Lists unlocked characters, including those with no actor or attribute snapshot. */
	UFUNCTION(BlueprintPure, Category="RPG|Character|Roster")
	TArray<FRPGId> GetUnlockedCharacterIds() const;

	FCharacterStatSnapshot ReadCharacterStats(FRPGId Id) const;

	UFUNCTION(BlueprintCallable, Category="RPG|Character|Roster")
	bool UnlockCharacter(UPARAM(meta=(IdType="Character")) FRPGId Id);

#if WITH_EDITOR
	const TMap<FRPGId, FCharacterRosterState>& GetCharacterRosterForTesting() const { return CharacterRoster; }
	TRPGAsyncResult<> LockCharacterForTesting(FRPGId Id);
#endif

	UFUNCTION(BlueprintCallable, Category="RPG|Character|Roster")
	bool EndCharacterTemporaryLeave(UPARAM(meta=(IdType="Character")) FRPGId Id);

	// Mark a character already in the party as required, or release that requirement.
	UFUNCTION(BlueprintCallable, Category="RPG|Character|Roster")
	bool SetPartyMemberRequired(UPARAM(meta=(IdType="Character")) FRPGId Id, bool bRequired);

	UFUNCTION(BlueprintPure, Category="RPG|Character|Roster")
	bool IsPartyMemberRequired(UPARAM(meta=(IdType="Character")) FRPGId Id) const;

	UFUNCTION(BlueprintPure, Category="RPG|Character|Roster")
	bool CanEditPartyMembership(UPARAM(meta=(IdType="Character")) FRPGId Id) const;

	UFUNCTION(BlueprintCallable, Category="RPG|Character|Roster", meta=(Latent, LatentInfo="LatentInfo", InternalUseParam="ReturnValue"))
	FRPGVoidCoroutine BeginCharacterTemporaryLeave(UPARAM(meta=(IdType="Character")) FRPGId Id, bool bReleaseRequirement, bool& bSuccess, FLatentActionInfo LatentInfo);

	TRPGCoroutine<TRPGAsyncResult<>> BeginCharacterTemporaryLeaveAsync(FRPGId Id, bool bReleaseRequirement = false);

	UFUNCTION(BlueprintPure, Category = "RPG|Character")
	TArray<FRPGId> GetPartyMembers() const;

	UFUNCTION(BlueprintPure, Category = "RPG|Character")
	ABaseCharacter* GetPlayerCharacter() const;

	UFUNCTION(BlueprintPure, Category = "RPG|Character")
	TArray<ABaseCharacter*> GetPartyMemberInstances() const;

	UFUNCTION(BlueprintPure, Category = "RPG|Character")
	ABaseCharacter* GetPartyMemberInstanceById(UPARAM(meta=(IdType="Character")) FRPGId Id) const;

	// Attach an initialized actor to its existing empty party slot without changing the roster.
	UFUNCTION(BlueprintCallable, Category="RPG|Character")
	bool AttachPartyMemberInstance(ABaseCharacter* Character);

	// Compatibility entry point for the existing party menu Blueprint.
	UFUNCTION(BlueprintCallable, Category="RPG|Character|Party Edit", meta=(Latent, LatentInfo="LatentInfo", InternalUseParam="ReturnValue"))
	FRPGVoidCoroutine SpawnPartyMembersAsync(FVector Location, FRotator Rotation, ESpawnPartyMode SpawnPartyMode, FLatentActionInfo LatentInfo);

	UFUNCTION(BlueprintCallable, Category = "RPG|Character", meta=(Latent, LatentInfo = "LatentInfo", InternalUseParam = "ReturnValue"))
	FRPGVoidCoroutine SpawnNewPartyMembersAsync(TArray<FRPGId> NewParty, FVector Location, FRotator Rotation, ESpawnPartyMode SpawnPartyMode, FLatentActionInfo LatentInfo);

	// Rebuild the committed party for Travel, or explicitly replace it for gameplay.
	TRPGCoroutine<TRPGAsyncResult<>> SpawnPartyMembersCoreAsync(
		FVector Location,
		FRotator Rotation,
		ESpawnPartyMode SpawnPartyMode
	);

	TRPGCoroutine<TRPGAsyncResult<>> SpawnNewPartyMembersCoreAsync(
		TArray<FRPGId> NewParty,
		FVector Location,
		FRotator Rotation,
		ESpawnPartyMode SpawnPartyMode,
		TFunction<bool()> CanCommit = {},
		bool bTeleportExistingParty = true
	);

	UFUNCTION(BlueprintCallable, Category = "RPG|Character")
	void DespawnPartyMembers();

	UFUNCTION(BlueprintCallable, Category = "RPG|Character")
	void TeleportPartyMembers(const FVector Location, const FRotator Rotation);

	void AddPartyMember(const FRPGId& Id, const int32 Index = -1);

	void RemovePartyMember(const FRPGId& Id);

	void RemovePartyMemberByIndex(const int32 Index);

	// These operations only edit the player's draft. Confirm validates and applies it.
	UFUNCTION(BlueprintCallable, Category="RPG|Character|Party Edit", meta=(ExpandEnumAsExecs=Result, AdvancedDisplay=3))
	void AddPartyMember(EPartyOperationResult& Result, UPARAM(meta=(IdType="Character")) FRPGId Id, const int32 Index = -1);

	UFUNCTION(BlueprintCallable, Category="RPG|Character|Party Edit", meta=(ExpandEnumAsExecs=Result, AdvancedDisplay=3))
	void RemovePartyMember(EPartyOperationResult& Result, UPARAM(meta=(IdType="Character")) FRPGId Id);

	UFUNCTION(BlueprintCallable, Category="RPG|Character|Party Edit", meta=(ExpandEnumAsExecs=Result, AdvancedDisplay=3))
	void RemovePartyMemberByIndex(EPartyOperationResult& Result, const int32 Index);

	UFUNCTION(BlueprintPure, Category="RPG|Character|Party Edit")
	TArray<FRPGId> GetPartyEditMembers() const;

	UFUNCTION(BlueprintCallable, Category="RPG|Character|Party Edit")
	void DiscardPartyEdit();

	UFUNCTION(BlueprintCallable, Category="RPG|Character|Party Edit", meta=(Latent, LatentInfo="LatentInfo", InternalUseParam="ReturnValue"))
	FRPGVoidCoroutine ConfirmPartyEdit(FVector Location, FRotator Rotation, ESpawnPartyMode SpawnPartyMode,
		EPartyOperationResult& Result, FLatentActionInfo LatentInfo);

	TRPGCoroutine<EPartyOperationResult> ConfirmPartyEditCoreAsync(FVector Location, FRotator Rotation, ESpawnPartyMode SpawnPartyMode,
		TFunction<bool()> CanCommit = {});

	UFUNCTION(BlueprintPure, Category = "RPG|Character")
	bool IsPartyMember(UPARAM(meta=(IdType="Character")) FRPGId Id) const;

	UFUNCTION(BlueprintPure, Category="RPG|Character|Party Edit", meta=(DisplayName="Get Party Edit Index by ID"))
	int32 GetPartyIndexById(UPARAM(meta=(IdType="Character")) FRPGId Id) const;

	UFUNCTION(BlueprintPure, Category = "RPG|Character")
	bool CanJoinParty(UPARAM(meta=(IdType="Character")) FRPGId Id) const;

	UFUNCTION(BlueprintPure, Category="RPG|Character|Party Edit", meta=(DisplayName="Is Party Edit Empty"))
	bool IsPartyEmpty() const;

	UFUNCTION(BlueprintPure, Category = "RPG|Character")
	int32 GetMaxPartyMembers() const { return MaxPartyMembers; }

	UFUNCTION(BlueprintCallable, Category = "RPG|Character")
	void PossessParty();

	UFUNCTION(BlueprintCallable, Category = "RPG|Character")
	void SwitchToCharacter(ESwitchCharacterPolicy SwitchPolicy, float DurationOverridden = -1.0f, bool bCanSwitchToDead = false);

	UFUNCTION(BlueprintPure, Category = "RPG|Character")
	FRPGId GetPartySwitchTargetId(ESwitchCharacterPolicy SwitchPolicy, bool bCanSwitchToDead = false) const;

	UFUNCTION(BlueprintCallable, Category = "RPG|Character")
	void SwitchPlayerCharacterByIndex(const int32 Index, const float DurationOverridden = -1.0f);

	UFUNCTION(BlueprintCallable, Category = "RPG|Character")
	void SwitchPlayerCharacterById(UPARAM(meta=(IdType="Character")) FRPGId Id, const float DurationOverridden = -1.0f);

	// Used by a switch that has already prepared its presentation or placement.
	bool TryCommitPartyPossession(ARPGPlayerController& Controller, FGuid TargetInstanceId, const FRotator& ControlRotation, const APawn* ExpectedPawn = nullptr);
	bool CanPossessLivingPartyMember(const ARPGPlayerController& Controller, const ABaseCharacter* Member) const;
	ABaseCharacter* FindNextLivingPartyMember(const ARPGPlayerController& Controller, const ABaseCharacter& Source) const;
	float GetPartySwitchCameraDuration() const { return SwitchCharacterDuration; }
	void CancelPartySwitchCamera(const ARPGPlayerController& Controller, const ABaseCharacter& Source);

private:
	TRPGCoroutine<TRPGAsyncResult<>> RebuildPartyAsync(TArray<FRPGId> NewParty, FVector Location, FRotator Rotation, ESpawnPartyMode SpawnPartyMode,
		TFunction<bool()> CanCommit, bool bTeleportExistingParty, FRPGId LeavingId, bool bConfirmingPartyEdit = false);
	const TArray<FRPGId>& GetEditedPartyMembers() const;
	EPartyOperationResult ValidateParty(const TArray<FRPGId>& Members, const FRPGId& LeavingId = FRPGId()) const;
	int32 FindPartySwitchIndex(ESwitchCharacterPolicy SwitchPolicy, bool bCanSwitchToDead) const;

private:
	bool bCommittingPartyPossession = false;
	TWeakObjectPtr<ABaseCharacter> PartySwitchCameraSource;
	uint64 PartySwitchCameraId = 0;

public:
	UPROPERTY(BlueprintAssignable, Category="RPG|Character|Roster")
	FOnCharacterRosterChanged OnCharacterRosterChanged;

public: // ISaveable
	virtual FName GetSaveModuleType() const override;
	virtual void SaveDataTo(FInstancedStruct& SaveData) override;
	virtual void LoadDataFrom(const FInstancedStruct& SaveData) override;

	virtual FSimpleMulticastDelegate& OnLoadComplete() override;
	FSimpleMulticastDelegate LoadCompleteDelegate;

};
