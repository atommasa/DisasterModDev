// Copyright Ironic Studio. All Rights Reserved.
#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "Tests/Abilities/AbilityQueryTestTypes.h"
#include "Abilities/RPGAbilitySystemComponent.h"
#include "Characters/BaseCharacter.h"
#include "Characters/CharacterAsset.h"
#include "Engine/AssetManager.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "Misc/DataValidation.h"
#include "UObject/UnrealType.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "Serialization/ObjectAndNameAsStringProxyArchive.h"

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SelectionSkill, "Test.IronicRPG.AbilitySelection.Skill.Melee");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SelectionOwnerState, "Test.IronicRPG.AbilitySelection.OwnerState");

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_ActivationInputFirst, "Input.Test.Origin.First");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_ActivationInputSecond, "Input.Test.Origin.Second");

namespace AbilityQueryTests
{
	struct FFixture
	{
		UWorld* World;
		AActor* Owner;
		ABaseCharacter* Avatar;
		URPGAbilitySystemComponent* ASC;
		FFixture(TSubclassOf<ABaseCharacter> AvatarClass = ABaseCharacter::StaticClass())
		{
			const auto Values = UWorld::InitializationValues().AllowAudioPlayback(false).CreatePhysicsScene(true)
				.CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false).CreateFXSystem(false);
			World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &Values);
			GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
			Owner = World->SpawnActor<AActor>();
			Avatar = World->SpawnActor<ABaseCharacter>(AvatarClass);
			ASC = NewObject<URPGAbilitySystemComponent>(Owner);
			Owner->AddInstanceComponent(ASC);
			ASC->RegisterComponent();
			ASC->InitAbilityActorInfo(Owner, Avatar);
		}
		FGameplayAbilitySpecHandle Grant(const FRPGId& Id, TSubclassOf<UGameplayAbility> Class)
		{
			auto* Asset = NewObject<UAbilityAsset>(ASC);
			const auto Handle = ASC->GiveAbility(FGameplayAbilitySpec(Class, 3, INDEX_NONE, Asset));
			FAbilityData Data(Id, 3, false);
			Data.AbilityAsset = Asset; Data.AbilitySpecHandle = Handle;
			auto* Property = FindFProperty<FMapProperty>(URPGAbilitySystemComponent::StaticClass(), TEXT("LearnedAbilities"));
			Property->ContainerPtrToValuePtr<TMap<FRPGId, FAbilityData>>(ASC)->Add(Id, Data);
			return Handle;
		}
		~FFixture()
		{
			ASC->CancelAllAbilities();
			World->DestroyWorld(false);
			GEngine->DestroyWorldContext(World);
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAbilityQueryInstances, "IronicRPG.RPGCore.AbilityQueries.InstancesAndState",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAbilityQueryInstances::RunTest(const FString& Parameters)
{
	for (bool bPerExecution : { false, true })
	{
		AbilityQueryTests::FFixture F;
		const FRPGId Id(FName(TEXT("a980001")));
		FAbilityData Data(Id, 99, false);
		TestFalse(TEXT("Missing data fails"), F.ASC->FindAbilityDataById(Id, Data));
		TestFalse(TEXT("Failure clears stale output"), Data.AbilityId.IsValid());
		TestFalse(TEXT("An invalid id is inactive"), F.ASC->IsAbilityActiveById(FRPGId()));
		TestTrue(TEXT("Missing instances are empty"), F.ASC->GetAbilityInstancesById(Id).IsEmpty());
		const auto Handle = F.Grant(Id, bPerExecution ? UAbilityQueryExecutionAbility::StaticClass() : UAbilityQueryActorAbility::StaticClass());
		TestTrue(TEXT("Granted learned data is found"), F.ASC->FindAbilityDataById(Id, Data));
		TestEqual(TEXT("The learned level is copied"), Data.Level, 3);
		TestTrue(TEXT("The GAS handle is preserved"), Data.AbilitySpecHandle == Handle);
		TestFalse(TEXT("Granting is not activation"), F.ASC->IsAbilityActiveById(Id));
		TestTrue(TEXT("Active-only excludes inactive instances"), F.ASC->GetAbilityInstancesById(Id, true).IsEmpty());
		TestEqual(TEXT("Per-execution instances are created only on activation"), F.ASC->GetAbilityInstancesById(Id).Num(), bPerExecution ? 0 : 1);
		TestTrue(TEXT("First GAS activation succeeds"), F.ASC->TryActivateAbilityById(Id));
		if (bPerExecution) { TestTrue(TEXT("A second concurrent execution succeeds"), F.ASC->TryActivateAbilityById(Id)); }
		TestTrue(TEXT("Spec state reports active"), F.ASC->IsAbilityActiveById(Id));
		const auto Active = F.ASC->GetAbilityInstancesById(Id, true);
		TestEqual(TEXT("All concurrent instances are returned"), Active.Num(), bPerExecution ? 2 : 1);
		for (URPGGameplayAbility* Ability : Active)
		{
			TestFalse(TEXT("Results never contain CDOs"), Ability->HasAnyFlags(RF_ClassDefaultObject));
			CastChecked<UAbilityQueryExecutionAbility>(Ability)->Finish();
		}
		TestFalse(TEXT("Finishing every execution clears active state"), F.ASC->IsAbilityActiveById(Id));
		TestTrue(TEXT("Finished instances are not active"), F.ASC->GetAbilityInstancesById(Id, true).IsEmpty());
		F.ASC->ClearAbility(Handle);
		TestFalse(TEXT("An obsolete learned handle does not return stale data"), F.ASC->FindAbilityDataById(Id, Data));
		TestTrue(TEXT("Removed specs return no instances"), F.ASC->GetAbilityInstancesById(Id).IsEmpty());
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAbilityQueryAvatar, "IronicRPG.RPGCore.AbilityQueries.AvatarAccess",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAbilityQueryAvatar::RunTest(const FString& Parameters)
{
	AbilityQueryTests::FFixture F;
	const FRPGId Id(FName(TEXT("a980002")));
	F.Grant(Id, UAbilityQueryActorAbility::StaticClass());
	TestTrue(TEXT("Activation succeeds"), F.ASC->TryActivateAbilityById(Id));
	const auto Instances = F.ASC->GetAbilityInstancesById(Id, true);
	if (!TestEqual(TEXT("One active actor instance"), Instances.Num(), 1)) { return false; }
	URPGGameplayAbility* Ability = Instances[0];
	TestEqual(TEXT("ASC comes from actor info even when owned by another actor"), Ability->GetRPGAbilitySystemComponentFromActorInfo(), F.ASC);
	TestEqual(TEXT("Avatar is used rather than the ASC owner"), Ability->GetAvatarBaseCharacter(), F.Avatar);
	CastChecked<UAbilityQueryExecutionAbility>(Ability)->Finish();
	F.ASC->InitAbilityActorInfo(F.Owner, F.Owner);
	F.ASC->TryActivateAbilityById(Id);
	TestNull(TEXT("A non-character avatar returns null"), Ability->GetAvatarBaseCharacter());
	TestEqual(TEXT("A non-character avatar still has its RPG ASC"), Ability->GetRPGAbilitySystemComponentFromActorInfo(), F.ASC);
	auto* Uninitialized = NewObject<URPGGameplayAbility>();
	TestNull(TEXT("An uninitialized GA has no avatar"), Uninitialized->GetAvatarBaseCharacter());
	TestNull(TEXT("An uninitialized GA has no ASC"), Uninitialized->GetRPGAbilitySystemComponentFromActorInfo());
	TestNull(TEXT("The CDO has no avatar"), GetDefault<URPGGameplayAbility>()->GetAvatarBaseCharacter());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAbilityPolicyMigration, "IronicRPG.RPGCore.AbilityQueries.PolicyMigration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAbilityPolicyMigration::RunTest(const FString& Parameters)
{
	for (EAbilitySavePolicy Policy : { EAbilitySavePolicy::NonSavable, EAbilitySavePolicy::Default, EAbilitySavePolicy::Equippable })
	{
		FLegacyAbilityPolicyTestRecord Old;
		Old.AbilityId = FRPGId(FName(TEXT("a980003")));
		Old.Level = 7;
		Old.AbilityGrantType = Policy;
		TArray<uint8> Bytes;
		FMemoryWriter Writer(Bytes);
		FObjectAndNameAsStringProxyArchive WriteArchive(Writer, false);
		FLegacyAbilityPolicyTestRecord::StaticStruct()->SerializeItem(WriteArchive, &Old, nullptr);
		FAbilityData Loaded;
		FMemoryReader Reader(Bytes);
		FObjectAndNameAsStringProxyArchive ReadArchive(Reader, true);
		FAbilityData::StaticStruct()->SerializeItem(ReadArchive, &Loaded, nullptr);
		TestFalse(TEXT("Legacy archive loads without error"), ReadArchive.IsError());
		TestTrue(TEXT("Legacy id survives"), Loaded.AbilityId == Old.AbilityId);
		TestEqual(TEXT("Legacy level survives"), Loaded.Level, 7);
		TestEqual(TEXT("Only old Equippable records persist"), Loaded.bSaveToCharacterData, Policy == EAbilitySavePolicy::Equippable);
		TestTrue(TEXT("Legacy value is retired"), Loaded.AbilityGrantType == EAbilitySavePolicy::Default);
		// A new authoring decision must survive saving and reloading a migrated record.
		Loaded.bSaveToCharacterData = !Loaded.bSaveToCharacterData;
		TArray<uint8> NewBytes;
		FMemoryWriter NewWriter(NewBytes);
		FObjectAndNameAsStringProxyArchive NewWriteArchive(NewWriter, false);
		FAbilityData::StaticStruct()->SerializeItem(NewWriteArchive, &Loaded, nullptr);
		FAbilityData Reloaded;
		FMemoryReader NewReader(NewBytes);
		FObjectAndNameAsStringProxyArchive NewReadArchive(NewReader, true);
		FAbilityData::StaticStruct()->SerializeItem(NewReadArchive, &Reloaded, nullptr);
		TestFalse(TEXT("New archive loads without error"), NewReadArchive.IsError());
		TestEqual(TEXT("New persistence choice survives round trip"), Reloaded.bSaveToCharacterData, Loaded.bSaveToCharacterData);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAbilityEligibility, "IronicRPG.RPGCore.AbilityQueries.IndependentPolicies",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAbilityEligibility::RunTest(const FString& Parameters)
{
	AbilityQueryTests::FFixture F;
	const FRPGId Id(FName(TEXT("a980004")));
	F.Grant(Id, UAbilityQueryActorAbility::StaticClass());
	FAbilityData Data;
	F.ASC->FindAbilityDataById(Id, Data);
	auto* Asset = const_cast<UAbilityAsset*>(Data.AbilityAsset.Get());
	auto* EquipProperty = FindFProperty<FBoolProperty>(UAbilityAsset::StaticClass(), TEXT("bCanBeEquipped"));
	auto* AIProperty = FindFProperty<FBoolProperty>(UAbilityAsset::StaticClass(), TEXT("bCanBeUsedByAI"));
	const FGameplayTag Input = Input_Root;
	TestTrue(TEXT("Existing assets remain equippable by default"), F.ASC->CanEquipAbilityById(Id));
	TestTrue(TEXT("Existing AI actions remain eligible by default"), F.ASC->CanUseAbilityByAI(Id));
	TestFalse(TEXT("Missing abilities cannot equip"), F.ASC->CanEquipAbilityById(FRPGId()));
	TestFalse(TEXT("Missing abilities are not AI eligible"), F.ASC->CanUseAbilityByAI(FRPGId()));
	auto* EquippedProperty = FindFProperty<FMapProperty>(URPGAbilitySystemComponent::StaticClass(), TEXT("EquippedAbilities"));
	auto& Equipped = *EquippedProperty->ContainerPtrToValuePtr<TMap<FGameplayTag, FRPGId>>(F.ASC);
	EquipProperty->SetPropertyValue_InContainer(Asset, false);
	TestEqual(TEXT("The asset reports that equipment is disabled"), Asset->EvaluateEquipEligibility(FRPGId()), EAbilityEquipEligibility::NotEquippable);
	F.ASC->EquipAbilityById(Id, Input);
	TestTrue(TEXT("Rejected equipment does not modify the slot map"), Equipped.IsEmpty());
	TestTrue(TEXT("Not equippable may still be AI eligible"), F.ASC->CanUseAbilityByAI(Id));
	TestTrue(TEXT("Not equippable still allows explicit GAS activation"), F.ASC->TryActivateAbilityById(Id));
	F.ASC->CancelAllAbilities();
	EquipProperty->SetPropertyValue_InContainer(Asset, true);
	AIProperty->SetPropertyValue_InContainer(Asset, false);
	F.ASC->EquipAbilityById(Id, Input);
	TestTrue(TEXT("Not AI eligible may still be equipped"), Equipped.FindRef(Input) == Id);
	TestFalse(TEXT("AI eligibility follows the asset"), F.ASC->CanUseAbilityByAI(Id));
	TestTrue(TEXT("AI exclusion does not block event or explicit activation"), F.ASC->TryActivateAbilityById(Id));
	F.ASC->CancelAllAbilities();
	auto* CharacterASC = F.Avatar->FindComponentByClass<URPGAbilitySystemComponent>();
	auto* LearnedProperty = FindFProperty<FMapProperty>(URPGAbilitySystemComponent::StaticClass(), TEXT("LearnedAbilities"));
	auto& Learned = *LearnedProperty->ContainerPtrToValuePtr<TMap<FRPGId, FAbilityData>>(CharacterASC);
	Learned.Add(Id, FAbilityData(Id, 7, true));
	const FRPGId TemporaryId(FName(TEXT("a980005")));
	Learned.Add(TemporaryId, FAbilityData(TemporaryId, 4, false));
	const auto& Saved = F.Avatar->GetCharacterData().LearnedAbilities;
	TestEqual(TEXT("Only explicitly persistent records are saved"), Saved.Num(), 1);
	if (Saved.Num() == 1)
	{
		TestTrue(TEXT("Persistence is independent of AI eligibility"), Saved[0].AbilityId == Id);
		TestEqual(TEXT("Persistent level survives"), Saved[0].Level, 7);
	}
	F.ASC->ClearAllAbilities();
	TestFalse(TEXT("Removed specs cannot equip through stale learned records"), F.ASC->CanEquipAbilityById(Id));
	TestFalse(TEXT("Removed specs cannot be AI eligible"), F.ASC->CanUseAbilityByAI(Id));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAbilityEquipByCharacterTest, "IronicRPG.RPGCore.AbilityQueries.EquipByCharacter",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAbilityEquipByCharacterTest::RunTest(const FString& Parameters)
{
	AbilityQueryTests::FFixture F;
	const FRPGId AbilityId(FName(TEXT("a980006")));
	const FRPGId AllowedCharacterId(FName(TEXT("c9901")));
	const FRPGId OtherCharacterId(FName(TEXT("c9902")));
	const FGameplayTag Slot = FGameplayTag::RequestGameplayTag(TEXT("Input.Ability_1"));
	F.Grant(AbilityId, UAbilityQueryActorAbility::StaticClass());
	FAbilityData Data;
	if (!TestTrue(TEXT("The learned spec is available"), F.ASC->FindAbilityDataById(AbilityId, Data))) { return false; }
	auto* Asset = const_cast<UAbilityAsset*>(Data.AbilityAsset.Get());
	const auto* AllowedProperty = FindFProperty<FArrayProperty>(UAbilityAsset::StaticClass(), TEXT("AllowedCharacterIds"));
	const auto* CharacterIdProperty = FindFProperty<FStructProperty>(ABaseCharacter::StaticClass(), TEXT("CharacterId"));
	if (!TestNotNull(TEXT("The authoring list is reflected"), AllowedProperty)
		|| !TestNotNull(TEXT("The avatar identity is reflected"), CharacterIdProperty)) { return false; }
	auto& AllowedCharacters = *AllowedProperty->ContainerPtrToValuePtr<TArray<FRPGId>>(Asset);
	auto& AvatarId = *CharacterIdProperty->ContainerPtrToValuePtr<FRPGId>(F.Avatar);

	TestEqual(TEXT("A legacy unrestricted definition allows any character"),
		Asset->EvaluateEquipEligibility(OtherCharacterId), EAbilityEquipEligibility::Allowed);
	AllowedCharacters = { AllowedCharacterId, FRPGId() };
	TestEqual(TEXT("A restricted definition requires a valid character identity"),
		Asset->EvaluateEquipEligibility(FRPGId()), EAbilityEquipEligibility::CharacterNotAllowed);
	AvatarId = OtherCharacterId;
	TestFalse(TEXT("The ASC rejects a learned skill for an unlisted avatar"), F.ASC->CanEquipAbilityById(AbilityId));
	F.ASC->EquipAbilityById(AbilityId, Slot);
	TestFalse(TEXT("A rejected equip leaves the slot empty"), F.ASC->GetEquippedAbilities().Contains(Slot));
	TestTrue(TEXT("The equipment restriction is independent of AI eligibility"), F.ASC->CanUseAbilityByAI(AbilityId));
	TestTrue(TEXT("The equipment restriction permits direct activation"), F.ASC->TryActivateAbilityById(AbilityId));
	F.ASC->CancelAllAbilities();

	AvatarId = AllowedCharacterId;
	TestTrue(TEXT("The ASC uses the matching avatar instead of its non-character owner"), F.ASC->CanEquipAbilityById(AbilityId));
	F.ASC->EquipAbilityById(AbilityId, Slot);
	TestEqual(TEXT("Equipping for the listed avatar assigns the slot"), F.ASC->GetEquippedAbilities().FindRef(Slot).Id, AbilityId.Id);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAbilityEquipAuthoringTest, "IronicRPG.RPGCore.AbilityQueries.EquipAuthoring",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAbilityEquipAuthoringTest::RunTest(const FString& Parameters)
{
	const FName CharacterType = UCharacterAsset::GetAssetTypeStatic();
	TArray<FPrimaryAssetId> RegisteredCharacters;
	UAssetManager::Get().GetPrimaryAssetIdList(CharacterType, RegisteredCharacters);
	if (!TestFalse(TEXT("A registered Character definition exists"), RegisteredCharacters.IsEmpty())) { return false; }
	const FRPGId CharacterId(RegisteredCharacters[0].PrimaryAssetName);
	const FRPGId MissingId(FName(TEXT("c9999")));
	if (!TestFalse(TEXT("The missing Character fixture is unregistered"), RegisteredCharacters.Contains(FPrimaryAssetId(CharacterType, MissingId.Id))))
	{
		return false;
	}

	auto* Asset = NewObject<UAbilityAsset>();
	const auto* AllowedProperty = FindFProperty<FArrayProperty>(UAbilityAsset::StaticClass(), TEXT("AllowedCharacterIds"));
	if (!TestNotNull(TEXT("The authoring list is reflected"), AllowedProperty)) { return false; }
	TestEqual(TEXT("The list uses the Character RPG ID picker"), AllowedProperty->GetMetaData(ID_TYPE_TAG), CharacterType.ToString());
	auto& AllowedCharacters = *AllowedProperty->ContainerPtrToValuePtr<TArray<FRPGId>>(Asset);
	FDataValidationContext DefaultContext;
	TestEqual(TEXT("An empty list validates"), Asset->IsDataValid(DefaultContext), EDataValidationResult::Valid);
	AllowedCharacters = { CharacterId };
	FDataValidationContext ValidContext;
	TestEqual(TEXT("A registered Character RPG ID validates"), Asset->IsDataValid(ValidContext), EDataValidationResult::Valid);

	AllowedCharacters = { CharacterId, CharacterId, FRPGId(), FRPGId(FName(TEXT("a2000"))), MissingId };
	FDataValidationContext InvalidContext;
	TestEqual(TEXT("Invalid entries make the definition invalid"), Asset->IsDataValid(InvalidContext), EDataValidationResult::Invalid);
	TestEqual(TEXT("Reports duplicate, empty, wrong-type, and unresolved entries"), InvalidContext.GetNumErrors(), 4u);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAbilitySelectionContextTest, "IronicRPG.RPGCore.AbilitySelection.Context",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAbilitySelectionContextTest::RunTest(const FString& Parameters)
{
	AbilityQueryTests::FFixture F;
	F.Avatar->AbilitySystemComponent = F.ASC;
	const FRPGId First(FName(TEXT("a980010"))), Second(FName(TEXT("a980020"))), Excluded(FName(TEXT("a980030")));
	F.Grant(Second, UAbilityQueryActorAbility::StaticClass());
	const auto FirstHandle = F.Grant(First, UAbilityQueryActorAbility::StaticClass());
	F.Grant(Excluded, UAbilityQueryActorAbility::StaticClass());
	FAbilityData Data;
	F.ASC->FindAbilityDataById(Excluded, Data);
	FindFProperty<FBoolProperty>(UAbilityAsset::StaticClass(), TEXT("bCanBeUsedByAI"))
		->SetPropertyValue_InContainer(const_cast<UAbilityAsset*>(Data.AbilityAsset.Get()), false);
	TestTrue(TEXT("Equipped source starts empty"), F.ASC->GetAbilitySelectionCandidates().IsEmpty());
	F.ASC->FindAbilitySpecFromHandle(FirstHandle)->Level = 9;
	F.ASC->FindAbilityDataById(First, Data);
	auto* FirstAsset = const_cast<UAbilityAsset*>(Data.AbilityAsset.Get());
	auto* TagsProperty = FindFProperty<FStructProperty>(UAbilityAsset::StaticClass(), TEXT("AbilityTags"));
	auto& AssetTags = *TagsProperty->ContainerPtrToValuePtr<FGameplayTagContainer>(FirstAsset);
	AssetTags.AddTag(TAG_SelectionSkill);
	F.ASC->AddLooseGameplayTag(TAG_SelectionOwnerState);
	const auto Learned = F.ASC->GetAbilitySelectionCandidates(EAbilitySelectionSource::Learned);
	if (!TestEqual(TEXT("Learned source excludes AI-ineligible skills"), Learned.Num(), 2)) { return false; }
	TestTrue(TEXT("Candidate order is deterministic by Id"), Learned[0].AbilityData.AbilityId == First);
	TestEqual(TEXT("Current GAS level is exposed rather than the old learned snapshot"), Learned[0].AbilityData.Level, 9);
	TestTrue(TEXT("A ready GAS skill is marked available"), Learned[0].bCanActivate);
	TestFalse(TEXT("Learned does not imply equipped"), Learned[0].bIsEquipped);
	TestTrue(TEXT("Candidates expose authored ability tags"), Learned[0].AbilityTags.HasTagExact(TAG_SelectionSkill));
	TestFalse(TEXT("Ability tags do not include owner state tags"), Learned[0].AbilityTags.HasTagExact(TAG_SelectionOwnerState));
	TestTrue(TEXT("An untagged ability remains untagged"), Learned[1].AbilityTags.IsEmpty());
	AssetTags.Reset();
	TestTrue(TEXT("Previously built context keeps a value snapshot"), Learned[0].AbilityTags.HasTagExact(TAG_SelectionSkill));
	TestTrue(TEXT("A fresh query reflects the current asset tags"),
		F.ASC->GetAbilitySelectionCandidates(EAbilitySelectionSource::Learned)[0].AbilityTags.IsEmpty());
	AssetTags.AddTag(TAG_SelectionSkill);
	F.ASC->EquipAbilityById(First, Input_Root);
	const auto Equipped = F.Avatar->BuildAbilitySelectionContext(F.Owner);
	if (!TestEqual(TEXT("Equipped source contains only equipped skills"), Equipped.Candidates.Num(), 1)) { return false; }
	TestEqual(TEXT("Context identifies the character"), Equipped.Character.Get(), F.Avatar);
	TestEqual(TEXT("Context preserves the optional action target"), Equipped.TargetActor.Get(), F.Owner);
	TestTrue(TEXT("Input assignments are available to the policy"), Equipped.Candidates[0].EquippedInputTags.HasTagExact(Input_Root));
	TestTrue(TEXT("The character context forwards ability tags"), Equipped.Candidates[0].AbilityTags.HasTagExact(TAG_SelectionSkill));
	TestFalse(TEXT("Equipment input tags are separate from ability tags"), Equipped.Candidates[0].AbilityTags.HasTagExact(Input_Root));
	TestTrue(TEXT("Context construction does not activate a skill"), F.ASC->GetAbilityInstancesById(First, true).IsEmpty());
	F.ASC->TryActivateAbilityById(First);
	const auto Active = F.ASC->GetAbilitySelectionCandidates();
	TestTrue(TEXT("Active skills remain visible in the context"), Active.Num() == 1 && Active[0].bIsActive);
	TestTrue(TEXT("An active skill is not selected for a new activation"), Active.Num() == 1 && !Active[0].bCanActivate);
	F.ASC->CancelAllAbilities();
	F.ASC->ClearAbility(FirstHandle);
	TestTrue(TEXT("Stale equipped mappings cannot produce candidates"), F.ASC->GetAbilitySelectionCandidates().IsEmpty());
	TestTrue(TEXT("Unknown source enums are rejected"), F.ASC->GetAbilitySelectionCandidates(static_cast<EAbilitySelectionSource>(255)).IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAbilitySelectionPolicyTest, "IronicRPG.RPGCore.AbilitySelection.PolicyAndValidation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAbilitySelectionPolicyTest::RunTest(const FString& Parameters)
{
	AbilityQueryTests::FFixture F(AAbilitySelectionPolicyTestCharacter::StaticClass());
	auto* Character = CastChecked<AAbilitySelectionPolicyTestCharacter>(F.Avatar);
	Character->AbilitySystemComponent = F.ASC;
	const FRPGId First(FName(TEXT("a980040"))), Second(FName(TEXT("a980050"))), Missing(FName(TEXT("a980060")));
	F.Grant(First, UAbilityQueryActorAbility::StaticClass());
	F.Grant(Second, UAbilityQueryActorAbility::StaticClass());
	FRPGId Output = Missing;
	Character->bUseNativePolicy = true;
	TestTrue(TEXT("The native policy can select a learned skill"),
		Character->EvaluateAbilitySelection(nullptr, EAbilitySelectionSource::Learned, Output));
	TestTrue(TEXT("Native selection is deterministic"), Output == First);
	TestFalse(TEXT("Selection does not activate GAS"), F.ASC->IsAbilityActiveById(First));
	Character->bUseNativePolicy = false;
	Character->SelectedId = Second;
	const int32 Before = Character->PolicyCalls;
	TestTrue(TEXT("The character override determines the selected Id"),
		Character->EvaluateAbilitySelection(F.Owner, EAbilitySelectionSource::Learned, Output));
	TestTrue(TEXT("The override result is returned"), Output == Second);
	TestEqual(TEXT("Policy is evaluated exactly once"), Character->PolicyCalls, Before + 1);
	TestEqual(TEXT("The override receives both candidates"), Character->LastContext.Candidates.Num(), 2);
	Character->SelectedId = FRPGId();
	TestFalse(TEXT("An empty override explicitly declines without native fallback"),
		Character->EvaluateAbilitySelection(nullptr, EAbilitySelectionSource::Learned, Output));
	TestFalse(TEXT("Failure clears the previous output"), Output.IsValid());
	Character->SelectedId = Missing;
	TestFalse(TEXT("A fabricated Id is rejected"), Character->EvaluateAbilitySelection(nullptr, EAbilitySelectionSource::Learned, Output));
	Character->SelectedId = Second;
	Character->OnSelect = [&](const FAbilitySelectionContext& Context)
	{
		FRPGId Nested = Missing;
		TestFalse(TEXT("Reentrant evaluation is rejected"), Character->EvaluateAbilitySelection(nullptr, Context.Source, Nested));
		TestFalse(TEXT("Rejected nested evaluation resets its output"), Nested.IsValid());
	};
	TestTrue(TEXT("A rejected nested query does not break the outer selection"),
		Character->EvaluateAbilitySelection(nullptr, EAbilitySelectionSource::Learned, Output));
	Character->OnSelect = [&](const FAbilitySelectionContext&) { F.ASC->UnlearnAbility(Second); };
	TestFalse(TEXT("An ability removed during the override is rejected"),
		Character->EvaluateAbilitySelection(nullptr, EAbilitySelectionSource::Learned, Output));
	TestFalse(TEXT("Removal failure clears output"), Output.IsValid());
	Character->OnSelect = nullptr;
	UFunction* Function = ABaseCharacter::StaticClass()->FindFunctionByName(TEXT("SelectAbility"));
	if (!TestNotNull(TEXT("SelectAbility is reflected on the character"), Function)) { return false; }
	TestTrue(TEXT("Character Blueprints can override the native event"), Function->HasAnyFunctionFlags(FUNC_BlueprintEvent));
	TestFalse(TEXT("Selection uses an execution pin to avoid repeated pure evaluation"), Function->HasAnyFunctionFlags(FUNC_BlueprintPure));
	const auto* ContextProperty = FindFProperty<FStructProperty>(Function, TEXT("Context"));
	TestTrue(TEXT("Context is a const reference parameter"), ContextProperty && ContextProperty->HasAllPropertyFlags(CPF_ConstParm | CPF_ReferenceParm));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAbilitySelectionFreshnessTest, "IronicRPG.RPGCore.AbilitySelection.Freshness",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAbilitySelectionFreshnessTest::RunTest(const FString& Parameters)
{
	AbilityQueryTests::FFixture F(AAbilitySelectionPolicyTestCharacter::StaticClass());
	auto* Character = CastChecked<AAbilitySelectionPolicyTestCharacter>(F.Avatar);
	Character->AbilitySystemComponent = F.ASC;
	const FRPGId Id(FName(TEXT("a980070")));
	F.Grant(Id, UAbilityQueryActorAbility::StaticClass());
	F.ASC->EquipAbilityById(Id, Input_Root);
	Character->SelectedId = Id;
	FRPGId Output;
	Character->OnSelect = [&](const FAbilitySelectionContext&) { F.ASC->UnequipAbilityByInputId(Input_Root); };
	TestFalse(TEXT("Unequipping during evaluation invalidates the equipped selection"),
		Character->EvaluateAbilitySelection(nullptr, EAbilitySelectionSource::Equipped, Output));
	Character->OnSelect = [&](const FAbilitySelectionContext&)
	{
		F.ASC->UnlearnAbility(Id);
		F.Grant(Id, UAbilityQueryActorAbility::StaticClass());
	};
	TestFalse(TEXT("Removing and relearning the same Id cannot substitute a different GAS spec"),
		Character->EvaluateAbilitySelection(nullptr, EAbilitySelectionSource::Learned, Output));
	Character->OnSelect = [&](const FAbilitySelectionContext&) { F.ASC->TryActivateAbilityById(Id); };
	TestFalse(TEXT("Starting the chosen ability during policy evaluation makes it unavailable"),
		Character->EvaluateAbilitySelection(nullptr, EAbilitySelectionSource::Learned, Output));
	F.ASC->CancelAllAbilities();
	AActor* Target = F.World->SpawnActor<AActor>();
	Character->OnSelect = [&](const FAbilitySelectionContext&) { Target->Destroy(); };
	TestFalse(TEXT("A target destroyed during evaluation invalidates the result"),
		Character->EvaluateAbilitySelection(Target, EAbilitySelectionSource::Learned, Output));
	Character->OnSelect = nullptr;
	TestTrue(TEXT("A failed target query does not poison later selections"),
		Character->EvaluateAbilitySelection(nullptr, EAbilitySelectionSource::Learned, Output));
	FAbilityData Data;
	F.ASC->FindAbilityDataById(Id, Data);
	auto* Asset = const_cast<UAbilityAsset*>(Data.AbilityAsset.Get());
	Character->OnSelect = [&](const FAbilitySelectionContext&)
	{
		FindFProperty<FBoolProperty>(UAbilityAsset::StaticClass(), TEXT("bCanBeUsedByAI"))->SetPropertyValue_InContainer(Asset, false);
	};
	TestFalse(TEXT("AI eligibility is revalidated after the override"),
		Character->EvaluateAbilitySelection(nullptr, EAbilitySelectionSource::Learned, Output));
	Character->OnSelect = nullptr;
	Character->AbilitySystemComponent = nullptr;
	TestFalse(TEXT("Missing ASC returns failure"), Character->EvaluateAbilitySelection(nullptr, EAbilitySelectionSource::Learned, Output));
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAbilityInputOrigin, "IronicRPG.RPGCore.ActivationInput.OriginAndReuse",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAbilityInputOrigin::RunTest(const FString& Parameters)
{
	AbilityQueryTests::FFixture F;
	const FRPGId Id(FName(TEXT("a980101")));
	const auto Handle = F.Grant(Id, UAbilityQueryActorAbility::StaticClass());
	F.ASC->EquipAbilityById(Id, TAG_ActivationInputFirst);
	F.ASC->EquipAbilityById(Id, TAG_ActivationInputSecond);
	auto* Ability = CastChecked<URPGGameplayAbility>(F.ASC->FindAbilitySpecFromHandle(Handle)->GetPrimaryInstance());
	FGameplayTag SeenAtActivation;
	F.ASC->AbilityActivatedCallbacks.AddLambda([&](UGameplayAbility* Activated)
	{
		SeenAtActivation = CastChecked<URPGGameplayAbility>(Activated)->GetActivationInputTag();
	});
	F.ASC->AbilityInputTagPressed(TAG_ActivationInputFirst);
	TestTrue(TEXT("The exact originating slot is available before ActivateAbility"), SeenAtActivation == TAG_ActivationInputFirst);
	F.ASC->AbilityInputTagPressed(TAG_ActivationInputSecond);
	TestTrue(TEXT("Pressing another bound slot while active cannot replace the origin"), Ability->GetActivationInputTag() == TAG_ActivationInputFirst);
	F.ASC->AbilityInputTagReleased(TAG_ActivationInputSecond);
	const auto Listener = F.ASC->RegisterInputTagListener(F.Owner,
		FInputTagListener::CreateLambda([](const FGameplayTag&) { return EInputRouteResult::Consumed; }), 100);
	F.ASC->AbilityInputTagPressed(TAG_ActivationInputSecond);
	TestTrue(TEXT("A routed combo input cannot replace the activation origin"), Ability->GetActivationInputTag() == TAG_ActivationInputFirst);
	F.ASC->UnregisterInputTagListener(Listener);
	F.ASC->UnequipAbilityByInputId(TAG_ActivationInputFirst);
	TestTrue(TEXT("Changing equipment cannot change an active origin"), Ability->GetActivationInputTag() == TAG_ActivationInputFirst);
	F.ASC->CancelAllAbilities();
	TestFalse(TEXT("Ending clears the input origin"), Ability->GetActivationInputTag().IsValid());
	TestTrue(TEXT("Direct activation still succeeds"), F.ASC->TryActivateAbilityById(Id));
	TestFalse(TEXT("Direct activation does not infer an origin from equipment or InputPressed"), SeenAtActivation.IsValid());
	F.ASC->CancelAllAbilities();
	F.ASC->AbilityInputTagReleased(TAG_ActivationInputSecond);
	F.ASC->AbilityInputTagPressed(TAG_ActivationInputSecond);
	TestTrue(TEXT("A reused per-actor instance records the new activation input"), SeenAtActivation == TAG_ActivationInputSecond);
	F.ASC->CancelAllAbilities();
	FGameplayEventData Event;
	Event.InstigatorTags.AddTag(TAG_ActivationInputFirst);
	TestTrue(TEXT("Gameplay-event activation succeeds"), F.ASC->TriggerAbilityFromGameplayEvent(
		Handle, F.ASC->AbilityActorInfo.Get(), TAG_ActivationInputSecond, &Event, *F.ASC));
	TestFalse(TEXT("Event tags are not an activating key"), SeenAtActivation.IsValid());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAbilityInputNestedOrigin, "IronicRPG.RPGCore.ActivationInput.NestedAndConcurrent",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAbilityInputNestedOrigin::RunTest(const FString& Parameters)
{
	AbilityQueryTests::FFixture F;
	const FRPGId FirstId(FName(TEXT("a980102"))), SecondId(FName(TEXT("a980103")));
	const auto First = F.Grant(FirstId, UAbilityQueryExecutionAbility::StaticClass());
	F.Grant(SecondId, UAbilityQueryExecutionAbility::StaticClass());
	F.ASC->EquipAbilityById(FirstId, TAG_ActivationInputFirst);
	F.ASC->EquipAbilityById(SecondId, TAG_ActivationInputSecond);
	TArray<FGameplayTag> Origins;
	bool bNested = false;
	F.ASC->AbilityActivatedCallbacks.AddLambda([&](UGameplayAbility* Activated)
	{
		Origins.Add(CastChecked<URPGGameplayAbility>(Activated)->GetActivationInputTag());
		if (!bNested)
		{
			bNested = true;
			TestTrue(TEXT("Nested direct execution of the same spec succeeds"), F.ASC->TryActivateAbility(First));
		}
	});
	F.ASC->AbilityInputTagPressed(TAG_ActivationInputFirst);
	if (!TestEqual(TEXT("One input execution and one nested execution"), Origins.Num(), 2)) { return false; }
	TestTrue(TEXT("The outer execution owns the input"), Origins[0] == TAG_ActivationInputFirst);
	TestFalse(TEXT("The nested execution cannot inherit a consumed input"), Origins[1].IsValid());
	F.ASC->AbilityInputTagPressed(TAG_ActivationInputSecond);
	if (TestEqual(TEXT("Another spec may execute concurrently"), Origins.Num(), 3))
	{
		TestTrue(TEXT("Concurrent specs retain their own exact origin"), Origins[2] == TAG_ActivationInputSecond);
	}
	TestFalse(TEXT("The shared CDO never carries per-execution input"), GetDefault<UAbilityQueryExecutionAbility>()->GetActivationInputTag().IsValid());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAbilityInputRejectedOrigin, "IronicRPG.RPGCore.ActivationInput.RejectedRequests",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAbilityInputRejectedOrigin::RunTest(const FString& Parameters)
{
	AbilityQueryTests::FFixture F;
	const FRPGId Id(FName(TEXT("a980104")));
	const auto Handle = F.Grant(Id, UAbilityQueryActorAbility::StaticClass());
	F.ASC->EquipAbilityById(Id, TAG_ActivationInputFirst);
	auto* Ability = CastChecked<URPGGameplayAbility>(F.ASC->FindAbilitySpecFromHandle(Handle)->GetPrimaryInstance());
	auto* BlockedProperty = FindFProperty<FStructProperty>(UGameplayAbility::StaticClass(), TEXT("ActivationBlockedTags"));
	BlockedProperty->ContainerPtrToValuePtr<FGameplayTagContainer>(Ability)->AddTag(TAG_SelectionOwnerState);
	F.ASC->AddLooseGameplayTag(TAG_SelectionOwnerState);
	F.ASC->AbilityInputTagPressed(TAG_ActivationInputFirst);
	TestFalse(TEXT("GAS rejects the blocked input activation"), F.ASC->IsAbilityActiveById(Id));
	F.ASC->RemoveLooseGameplayTag(TAG_SelectionOwnerState);
	TestTrue(TEXT("The next direct activation succeeds"), F.ASC->TryActivateAbilityById(Id));
	TestFalse(TEXT("Failed input attempts do not leak an origin"), Ability->GetActivationInputTag().IsValid());
	F.ASC->CancelAllAbilities();
	const auto Listener = F.ASC->RegisterInputTagListener(F.Owner,
		FInputTagListener::CreateLambda([](const FGameplayTag&) { return EInputRouteResult::Blocked; }), 100);
	F.ASC->AbilityInputTagPressed(TAG_ActivationInputFirst);
	TestFalse(TEXT("Routed blocked inputs never activate"), F.ASC->IsAbilityActiveById(Id));
	F.ASC->UnregisterInputTagListener(Listener);
	TestTrue(TEXT("A later direct request still succeeds"), F.ASC->TryActivateAbilityById(Id));
	TestFalse(TEXT("Routed blocked inputs leave no pending origin"), Ability->GetActivationInputTag().IsValid());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FInputTagNamespaceEquipment, "IronicRPG.RPGCore.InputTagNamespace.EquipmentAndMetadata",
 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FInputTagNamespaceEquipment::RunTest(const FString&)
{
 AbilityQueryTests::FFixture F;
 const FRPGId Id(FName(TEXT("a985101")));
 const auto Handle = F.Grant(Id, UAbilityQueryActorAbility::StaticClass());
 const auto First = FGameplayTag::RequestGameplayTag(TEXT("Input.NormalAttack"));
 const auto Second = FGameplayTag::RequestGameplayTag(TEXT("Input.NormalAttack_Heavy"));
 const auto AbilityTag = FGameplayTag::RequestGameplayTag(TEXT("Ability.Jump"));
 auto* Spec = F.ASC->FindAbilitySpecFromHandle(Handle);
 Spec->GetDynamicSpecSourceTags().AddTag(AbilityTag);
 F.ASC->EquipAbilityById(Id, First);
 TestTrue(TEXT("New input reaches the GAS spec"), Spec->GetDynamicSpecSourceTags().HasTagExact(First));
 F.ASC->EquipAbilityById(Id, Second);
 TestTrue(TEXT("Equipping a second slot retains the first input tag"), Spec->GetDynamicSpecSourceTags().HasTagExact(First));
 TestTrue(TEXT("Both bound slots reach the same Spec"), Spec->GetDynamicSpecSourceTags().HasTagExact(Second));
 const FRPGId ReplacementId(FName(TEXT("a985102")));
 const auto ReplacementHandle = F.Grant(ReplacementId, UAbilityQueryActorAbility::StaticClass());
 Spec = F.ASC->FindAbilitySpecFromHandle(Handle);
 auto* Replacement = F.ASC->FindAbilitySpecFromHandle(ReplacementHandle);
 F.ASC->EquipAbilityById(ReplacementId, Second);
 TestFalse(TEXT("Replacing the slot clears the displaced Spec's matching tag"), Spec->GetDynamicSpecSourceTags().HasTagExact(Second));
 TestTrue(TEXT("The replacement Spec receives the input tag"), Replacement->GetDynamicSpecSourceTags().HasTagExact(Second));
 F.ASC->UnequipAbilityByInputId(Second);
 TestFalse(TEXT("Unequip clears the replacement's matching tag"), Replacement->GetDynamicSpecSourceTags().HasTagExact(Second));
 TestTrue(TEXT("Unequip preserves the other slot's tag"), Spec->GetDynamicSpecSourceTags().HasTagExact(First));
 TestTrue(TEXT("Input cleanup preserves unrelated ability tags"), Spec->GetDynamicSpecSourceTags().HasTagExact(AbilityTag));
 F.ASC->EquipAbilityById(Id, Second);
 F.ASC->UnlearnAbility(Id);
 TestTrue(TEXT("Forgetting a skill clears all of its bindings"), F.ASC->GetEquippedAbilities().IsEmpty());
 const auto* Slots = FindFProperty<FMapProperty>(FCharacterSaveData::StaticStruct(), TEXT("EquippedAbilities"));
 TestEqual(TEXT("Saved and authored equipment selects the neutral tree"), Slots->GetMetaData(TEXT("Categories")), FString(TEXT("Input")));
 for (const FName FunctionName : { FName(TEXT("EquipAbilityById")), FName(TEXT("UnequipAbilityByInputId")) })
 {
  const auto* Parameter = FindFProperty<FStructProperty>(F.ASC->FindFunction(FunctionName), TEXT("InputTag"));
  TestTrue(TEXT("Blueprint input pin selects the neutral tree"), Parameter && Parameter->GetMetaData(TEXT("Categories")) == TEXT("Input"));
 }
 return true;
}
#endif
