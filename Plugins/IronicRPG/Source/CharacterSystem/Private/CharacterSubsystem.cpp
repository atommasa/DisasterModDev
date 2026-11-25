// Copyright Ironic Studio. All Rights Reserved.


#include "CharacterSubsystem.h"
#include "Settings/CharacterSystemSettings.h"
#include "SaveGameSubsystem.h"
#include "Kismet/GameplayStatics.h"

#include "Characters/Attributes/RPGAttributeSet.h"
#include "Characters/Components/CharacterAbilitySystemComponent.h"
#include "Characters/Components/RPGCharacterMovementComponent.h"
#include "Characters/CharacterControlComponent.h"
#include "Characters/Components/CombatComponent.h"
#include "Characters/CombatSignalSubsystem.h"

#include "Camera/RPGPlayerCameraManager.h"
#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"

#include "CharacterSaveModule.h"
#include "SaveGame/RPGSaveGame.h"

#include "Helpers/RPGHelperMacros.h"
#include "Assets/RPGAssetLibrary.h"

namespace
{
	void NotifyPartyCombatContext(UWorld* World)
	{
		if (World)
		{
			if (UCombatSignalSubsystem* Signals = World->GetSubsystem<UCombatSignalSubsystem>()) { Signals->NotifyCombatContextChanged(); }
		}
	}
}

DEFINE_LOG_CATEGORY(LogCharacterSubsystem);

void UCharacterSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	CharacterReadyHandle = ABaseCharacter::OnCharacterReady.AddUObject(this, &UCharacterSubsystem::HandleCharacterReady);
	CharacterEndingPlayHandle = ABaseCharacter::OnCharacterEndingPlay.AddUObject(this, &UCharacterSubsystem::UnregisterCharacter);

	// Load settings
	const UCharacterSystemSettings* Settings = GetDefault<UCharacterSystemSettings>();
	if (!Settings)
	{
		return;
	}

	MaxPartyMembers = Settings->MaxPartyMembers;
}

void UCharacterSubsystem::Deinitialize()
{
	++LoadRequestSerial;
	ABaseCharacter::OnCharacterReady.Remove(CharacterReadyHandle);
	ABaseCharacter::OnCharacterEndingPlay.Remove(CharacterEndingPlayHandle);
	InstanceCharacters.Empty();
	Super::Deinitialize();
}

void UCharacterSubsystem::SaveCharacterDataToMap(ABaseCharacter* Instance)
{
	if (IsValid(Instance) && Instance->UsesCharacterDataMap() && Instance->IsCharacterDataInitialized() && CharacterDataMap.Contains(Instance->GetId()))
	{
		FCharacterSaveData Data = Instance->GetCharacterData();
		// Equipment remains authoritative in the data layer while old Pawns retire after a load.
		Data.Equipment = CharacterDataMap.FindChecked(Instance->GetId()).Equipment;
		Data.bIsSaveData = true; // Mark as save data

		CharacterDataMap[Instance->GetId()] = Data;
	}
}

void UCharacterSubsystem::SavePartyMembersDataToMap()
{
	for (const FGuid& Guid : PartyMemberGuids)
	{
		SaveCharacterDataToMap(InstanceCharacters.FindRef(Guid).Get());
	}
}

bool UCharacterSubsystem::SetCharacterEquipment(FRPGId CharacterId, const FEquipmentSaveData& Equipment)
{
	FCharacterSaveData* Data = CharacterDataMap.Find(CharacterId);
	if (!Data) { return false; }
	Data->Equipment = Equipment;
	for (ABaseCharacter* Character : FindCharactersById(CharacterId))
	{
		if (Character->UsesCharacterDataMap()) { Character->SetEquipmentData(Equipment); }
	}
	return true;
}

void UCharacterSubsystem::ModifyCharactersData(const TArray<FRPGId>& Ids, UGameplayEffect* Effect, const float Level)
{
	if (!Effect)
	{
		return;
	}

	ABaseCharacter* TempOwner = nullptr;

	for (const FRPGId& Id : Ids)
	{
		if (!CharacterDataMap.Contains(Id))
		{
			continue;
		}

		int32 InstanceIndex = PartyMemberIds.IndexOfByKey(Id);
		if (PartyMemberGuids.IsValidIndex(InstanceIndex))
		{
			if (ABaseCharacter* Instance = InstanceCharacters.FindRef(PartyMemberGuids[InstanceIndex]).Get())
			{
				Instance->AbilitySystemComponent->ApplyGameplayEffectToSelf(Effect, Level, Instance->AbilitySystemComponent->MakeEffectContext());
				continue;
			}
		}

		if (!TempOwner)
		{
			FActorSpawnParameters Params;
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			TempOwner = GetWorld()->SpawnActor<ABaseCharacter>(PlayableCharacterClass, Params);
			TempOwner->PrimaryActorTick.bCanEverTick = false; // Disable ticking for performance
			TempOwner->GetCapsuleComponent()->SetCollisionEnabled(ECollisionEnabled::NoCollision); // Disable collision
		}

		FCharacterSaveData Data;
		Data.Attributes = CharacterDataMap[Id].Attributes;
		TempOwner->SetCharacterData(Data);

		TempOwner->AbilitySystemComponent->ApplyGameplayEffectToSelf(Effect, Level, TempOwner->AbilitySystemComponent->MakeEffectContext());

		// Update character data in subsystem
		for (UAttributeSet* Set : TempOwner->AbilitySystemComponent->GetSpawnedAttributes())
		{
			if (URPGAttributeSet* RPGSet = Cast<URPGAttributeSet>(Set))
			{
				CharacterDataMap[Id].Attributes = TempOwner->GetCharacterData().Attributes;
				RPGSet->SaveAttributesTo(CharacterDataMap[Id]);

				CharacterDataMap[Id].bIsSaveData = true; // Mark as save data
			}
		}
	}

	if (TempOwner)
	{
		TempOwner->Destroy();
	}
}

void UCharacterSubsystem::AddInstanceCharacter(ABaseCharacter* Character)
{
	RegisterCharacter(Character);
}

void UCharacterSubsystem::HandleCharacterReady(ABaseCharacter* Character)
{
	RegisterCharacter(Character);
}

void UCharacterSubsystem::PruneInvalidCharacters() const
{
	for (auto It = InstanceCharacters.CreateIterator(); It; ++It)
	{
		ABaseCharacter* Character = It.Value().Get();
		if (!Character || Character->IsActorBeingDestroyed() || Character->HasCharacterEndedPlay() ||
			!Character->IsCharacterDataInitialized() || Character->GetGameInstance() != GetGameInstance())
		{
			It.RemoveCurrent();
		}
	}
}

bool UCharacterSubsystem::RegisterCharacter(ABaseCharacter* Character)
{
	PruneInvalidCharacters();
	if (!IsValid(Character) || Character->IsActorBeingDestroyed() || Character->HasCharacterEndedPlay() ||
		!Character->GetWorld() || !Character->GetWorld()->IsGameWorld() || Character->GetGameInstance() != GetGameInstance() ||
		!Character->GetId().IsValid() || !Character->GetInstanceId().IsValid() || !Character->IsCharacterDataInitialized())
	{
		return false;
	}

	const FGuid Guid = Character->GetInstanceId();
	if (ABaseCharacter* Existing = InstanceCharacters.FindRef(Guid).Get())
	{
		if (Existing != Character)
		{
			UE_LOG(LogCharacterSubsystem, Error, TEXT("Duplicate character InstanceId %s: %s and %s"),
				*Guid.ToString(), *Existing->GetPathName(), *Character->GetPathName());
			return false;
		}
		return true;
	}
	InstanceCharacters.Add(Guid, Character);
	NotifyPartyCombatContext(GetWorld());
	return true;
}

void UCharacterSubsystem::UnregisterCharacter(ABaseCharacter* Character)
{
	if (!Character)
	{
		return;
	}
	const FGuid Guid = Character->GetInstanceId();
	if (InstanceCharacters.FindRef(Guid).Get() == Character)
	{
		SaveCharacterDataToMap(Character);
		InstanceCharacters.Remove(Guid);
		NotifyPartyCombatContext(GetWorld());
	}
}

ABaseCharacter* UCharacterSubsystem::FindCharacterByInstanceId(const FGuid& InstanceId) const
{
	PruneInvalidCharacters();
	ABaseCharacter* Character = InstanceCharacters.FindRef(InstanceId).Get();
	return Character && Character->IsCharacterDataInitialized() ? Character : nullptr;
}

TArray<ABaseCharacter*> UCharacterSubsystem::FindCharactersById(FRPGId Id) const
{
	PruneInvalidCharacters();
	TArray<ABaseCharacter*> Result;
	for (const auto& Pair : InstanceCharacters)
	{
		ABaseCharacter* Character = Pair.Value.Get();
		if (Character && Character->IsCharacterDataInitialized() && Character->GetId() == Id)
		{
			Result.Add(Character);
		}
	}
	return Result;
}

FCharacterRosterState UCharacterSubsystem::GetCharacterRosterState(FRPGId Id) const
{
	return CharacterRoster.FindRef(Id);
}

ECharacterRosterPresentation UCharacterSubsystem::GetCharacterRosterPresentation(FRPGId Id) const
{
	const FCharacterRosterState State = GetCharacterRosterState(Id);
	if (!State.bUnlocked) { return ECharacterRosterPresentation::Locked; }
	if (State.bTemporarilyAway) { return ECharacterRosterPresentation::TemporarilyAway; }
	return IsPartyMemberRequired(Id) ? ECharacterRosterPresentation::RequiredInParty : ECharacterRosterPresentation::Recruitable;
}

bool UCharacterSubsystem::UnlockCharacter(FRPGId Id)
{
	FCharacterRosterState* State = CharacterRoster.Find(Id);
	if (!State || bIsSpawningPartyMembers) { return false; }
	if (State->bUnlocked) { return true; }
	State->bUnlocked = true;
	OnCharacterRosterChanged.Broadcast();
	return true;
}

bool UCharacterSubsystem::EndCharacterTemporaryLeave(FRPGId Id)
{
	FCharacterRosterState* State = CharacterRoster.Find(Id);
	if (!State || !State->bUnlocked || bIsSpawningPartyMembers) { return false; }
	if (!State->bTemporarilyAway) { return true; }
	State->bTemporarilyAway = false;
	OnCharacterRosterChanged.Broadcast();
	return true;
}

bool UCharacterSubsystem::SetPartyMemberRequired(FRPGId Id, bool bRequired)
{
	if (bIsSpawningPartyMembers || !CanJoinParty(Id) || (bRequired && !IsPartyMember(Id))) { return false; }
	if (IsPartyMemberRequired(Id) == bRequired) { return true; }
	if (bRequired) { RequiredPartyMemberIds.Add(Id); }
	else { RequiredPartyMemberIds.Remove(Id); }
	OnCharacterRosterChanged.Broadcast();
	return true;
}

bool UCharacterSubsystem::IsPartyMemberRequired(FRPGId Id) const
{
	return RequiredPartyMemberIds.Contains(Id);
}

bool UCharacterSubsystem::CanEditPartyMembership(FRPGId Id) const
{
	return CanJoinParty(Id) && !IsPartyMemberRequired(Id);
}

FRPGVoidCoroutine UCharacterSubsystem::BeginCharacterTemporaryLeave(FRPGId Id, bool bReleaseRequirement, bool& bSuccess, FLatentActionInfo LatentInfo)
{
	bSuccess = false;
	const auto Result = co_await BeginCharacterTemporaryLeaveAsync(Id, bReleaseRequirement);
	bSuccess = Result.IsSuccess();
	co_return;
}

TRPGCoroutine<TRPGAsyncResult<>> UCharacterSubsystem::BeginCharacterTemporaryLeaveAsync(FRPGId Id, bool bReleaseRequirement)
{
	if (bIsSpawningPartyMembers)
	{
		co_return TRPGAsyncResult<>::Failure(TEXT("Party.SpawnInProgress"), TEXT("A party change is already in progress."));
	}
	const FCharacterRosterState State = GetCharacterRosterState(Id);
	if (!State.bUnlocked)
	{
		co_return TRPGAsyncResult<>::Failure(TEXT("Party.CharacterLocked"), TEXT("Only unlocked characters can take temporary leave."));
	}
	if (State.bTemporarilyAway) { co_return TRPGAsyncResult<>::Success(); }
	if (IsPartyMemberRequired(Id) && !bReleaseRequirement)
	{
		co_return TRPGAsyncResult<>::Failure(TEXT("Party.RequiredMember"), TEXT("Release the party requirement before taking temporary leave."));
	}

	if (!IsPartyMember(Id))
	{
		CharacterRoster.FindChecked(Id).bTemporarilyAway = true;
		OnCharacterRosterChanged.Broadcast();
		co_return TRPGAsyncResult<>::Success();
	}

	TArray<FRPGId> NewParty = PartyMemberIds;
	NewParty.Remove(Id);
	if (GetPartyMemberInstances().IsEmpty())
	{
		NewParty.RemoveAll([](const FRPGId& Member) { return !Member.IsValid(); });
		if (ValidateParty(NewParty, Id) != EPartyOperationResult::Success)
		{
			co_return TRPGAsyncResult<>::Failure(TEXT("Party.InvalidRoster"), TEXT("The remaining roster is not a valid party."));
		}
		const FRPGId ActiveId = PartyMemberIds.IsValidIndex(PlayerPartyIndex) ? PartyMemberIds[PlayerPartyIndex] : FRPGId();
		PlayerPartyIndex = FMath::Max(0, NewParty.Find(ActiveId));
		PartyMemberIds = MoveTemp(NewParty);
		PartyMemberGuids.Reset();
		PendingPartyMembers.Reset();
		CharacterRoster.FindChecked(Id).bTemporarilyAway = true;
		RequiredPartyMemberIds.Remove(Id);
		OnCharacterRosterChanged.Broadcast();
		co_return TRPGAsyncResult<>::Success();
	}
	ABaseCharacter* Player = GetPlayerCharacter();
	const FVector Location = Player ? Player->GetActorLocation() : FVector::ZeroVector;
	const FRotator Rotation = Player ? Player->GetActorRotation() : FRotator::ZeroRotator;
	co_return co_await RebuildPartyAsync(MoveTemp(NewParty), Location, Rotation, ESpawnPartyMode::KeepControlSameCharacter, {}, false, Id);
}

FRPGVoidCoroutine UCharacterSubsystem::SpawnCharacterAsync(
	FRPGId Id,
	TSubclassOf<ABaseCharacter> CharacterClass,
	FVector Location,
	FRotator Rotation,
	ABaseCharacter*& OutCharacter,
	FLatentActionInfo LatentInfo)
{
	OutCharacter = nullptr;

	const TRPGAsyncResult<ABaseCharacter*> Result = co_await SpawnCharacterCoreAsync(Id, CharacterClass, Location, Rotation);

	if (Result.IsSuccess() && IsValid(Result.Value))
	{
		OutCharacter = Result.Value;
	}
	else
	{
		UE_LOG(
			LogCharacterSubsystem,
			Error,
			TEXT("SpawnCharacterAsync failed for Id: %s"),
			*Id.ToString());
	}

	co_return;
}

TRPGCoroutine<TRPGAsyncResult<ABaseCharacter*>> UCharacterSubsystem::SpawnCharacterCoreAsync(
	FRPGId Id,
	TSubclassOf<ABaseCharacter> CharacterClass,
	FVector Location,
	FRotator Rotation)
{
	if (!Id.IsValid())
	{
		co_return TRPGAsyncResult<ABaseCharacter*>::Failure(
			TEXT("Character.InvalidId"),
			TEXT("Cannot spawn a character with an invalid character Id."));
	}

	UWorld* World = GetWorld();
	if (!IsValid(World))
	{
		co_return TRPGAsyncResult<ABaseCharacter*>::Failure(
			TEXT("Character.InvalidWorld"),
			TEXT("Character subsystem does not have a valid world."));
	}

	TSubclassOf<ABaseCharacter> SpawnClass = CharacterClass;
	if (!SpawnClass)
	{
		SpawnClass = PlayableCharacterClass;
	}
	if (!SpawnClass)
	{
		SpawnClass = ABaseCharacter::StaticClass();
	}

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride =
		ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;
	Params.OverrideLevel = World->PersistentLevel;
	Params.bDeferConstruction = true;

	// Spawn the shell immediately. The coroutine does not return success until
	// its asset and character data are fully initialized.
	ABaseCharacter* NewCharacter = World->SpawnActor<ABaseCharacter>(SpawnClass, Location, Rotation, Params);

	if (!IsValid(NewCharacter))
	{
		co_return TRPGAsyncResult<ABaseCharacter*>::Failure(
			TEXT("Character.SpawnFailed"),
			TEXT("Failed to spawn the character actor."));
	}

	NewCharacter->PrepareForSubsystemSpawn(CharacterDataMap.Contains(Id));
	NewCharacter->FinishSpawning(FTransform(Rotation, Location));
	const TWeakObjectPtr<ABaseCharacter> WeakCharacter(NewCharacter);
	const TWeakObjectPtr<UCharacterSubsystem> WeakThis(this);
	const uint32 RequestSerial = LoadRequestSerial;
	const FCharacterSaveData Data = CharacterDataMap.FindRef(Id);
	const TRPGAsyncResult<> InitResult = co_await NewCharacter->InitializeCharacterAsync(Id, Data);

	UCharacterSubsystem* Subsystem = WeakThis.Get();
	ABaseCharacter* InitializedCharacter = WeakCharacter.Get();
	if (!InitResult.IsSuccess() || !Subsystem || Subsystem->LoadRequestSerial != RequestSerial ||
		!InitializedCharacter || InitializedCharacter->HasCharacterEndedPlay() || !Subsystem->RegisterCharacter(InitializedCharacter))
	{
		if (InitializedCharacter && !InitializedCharacter->IsActorBeingDestroyed())
		{
			InitializedCharacter->Destroy();
		}
		co_return TRPGAsyncResult<ABaseCharacter*>::Failure(TEXT("Character.InitializationFailed"), TEXT("Failed to initialize the character."));
	}
	co_return TRPGAsyncResult<ABaseCharacter*>::Success(InitializedCharacter);
}

ABaseCharacter* UCharacterSubsystem::SpawnCharacterByAsset(UCharacterAsset* Asset, const TSubclassOf<ABaseCharacter> CharacterClass, const FVector Location, const FRotator Rotation)
{
	if (!Asset || !GetWorld())
	{
		UE_LOG(LogCharacterSubsystem, Warning, TEXT(__FUNCTION__ "Invalid Character Asset!"));
		return nullptr;
	}

	TSubclassOf<ABaseCharacter> SpawnClass = CharacterClass;
	if (!SpawnClass)
	{
		SpawnClass = ABaseCharacter::StaticClass();
	}

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;
	Params.OverrideLevel = GetWorld()->PersistentLevel;
	Params.bDeferConstruction = true;

	ABaseCharacter* NewCharacter = GetWorld()->SpawnActor<ABaseCharacter>(SpawnClass, Location, Rotation, Params);
	if (!IsValid(NewCharacter))
	{
		UE_LOG(LogCharacterSubsystem, Warning, TEXT("Failed to spawn character for asset: %s"), *GetNameSafe(Asset));
		return nullptr;
	}

	NewCharacter->PrepareForSubsystemSpawn(CharacterDataMap.Contains(Asset->GetId()));
	NewCharacter->FinishSpawning(FTransform(Rotation, Location));

	if (FCharacterSaveData* SavedData = CharacterDataMap.Find(Asset->GetId()))
	{
		NewCharacter->InitCharacterData(Asset, *SavedData);
	}
	else
	{
		NewCharacter->InitCharacterDataDefault(Asset);
	}

	return NewCharacter;
}

void UCharacterSubsystem::DespawnCharacterInstance(const FGuid& Guid)
{
	if (!Guid.IsValid())
	{
		return;
	}

	if (ABaseCharacter* Character = InstanceCharacters.FindRef(Guid).Get())
	{
		SaveCharacterDataToMap(Character);
		Character->Destroy();
	}

	InstanceCharacters.Remove(Guid);
	NotifyPartyCombatContext(GetWorld());
}

void UCharacterSubsystem::DespawnCharacter(const FGuid& Guid)
{
	if (!Guid.IsValid())
	{
		return;
	}

	DespawnCharacterInstance(Guid);

	const int32 PartyIndex = PartyMemberGuids.IndexOfByKey(Guid);
	if (PartyIndex != INDEX_NONE)
	{
		PartyMemberGuids.RemoveAt(PartyIndex);
		if (PartyMemberIds.IsValidIndex(PartyIndex))
		{
			PartyMemberIds.RemoveAt(PartyIndex);
		}

		PlayerPartyIndex = PartyMemberIds.IsEmpty()
			? INDEX_NONE
			: FMath::Clamp(PlayerPartyIndex, 0, PartyMemberIds.Num() - 1);
		NotifyPartyCombatContext(GetWorld());
	}
}

void UCharacterSubsystem::PartyTravelStart()
{
	for (ABaseCharacter* Character : GetPartyMemberInstances())
	{
		if (!IsValid(Character))
		{
			continue;
		}

		Character->SetActorTickEnabled(false);
		Character->SetActorEnableCollision(false);

		if (UCharacterMovementComponent* Movement = Character->GetCharacterMovement())
		{
			Movement->StopMovementImmediately();
			Movement->DisableMovement();
		}
	}
}

void UCharacterSubsystem::PartyTravelEnd()
{
	const TArray<ABaseCharacter*>& Instances = GetPartyMemberInstances();

	if (Instances.IsEmpty())
	{
		// Core coroutines are eager. Party construction will continue asynchronously
		// and broadcast OnPartyReady only after every member is initialized.
		SpawnPartyMembersCoreAsync(
			FVector::ZeroVector,
			FRotator::ZeroRotator,
			ESpawnPartyMode::KeepControlSameCharacter);
		return;
	}

	for (ABaseCharacter* Character : Instances)
	{
		if (!Character)
		{
			continue;
		}

		Character->SetActorEnableCollision(true);
		Character->SetActorTickEnabled(true);

		if (UCharacterMovementComponent* Movement = Character->GetCharacterMovement())
		{
			Movement->SetMovementMode(MOVE_Walking);
		}
	}

	if (ARPGPlayerController* PlayerController = Cast<ARPGPlayerController>(UGameplayStatics::GetPlayerController(this, 0)))
	{
		ABaseCharacter* PlayerCharacter = GetPlayerCharacter();

		if (PlayerCharacter && PlayerController->GetPawn() != PlayerCharacter)
		{
			PlayerController->PossessCharacterWithMode(PlayerCharacter, ERPGControlMode::None);
		}
	}
}

TArray<FRPGId> UCharacterSubsystem::GetPartyMembers() const
{
	return PartyMemberIds;
}

ABaseCharacter* UCharacterSubsystem::GetPlayerCharacter() const
{
	if (!PartyMemberGuids.IsValidIndex(PlayerPartyIndex))
	{
		return nullptr;
	}

	return FindCharacterByInstanceId(PartyMemberGuids[PlayerPartyIndex]);
}

TArray<ABaseCharacter*> UCharacterSubsystem::GetPartyMemberInstances() const
{
	TArray<ABaseCharacter*> Result;
	for (const FGuid& Guid : PartyMemberGuids)
	{
		if (Guid.IsValid())
		{
			if (ABaseCharacter* Member = FindCharacterByInstanceId(Guid))
			{
				Result.Add(Member);
			}
		}
	}

	return Result;
}

ABaseCharacter* UCharacterSubsystem::GetPartyMemberInstanceById(FRPGId Id) const
{
	const int32 Index = PartyMemberIds.IndexOfByKey(Id);
	if (!PartyMemberGuids.IsValidIndex(Index))
	{
		return nullptr;
	}

	return FindCharacterByInstanceId(PartyMemberGuids[Index]);
}

bool UCharacterSubsystem::AttachPartyMemberInstance(ABaseCharacter* Character)
{
	if (bIsSpawningPartyMembers || !IsValid(Character) || Character->IsActorBeingDestroyed() ||
		Character->GetWorld() != GetWorld() || !Character->GetId().IsValid())
	{
		return false;
	}
	const FGuid Guid = Character->GetInstanceId();
	const FRPGId Id = Character->GetId();
	const int32 Index = PartyMemberIds.IndexOfByKey(Id);
	if (Index == INDEX_NONE || FindCharacterByInstanceId(Guid) != Character) { return false; }
	if (PartyMemberGuids.Contains(Guid)) { return PartyMemberGuids.IsValidIndex(Index) && PartyMemberGuids[Index] == Guid; }
	if (PartyMemberGuids.IsValidIndex(Index) && FindCharacterByInstanceId(PartyMemberGuids[Index])) { return false; }
	if (!PartyMemberGuids.IsValidIndex(Index)) { PartyMemberGuids.SetNum(Index + 1); }
	PartyMemberGuids[Index] = Guid;
	OnPartyConstructed.Broadcast();
	NotifyPartyCombatContext(GetWorld());
	return GetPartyMemberInstanceById(Id) == Character;
}

FRPGVoidCoroutine UCharacterSubsystem::SpawnPartyMembersAsync(
	FVector Location,
	FRotator Rotation,
	ESpawnPartyMode SpawnPartyMode,
	FLatentActionInfo LatentInfo)
{
	const EPartyOperationResult Result = co_await ConfirmPartyEditCoreAsync(Location, Rotation, SpawnPartyMode);
	if (Result != EPartyOperationResult::Success)
	{
		UE_LOG(LogCharacterSubsystem, Warning, TEXT("Party edit could not be confirmed: %s"), *UEnum::GetValueAsString(Result));
	}
	co_return;
}

TRPGCoroutine<TRPGAsyncResult<>> UCharacterSubsystem::SpawnPartyMembersCoreAsync(
	FVector Location,
	FRotator Rotation,
	ESpawnPartyMode SpawnPartyMode)
{
	co_return co_await SpawnNewPartyMembersCoreAsync(
		PartyMemberIds,
		Location,
		Rotation,
		SpawnPartyMode);
}

FRPGVoidCoroutine UCharacterSubsystem::ConfirmPartyEdit(FVector Location, FRotator Rotation, ESpawnPartyMode SpawnPartyMode,
	EPartyOperationResult& Result, FLatentActionInfo LatentInfo)
{
	Result = co_await ConfirmPartyEditCoreAsync(Location, Rotation, SpawnPartyMode);
	co_return;
}

TRPGCoroutine<EPartyOperationResult> UCharacterSubsystem::ConfirmPartyEditCoreAsync(FVector Location, FRotator Rotation, ESpawnPartyMode SpawnPartyMode)
{
	if (bIsSpawningPartyMembers) { co_return EPartyOperationResult::InvalidOperation; }
	TArray<FRPGId> Candidate = GetEditedPartyMembers();
	const EPartyOperationResult Validation = ValidateParty(Candidate);
	if (Validation != EPartyOperationResult::Success) { co_return Validation; }

	const TRPGAsyncResult<> Result = co_await RebuildPartyAsync(MoveTemp(Candidate), Location, Rotation, SpawnPartyMode, {}, true, {}, true);
	co_return Result.IsSuccess() ? EPartyOperationResult::Success : EPartyOperationResult::InvalidOperation;
}

FRPGVoidCoroutine UCharacterSubsystem::SpawnNewPartyMembersAsync(
	TArray<FRPGId> NewParty,
	FVector Location,
	FRotator Rotation,
	ESpawnPartyMode SpawnPartyMode,
	FLatentActionInfo LatentInfo)
{
	const TRPGAsyncResult<> Result =
		co_await SpawnNewPartyMembersCoreAsync(
			MoveTemp(NewParty),
			Location,
			Rotation,
			SpawnPartyMode);

	if (!Result.IsSuccess())
	{
		UE_LOG(
			LogCharacterSubsystem,
			Error,
			TEXT("SpawnNewPartyMembersAsync failed."));
	}

	co_return;
}

TRPGCoroutine<TRPGAsyncResult<>> UCharacterSubsystem::SpawnNewPartyMembersCoreAsync(
	TArray<FRPGId> NewParty,
	FVector Location,
	FRotator Rotation,
	ESpawnPartyMode SpawnPartyMode,
	TFunction<bool()> CanCommit,
	bool bTeleportExistingParty)
{
	co_return co_await RebuildPartyAsync(MoveTemp(NewParty), Location, Rotation, SpawnPartyMode, MoveTemp(CanCommit), bTeleportExistingParty, {});
}

EPartyOperationResult UCharacterSubsystem::ValidateParty(const TArray<FRPGId>& Members, const FRPGId& LeavingId) const
{
	TSet<FRPGId> Seen;
	for (const FRPGId& Id : Members)
	{
		if (!Id.IsValid()) { continue; }
		if (!CharacterRoster.Contains(Id)) { return EPartyOperationResult::CharacterNotFound; }
		if (Id == LeavingId || !CanJoinParty(Id)) { return EPartyOperationResult::CharacterUnavailable; }
		if (Seen.Contains(Id)) { return EPartyOperationResult::AlreadyInParty; }
		Seen.Add(Id);
	}
	if (Seen.IsEmpty()) { return EPartyOperationResult::NoPlayablePartyMember; }
	for (const FRPGId& RequiredId : RequiredPartyMemberIds)
	{
		if (RequiredId != LeavingId && !Seen.Contains(RequiredId)) { return EPartyOperationResult::RequiredPartyMember; }
	}
	if (Seen.Num() > MaxPartyMembers) { return EPartyOperationResult::PartyFull; }
	return EPartyOperationResult::Success;
}

TRPGCoroutine<TRPGAsyncResult<>> UCharacterSubsystem::RebuildPartyAsync(
	TArray<FRPGId> NewParty, FVector Location, FRotator Rotation, ESpawnPartyMode SpawnPartyMode,
	TFunction<bool()> CanCommit, bool bTeleportExistingParty, FRPGId LeavingId, bool bConfirmingPartyEdit)
{
	if (bIsSpawningPartyMembers)
	{
		co_return TRPGAsyncResult<>::Failure(
			TEXT("Party.SpawnInProgress"),
			TEXT("Another party spawn operation is already in progress."));
	}

	if (!PlayableCharacterClass)
	{
		co_return TRPGAsyncResult<>::Failure(
			TEXT("Party.InvalidCharacterClass"),
			TEXT("PlayableCharacterClass is null."));
	}

	NewParty.RemoveAll(
		[](const FRPGId& MemberId)
		{
			return !MemberId.IsValid();
		});

	const EPartyOperationResult Validation = ValidateParty(NewParty, LeavingId);
	if (Validation != EPartyOperationResult::Success)
	{
		co_return TRPGAsyncResult<>::Failure(TEXT("Party.InvalidRoster"),
			UEnum::GetValueAsString(Validation));
	}

	bIsSpawningPartyMembers = true;
	const uint32 ThisLoadRequest = LoadRequestSerial;

	const TArray<FRPGId> OldPartyIds = PartyMemberIds;
	const TArray<FGuid> OldPartyGuids = PartyMemberGuids;
	const int32 OldPlayerPartyIndex = PlayerPartyIndex;

	FRPGId PreviouslyControlledId;
	if (SpawnPartyMode == ESpawnPartyMode::KeepControlSameCharacter && OldPartyIds.IsValidIndex(OldPlayerPartyIndex))
	{
		PreviouslyControlledId = OldPartyIds[OldPlayerPartyIndex];
	}

	// Candidate arrays are not exposed until every new character is ready.
	TArray<FGuid> CandidatePartyGuids;
	CandidatePartyGuids.SetNum(NewParty.Num());

	TSet<FGuid> ReusedGuids;

	for (int32 NewIndex = 0; NewIndex < NewParty.Num(); ++NewIndex)
	{
		for (int32 OldIndex = 0; OldIndex < OldPartyIds.Num(); ++OldIndex)
		{
			if (OldPartyIds[OldIndex] != NewParty[NewIndex] || !OldPartyGuids.IsValidIndex(OldIndex))
			{
				continue;
			}

			const FGuid CandidateGuid = OldPartyGuids[OldIndex];
			if (!CandidateGuid.IsValid() || ReusedGuids.Contains(CandidateGuid))
			{
				continue;
			}

			ABaseCharacter* Candidate = InstanceCharacters.FindRef(CandidateGuid).Get();

			if (IsValid(Candidate) && Candidate->GetId() == NewParty[NewIndex])
			{
				CandidatePartyGuids[NewIndex] = CandidateGuid;
				ReusedGuids.Add(CandidateGuid);
				break;
			}
		}
	}

	struct FPendingPartySpawn
	{
		int32 PartyIndex = INDEX_NONE;
		TRPGCoroutine<TRPGAsyncResult<ABaseCharacter*>> Task;
	};

	TArray<FPendingPartySpawn> PendingSpawns;
	PendingSpawns.Reserve(NewParty.Num());

	// SpawnCharacterCoreAsync is eager. Every task starts here before we await
	// any individual result, so asset loading still proceeds concurrently.
	for (int32 Index = 0; Index < NewParty.Num(); ++Index)
	{
		if (CandidatePartyGuids[Index].IsValid())
		{
			continue;
		}

		FPendingPartySpawn& Pending = PendingSpawns.AddDefaulted_GetRef();

		Pending.PartyIndex = Index;
		Pending.Task = SpawnCharacterCoreAsync(
			NewParty[Index],
			PlayableCharacterClass,
			Location,
			Rotation);
	}

	TArray<FGuid> NewlySpawnedGuids;
	NewlySpawnedGuids.Reserve(PendingSpawns.Num());

	bool bSpawnFailed = false;
	for (FPendingPartySpawn& Pending : PendingSpawns)
	{
		const TRPGAsyncResult<ABaseCharacter*> SpawnResult = co_await Pending.Task;

		if (!SpawnResult.IsSuccess() || !IsValid(SpawnResult.Value))
		{
			// Other tasks started eagerly and may still produce actors that need cleanup.
			bSpawnFailed = true;
			continue;
		}

		const FGuid SpawnedGuid = SpawnResult.Value->GetInstanceId();

		CandidatePartyGuids[Pending.PartyIndex] = SpawnedGuid;
		NewlySpawnedGuids.Add(SpawnedGuid);
	}

	const bool bExpired = (CanCommit && !CanCommit()) || ThisLoadRequest != LoadRequestSerial;
	if (bSpawnFailed || bExpired)
	{
		for (const FGuid& SpawnedGuid : NewlySpawnedGuids)
		{
			DespawnCharacterInstance(SpawnedGuid);
		}
		bIsSpawningPartyMembers = false;
		co_return TRPGAsyncResult<>::Failure(
			bSpawnFailed ? TEXT("Party.MemberSpawnFailed") : TEXT("Party.RequestExpired"),
			bSpawnFailed ? TEXT("One or more party members failed to spawn.") : TEXT("The party request expired before it could commit."));
	}

	const TWeakObjectPtr<APlayerController> Controller = UGameplayStatics::GetPlayerController(GetWorld(), 0);
	const ABaseCharacter* ControlledPawn = Controller.IsValid() ? Cast<ABaseCharacter>(Controller->GetPawn()) : nullptr;
	const bool bLeavingControlledCharacter = LeavingId.IsValid() && (ControlledPawn
		? ControlledPawn->GetId() == LeavingId && OldPartyGuids.Contains(ControlledPawn->GetInstanceId())
		: PreviouslyControlledId == LeavingId);
	int32 HandoffIndex = INDEX_NONE;
	for (int32 Index = 0; Index < CandidatePartyGuids.Num(); ++Index)
	{
		ABaseCharacter* Candidate = FindCharacterByInstanceId(CandidatePartyGuids[Index]);
		if (!Candidate)
		{
			for (const FGuid& SpawnedGuid : NewlySpawnedGuids)
			{
				DespawnCharacterInstance(SpawnedGuid);
			}

			bIsSpawningPartyMembers = false;
			co_return TRPGAsyncResult<>::Failure(
				TEXT("Party.InvalidCandidate"),
				TEXT("The constructed party contains an invalid character."));
		}
		if (bLeavingControlledCharacter && HandoffIndex == INDEX_NONE && !(Candidate->CombatComponent && Candidate->CombatComponent->IsCharacterDead()))
		{
			HandoffIndex = Index;
		}
	}
	if (bLeavingControlledCharacter && HandoffIndex == INDEX_NONE)
	{
		for (const FGuid& SpawnedGuid : NewlySpawnedGuids) { DespawnCharacterInstance(SpawnedGuid); }
		bIsSpawningPartyMembers = false;
		co_return TRPGAsyncResult<>::Failure(TEXT("Party.NoPlayableMember"), TEXT("No remaining character can take control."));
	}

	// Commit atomically only after every new member is initialized.
	PartyMemberIds = NewParty;
	PartyMemberGuids = CandidatePartyGuids;
	if (bConfirmingPartyEdit || NewParty != OldPartyIds) { PendingPartyMembers.Reset(); }
	if (LeavingId.IsValid())
	{
		CharacterRoster.FindChecked(LeavingId).bTemporarilyAway = true;
		RequiredPartyMemberIds.Remove(LeavingId);
	}

	if (SpawnPartyMode == ESpawnPartyMode::KeepControlSameCharacter)
	{
		const int32 NewPlayerIndex = NewParty.IndexOfByKey(PreviouslyControlledId);

		PlayerPartyIndex =
			NewPlayerIndex != INDEX_NONE
			? NewPlayerIndex
			: 0;
	}
	else
	{
		PlayerPartyIndex =
			FMath::Clamp(
				OldPlayerPartyIndex,
				0,
				NewParty.Num() - 1);
	}

	if (HandoffIndex != INDEX_NONE)
	{
		PlayerPartyIndex = HandoffIndex;
		if (APlayerController* PlayerController = Controller.Get())
		{
			if (ARPGPlayerController* RPGController = Cast<ARPGPlayerController>(PlayerController)) { RPGController->PossessCharacter(GetPlayerCharacter()); }
			else { PlayerController->Possess(GetPlayerCharacter()); }
		}
	}

	// Old actors are destroyed only after the new party state has committed.
	for (const FGuid& OldGuid : OldPartyGuids)
	{
		if (OldGuid.IsValid() && !ReusedGuids.Contains(OldGuid))
		{
			DespawnCharacterInstance(OldGuid);
		}
	}

	if (bTeleportExistingParty) { TeleportPartyMembers(Location, Rotation); }
	bPartyTeleportDone = true;
	bIsSpawningPartyMembers = false;

	if (bTeleportExistingParty || GetPlayerCharacter() == nullptr || !GetPlayerCharacter()->IsPlayerControlled()) { PossessParty(); }

	OnPartyConstructed.Broadcast();
	OnPartyReady.Broadcast();
	if (LeavingId.IsValid()) { OnCharacterRosterChanged.Broadcast(); }
	NotifyPartyCombatContext(GetWorld());

	co_return TRPGAsyncResult<>::Success();
}

void UCharacterSubsystem::DespawnPartyMembers()
{
	for (const FGuid& Guid : PartyMemberGuids)
	{
		DespawnCharacterInstance(Guid);
	}
}

void UCharacterSubsystem::TeleportPartyMembers(const FVector Location, const FRotator Rotation)
{
	for (int32 i = 0; i < PartyMemberGuids.Num(); i++)
	{
		const FGuid& Guid = PartyMemberGuids[i];
		ABaseCharacter* Character = FindCharacterByInstanceId(Guid);
		if (!Character)
		{
			continue;
		}

		FVector SpawnLocation = Location;
		FRotator SpawnRotation = Rotation;

		if (i != PlayerPartyIndex)
		{
			SpawnLocation.X += FMath::RandRange(-SpawnLocationOffset, SpawnLocationOffset);
			SpawnLocation.Y += FMath::RandRange(-SpawnLocationOffset, SpawnLocationOffset);
			SpawnRotation.Yaw += FMath::RandRange(-SpawnRotationOffset, SpawnRotationOffset);
		}

		Character->SetActorLocationAndRotation(SpawnLocation, SpawnRotation);

		// TODO: Reset character state (e.g., stop animations, reset physics, etc.)
	}
}

void UCharacterSubsystem::AddPartyMember(const FRPGId& Id, const int32 Index)
{
	EPartyOperationResult Result;
	AddPartyMember(Result, Id, Index);
}

void UCharacterSubsystem::RemovePartyMember(const FRPGId& Id)
{
	EPartyOperationResult Result;
	RemovePartyMember(Result, Id);
}

void UCharacterSubsystem::RemovePartyMemberByIndex(const int32 Index)
{
	EPartyOperationResult Result;
	RemovePartyMemberByIndex(Result, Index);
}

const TArray<FRPGId>& UCharacterSubsystem::GetEditedPartyMembers() const
{
	return PendingPartyMembers.IsSet() ? PendingPartyMembers.GetValue() : PartyMemberIds;
}

TArray<FRPGId> UCharacterSubsystem::GetPartyEditMembers() const
{
	return GetEditedPartyMembers();
}

void UCharacterSubsystem::DiscardPartyEdit()
{
	if (!bIsSpawningPartyMembers) { PendingPartyMembers.Reset(); }
}

void UCharacterSubsystem::AddPartyMember(OUT EPartyOperationResult& Result, FRPGId Id, const int32 Index)
{
	if (bIsSpawningPartyMembers)
	{
		Result = EPartyOperationResult::InvalidOperation;
		return;
	}
	if (!Id.IsValid())
	{
		Result = EPartyOperationResult::CharacterNotFound;
		return;
	}
	if (GetCharacterRosterState(Id).bTemporarilyAway)
	{
		Result = EPartyOperationResult::CharacterUnavailable;
		return;
	}

	TArray<FRPGId> Candidate = GetEditedPartyMembers();
	if (Candidate.Contains(Id))
	{
		Result = EPartyOperationResult::AlreadyInParty;
		return;
	}

	if (Candidate.IsValidIndex(Index))
	{
		if (IsPartyMemberRequired(Candidate[Index]))
		{
			Result = EPartyOperationResult::RequiredPartyMember;
			return;
		}
		Candidate[Index] = Id;
	}
	else if (Index != INDEX_NONE)
	{
		Result = EPartyOperationResult::InvalidOperation;
		return;
	}

	else if (FRPGId* EmptySlot = Candidate.FindByPredicate([](const FRPGId& Member) { return !Member.IsValid(); }))
	{
		*EmptySlot = Id;
	}
	else if (Candidate.Num() < MaxPartyMembers)
	{
		Candidate.Add(Id);
	}
	else
	{
		Result = EPartyOperationResult::PartyFull;
		return;
	}
	PendingPartyMembers = MoveTemp(Candidate);
	Result = EPartyOperationResult::Success;
}

void UCharacterSubsystem::RemovePartyMember(OUT EPartyOperationResult& Result, FRPGId Id)
{
	if (!Id.IsValid())
	{
		Result = EPartyOperationResult::CharacterNotFound;
		return;
	}

	const int32 FoundIndex = GetEditedPartyMembers().IndexOfByKey(Id);
	if (FoundIndex == INDEX_NONE) { Result = EPartyOperationResult::NotInParty; }
	else { RemovePartyMemberByIndex(Result, FoundIndex); }
}

void UCharacterSubsystem::RemovePartyMemberByIndex(OUT EPartyOperationResult& Result, const int32 Index)
{
	const TArray<FRPGId>& EditedMembers = GetEditedPartyMembers();
	if (bIsSpawningPartyMembers || !EditedMembers.IsValidIndex(Index))
	{
		Result = EPartyOperationResult::InvalidOperation;
		return;
	}
	if (!EditedMembers[Index].IsValid())
	{
		Result = EPartyOperationResult::NotInParty;
		return;
	}
	if (IsPartyMemberRequired(EditedMembers[Index]))
	{
		Result = EPartyOperationResult::RequiredPartyMember;
		return;
	}
	TArray<FRPGId> Candidate = EditedMembers;
	Candidate[Index] = FRPGId();
	PendingPartyMembers = MoveTemp(Candidate);
	Result = EPartyOperationResult::Success;
}

bool UCharacterSubsystem::IsPartyMember(FRPGId Id) const
{
	return PartyMemberIds.Contains(Id);
}

int32 UCharacterSubsystem::GetPartyIndexById(FRPGId Id) const
{
	return GetEditedPartyMembers().Find(Id);
}

bool UCharacterSubsystem::CanJoinParty(FRPGId Id) const
{
	const FCharacterRosterState State = GetCharacterRosterState(Id);
	return State.bUnlocked && !State.bTemporarilyAway;
}

bool UCharacterSubsystem::IsPartyEmpty() const
{
	return !GetEditedPartyMembers().ContainsByPredicate([](const FRPGId& Id) { return Id.IsValid(); });
}

void UCharacterSubsystem::PossessParty()
{
	if (ARPGPlayerController* PC = Cast<ARPGPlayerController>(UGameplayStatics::GetPlayerController(GetWorld(), 0)))
	{
		if (ABaseCharacter* Member = GetPlayerCharacter()) { PC->PossessCharacter(Member); }
	}
}

void UCharacterSubsystem::SwitchToCharacter(ESwitchCharacterPolicy SwitchPolicy, float DurationOverridden, bool bCanSwitchToDead)
{
	const int32 Count = PartyMemberGuids.Num();
	const int32 Direction = SwitchPolicy == ESwitchCharacterPolicy::ToNext ? 1 : -1;
	for (int32 Step = 1; Step < Count; ++Step)
	{
		const int32 Index = (FMath::Clamp(PlayerPartyIndex, 0, Count - 1) + Count + Direction * Step) % Count;
		const ABaseCharacter* Candidate = FindCharacterByInstanceId(PartyMemberGuids[Index]);
		if (Candidate && (bCanSwitchToDead || !(Candidate->CombatComponent && Candidate->CombatComponent->IsCharacterDead())))
		{
			SwitchPlayerCharacterByIndex(Index, DurationOverridden);
			return;
		}
	}
}

void UCharacterSubsystem::SwitchPlayerCharacterByIndex(const int32 Index, const float DurationOverridden)
{
	if (bIsSpawningPartyMembers || !PartyMemberGuids.IsValidIndex(Index) || !PartyMemberIds.IsValidIndex(Index) || !CanJoinParty(PartyMemberIds[Index]))
	{
		return;
	}

	if (APlayerController* PC = UGameplayStatics::GetPlayerController(GetWorld(), 0))
	{
		ABaseCharacter* NewPlayerCharacter = InstanceCharacters.FindRef(PartyMemberGuids[Index]).Get();

		if (NewPlayerCharacter && NewPlayerCharacter->GetId() == PartyMemberIds[Index])
		{
			if (GetPlayerCharacter() == NewPlayerCharacter)
			{
				return;
			}

			// We do not want character to move when switching
			if (UCharacterControlComponent* ControlComponent = PC->FindComponentByClass<UCharacterControlComponent>())
			{
				ControlComponent->DisableAllInputs();
			}

			if (ARPGPlayerCameraManager* CamMgr = Cast<ARPGPlayerCameraManager>(PC->PlayerCameraManager))
			{
				CamMgr->ActorCameraViewTransition(
					NewPlayerCharacter,
					DurationOverridden >= 0.0f ? DurationOverridden : SwitchCharacterDuration,
					nullptr,
					[WeakThis = TWeakObjectPtr<UCharacterSubsystem>(this), Guid = NewPlayerCharacter->GetInstanceId()](const FVector& Position, const FRotator& Rotation) {
						UCharacterSubsystem* Characters = WeakThis.Get();
						if (!Characters) { return; }
						const int32 CurrentIndex = Characters->PartyMemberGuids.Find(Guid);
						ABaseCharacter* Target = Characters->FindCharacterByInstanceId(Guid);
						if (!Target || !Characters->PartyMemberIds.IsValidIndex(CurrentIndex) || Characters->PartyMemberIds[CurrentIndex] != Target->GetId())
						{
							if (APlayerController* PC = UGameplayStatics::GetPlayerController(Characters->GetWorld(), 0))
							{
								if (UCharacterControlComponent* Control = PC->FindComponentByClass<UCharacterControlComponent>()) { Control->EnableAllInputs(); }
							}
							return;
						}
						Characters->PlayerPartyIndex = CurrentIndex;
						Characters->UpdatePossessedCharacter(Target, Position, Rotation);
					}
				);
			}
		}
	}
}

void UCharacterSubsystem::SwitchPlayerCharacterById(FRPGId Id, const float DurationOverridden)
{
	SwitchPlayerCharacterByIndex(PartyMemberIds.IndexOfByKey(Id), DurationOverridden);
}

void UCharacterSubsystem::UpdatePossessedCharacter(ABaseCharacter* NewCharacter, const FVector& Position, const FRotator& Rotation)
{
	if (!NewCharacter)
	{
		return;
	}

	if (ARPGPlayerController* PC = Cast<ARPGPlayerController>(UGameplayStatics::GetPlayerController(GetWorld(), 0)))
	{
		// A camera transition can theoretically complete after another possession
		// path has already selected this pawn. Avoid a redundant direct Possess;
		// ARPGPlayerController::PossessCharacter also protects this invariant for
		// the party-ready path.
		if (PC->GetPawn() != NewCharacter)
		{
			PC->PossessCharacter(NewCharacter);
		}

		PC->SetControlRotation(Rotation);
	}
	else
	{
		UE_LOG(LogCharacterSubsystem, Warning, TEXT("PlayerController is not a RPGPlayerController!"));
	}
}

FName UCharacterSubsystem::GetSaveModuleType() const
{
	return FCharacterSaveModule::StaticStruct()->GetFName();
}

void UCharacterSubsystem::SaveDataTo(FInstancedStruct& SaveData)
{
	SaveData.Reset();

	FCharacterSaveModule CharacterSave;

	// Force save all party members' data to map before saving
	SavePartyMembersDataToMap();

	CharacterSave.CharacterData = CharacterDataMap;

	CharacterSave.PlayerPartyIndex = PlayerPartyIndex;
	CharacterSave.PartyMembers = PartyMemberIds;
	CharacterSave.Roster = CharacterRoster;
	CharacterSave.RequiredPartyMembers = RequiredPartyMemberIds;

	SaveData.InitializeAs<FCharacterSaveModule>(CharacterSave);
}

void UCharacterSubsystem::LoadDataFrom(const FInstancedStruct& SaveData)
{
	// GameInstanceSubsystem survives map changes and repeated loads. Clear the
	// previous runtime layer before accepting the new saved data.
	const uint32 ThisLoadRequest = ++LoadRequestSerial;
	TWeakObjectPtr<UCharacterSubsystem> WeakThis(this);
	PendingPartyMembers.Reset();

	if (const FCharacterSaveModule* CharacterSave = SaveData.GetPtr<FCharacterSaveModule>())
	{
		CharacterDataMap = CharacterSave->CharacterData;
		PlayerPartyIndex = CharacterSave->PlayerPartyIndex;
		PartyMemberIds = CharacterSave->PartyMembers;
		CharacterRoster = CharacterSave->Roster;
		RequiredPartyMemberIds = CharacterSave->RequiredPartyMembers;

		OnCharacterDataRestored.Broadcast();
		OnCharacterRosterChanged.Broadcast();
		OnLoadComplete().Broadcast();

		return;
	}

	CharacterDataMap.Reset();
	CharacterRoster.Reset();
	RequiredPartyMemberIds.Reset();
	const UCharacterSystemSettings* Settings = GetDefault<UCharacterSystemSettings>();
	if (!Settings)
	{
		OnCharacterDataRestored.Broadcast();
		OnLoadComplete().Broadcast();
		return;
	}

	PartyMemberIds = Settings->DefaultPartyMembers;
	PlayerPartyIndex = Settings->DefaultPlayerIndex;
	const TArray<FRPGId> DefaultParty = Settings->DefaultPartyMembers;
	TArray<FRPGId> RosterIds = Settings->PlayableCharacters;
	for (const FRPGId& Id : DefaultParty) { RosterIds.AddUnique(Id); }
	RosterIds.RemoveAll([](const FRPGId& Id) { return !Id.IsValid(); });

	URPGAssetLibrary::LoadAssetArrayByRPGIdsAsync(RosterIds, {},
		[WeakThis, ThisLoadRequest, DefaultParty](TArray<URPGPrimaryAsset*> Result)
		{
			UCharacterSubsystem* StrongThis = WeakThis.Get();
			if (!StrongThis || StrongThis->LoadRequestSerial != ThisLoadRequest)
			{
				return;
			}

			for (URPGPrimaryAsset* Asset : Result)
			{
				if (UCharacterAsset* CharacterAsset = Cast<UCharacterAsset>(Asset))
				{
					const FRPGId Id = CharacterAsset->GetId();
					StrongThis->CharacterDataMap.Add(Id, CharacterAsset->GetDefaultData());
					StrongThis->CharacterRoster.Add(Id).bUnlocked = CharacterAsset->StartsUnlocked() || DefaultParty.Contains(Id);
				}
			}

			StrongThis->OnCharacterDataRestored.Broadcast();
			StrongThis->OnCharacterRosterChanged.Broadcast();
			StrongThis->OnLoadComplete().Broadcast();
		});
}

FSimpleMulticastDelegate& UCharacterSubsystem::OnLoadComplete()
{
	return LoadCompleteDelegate;
}


TRPGCoroutine<TRPGAsyncResult<ABaseCharacter*>> UCharacterSubsystem::SpawnSceneCharacterAsync(
	FRPGId Id, TSubclassOf<ABaseCharacter> CharacterClass, FVector Location, FRotator Rotation)
{
	if (!GetWorld() || !GetWorld()->HasBegunPlay())
	{ co_return TRPGAsyncResult<ABaseCharacter*>::Failure(TEXT("Character.WorldNotReady"), TEXT("Scene spawning requires a world in play.")); }
	co_return co_await SpawnCharacterCoreAsync(Id, CharacterClass, Location, Rotation);
}
