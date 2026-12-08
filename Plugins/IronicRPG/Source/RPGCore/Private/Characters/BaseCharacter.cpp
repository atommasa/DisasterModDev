// Copyright Ironic Studio. All Rights Reserved.


#include "Characters/BaseCharacter.h"
#include "Characters/CharacterAppearanceAsset.h"
#include "Characters/Components/CharacterAppearanceComponent.h"
#include "Characters/Components/RPGCharacterMovementComponent.h"
#include "Characters/Components/CombatComponent.h"
#include "Abilities/RPGAbilitySystemComponent.h"
#include "Characters/Attributes/RPGAttributeSet.h"
#include "Characters/Attributes/CombatAttributeSet.h"
#include "Characters/Attributes/LevelAttributeSet.h"

#include "Abilities/RPGGameplayAbility.h"

#include "Components/CapsuleComponent.h"

#include "Helpers/RPGHelperMacros.h"
#include "Assets/RPGAssetLibrary.h"

#include "AIController.h"
#include "BrainComponent.h"
#include "NavigationInvokerComponent.h"

#include "Chooser.h"
#include "ChooserFunctionLibrary.h"
#include "ObjectChooser_Asset.h"
#include "GameplayTagColumn.h"

FOnCharacterDataInitialized ABaseCharacter::OnCharacterReady;
FOnCharacterDataInitialized ABaseCharacter::OnCharacterEndingPlay;

// Sets default values
ABaseCharacter::ABaseCharacter(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer.SetDefaultSubobjectClass<URPGCharacterMovementComponent>(CharacterMovementComponentName))
{
 	// We don't need to call Tick every frame
	PrimaryActorTick.bCanEverTick = false;

	// We do not use network replication by default
	bReplicates = false;
	SetReplicateMovement(false);

	bAlwaysRelevant = false;
	bOnlyRelevantToOwner = false;
	bNetUseOwnerRelevancy = false;

	NetDormancy = DORM_Never;
	NetUpdateFrequency = 0.0f;
	MinNetUpdateFrequency = 0.0f;

	// Controller settings
	bUseControllerRotationPitch = false;
	bUseControllerRotationYaw = false;
	bUseControllerRotationRoll = false;

	if (USkeletalMeshComponent* MeshComp = GetMesh())
	{
		MeshComp->SetRelativeRotation(FRotator(0.f, 270.f, 0.f));
	}

	// Create Navigation Invoker Component
	NavigationInvoker = CreateDefaultSubobject<UNavigationInvokerComponent>(TEXT("NavigationInvokerComp"));

	// Create AbilitySystemComponent
	AbilitySystemComponent = CreateDefaultSubobject<URPGAbilitySystemComponent>(TEXT("AbilitySystemComp"));
	AppearanceComponent = CreateDefaultSubobject<UCharacterAppearanceComponent>(TEXT("AppearanceComp"));

	AutoPossessAI = EAutoPossessAI::Disabled;

}

// Called when the game starts or when spawned
void ABaseCharacter::BeginPlay()
{
	Super::BeginPlay();

	// Initialize team tag
	ResetDefaultTeamTag();
	bCharacterEndedPlay = false;
	if (bInitializeOnBeginPlay && CharacterId.IsValid() && !IsCharacterDataInitialized() && !ActiveCharacterInitialization)
	{
		InitCharacterDataDefaultById(CharacterId);
	}
}

void ABaseCharacter::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	bCharacterEndedPlay = true;
	OnCharacterEndingPlay.Broadcast(this);
	CancelCharacterInitialization();
	bCharacterDataInitialized = false;
	OnCharacterDataInitializing.Broadcast(this);
	// Do not allow an old animation preload request to complete after this
	// character has entered EndPlay or after a world travel has completed.
	CancelActiveAnimPreload();

	if (AIController)
	{
		if (UBrainComponent* Brain = AIController->GetBrainComponent())
		{
			Brain->StopLogic(TEXT("Character EndPlay"));
		}

		AIController->UnPossess();
	}

	RPGFlow::NotifyObjectEndingPlay(this);

	Super::EndPlay(EndPlayReason);
}

void ABaseCharacter::PostInitializeComponents()
{
	// Blueprint components already exist; resolve combat before Pawn initialization may auto-possess.
	CombatComponent = FindComponentByClass<UCombatComponent>();

	Super::PostInitializeComponents();

	EnsureInstanceId();

	if (!GetWorld() || !GetWorld()->IsGameWorld() || !AbilitySystemComponent)
	{
		return;
	}

	AbilitySystemComponent->InitAbilityActorInfo(this, this); // OwnerActor, AvatarActor

	if (!HasAuthority())
	{
		return;
	}
	
	// Create configured Attribute Sets before character data is available.
	for (TSubclassOf<URPGAttributeSet> AttributeClass : AttributeSets)
	{
		AddCharacterAttributeSet(AttributeClass);
	}
}

void ABaseCharacter::EnsureInstanceId()
{
	if (IsTemplate()) { return; }
	const ABaseCharacter* Archetype = Cast<ABaseCharacter>(GetArchetype());
	if (!InstanceId.IsValid() || (Archetype && Archetype != this && InstanceId == Archetype->InstanceId))
	{
		InstanceId = FGuid::NewGuid();
#if WITH_EDITOR
		bInstanceIdNeedsSave = true;
#endif
	}
#if WITH_EDITOR
	// PostLoad may precede the owning world's adoption by the editor.
	if (bInstanceIdNeedsSave && !IsRunningCommandlet() && GetWorld() && GetWorld() == GWorld && GetWorld()->WorldType == EWorldType::Editor)
	{
		MarkPackageDirty();
		bInstanceIdNeedsSave = false;
	}
#endif
}

void ABaseCharacter::PostActorCreated()
{
	Super::PostActorCreated();
	EnsureInstanceId();
}

void ABaseCharacter::PostLoad()
{
	Super::PostLoad();
	EnsureInstanceId();
}

void ABaseCharacter::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	EnsureInstanceId();
#if WITH_EDITOR
	UpdateCharacterPreview();
#endif
}

void ABaseCharacter::PostRegisterAllComponents()
{
	Super::PostRegisterAllComponents();
	EnsureInstanceId();
#if WITH_EDITOR
	UpdateCharacterPreview();
#endif
}

void ABaseCharacter::ApplyCharacterDimensions(const UCharacterAsset* Asset)
{
	GetCapsuleComponent()->SetCapsuleSize(Asset->GetDefaultCapsuleRadius(), Asset->GetDefaultCapsuleHalfHeight());
	GetMesh()->SetRelativeLocation(FVector(0.f, 0.f, -Asset->GetDefaultCapsuleHalfHeight()));
}

void ABaseCharacter::AddCharacterAttributeSet(TSubclassOf<URPGAttributeSet> AttributeClass)
{
	if (!HasAuthority() || !AbilitySystemComponent || !AttributeClass || AttributeClass->HasAnyClassFlags(CLASS_Abstract))
	{
		return;
	}
	for (const UAttributeSet* Existing : AbilitySystemComponent->GetSpawnedAttributes())
	{
		if (Existing && Existing->IsA(AttributeClass))
		{
			return;
		}
	}
	URPGAttributeSet* Attributes = NewObject<URPGAttributeSet>(this, AttributeClass);
	AbilitySystemComponent->AddSpawnedAttribute(Attributes);
	Attributes->BindAttributeChangedDelegates(AbilitySystemComponent);
	if (UCombatAttributeSet* CombatAttributes = Cast<UCombatAttributeSet>(Attributes))
	{
		CombatComponent = FindComponentByClass<UCombatComponent>();
		if (IsValid(CombatComponent) && CombatComponent->IsRegistered())
		{
			CombatAttributes->OnOutOfHealth.AddUObject(CombatComponent, &UCombatComponent::RequestDeath);
			CombatAttributes->OnRevive.AddUObject(CombatComponent, &UCombatComponent::RequestRevive);
			CombatAttributes->OnTakeDamage.AddUObject(CombatComponent, &UCombatComponent::HandleDamage);
		}
	}
}

void ABaseCharacter::PossessedBy(AController* NewController)
{
	Super::PossessedBy(NewController);

	
}

// Called every frame
void ABaseCharacter::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

}

// Called to bind functionality to input
void ABaseCharacter::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
	Super::SetupPlayerInputComponent(PlayerInputComponent);

}

void ABaseCharacter::GetCharacterAnimEntry(FCharacterAnimInput& InputStruct, OUT FCharacterAnimEntry& OutEntry) const
{
	if (!CharacterAsset)
	{
		return;
	}

	UChooserTable* AnimationTable = CharacterAsset->GetAnimationTable().Get();
	if (!AnimationTable)
	{
		UE_LOG(LogTemp, Display, TEXT("[ABaseCharacter::GetCharacterAnimEntry] No animation table found for character %s"), *GetName());

		return;
	}

	const FInstancedStruct& ChooserInstance = UChooserFunctionLibrary::MakeEvaluateChooser(AnimationTable);
	if (!ChooserInstance.IsValid())
	{
		return;
	}

	FChooserEvaluationContext Ctx = UChooserFunctionLibrary::MakeChooserEvaluationContext();
	Ctx.AddStructParam(InputStruct);
	Ctx.AddStructParam(OutEntry);

	TSoftObjectPtr<UObject> ResultObj = UChooserFunctionLibrary::EvaluateObjectChooserBaseSoft(
		Ctx, ChooserInstance, UAnimMontage::StaticClass()
	);

	if (ResultObj.IsNull())
	{
		UE_LOG(LogTemp, Display, TEXT("[ABaseCharacter::GetCharacterAnimEntry] Failed to get montage from animation table for character %s"), *GetName());
		return;
	}

	// Return the found montage
	OutEntry.Montage = ResultObj;
}

void ABaseCharacter::PreloadAnimData(TFunction<void()> Callback)
{
	check(IsInGameThread());

	CancelActiveAnimPreload();

	const TSharedRef<FAnimPreloadRequestState, ESPMode::ThreadSafe> RequestState =
		MakeShared<FAnimPreloadRequestState, ESPMode::ThreadSafe>();

	RequestState->Generation = ++AnimPreloadGeneration;
	RequestState->CompletionCallback = MoveTemp(Callback);
	ActiveAnimPreloadRequest = RequestState;

	if (!AbilitySystemComponent || !CharacterAsset)
	{
		UE_LOG(LogTemp, Warning,
			TEXT("[ABaseCharacter::PreloadAnimData] Missing ability system or character asset for %s; skipping animation preload. Generation=%d"),
			*GetName(), RequestState->Generation);

		RequestState->bEnumerationFinished = true;
		TryFinishAnimPreload(RequestState);
		return;
	}

	UChooserTable* AnimationTable = CharacterAsset->GetAnimationTable().Get();
	if (!AnimationTable)
	{
		UE_LOG(LogTemp, Display,
			TEXT("[ABaseCharacter::PreloadAnimData] No animation table found for character %s; skipping animation preload. Generation=%d"),
			*GetName(), RequestState->Generation);

		RequestState->bEnumerationFinished = true;
		TryFinishAnimPreload(RequestState);
		return;
	}

	TArray<FGameplayTagContainer> AbilityTagsSet;
	for (const auto& AbilityDataPair : AbilitySystemComponent->GetLearnedAbilities())
	{
		if (const UAbilityAsset* AbilityData = AbilityDataPair.Value.AbilityAsset)
		{
			for (const FGameplayTagContainer& Container : AbilityData->GetRequireAnimTagContainers())
			{
				AbilityTagsSet.AddUnique(Container);
			}
		}
	}

	for (FInstancedStruct& Struct : AnimationTable->ColumnsStructs)
	{
		FGameplayTagColumn* Column = Struct.GetMutablePtr<FGameplayTagColumn>();
		if (!Column)
		{
			continue;
		}

		const FChooserParameterGameplayTagBase* Param =
			Column->InputValue.GetPtr<FChooserParameterGameplayTagBase>();
		if (!Param)
		{
			continue;
		}

#if WITH_EDITORONLY_DATA
		const TArray<FInstancedStruct>* ResultsStructsPtr =
			AnimationTable->IsCookedData() ? &AnimationTable->CookedResults : &AnimationTable->ResultsStructs;
#else
		const TArray<FInstancedStruct>* ResultsStructsPtr = &AnimationTable->CookedResults;
#endif

		if (!ResultsStructsPtr)
		{
			UE_LOG(LogTemp, Display,
				TEXT("[ABaseCharacter::PreloadAnimData] No results found for character %s; skipping animation preload. Generation=%d"),
				*GetName(), RequestState->Generation);

			RequestState->bEnumerationFinished = true;
			TryFinishAnimPreload(RequestState);
			return;
		}

		const TArray<FInstancedStruct>& ResultsStructs = *ResultsStructsPtr;
		UE_LOG(LogTemp, Display,
			TEXT("[ABaseCharacter::PreloadAnimData] Found %d rows for character %s. Generation=%d"),
			ResultsStructs.Num(), *GetName(), RequestState->Generation);
		
		bool bHasMatchingTag = false;
		for (int32 Index = 0; Index < Column->RowValues.Num(); ++Index)
		{
			if (!AbilityTagsSet.Contains(Column->RowValues[Index]) || !ResultsStructs.IsValidIndex(Index))
			{
				continue;
			}

			UE_LOG(LogTemp, Display,
				TEXT("[ABaseCharacter::PreloadAnimData] Container=%s Generation=%d"),
				*Column->RowValues[Index].ToString(), RequestState->Generation);

			RecursivePreloadAnimData(ResultsStructs[Index], RequestState);
			bHasMatchingTag = true;
		}

		RequestState->bEnumerationFinished = true;
		TryFinishAnimPreload(RequestState);

		if (bHasMatchingTag)
		{
			return;
		}
	}

	RequestState->bEnumerationFinished = true;
	TryFinishAnimPreload(RequestState);
}

void ABaseCharacter::RecursivePreloadAnimData(
	const FInstancedStruct& ResultsStruct,
	const TSharedRef<FAnimPreloadRequestState, ESPMode::ThreadSafe>& RequestState)
{
	check(IsInGameThread());

	if (RequestState->bCanceled || RequestState->bFinished)
	{
		return;
	}

	if (const FSoftAssetChooser* SoftAssetChooser = ResultsStruct.GetPtr<FSoftAssetChooser>())
	{
		if (SoftAssetChooser->Asset.IsNull())
		{
			return;
		}

		++RequestState->PendingCount;

		const TWeakObjectPtr<ABaseCharacter> WeakThis(this);
		const TWeakPtr<FAnimPreloadRequestState, ESPMode::ThreadSafe> WeakRequest = RequestState;

		TSharedPtr<FStreamableHandle> Handle = UAssetManager::GetStreamableManager().RequestAsyncLoad(
			SoftAssetChooser->Asset.ToSoftObjectPath(),
			FStreamableDelegate::CreateLambda([WeakThis, WeakRequest]()
			{
				ABaseCharacter* StrongThis = WeakThis.Get();
				const TSharedPtr<FAnimPreloadRequestState, ESPMode::ThreadSafe> StrongRequest = WeakRequest.Pin();
				if (!StrongThis || !StrongRequest)
				{
					return;
				}

				StrongRequest->PendingCount = FMath::Max(0, StrongRequest->PendingCount - 1);

				if (StrongRequest->bCanceled || StrongRequest->bFinished)
				{
					return;
				}

				StrongThis->TryFinishAnimPreload(StrongRequest.ToSharedRef());
			}));

		if (Handle.IsValid())
		{
			RequestState->Handles.Add(Handle);
		}
		else
		{
			RequestState->PendingCount = FMath::Max(0, RequestState->PendingCount - 1);
			UE_LOG(LogTemp, Warning,
				TEXT("[ABaseCharacter::RecursivePreloadAnimData] Failed to create preload handle for character %s. Generation=%d"),
				*GetName(), RequestState->Generation);
		}

		return;
	}

	if (const FNestedChooser* NestedChooser = ResultsStruct.GetPtr<FNestedChooser>())
	{
		UChooserTable* NestedTable = Cast<UChooserTable>(NestedChooser->Chooser);
		if (!NestedTable)
		{
			return;
		}

		const TArray<FInstancedStruct>* ResultsStructsPtr = nullptr;
#if WITH_EDITORONLY_DATA
		ResultsStructsPtr = NestedTable->IsCookedData() ? &NestedTable->CookedResults : &NestedTable->ResultsStructs;
#else
		ResultsStructsPtr = &NestedTable->CookedResults;
#endif

		if (!ResultsStructsPtr)
		{
			return;
		}

		for (const FInstancedStruct& NestedResultStruct : *ResultsStructsPtr)
		{
			RecursivePreloadAnimData(NestedResultStruct, RequestState);
		}
	}
}

void ABaseCharacter::TryFinishAnimPreload(
	const TSharedRef<FAnimPreloadRequestState, ESPMode::ThreadSafe>& RequestState)
{
	check(IsInGameThread());

	if (RequestState->bCanceled || RequestState->bFinished ||
		!RequestState->bEnumerationFinished || RequestState->PendingCount > 0)
	{
		return;
	}

	if (!ActiveAnimPreloadRequest.IsValid() ||
		ActiveAnimPreloadRequest.Get() != &RequestState.Get())
	{
		return;
	}

	RequestState->bFinished = true;
	RequestState->Handles.Empty();

	UE_LOG(LogTemp, Display,
		TEXT("[ABaseCharacter::PreloadAnimData] Finished animation preload for character %s. Generation=%d"),
		*GetName(), RequestState->Generation);

	TFunction<void()> CompletionCallback = MoveTemp(RequestState->CompletionCallback);
	ActiveAnimPreloadRequest.Reset();

	if (CompletionCallback)
	{
		CompletionCallback();
	}
}

void ABaseCharacter::CancelActiveAnimPreload()
{
	check(IsInGameThread());

	if (!ActiveAnimPreloadRequest.IsValid())
	{
		return;
	}

	TSharedPtr<FAnimPreloadRequestState, ESPMode::ThreadSafe> PreviousRequest = MoveTemp(ActiveAnimPreloadRequest);
	PreviousRequest->bCanceled = true;
	PreviousRequest->CompletionCallback = nullptr;

	UE_LOG(LogTemp, Display,
		TEXT("[ABaseCharacter::PreloadAnimData] Canceling generation %d with %d handles for character %s"),
		PreviousRequest->Generation, PreviousRequest->Handles.Num(), *GetName());

	for (const TSharedPtr<FStreamableHandle>& Handle : PreviousRequest->Handles)
	{
		if (Handle.IsValid())
		{
			Handle->CancelHandle();
		}
	}

	PreviousRequest->Handles.Empty();
}

void ABaseCharacter::SetAIControl(bool bEnable)
{
	if (bEnable)
	{
		if (!AIController)
		{
			SpawnDefaultController();
			AIController = Cast<AAIController>(GetController());
		}
		else if (!AIController->GetPawn())
		{
			AIController->Possess(this);
		}
	}
	else
	{
		if (AIController && AIController->GetPawn() == this)
		{
			AIController->UnPossess();
		}
	}
}

bool ABaseCharacter::IsAIControlled() const
{
	return Controller ? Controller->IsA(AAIController::StaticClass()) : false;
}

TSharedRef<ABaseCharacter::FCharacterInitializationRequest> ABaseCharacter::BeginCharacterInitialization(
	const FRPGId& Id, const FCharacterSaveData& Data)
{
	CancelCharacterInitialization();
	bCharacterDataInitialized = false;
	CharacterId = Id;
	ActiveCharacterInitialization = MakeShared<FCharacterInitializationRequest>();
	ActiveCharacterInitialization->Id = Id;
	ActiveCharacterInitialization->Data = Data;
	return ActiveCharacterInitialization.ToSharedRef();
}

void ABaseCharacter::CancelCharacterInitialization()
{
	++CharacterDataGeneration;
	AppearanceComponent->CancelRequest();
	CancelPendingAnimMontageRequests();
	CancelActiveAnimPreload();
	FinishCharacterInitialization(false);
}

void ABaseCharacter::FinishCharacterInitialization(bool bSucceeded)
{
	TSharedPtr<FCharacterInitializationRequest> Request = MoveTemp(ActiveCharacterInitialization);
	if (Request)
	{
		Request->bFinished = true;
		Request->bSucceeded = bSucceeded;
	}

	if (bSucceeded && !bCharacterEndedPlay && !IsActorBeingDestroyed())
	{
		if (bAutoRegister && GetWorld() && GetWorld()->IsGameWorld())
		{
			OnCharacterReady.Broadcast(this);
		}
		OnCharacterDataInitialized.Broadcast(this);
		TryFinishAttributeResourceRestoration();
	}

	if (Request)
	{
		Request->Completed.Broadcast();
	}
}

TRPGCoroutine<TRPGAsyncResult<>> ABaseCharacter::WaitForCharacterInitialization(
	TWeakObjectPtr<ABaseCharacter> Character, TSharedRef<FCharacterInitializationRequest> Request)
{
	if (!Request->bFinished)
	{
		const auto Result = co_await RPGFlow::WaitDelegate(Character.Get(), Request->Completed);
		if (!Result.WasCompleted())
		{
			co_return TRPGAsyncResult<>::Failure(TEXT("Character.EndedPlay"), TEXT("Character initialization was interrupted."));
		}
	}

	ABaseCharacter* Instance = Character.Get();
	if (!Request->bSucceeded || !Instance || Instance->HasCharacterEndedPlay() || !Instance->IsCharacterDataInitialized())
	{
		co_return TRPGAsyncResult<>::Failure(TEXT("Character.InitializationFailed"), TEXT("Character initialization failed or was superseded."));
	}
	co_return TRPGAsyncResult<>::Success();
}

TRPGCoroutine<TRPGAsyncResult<>> ABaseCharacter::InitializeCharacterAsync(FRPGId Id, FCharacterSaveData Data)
{
	if (bCharacterEndedPlay || IsActorBeingDestroyed() || !GetWorld() || !GetWorld()->IsGameWorld() || !Id.IsValid())
	{
		co_return TRPGAsyncResult<>::Failure(TEXT("Character.InvalidRequest"), TEXT("Character initialization requires a live game actor and a valid Id."));
	}

	// Identical pending requests share initialization; changed save data supersedes the old request.
	if (ActiveCharacterInitialization && ActiveCharacterInitialization->Id == Id &&
		FCharacterSaveData::StaticStruct()->CompareScriptStruct(&ActiveCharacterInitialization->Data, &Data, 0))
	{
		co_return co_await WaitForCharacterInitialization(this, ActiveCharacterInitialization.ToSharedRef());
	}

	const TSharedRef<FCharacterInitializationRequest> Request = BeginCharacterInitialization(Id, Data);
	const TWeakObjectPtr<ABaseCharacter> WeakThis(this);
	URPGAssetLibrary::LoadAssetByRPGIdAsync(Id, { "Character", "UI" }, [WeakThis, Request, Data](URPGPrimaryAsset* Result)
		{
			ABaseCharacter* Character = WeakThis.Get();
			if (!Character || Character->bCharacterEndedPlay || Character->IsActorBeingDestroyed() ||
				Character->ActiveCharacterInitialization != Request || Request->bAssetDataApplied)
			{
				return;
			}
			const UCharacterAsset* Asset = Cast<UCharacterAsset>(Result);
			if (!Asset || Asset->GetId() != Request->Id)
			{
				UE_LOG(LogTemp, Warning, TEXT("Character asset load failed for %s"), *Request->Id.ToString());
				Character->FinishCharacterInitialization(false);
				return;
			}
			Request->bAssetDataApplied = true;
			Character->bApplyCharacterDataForRequest = true;
			Character->InitCharacterData(Asset, Data);
			Character->bApplyCharacterDataForRequest = false;
		});

	co_return co_await WaitForCharacterInitialization(WeakThis, Request);
}

TRPGCoroutine<TRPGAsyncResult<>> ABaseCharacter::InitializeCharacterAsync(const UCharacterAsset* Asset, FCharacterSaveData Data)
{
	if (!Asset || bCharacterEndedPlay || IsActorBeingDestroyed() || !GetWorld() || !GetWorld()->IsGameWorld())
	{
		co_return TRPGAsyncResult<>::Failure(TEXT("Character.InvalidRequest"), TEXT("Character initialization requires a live game actor and an asset."));
	}

	const TSharedRef<FCharacterInitializationRequest> Request = BeginCharacterInitialization(Asset->GetId(), Data);
	const TWeakObjectPtr<ABaseCharacter> WeakThis(this);
	bApplyCharacterDataForRequest = true;
	InitCharacterData(Asset, Data);
	bApplyCharacterDataForRequest = false;
	co_return co_await WaitForCharacterInitialization(WeakThis, Request);
}

void ABaseCharacter::InitCharacterData(const UCharacterAsset* Asset, const FCharacterSaveData& Data)
{
	if (bApplyCharacterDataForRequest)
	{
		bApplyCharacterDataForRequest = false;
		ApplyCharacterData(Asset, Data);
		return;
	}
	InitializeCharacterAsync(Asset, Data);
}

void ABaseCharacter::ApplyCharacterData(const UCharacterAsset* Asset, const FCharacterSaveData& Data)
{
	if (!Asset)
	{
		return;
	}

	FString AbilityError;
	if (!Asset->ValidateAbilityDefinitions(AbilityError))
	{
		UE_LOG(LogTemp, Warning, TEXT("Character initialization rejected: %s"), *AbilityError);
		FinishCharacterInitialization(false);
		return;
	}

	bCharacterDataInitialized = false;
	bCharacterDataSetupInProgress = true;
	CharacterAsset = Asset;
	CharacterId = Asset->GetId();

	ApplyCharacterDimensions(Asset);

	// Check Animation Table
	if (!Asset->GetAnimationTable().IsValid())
	{
		UE_LOG(LogTemp, Warning, TEXT("[ABaseCharacter::InitCharacterData] No animation table found for character %s"), *GetName());
	}

	if (!Controller)
	{
		SpawnDefaultController();
	}

	// If the data is from save file, use it directly; otherwise, use the default level attributes from the asset
	if (Data.bIsSaveData)
	{
		SetCharacterData(Data);
	}
	else
	{
		FCharacterSaveData NewData = Asset->GetDefaultData();
		const FGameplayAttribute ExperienceAttribute = ULevelAttributeSet::GetCurrentExpAttribute();
		float ExperienceDelta = 0.f;
		if (bUseCharacterDataMap)
		{
			NewData.Equipment = Data.Equipment;
			NewData.LearnedAbilities = Data.LearnedAbilities;
			NewData.EquippedAbilities = Data.EquippedAbilities;
			if (const float* StoredExperience = Data.Attributes.Find(ExperienceAttribute))
			{
				const float InitialExperience = NewData.Attributes.FindOrAdd(ExperienceAttribute, GetDefault<ULevelAttributeSet>()->GetCurrentExp());
				ExperienceDelta = *StoredExperience - InitialExperience;
			}
		}
		NewData.bIsSaveData = true; // Mark as save data

		SetCharacterData(NewData); // Set default data first

		// Then initialize attributes with growth curve
		if (UCurveTable* GrowthTable = Asset->GetGrowthTable().Get())
		{
			InitAttributeWithGrowthCurve(GrowthTable);
		}
		else
		{
			UE_LOG(LogTemp, Warning, TEXT("[ABaseCharacter::InitCharacterData] No growth table found for character %s"), *GetName());
		}
		if (ExperienceDelta != 0.f)
		{
			// Preserve experience granted before the character's first spawn, after applying its authored growth.
			const float InitialExperience = AbilitySystemComponent->GetNumericAttributeBase(ExperienceAttribute);
			AbilitySystemComponent->SetNumericAttributeBase(ExperienceAttribute, InitialExperience + ExperienceDelta);
		}
	}
	bCharacterDataSetupInProgress = false;
	if (bCharacterDataInitialized)
	{
		FinishCharacterInitialization(true);
	}
}

void ABaseCharacter::InitCharacterDataById(const FRPGId& InId, const FCharacterSaveData& Data)
{
	InitializeCharacterAsync(InId, Data);
}

void ABaseCharacter::InitCharacterDataDefault(const UCharacterAsset* Asset)
{
	InitCharacterData(Asset, FCharacterSaveData());
}

void ABaseCharacter::InitCharacterDataDefaultById(const FRPGId& InId)
{
	InitializeCharacterAsync(InId, FCharacterSaveData());
}

void ABaseCharacter::InitAttributeWithGrowthCurve(const UCurveTable* CurveTable)
{
	if (!CurveTable)
	{
		return;
	}

	UGameplayEffect* InitGE = NewObject<UGameplayEffect>(GetTransientPackage(), TEXT("InitAttributesGE"));
	InitGE->DurationPolicy = EGameplayEffectDurationType::Instant;

	for (const auto& Pair : CharacterSaveData.Attributes)
	{ 
		if (!CurveTable->FindCurve(FName(Pair.Key.AttributeName), ""))
		{
			continue;
		}

		FScalableFloat ScalableFloat(Pair.Value);
		ScalableFloat.Curve.CurveTable = CurveTable;
		ScalableFloat.Curve.RowName = FName(Pair.Key.AttributeName);

		FGameplayModifierInfo Mod;
		Mod.Attribute = Pair.Key;
		Mod.ModifierOp = EGameplayModOp::Override;

		Mod.ModifierMagnitude = FGameplayEffectModifierMagnitude(ScalableFloat);
		InitGE->Modifiers.Add(Mod); 
	}

	float FinalLevel = 1.0f;
	if (const float* FoundLevel = CharacterSaveData.Attributes.Find(ULevelAttributeSet::GetLevelAttribute()))
	{
		FinalLevel = *FoundLevel;
	}

	AbilitySystemComponent->ApplyGameplayEffectToSelf(InitGE, FinalLevel, AbilitySystemComponent->MakeEffectContext());
}

void ABaseCharacter::SetCharacterData(const FCharacterSaveData& Data)
{
	if (bCharacterEndedPlay || IsActorBeingDestroyed())
	{
		return;
	}
	if (!bCharacterDataSetupInProgress)
	{
		CancelCharacterInitialization();
	}
	// Keep the request origin: default data is promoted to bIsSaveData before reaching this setter.
	bNeedsInitialResourceScaling = bCharacterDataSetupInProgress && ActiveCharacterInitialization &&
		!ActiveCharacterInitialization->Data.bIsSaveData;
	const uint32 Generation = ++CharacterDataGeneration;
	bCharacterDataInitialized = false;
	AttributeResourceRestoreOwners.Reset();
	OnCharacterDataInitializing.Broadcast(this);
	AppearanceComponent->CancelRequest();
	FTransform VisualBase = CastChecked<USkeletalMeshComponent>(GetMesh()->GetArchetype())->GetRelativeTransform();
	if (CharacterAsset) { VisualBase.SetLocation(FVector(0.f, 0.f, -CharacterAsset->GetDefaultCapsuleHalfHeight())); }
	AppearanceComponent->SetVisualBaseTransform(VisualBase);
	if (!Data.AppearanceId.IsValid() && Data.CharacterMesh) { AppearanceComponent->RestoreLegacyAppearance(Data.CharacterMesh); }

	// Native placed actors can infer missing sets from their definition/save attributes.
	for (const auto& Pair : Data.Attributes)
	{
		UClass* AttributeClass = Pair.Key.IsValid() ? Pair.Key.GetAttributeSetClass() : nullptr;
		if (AttributeClass && AttributeClass->IsChildOf(URPGAttributeSet::StaticClass()))
		{
			AddCharacterAttributeSet(AttributeClass);
		}
	}

	for (UAttributeSet* Set : AbilitySystemComponent->GetSpawnedAttributes())
	{
		if (URPGAttributeSet* RPGSet = Cast<URPGAttributeSet>(Set))
		{
			RPGSet->LoadAttributesFrom(Data);
		}
	}

	// Unlearn all current abilities
	AbilitySystemComponent->ResetAbilitiesForCharacterData();

	// Saved learned records are authoritative; never re-seed forgotten initial skills.
	TArray<FAbilityData> AbilitiesToLearn = GetInnateAbilities();
	for (FAbilityData AbilityData : Data.LearnedAbilities)
	{
		FAbilityData Innate;
		if (FindInnateAbility(AbilityData.AbilityId, Innate)) { continue; }
		AbilityData.bSaveToCharacterData = true;
		AbilitiesToLearn.Add(AbilityData);
	}

	CharacterSaveData = Data;
	AbilitySystemComponent->LearnAbilities(AbilitiesToLearn,
		[WeakCharacter = TWeakObjectPtr<ABaseCharacter>(this), Data, Generation](const TArray<FAbilityData>& LearnedAbilities)
		{
			ABaseCharacter* CharacterOwner = WeakCharacter.Get();
			if (!CharacterOwner || CharacterOwner->CharacterDataGeneration != Generation ||
				CharacterOwner->IsActorBeingDestroyed() || CharacterOwner->bCharacterEndedPlay)
			{
				return;
			}
			for (const auto& Pair : Data.EquippedAbilities)
			{
				const EAbilitySlotResult Result = CharacterOwner->AbilitySystemComponent->TryEquipAbilityById(Pair.Value, Pair.Key);
				if (Result != EAbilitySlotResult::Success)
				{
					UE_LOG(LogTemp, Warning, TEXT("Skipped saved ability slot %s for %s (%s): %s"),
						*Pair.Key.ToString(), *CharacterOwner->GetId().ToString(), *Pair.Value.ToString(), *UEnum::GetValueAsString(Result));
				}
			}

			CharacterOwner->PreloadAnimData([WeakThis = WeakCharacter, Generation]()
				{
					if (ABaseCharacter* StrongThis = WeakThis.Get())
					{
						if (StrongThis->CharacterDataGeneration != Generation || StrongThis->IsActorBeingDestroyed() || StrongThis->bCharacterEndedPlay)
						{
							return;
						}
							StrongThis->CompleteCharacterDataSetup(Generation);
					}
				});
		});

}

TArray<FAbilityData> ABaseCharacter::GetInnateAbilities() const
{
	return GetInnateAbilitiesForAsset(CharacterAsset);
}

TArray<FAbilityData> ABaseCharacter::GetInnateAbilitiesForAsset(const UCharacterAsset* Asset) const
{
	TArray<FAbilityData> Result = Asset ? Asset->GetInnateAbilities() : TArray<FAbilityData>();
	// Preserve serialized Blueprint grants while new authoring lives on the character definition.
	for (FAbilityData Legacy : DefaultAbilities)
	{
		if (!Result.ContainsByPredicate([&Legacy](const FAbilityData& Item) { return Item.AbilityId == Legacy.AbilityId; }))
		{
			Legacy.bSaveToCharacterData = false;
			Result.Add(Legacy);
		}
	}
	return Result;
}

bool ABaseCharacter::FindInnateAbility(FRPGId AbilityId, FAbilityData& OutData) const
{
	for (const FAbilityData& Item : GetInnateAbilities())
	{
		if (Item.AbilityId == AbilityId) { OutData = Item; return true; }
	}
	OutData = FAbilityData();
	return false;
}

FSimpleDelegate ABaseCharacter::DeferAttributeResourceRestoration(UObject* Requester)
{
	if (!IsValid(Requester) || bCharacterEndedPlay) { return FSimpleDelegate(); }
	AttributeResourceRestoreOwners.Add(Requester);
	const uint32 Generation = CharacterDataGeneration;
	TWeakObjectPtr<ABaseCharacter> WeakThis(this);
	TWeakObjectPtr<UObject> WeakRequester(Requester);
	return FSimpleDelegate::CreateLambda([WeakThis, WeakRequester, Generation]()
	{
		if (ABaseCharacter* Character = WeakThis.Get(); Character && Character->CharacterDataGeneration == Generation)
		{
			Character->AttributeResourceRestoreOwners.Remove(WeakRequester);
			Character->TryFinishAttributeResourceRestoration();
		}
	});
}

void ABaseCharacter::TryFinishAttributeResourceRestoration()
{
	for (auto It = AttributeResourceRestoreOwners.CreateIterator(); It; ++It) { if (!It->IsValid()) { It.RemoveCurrent(); } }
	if (IsCharacterDataInitialized() && !bCharacterEndedPlay && AttributeResourceRestoreOwners.IsEmpty())
	{
		URPGAttributeSet::ClampRestoredResources(AbilitySystemComponent);
	}
}

const FCharacterSaveData& ABaseCharacter::GetCharacterData() const
{
	for (UAttributeSet* Set : AbilitySystemComponent->GetSpawnedAttributes())
	{
		if (URPGAttributeSet* RPGSet = Cast<URPGAttributeSet>(Set))
		{
			RPGSet->SaveAttributesTo(CharacterSaveData);
		}
	}

	CharacterSaveData.EquippedAbilities = AbilitySystemComponent->GetEquippedAbilities();
	CharacterSaveData.LearnedAbilities.Empty();

	for (const auto& AbilityDataPair : AbilitySystemComponent->GetLearnedAbilities())
	{
		const FAbilityData& AbilityData = AbilityDataPair.Value;

		// Persist only explicitly saveable learned records.
		if (!AbilityData.bSaveToCharacterData || AbilitySystemComponent->IsInnateAbilityById(AbilityData.AbilityId))
		{
			continue;
		}

		CharacterSaveData.LearnedAbilities.Add(AbilityData);
	}

	return CharacterSaveData;
}

#if WITH_EDITOR
void ABaseCharacter::PostDuplicate(EDuplicateMode::Type DuplicateMode)
{
	Super::PostDuplicate(DuplicateMode);
	if (DuplicateMode != EDuplicateMode::PIE && !IsTemplate())
	{
		InstanceId = FGuid::NewGuid();
	}
}

void ABaseCharacter::PostEditImport()
{
	Super::PostEditImport();
	if (!IsTemplate()) { InstanceId = FGuid::NewGuid(); }
	UpdateCharacterPreview();
}

void ABaseCharacter::PostEditUndo()
{
	Super::PostEditUndo();
	EnsureInstanceId();
	UpdateCharacterPreview();
}

void ABaseCharacter::UpdateCharacterPreview()
{
	// Preview only applies appearance; it never initializes GAS, AI, saves or the runtime registry.
	if (IsTemplate() || !GetWorld() || GetWorld()->WorldType != EWorldType::Editor || !UAssetManager::IsInitialized()) { return; }
	const UCharacterAsset* Asset = CharacterId.IsValid() ? Cast<UCharacterAsset>(URPGAssetLibrary::LoadAssetByRPGId(CharacterId)) : nullptr;
	if (Asset && Asset->GetId() == CharacterId)
	{
		ApplyCharacterDimensions(Asset);
		const USkeletalMeshComponent* MeshTemplate = CastChecked<USkeletalMeshComponent>(GetMesh()->GetArchetype());
		USkeletalMesh* DefinitionMesh = Asset->GetDefaultData().CharacterMesh.Get();
		FTransform Base = MeshTemplate->GetRelativeTransform();
		Base.SetLocation(FVector(0.f, 0.f, -Asset->GetDefaultCapsuleHalfHeight()));
		AppearanceComponent->SetVisualBaseTransform(Base);
		UCharacterAppearanceAsset* Appearance = Asset->GetDefaultAppearance().LoadSynchronous();
		if (Appearance)
		{
			TArray<FSoftObjectPath> Paths;
			Appearance->GatherResourcePaths(Paths);
			for (const FSoftObjectPath& Path : Paths) { Path.TryLoad(); }
			FString Error;
			if (!AppearanceComponent->ApplyLoadedAppearance(Appearance, Error))
			{
				AppearanceComponent->RestoreLegacyAppearance(DefinitionMesh);
			}
		}
		else { AppearanceComponent->RestoreLegacyAppearance(DefinitionMesh ? DefinitionMesh : MeshTemplate->GetSkeletalMeshAsset()); }
		PreviewCharacterId = CharacterId;
	}
	else if (PreviewCharacterId.IsValid())
	{
		// Clearing an Id restores the Blueprint's authored component defaults.
		const USkeletalMeshComponent* MeshTemplate = CastChecked<USkeletalMeshComponent>(GetMesh()->GetArchetype());
		const UCapsuleComponent* CapsuleTemplate = CastChecked<UCapsuleComponent>(GetCapsuleComponent()->GetArchetype());
		AppearanceComponent->RestoreLegacyAppearance(MeshTemplate->GetSkeletalMeshAsset());
		GetMesh()->SetRelativeLocation(MeshTemplate->GetRelativeLocation());
		GetCapsuleComponent()->SetCapsuleSize(CapsuleTemplate->GetUnscaledCapsuleRadius(), CapsuleTemplate->GetUnscaledCapsuleHalfHeight());
		PreviewCharacterId = FRPGId();
	}
}

void ABaseCharacter::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	const FName& PropertyName = PropertyChangedEvent.GetPropertyName();
	if (PropertyName == GET_MEMBER_NAME_CHECKED(ABaseCharacter, CharacterId) ||
		PropertyChangedEvent.GetMemberPropertyName() == GET_MEMBER_NAME_CHECKED(ABaseCharacter, CharacterId))
	{
		UpdateCharacterPreview();
	}

	if (PropertyName == GET_MEMBER_NAME_CHECKED(ABaseCharacter, DefaultAbilities))
	{
		for (FAbilityData& AbilityData : DefaultAbilities)
		{
			AbilityData.bSaveToCharacterData = false;

#if WITH_EDITORONLY_DATA
			AbilityData.bSavePolicyLock = true;
#endif // WITH_EDITORONLY_DATA
		}
	}
}
#endif // WITH_EDITOR
