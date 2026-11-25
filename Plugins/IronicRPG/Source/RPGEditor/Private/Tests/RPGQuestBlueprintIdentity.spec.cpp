// Copyright Ironic Studio. All Rights Reserved.
#if WITH_DEV_AUTOMATION_TESTS
#include "RPGIdClaimEditor.h"
#include "RPGIdClaimSnapshot.h"
#include "RPGIdReferenceAudit.h"
#include "Abilities/AbilityAsset.h"
#include "RPGPrimaryAssetDataValidator.h"
#include "Assets/RPGAssetManager.h"
#include "Assets/RPGPrimaryAsset.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Factories/Factory.h"
#include "Engine/Blueprint.h"
#include "Editor.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Misc/AutomationTest.h"
#include "Misc/DataValidation.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/SavePackage.h"
#include "Misc/PackageName.h"
#include "HAL/FileManager.h"

namespace QuestIdentityTests
{
	struct FFixture
	{
	public:
		TStrongObjectPtr<UFactory> Factory;
		TStrongObjectPtr<UBlueprint> Blueprint;
	public:
		FFixture()
		{
			FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get().SearchAllAssets(true);
			UClass* FactoryClass = FindObject<UClass>(nullptr, TEXT("/Script/QuestSystemEditor.QuestBlueprintFactory"));
			UClass* BlueprintClass = FindObject<UClass>(nullptr, TEXT("/Script/QuestSystemRuntime.QuestBlueprint"));
			check(FactoryClass && BlueprintClass);
			Factory.Reset(NewObject<UFactory>(GetTransientPackage(), FactoryClass));
			const FString Name = TEXT("QuestIdTest_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
			UPackage* Package = CreatePackage(*(TEXT("/Game/DataAssets/Quest/") + Name));
			Blueprint.Reset(CastChecked<UBlueprint>(Factory->FactoryCreateNew(BlueprintClass, Package, FName(*Name),
				RF_Public | RF_Standalone | RF_Transactional, nullptr, GWarn, TEXT("QuestIdentityTest"))));
			FAssetRegistryModule::AssetCreated(Blueprint.Get());
			Package->SetDirtyFlag(false);
		}
		~FFixture()
		{
			FAssetRegistryModule::AssetDeleted(Blueprint.Get());
			Blueprint->ClearFlags(RF_Public | RF_Standalone); Blueprint->SetFlags(RF_Transient);
			Blueprint->GetOutermost()->SetDirtyFlag(false);
		}
		URPGPrimaryAsset* Definition() const { return URPGPrimaryAsset::ResolveDefinition(Blueprint.Get()); }
		FRPGIdClaimRequest Request(FRPGId Id) const { return { { Blueprint.Get() }, Definition()->GetId(), Id }; }
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRPGQuestBlueprintClaimTest, "IronicRPG.RPGId.Quest.BlueprintClaimCompileDuplicateAndUndo",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRPGQuestBlueprintClaimTest::RunTest(const FString&)
{
	using namespace QuestIdentityTests;
	FFixture F; FFixture Other;
	TestEqual(TEXT("Blueprint owner resolves to its definition"), F.Definition()->GetAssetOwner(), static_cast<UObject*>(F.Blueprint.Get()));
	TestEqual(TEXT("Quest prefix"), F.Definition()->GetAssetIdPrefix(), FName(TEXT("q")));
	TestEqual(TEXT("Id type registered"), URPGAssetManager::Get().GetIdTypeFromPrefix(TEXT("q")), FName(TEXT("Quest")));
	const FRPGId Id(TEXT("q0000"));
	const auto Preview = FRPGIdClaimEditor::Preview(F.Request(Id));
	if (!TestTrue(*Preview.Message.ToString(), Preview.CanApply())) { return false; }
	const auto Applied = FRPGIdClaimEditor::Execute(F.Request(Id));
	if (!TestTrue(*Applied.Message.ToString(), Applied.CanApply())) { return false; }
	TestEqual(TEXT("Zero is a valid four-digit Quest number"), F.Definition()->GetId(), Id);
	TestEqual(TEXT("Blueprint is the single Primary Asset"), F.Blueprint->GetPrimaryAssetId(), FPrimaryAssetId(TEXT("Quest"), TEXT("q0000")));
	TestEqual(TEXT("Registry resolves generated class, not CDO"), URPGAssetManager::Get().GetPrimaryAssetPath(F.Blueprint->GetPrimaryAssetId()),
		FSoftObjectPath(F.Blueprint->GeneratedClass.Get()));
	TMap<FSoftObjectPath, FName> Owners;
	TestTrue(TEXT("Ownership discovery completes"), RPGIdClaimPrivate::ReadOwners(Owners).CanApply());
	TestEqual(TEXT("Ownership uses Blueprint asset path"), Owners.FindRef(FSoftObjectPath(F.Blueprint.Get())), Id.Id);
	TestEqual(TEXT("Duplicate Claim rejected"), FRPGIdClaimEditor::Preview(Other.Request(Id)).Code, ERPGIdClaimResult::Collision);
	TestTrue(TEXT("One-step Undo"), GEditor->UndoTransaction());
	TestFalse(TEXT("Undo clears authored identity"), F.Definition()->GetId().IsValid());
	TestFalse(TEXT("Undo clears Blueprint primary identity"), F.Blueprint->GetPrimaryAssetId().IsValid());
	TestTrue(TEXT("One-step Redo"), GEditor->RedoTransaction());
	TestEqual(TEXT("Redo restores identity"), F.Definition()->GetId(), Id);
	FKismetEditorUtilities::CompileBlueprint(F.Blueprint.Get());
	TestEqual(TEXT("Recompile succeeds"), F.Blueprint->Status, BS_UpToDate);
	TestEqual(TEXT("Recompile preserves identity"), F.Definition()->GetId(), Id);
	TStrongObjectPtr<UBlueprint> Duplicate(DuplicateObject<UBlueprint>(F.Blueprint.Get(), GetTransientPackage(),
		MakeUniqueObjectName(GetTransientPackage(), F.Blueprint->GetClass(), TEXT("QuestDuplicate"))));
	TestFalse(TEXT("Normal duplicate is unclaimed"), Duplicate->GetPrimaryAssetId().IsValid());
	TestEqual(TEXT("Original keeps identity"), F.Definition()->GetId(), Id);
	Duplicate->ClearFlags(RF_Standalone);
	TStrongObjectPtr<UBlueprint> Child(FKismetEditorUtilities::CreateBlueprint(F.Blueprint->GeneratedClass, GetTransientPackage(),
		MakeUniqueObjectName(GetTransientPackage(), F.Blueprint->GetClass(), TEXT("QuestChild")), BPTYPE_Normal,
		F.Blueprint->GetClass(), F.Blueprint->GeneratedClass->GetClass(), TEXT("QuestIdentityTest")));
	TestFalse(TEXT("Child Blueprint does not inherit the parent's authored Id"), Child->GetPrimaryAssetId().IsValid());
	TestFalse(TEXT("Child CDO does not retain inherited identity"), URPGPrimaryAsset::ResolveDefinition(Child.Get())->GetId().IsValid());
	Child->ClearFlags(RF_Standalone);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRPGQuestBlueprintValidationTest, "IronicRPG.RPGId.Quest.BlueprintValidationAndSavedTags",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRPGQuestBlueprintValidationTest::RunTest(const FString&)
{
	using namespace QuestIdentityTests;
	FFixture F;
	TStrongObjectPtr<URPGPrimaryAssetDataValidator> Validator(NewObject<URPGPrimaryAssetDataValidator>());
	FDataValidationContext Draft(false, EDataValidationUsecase::Save, {});
	TestEqual(TEXT("Unclaimed Blueprint can be saved as a draft"), Validator->ValidateLoadedAsset(FAssetData(F.Blueprint.Get()),
		F.Blueprint.Get(), Draft), EDataValidationResult::Valid);
	const auto Suggested = FRPGIdClaimEditor::Suggest(F.Request({}));
	if (!TestTrue(*Suggested.Message.ToString(), Suggested.CanApply())) { return false; }
	TestTrue(TEXT("Suggestion has q and four digits"), Suggested.SuggestedId.ToString().StartsWith(TEXT("q")) &&
		Suggested.SuggestedId.ToString().Len() == 5);
	const auto Applied = FRPGIdClaimEditor::Execute(F.Request(Suggested.SuggestedId));
	if (!TestTrue(*Applied.Message.ToString(), Applied.CanApply())) { return false; }
	FDataValidationContext Manual(false, EDataValidationUsecase::Manual, {});
	TestEqual(TEXT("Claimed Quest passes common validation"), Validator->ValidateLoadedAsset(FAssetData(F.Blueprint.Get()),
		F.Blueprint.Get(), Manual), EDataValidationResult::Valid);
	const FAssetData Data(F.Blueprint.Get());
	FString Id, Type;
	TestTrue(TEXT("RPGId registry tag published"), Data.GetTagValue(TEXT("RPGId"), Id));
	TestEqual(TEXT("Registry tag matches definition"), Id, Suggested.SuggestedId.ToString());
	TestTrue(TEXT("Blueprint owner discriminator published"), Data.GetTagValue(TEXT("RPGBlueprintType"), Type));
	TestEqual(TEXT("Blueprint type"), Type, FString(TEXT("Quest")));
	auto* Nested = NewObject<UAbilityAsset>(F.Blueprint.Get());
	const auto* Set = FindFProperty<FSetProperty>(UAbilityAsset::StaticClass(), TEXT("AllowedCharacters"));
	FScriptSetHelper Values(Set, Set->ContainerPtrToValuePtr<void>(Nested));
	const int32 Slot = Values.AddDefaultValue_Invalid_NeedsRehash();
	*reinterpret_cast<FRPGId*>(Values.GetElementPtr(Slot)) = FRPGId(TEXT("c9999"));
	Values.Rehash();
	TestFalse(TEXT("Owned definition is not an engine template"), Nested->IsTemplate());
	const auto Evidence = RPGIdReferencePrivate::ExtractBlueprintEvidence(*F.Blueprint);
	TestTrue(TEXT("Owned graph definitions participate in Id reference audits"), Evidence.References.ContainsByPredicate([](const auto& Ref)
	{ return Ref.Id == FRPGId(TEXT("c9999")); }));
	return true;
}
#endif
