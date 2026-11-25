// Copyright Ironic Studio. All Rights Reserved.
#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "Characters/CharacterAppearanceAsset.h"
#include "Characters/CharacterAsset.h"
#include "Characters/Components/CharacterAppearanceComponent.h"
#include "Characters/Components/CharacterAbilitySystemComponent.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Tests/Characters/CharacterStandbyTestTypes.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/AssetManager.h"
#include "AssetRegistry/AssetBundleData.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "GameplayAbilitySpec.h"
#include "Abilities/GameplayAbility.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "NativeGameplayTags.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "Serialization/ObjectAndNameAsStringProxyArchive.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"

namespace CharacterAppearanceTests
{
	UE_DEFINE_GAMEPLAY_TAG_STATIC(UpperSlot, "Test.Appearance.UpperBody");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(LowerSlot, "Test.Appearance.LowerBody");

	struct FFixture
	{
		UWorld* World;
		ACharacterStandbyTestCharacter* Character;
		TStrongObjectPtr<UCharacterAppearanceAsset> Preset;
		TStrongObjectPtr<UCharacterAsset> Definition;

		FFixture()
		{
			const auto Values = UWorld::InitializationValues().AllowAudioPlayback(false).CreatePhysicsScene(true)
				.CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false).CreateFXSystem(false);
			World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &Values);
			GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
			Character = World->SpawnActor<ACharacterStandbyTestCharacter>();
			Preset.Reset(NewObject<UCharacterAppearanceAsset>());
			Definition.Reset(NewObject<UCharacterAsset>());
			Preset->MainMesh = LoadObject<USkeletalMesh>(nullptr, TEXT("/Game/Characters/Mannequins/Meshes/SKM_Quinn.SKM_Quinn"));
			check(Preset->MainMesh.IsValid());
			Character->GetMesh()->SetSkeletalMesh(Preset->MainMesh.Get());
		}

		~FFixture()
		{
			World->DestroyWorld(false);
			GEngine->DestroyWorldContext(World);
		}

		int32 CountGenerated() const
		{
			TArray<USceneComponent*> Components;
			Character->GetComponents(Components);
			return Components.FilterByPredicate([this](const USceneComponent* Item)
			{
				return Item != Character->GetMesh() && (Item->IsA<USkeletalMeshComponent>() || Item->IsA<UStaticMeshComponent>());
			}).Num();
		}
	};
}
using namespace CharacterAppearanceTests;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAppearanceAssemblyTest, "IronicRPG.Appearance.WholeModularCleanupAndFailure",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAppearanceAssemblyTest::RunTest(const FString& Parameters)
{
	FFixture Fixture;
	FString Error;
	const FTransform Base = Fixture.Character->GetMesh()->GetRelativeTransform();
	Fixture.Preset->VisualOffset.SetTranslation(FVector(0, 0, 3));
	TestTrue(TEXT("Whole preset applies"), Fixture.Character->AppearanceComponent->ApplyLoadedAppearance(Fixture.Preset.Get(), Error));
	const FTransform Offset = Fixture.Character->GetMesh()->GetRelativeTransform();
	Fixture.Preset->AssemblyMode = ECharacterAppearanceAssembly::Modular;
	Fixture.Preset->bMainMeshVisible = false;
	FCharacterAppearancePart& Part = Fixture.Preset->Parts.AddDefaulted_GetRef();
	Part.SlotTag = UpperSlot;
	Part.Mesh = Fixture.Preset->MainMesh;
	FCharacterAppearanceAttachment& Attachment = Fixture.Preset->Attachments.AddDefaulted_GetRef();
	Attachment.AttachmentId = TEXT("Hat");
	Attachment.Mesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	TestTrue(TEXT("Modular preset and attachment apply"), Fixture.Character->AppearanceComponent->ApplyLoadedAppearance(Fixture.Preset.Get(), Error));
	TestEqual(TEXT("Exactly one part and one attachment exist"), Fixture.CountGenerated(), 2);
	TestTrue(TEXT("Repeated application does not compound offsets"), Fixture.Character->GetMesh()->GetRelativeTransform().Equals(Offset));
	TestEqual(TEXT("Invisible driver still refreshes bones"), Fixture.Character->GetMesh()->VisibilityBasedAnimTickOption,
		EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones);
	TArray<USkeletalMeshComponent*> Meshes;
	Fixture.Character->GetComponents(Meshes);
	for (USkeletalMeshComponent* Mesh : Meshes)
	{
		if (Mesh != Fixture.Character->GetMesh()) { TestTrue(TEXT("Part follows the stable main mesh"),
		Mesh->LeaderPoseComponent.Get() == Fixture.Character->GetMesh()); }
	}
	Fixture.Preset->Parts[0].CoveredSlots.AddTag(UpperSlot);
	TestFalse(TEXT("Invalid occupied slots reject the whole change"),
		Fixture.Character->AppearanceComponent->ApplyLoadedAppearance(Fixture.Preset.Get(), Error));
	TestEqual(TEXT("Failure retains all current visual components"), Fixture.CountGenerated(), 2);
	Fixture.Preset->AssemblyMode = ECharacterAppearanceAssembly::Whole;
	Fixture.Preset->Attachments.Reset();
	TestTrue(TEXT("Whole ignores retained modular authoring data"),
		Fixture.Character->AppearanceComponent->ApplyLoadedAppearance(Fixture.Preset.Get(), Error));
	TestEqual(TEXT("Returning to whole removes all generated components"), Fixture.CountGenerated(), 0);
	TestTrue(TEXT("Whole main mesh becomes visible again"), Fixture.Character->GetMesh()->IsVisible());
	Fixture.Character->AppearanceComponent->RestoreLegacyAppearance(Fixture.Preset->MainMesh.Get());
	TestTrue(TEXT("Legacy fallback restores the original visual base"), Fixture.Character->GetMesh()->GetRelativeTransform().Equals(Base));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAppearanceValidationTest, "IronicRPG.Appearance.ResourceAndSlotValidation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAppearanceValidationTest::RunTest(const FString& Parameters)
{
	FFixture Fixture;
	FString Error;
	TestTrue(TEXT("Simple whole is valid"), Fixture.Preset->ValidateLoadedResources(Error));
	FCharacterAppearanceMaterial& Override = Fixture.Preset->MaterialOverrides.AddDefaulted_GetRef();
	Override.MaterialSlotName = TEXT("MissingSlot");
	TestFalse(TEXT("Invalid material overrides fail validation"), Fixture.Preset->ValidateLoadedResources(Error));
	Fixture.Preset->MaterialOverrides.Reset();
	Fixture.Preset->AssemblyMode = ECharacterAppearanceAssembly::Modular;
	TestFalse(TEXT("Empty modular presets fail validation"), Fixture.Preset->ValidateLoadedResources(Error));
	FCharacterAppearancePart& First = Fixture.Preset->Parts.AddDefaulted_GetRef();
	First.SlotTag = UpperSlot;
	First.Mesh = Fixture.Preset->MainMesh;
	First.CoveredSlots.AddTag(LowerSlot);
	FCharacterAppearancePart& Second = Fixture.Preset->Parts.AddDefaulted_GetRef();
	Second.SlotTag = LowerSlot;
	Second.Mesh = Fixture.Preset->MainMesh;
	TestFalse(TEXT("A garment cannot overlap another occupied slot"), Fixture.Preset->ValidateLoadedResources(Error));
	Fixture.Preset->Parts.RemoveAt(1);
	TestTrue(TEXT("A single garment may occupy multiple distinct slots"), Fixture.Preset->ValidateLoadedResources(Error));
	USkeletalMesh* SkippedRoot = NewObject<USkeletalMesh>();
	SkippedRoot->SetSkeleton(Fixture.Preset->MainMesh->GetSkeleton());
	{
		FReferenceSkeletonModifier Modifier(SkippedRoot->GetRefSkeleton(), SkippedRoot->GetSkeleton());
		const FName ChildBone = Fixture.Preset->MainMesh->GetRefSkeleton().GetBoneName(1);
		Modifier.Add(FMeshBoneInfo(ChildBone, ChildBone.ToString(), INDEX_NONE), FTransform::Identity);
	}
	Fixture.Preset->Parts[0].Mesh = SkippedRoot;
	TestFalse(TEXT("A part cannot skip the leader's root joint"), Fixture.Preset->ValidateLoadedResources(Error));
	Fixture.Preset->Parts[0].Mesh = Fixture.Preset->MainMesh;
	FCharacterAppearanceAttachment& Attachment = Fixture.Preset->Attachments.AddDefaulted_GetRef();
	Attachment.AttachmentId = TEXT("Accessory");
	Attachment.Mesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	Attachment.ParentSlot = LowerSlot;
	TestFalse(TEXT("Covered slots do not invent attachment parent meshes"), Fixture.Preset->ValidateLoadedResources(Error));
	Attachment.ParentSlot = UpperSlot;
	Attachment.SocketName = TEXT("DoesNotExist");
	TestFalse(TEXT("Missing sockets fail validation"), Fixture.Preset->ValidateLoadedResources(Error));
	Attachment.SocketName = NAME_None;
	TestTrue(TEXT("Valid attachment parent succeeds"), Fixture.Preset->ValidateLoadedResources(Error));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAppearanceSaveAndInitializationTest, "IronicRPG.Appearance.DefaultLegacyAndSaveRoundTrip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAppearanceSaveAndInitializationTest::RunTest(const FString& Parameters)
{
	FFixture Fixture;
	const auto Default = FindFProperty<FSoftObjectProperty>(UCharacterAsset::StaticClass(), TEXT("DefaultAppearance"));
	*Default->ContainerPtrToValuePtr<TSoftObjectPtr<UCharacterAppearanceAsset>>(Fixture.Definition.Get()) = Fixture.Preset.Get();
	Fixture.Character->InitCharacterDataDefault(Fixture.Definition.Get());
	TestTrue(TEXT("Appearance readiness is part of character initialization"), Fixture.Character->IsCharacterDataInitialized());
	TestTrue(TEXT("Default preset is applied"), Fixture.Character->AppearanceComponent->CurrentAppearance.Get() == Fixture.Preset.Get());
	const int32 AbilityCount = Fixture.Character->AbilitySystemComponent->GetActivatableAbilities().Num();
	const FGameplayAbilitySpecHandle Granted = Fixture.Character->AbilitySystemComponent->GiveAbility(FGameplayAbilitySpec(UGameplayAbility::StaticClass()));
	TestTrue(TEXT("An empty selection follows the definition"), Fixture.Character->RequestCharacterAppearance({}));
	TestTrue(TEXT("Clothing changes retain initialized state"), Fixture.Character->IsCharacterDataInitialized());
	TestEqual(TEXT("Clothing changes retain granted abilities"),
		Fixture.Character->AbilitySystemComponent->GetActivatableAbilities().Num(), AbilityCount + 1);
	TestNotNull(TEXT("The exact GAS spec survives a clothing change"), Fixture.Character->AbilitySystemComponent->FindAbilitySpecFromHandle(Granted));
	FCharacterSaveData Legacy;
	Legacy.bIsSaveData = true;
	Legacy.CharacterMesh = Fixture.Preset->MainMesh.Get();
	Fixture.Character->InitCharacterData(Fixture.Definition.Get(), Legacy);
	TestNull(TEXT("Existing legacy selection wins over a new authored default"), Fixture.Character->AppearanceComponent->CurrentAppearance.Get());
	TestEqual(TEXT("Legacy mesh persists"), Fixture.Character->GetCharacterData().CharacterMesh.Get(), Legacy.CharacterMesh.Get());
	FCharacterSaveData Saved = Legacy;
	Saved.AppearanceId = FRPGId(TEXT("ap1234"));
	TArray<uint8> Bytes;
	FMemoryWriter Writer(Bytes);
	FObjectAndNameAsStringProxyArchive SaveArchive(Writer, false);
	SaveArchive.ArIsSaveGame = true;
	FCharacterSaveData::StaticStruct()->SerializeItem(SaveArchive, &Saved, nullptr);
	FCharacterSaveData Loaded;
	FMemoryReader Reader(Bytes);
	FObjectAndNameAsStringProxyArchive LoadArchive(Reader, true);
	LoadArchive.ArIsSaveGame = true;
	FCharacterSaveData::StaticStruct()->SerializeItem(LoadArchive, &Loaded, nullptr);
	TestEqual(TEXT("Appearance RPG Id survives SaveGame serialization"), Loaded.AppearanceId, Saved.AppearanceId);
	TestEqual(TEXT("Legacy mesh still round trips without type migration"), Loaded.CharacterMesh.Get(), Legacy.CharacterMesh.Get());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAppearanceRequestResultTest, "IronicRPG.Appearance.RequestFailureAndIdentity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAppearanceRequestResultTest::RunTest(const FString& Parameters)
{
	FFixture Fixture;
	int32 Completed = 0;
	bool bSucceeded = false;
	Fixture.Character->AppearanceComponent->RequestAppearance(Fixture.Preset.Get(), [&](bool bSuccess, const FString&) { ++Completed; bSucceeded = bSuccess; });
	TestTrue(TEXT("Loaded resources can complete immediately"), bSucceeded);
	Fixture.Character->AppearanceComponent->RequestAppearance(Fixture.Preset.Get(), [&](bool bSuccess, const FString&) { ++Completed; bSucceeded = bSuccess; }, FRPGId(TEXT("ap9999")));
	TestFalse(TEXT("Wrong identity rejects before changing visuals"), bSucceeded);
	TestEqual(TEXT("Both requests settle exactly once"), Completed, 2);
	TestTrue(TEXT("Rejected request retains the previous appearance"),
		Fixture.Character->AppearanceComponent->CurrentAppearance.Get() == Fixture.Preset.Get());
	Fixture.Character->AppearanceComponent->CancelRequest();
	TestEqual(TEXT("Canceling a settled request does not settle it twice"), Completed, 2);
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAppearancePersistentSelectionTest, "IronicRPG.Appearance.PersistentSelectionAndReload",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAppearancePersistentSelectionTest::RunTest(const FString& Parameters)
{
	FFixture Fixture;
	const FRPGId Selection(TEXT("ap9988"));
	const FPrimaryAssetId PrimaryId(TEXT("Appearance"), Selection.Id);
	const FString TestPackageName = TEXT("/Game/DataAssets/Appearance/SelectionTest_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
	Fixture.Preset->Rename(nullptr, CreatePackage(*TestPackageName), REN_DontCreateRedirectors | REN_NonTransactional);
	Fixture.Preset->SetFlags(RF_Public | RF_Standalone);
	TestTrue(TEXT("The isolated test identity is unused"), UAssetManager::Get().GetPrimaryAssetPath(PrimaryId).IsNull());
	*FindFProperty<FStructProperty>(UCharacterAppearanceAsset::StaticClass(), TEXT("Id"))->ContainerPtrToValuePtr<FRPGId>(Fixture.Preset.Get()) = Selection;
	FAssetRegistryModule::AssetCreated(Fixture.Preset.Get());
	UAssetManager::Get().RefreshAssetData(Fixture.Preset.Get());
	Fixture.Character->InitCharacterDataDefault(Fixture.Definition.Get());
	TestTrue(TEXT("A registered RPG Id can be selected"), Fixture.Character->RequestCharacterAppearance(Selection));
	FCharacterSaveData Saved = Fixture.Character->GetCharacterData();
	TestEqual(TEXT("Successful selection is captured in character save data"), Saved.AppearanceId, Selection);
	TestNull(TEXT("New selection retires the legacy mesh fallback"), Saved.CharacterMesh.Get());
	Fixture.Character->InitCharacterData(Fixture.Definition.Get(), Saved);
	TestTrue(TEXT("Saved selection reconstructs a ready character"), Fixture.Character->IsCharacterDataInitialized());
	TestTrue(TEXT("Reload restores the appearance asset"), Fixture.Character->AppearanceComponent->CurrentAppearance.Get() == Fixture.Preset.Get());
	TestFalse(TEXT("Wrong RPG Id type is rejected"), Fixture.Character->RequestCharacterAppearance(FRPGId(TEXT("a9988"))));
	TestEqual(TEXT("Rejected selection preserves the previous saved Id"), Fixture.Character->GetCharacterData().AppearanceId, Selection);
	TestTrue(TEXT("Clearing the selection restores the definition fallback"), Fixture.Character->RequestCharacterAppearance({}));
	TestFalse(TEXT("Follow-default selection has no explicit saved Id"), Fixture.Character->GetCharacterData().AppearanceId.IsValid());
	UAssetManager::Get().RemovePrimaryAssetsForTypeInMountPoint(TEXT("Appearance"), TestPackageName);
	FAssetRegistryModule::AssetDeleted(Fixture.Preset.Get());
	Fixture.Preset->ClearFlags(RF_Public | RF_Standalone);
	Fixture.Preset->SetFlags(RF_Transient);
	Fixture.Preset->GetOutermost()->SetDirtyFlag(false);
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCharacterModelSourceTest, "IronicRPG.Appearance.ModelModesRPGIdAndLegacyMigration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCharacterModelSourceTest::RunTest(const FString& Parameters)
{
	FFixture Fixture;
	const FRPGId Selection(TEXT("ap9987"));
	const FString PackageName = TEXT("/Game/DataAssets/Appearance/ModelModeTest_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
	Fixture.Preset->Rename(nullptr, CreatePackage(*PackageName), REN_DontCreateRedirectors | REN_NonTransactional);
	Fixture.Preset->SetFlags(RF_Public | RF_Standalone);
	*FindFProperty<FStructProperty>(UCharacterAppearanceAsset::StaticClass(), TEXT("Id"))->ContainerPtrToValuePtr<FRPGId>(Fixture.Preset.Get()) = Selection;
	FAssetRegistryModule::AssetCreated(Fixture.Preset.Get());
	UAssetManager::Get().RefreshAssetData(Fixture.Preset.Get());
	auto* Mode = FindFProperty<FEnumProperty>(UCharacterAsset::StaticClass(), TEXT("ModelMode"));
	auto SetMode = [&](ECharacterModelMode Value)
	{
		Mode->GetUnderlyingProperty()->SetIntPropertyValue(Mode->ContainerPtrToValuePtr<void>(Fixture.Definition.Get()), static_cast<int64>(Value));
		FPropertyChangedEvent Change(Mode);
		static_cast<UObject*>(Fixture.Definition.Get())->PostEditChangeProperty(Change);
	};
	auto* Data = FindFProperty<FStructProperty>(UCharacterAsset::StaticClass(), TEXT("DefaultData"))->ContainerPtrToValuePtr<FCharacterSaveData>(Fixture.Definition.Get());
	Data->CharacterMesh = Fixture.Preset->MainMesh.Get();
	TestEqual(TEXT("A plain definition defaults to the simple model mode"), Fixture.Definition->GetModelMode(), ECharacterModelMode::SkeletalMesh);
	Fixture.Character->InitCharacterDataDefault(Fixture.Definition.Get());
	TestTrue(TEXT("Simple mode initializes without creating an Appearance asset"), Fixture.Character->IsCharacterDataInitialized());
	TestTrue(TEXT("Simple mode uses the configured skeletal mesh"), Fixture.Character->GetMesh()->GetSkeletalMeshAsset() == Data->CharacterMesh);
	auto* DefaultId = FindFProperty<FStructProperty>(UCharacterAsset::StaticClass(), TEXT("DefaultAppearanceId"))->ContainerPtrToValuePtr<FRPGId>(Fixture.Definition.Get());
	*DefaultId = Selection;
	SetMode(ECharacterModelMode::Appearance);
	TestNull(TEXT("Appearance mode does not seed the inactive simple mesh into saves"), Fixture.Definition->GetDefaultData().CharacterMesh.Get());
	Fixture.Character->InitCharacterDataDefault(Fixture.Definition.Get());
	TestTrue(TEXT("A registered default RPG Id initializes a real appearance"), Fixture.Character->AppearanceComponent->CurrentAppearance.Get() == Fixture.Preset.Get());
	TestFalse(TEXT("Following the default leaves explicit saved selection empty"), Fixture.Character->GetCharacterData().AppearanceId.IsValid());
	SetMode(ECharacterModelMode::SkeletalMesh);
	TestTrue(TEXT("Resetting a runtime selection returns to the simple default"), Fixture.Character->RequestCharacterAppearance({}));
	TestNull(TEXT("Returning to simple mode clears the appearance"), Fixture.Character->AppearanceComponent->CurrentAppearance.Get());
	TestTrue(TEXT("Returning to simple mode restores its mesh"), Fixture.Character->GetMesh()->GetSkeletalMeshAsset() == Data->CharacterMesh);
	*DefaultId = FRPGId(TEXT("a9987"));
	TestTrue(TEXT("A dormant invalid appearance does not affect simple mode"), Fixture.Definition->GetDefaultAppearance().IsNull());
	SetMode(ECharacterModelMode::Appearance);
	TestFalse(TEXT("An active wrong-type default cannot silently reset to another mesh"), Fixture.Character->RequestCharacterAppearance({}));

	TStrongObjectPtr<UCharacterAsset> Legacy(NewObject<UCharacterAsset>());
	auto* LegacyReference = FindFProperty<FSoftObjectProperty>(UCharacterAsset::StaticClass(), TEXT("DefaultAppearance"))->ContainerPtrToValuePtr<TSoftObjectPtr<UCharacterAppearanceAsset>>(Legacy.Get());
	*LegacyReference = Fixture.Preset.Get();
	Legacy->PostLoad();
	TestEqual(TEXT("Legacy soft reference migrates its appearance mode"), Legacy->GetModelMode(), ECharacterModelMode::Appearance);
	TestEqual(TEXT("Legacy soft reference migrates the claimed RPG Id"), Legacy->GetDefaultAppearanceId(), Selection);
	TestTrue(TEXT("Migrated identity resolves through the AssetManager"), Legacy->GetDefaultAppearance().Get() == Fixture.Preset.Get());
	TestTrue(TEXT("Migrated data retires the old soft reference"), LegacyReference->IsNull());
	SetMode(ECharacterModelMode::SkeletalMesh);
	*DefaultId = Selection;
	TArray<uint8> Bytes;
	FMemoryWriter Writer(Bytes);
	FObjectAndNameAsStringProxyArchive SaveArchive(Writer, false);
	Fixture.Definition->Serialize(SaveArchive);
	TStrongObjectPtr<UCharacterAsset> Reloaded(NewObject<UCharacterAsset>());
	FMemoryReader Reader(Bytes);
	FObjectAndNameAsStringProxyArchive LoadArchive(Reader, true);
	Reloaded->Serialize(LoadArchive);
	Reloaded->PostLoad();
	TestEqual(TEXT("Saved simple mode survives reload with a retained dormant appearance Id"), Reloaded->GetModelMode(), ECharacterModelMode::SkeletalMesh);
	TestEqual(TEXT("Switching mode preserves the inactive appearance selection"), Reloaded->GetDefaultAppearanceId(), Selection);
	TestTrue(TEXT("Inactive appearance does not become the active source after reload"), Reloaded->GetDefaultAppearance().IsNull());
	TestTrue(TEXT("Simple mesh survives definition serialization"), Reloaded->GetDefaultData().CharacterMesh == Data->CharacterMesh);

	UAssetManager::Get().RemovePrimaryAssetsForTypeInMountPoint(TEXT("Appearance"), PackageName);
	FAssetRegistryModule::AssetDeleted(Fixture.Preset.Get());
	Fixture.Preset->ClearFlags(RF_Public | RF_Standalone);
	Fixture.Preset->SetFlags(RF_Transient);
	Fixture.Preset->GetOutermost()->SetDirtyFlag(false);
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAppearanceMontageSafetyTest, "IronicRPG.Appearance.ActiveMontageSafety",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAppearanceMontageSafetyTest::RunTest(const FString& Parameters)
{
	FFixture Fixture;
	*FindFProperty<FSoftObjectProperty>(UCharacterAsset::StaticClass(), TEXT("DefaultAppearance"))->
		ContainerPtrToValuePtr<TSoftObjectPtr<UCharacterAppearanceAsset>>(Fixture.Definition.Get()) = Fixture.Preset.Get();
	Fixture.Character->InitCharacterDataDefault(Fixture.Definition.Get());
	Fixture.Character->GetMesh()->SetAnimInstanceClass(UAnimInstance::StaticClass());
	UAnimInstance* Animation = Fixture.Character->GetMesh()->GetAnimInstance();
	if (!TestNotNull(TEXT("The character has a real animation instance"), Animation)) { return false; }
	UAnimMontage* Montage = LoadObject<UAnimMontage>(nullptr, TEXT("/Game/Characters/Mannequins/Animations/Quinn/AM_Waiting.AM_Waiting"));
	TestTrue(TEXT("A real montage starts"), Animation->Montage_Play(Montage) > 0);
	TestFalse(TEXT("A clothing request cannot interrupt a playing montage"), Fixture.Character->RequestCharacterAppearance({}));
	FString Error;
	TestFalse(TEXT("Async completion also rechecks montage safety"), Fixture.Character->AppearanceComponent->ApplyLoadedAppearance(Fixture.Preset.Get(), Error));
	TestTrue(TEXT("The existing montage remains active"), Animation->Montage_IsPlaying(Montage));
	Animation->Montage_Stop(0.f);
	// Advance the real montage lifecycle independently of skeletal asset compilation and visibility.
	for (int32 Frame = 0; Frame < 10 && Animation->IsAnyMontagePlaying(); ++Frame) { Animation->TickMontageOnly(1.f / 60.f); }
	TestFalse(TEXT("The montage has fully retired before retrying"), Animation->IsAnyMontagePlaying());
	TestTrue(TEXT("The same change succeeds at a safe animation point"), Fixture.Character->RequestCharacterAppearance({}));
	return true;
}

namespace CharacterAppearanceTests
{
	struct FColdState
	{
		TUniquePtr<FFixture> Fixture = MakeUnique<FFixture>();
		TArray<FSoftObjectPath> Paths;
		TArray<FString> Filenames;
		int32 Canceled = 0;
		int32 Completed = 0;
		int32 Phase = 0;
		int32 Frames = 0;
		bool bSuccess = false;
		double Started = FPlatformTime::Seconds();

		~FColdState()
		{
			Fixture.Reset();
			FlushAsyncLoading();
			for (const FSoftObjectPath& Path : Paths)
			{
				if (UObject* Asset = Path.ResolveObject())
				{
					Asset->ClearFlags(RF_Public | RF_Standalone);
					Asset->SetFlags(RF_Transient);
					Asset->GetOutermost()->SetDirtyFlag(false);
				}
				if (UPackage* Package = FindPackage(nullptr, *Path.GetLongPackageName())) { ResetLoaders(Package); }
			}
			for (const FString& File : Filenames) { IFileManager::Get().Delete(*File); }
		}
	};
}

DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FWaitColdAppearance, TSharedPtr<FColdState>, State, FAutomationTestBase*, Test);
bool FWaitColdAppearance::Update()
{
	if (FPlatformTime::Seconds() - State->Started > 20)
	{
		State->Fixture->Character->AppearanceComponent->CancelRequest();
		Test->AddError(TEXT("Cold appearance request timed out."));
		return true;
	}
	if (State->Phase == 0)
	{
		if (State->Completed == 0) { return false; }
		Test->TestTrue(TEXT("Only the newest cold request succeeds"), State->bSuccess);
		Test->TestEqual(TEXT("Both replaced requests settle as canceled"), State->Canceled, 2);
		Test->TestEqual(TEXT("Cold C becomes the current appearance"),
			FSoftObjectPath(State->Fixture->Character->AppearanceComponent->CurrentAppearance.Get()), State->Paths[2]);
		State->Fixture->Character->AppearanceComponent->RequestAppearance(TSoftObjectPtr<UCharacterAppearanceAsset>(State->Paths[3]),
			[SharedState = State](bool bSuccess, const FString&) { ++SharedState->Canceled; SharedState->bSuccess = bSuccess; });
		State->Fixture->Character->AppearanceComponent->CancelRequest();
		State->Phase = 1;
		return false;
	}
	if (++State->Frames < 10) { return false; }
	Test->TestFalse(TEXT("An explicitly canceled request does not later succeed"), State->bSuccess);
	Test->TestEqual(TEXT("Cancel settles once even after delayed callbacks"), State->Canceled, 3);
	Test->TestEqual(TEXT("Canceled A cannot replace C"),
		FSoftObjectPath(State->Fixture->Character->AppearanceComponent->CurrentAppearance.Get()), State->Paths[2]);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAppearanceColdRequestsTest, "IronicRPG.Appearance.ColdReplacementAndCancellation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAppearanceColdRequestsTest::RunTest(const FString& Parameters)
{
	FlushAsyncLoading();
	const TSharedPtr<FColdState> State = MakeShared<FColdState>();
	const FString Root = TEXT("/Game/__AppearanceTests/") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
	for (const FString Name : { TEXT("A"), TEXT("B"), TEXT("C"), TEXT("D") })
	{
		const FString PackageName = Root / Name;
		UPackage* Package = CreatePackage(*PackageName);
		UCharacterAppearanceAsset* Asset = NewObject<UCharacterAppearanceAsset>(Package, *Name, RF_Public | RF_Standalone);
		Asset->MainMesh = State->Fixture->Preset->MainMesh;
		const FString Filename = FPackageName::LongPackageNameToFilename(PackageName, FPackageName::GetAssetPackageExtension());
		IFileManager::Get().MakeDirectory(*FPaths::GetPath(Filename), true);
		FSavePackageArgs Args;
		Args.TopLevelFlags = RF_Public | RF_Standalone;
		TestTrue(TEXT("Isolated cold fixture saves"), UPackage::SavePackage(Package, Asset, *Filename, Args));
		State->Paths.Add(FSoftObjectPath(Asset));
		State->Filenames.Add(Filename);
		Asset->ClearFlags(RF_Standalone);
		Package->SetDirtyFlag(false);
	}
	CollectGarbage(RF_NoFlags);
	for (const FSoftObjectPath& Path : State->Paths) { TestNull(TEXT("The preset is genuinely cold before requesting it"), Path.ResolveObject()); }
	for (int32 Index = 0; Index < 3; ++Index)
	{
		State->Fixture->Character->AppearanceComponent->RequestAppearance(TSoftObjectPtr<UCharacterAppearanceAsset>(State->Paths[Index]),
			[State, Index](bool bSuccess, const FString&)
			{
				if (Index < 2) { ++State->Canceled; }
				else { ++State->Completed; State->bSuccess = bSuccess; }
			});
	}
	ADD_LATENT_AUTOMATION_COMMAND(FWaitColdAppearance(State, this));
	return true;
}
#endif
