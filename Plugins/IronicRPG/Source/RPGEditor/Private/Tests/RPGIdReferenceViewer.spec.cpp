// Copyright Ironic Studio. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "RPGIdReferenceViewer.h"
#include "RPGIdReferenceAudit.h"
#include "SRPGIdClaimEditor.h"
#include "Abilities/AbilityAsset.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Assets/RPGAssetLibrary.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphNode.h"
#include "EdGraphSchema_K2.h"
#include "Editor.h"
#include "Engine/Blueprint.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "Framework/Docking/TabManager.h"
#include "GraphEditor.h"
#include "HAL/FileManager.h"
#include "K2Node_CallFunction.h"
#include "K2Node_FunctionEntry.h"
#include "K2Node_MakeStruct.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/AutomationTest.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "UObject/SavePackage.h"
#include "UObject/UnrealType.h"
#include "Widgets/Docking/SDockTab.h"
#include "Widgets/Input/SButton.h"

namespace
{
	TSharedPtr<SWidget> FindWidget(const TSharedRef<SWidget>& Widget, FName Type, FName Tag = NAME_None)
	{
		if (Widget->GetType() == Type && (Tag.IsNone() || Widget->GetTag() == Tag))
		{
			return Widget;
		}
		FChildren* Children = Widget->GetAllChildren();
		for (int32 Index = 0; Index < Children->Num(); ++Index)
		{
			if (const TSharedPtr<SWidget> Found = FindWidget(Children->GetChildAt(Index), Type, Tag))
			{
				return Found;
			}
		}
		return nullptr;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRPGIdReferenceViewerTest, "IronicRPG.RPGId.ReferenceViewer.SearchableNamesAndNativeTab",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRPGIdReferenceViewerTest::RunTest(const FString&)
{
	const FString Suffix = FGuid::NewGuid().ToString(EGuidFormats::Digits);
	const FString Mount = TEXT("/RPGIdReferenceViewerTest") + Suffix + TEXT("/");
	const FString Directory = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Automation/RPGIdReferenceViewer") / Suffix) + TEXT("/");
	const FString PackagePath = Mount + TEXT("AbilityReference");
	const FString Filename = Directory / TEXT("AbilityReference.uasset");
	IFileManager::Get().MakeDirectory(*Directory, true);
	FPackageName::RegisterMountPoint(Mount, Directory);

	UPackage* Package = CreatePackage(*PackagePath);
	UAbilityAsset* Asset = NewObject<UAbilityAsset>(Package, TEXT("AbilityReference"), RF_Public | RF_Standalone);
	ON_SCOPE_EXIT
	{
		Asset->ClearFlags(RF_Public | RF_Standalone);
		ResetLoaders(Package);
		FPackageName::UnRegisterMountPoint(Mount, Directory);
		IFileManager::Get().Delete(*Filename);
		IFileManager::Get().DeleteDirectory(*Directory);
	};

	const FRPGId Reference{ FName(*(TEXT("rpgidref_") + Suffix)) };
	const FRPGId Claim{ FName(*(TEXT("rpgidclaim_") + Suffix)) };
	FRPGId& OwnerId = *FindFProperty<FStructProperty>(URPGPrimaryAsset::StaticClass(), TEXT("Id"))->ContainerPtrToValuePtr<FRPGId>(Asset);
	OwnerId = Claim;
	auto* AllowedCharactersProperty = FindFProperty<FSetProperty>(UAbilityAsset::StaticClass(), TEXT("AllowedCharacters"));
	auto& AllowedCharacters = *AllowedCharactersProperty->ContainerPtrToValuePtr<TSet<FRPGId>>(Asset);
	AllowedCharacters.Add(Reference);
	AllowedCharacters.Add(FRPGId());

	IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
	Registry.WaitForCompletion();
	const FAssetIdentifier ReferringPackage{ FName(*PackagePath) };
	const FAssetIdentifier SearchRoot(FRPGId::StaticStruct(), Reference.Id);
	auto IsIndexed = [&Registry, &ReferringPackage](const FAssetIdentifier& Id)
	{
		TArray<FAssetIdentifier> Referencers;
		Registry.GetReferencers(Id, Referencers, UE::AssetRegistry::EDependencyCategory::SearchableName);
		return Referencers.Contains(ReferringPackage);
	};
	TestFalse(TEXT("The unsaved value has no package dependency"), IsIndexed(SearchRoot));

	FSavePackageArgs SaveArgs;
	SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
	if (!TestTrue(TEXT("The reference package saves"), UPackage::SavePackage(Package, Asset, *Filename, SaveArgs))) { return false; }
	Registry.ScanFilesSynchronous({ Filename }, true);
	TestTrue(TEXT("The saved FRPGId set element is indexed"), IsIndexed(SearchRoot));
	TestFalse(TEXT("The claimed asset identity is not a reference"), IsIndexed(FAssetIdentifier(FRPGId::StaticStruct(), Claim.Id)));
	TestFalse(TEXT("None is not indexed"), IsIndexed(FAssetIdentifier(FRPGId::StaticStruct(), NAME_None)));
	TestFalse(TEXT("None cannot open Reference Viewer"), RPGIdReferenceViewer::CanOpen(NAME_None));

	// Query the indexed value through the real Claim widget.
	OwnerId = Reference;
	const auto ClaimWidget = SNew(SRPGIdClaimEditor).Owners({ TWeakObjectPtr<UObject>(Asset) });
	const auto Button = StaticCastSharedPtr<SButton>(FindWidget(ClaimWidget, TEXT("SButton"), TEXT("FindRPGIdReferences")));
	if (!TestTrue(TEXT("The Claim row has an enabled reference action"), Button && Button->IsEnabled())) { return false; }

	const TSharedPtr<SDockTab> PreviousTab = FGlobalTabmanager::Get()->GetActiveTab();
	TArray<FAssetIdentifier> OpenedRoots;
	const FDelegateHandle Observer = FEditorDelegates::OnOpenReferenceViewer.AddLambda(
		[&OpenedRoots](const TArray<FAssetIdentifier> Ids, const FReferenceViewerParams) { OpenedRoots = Ids; });
	Button->SimulateClick();
	FEditorDelegates::OnOpenReferenceViewer.Remove(Observer);
	TestTrue(TEXT("The action opens the indexed FRPGId value root"), OpenedRoots.Num() == 1 && OpenedRoots[0] == SearchRoot);

	const TSharedPtr<SDockTab> Tab = FGlobalTabmanager::Get()->GetActiveTab();
	if (TestTrue(TEXT("The engine's native Reference Viewer opened"), Tab && Tab->GetContent()->GetType() == TEXT("SReferenceViewer")))
	{
		const auto GraphEditor = StaticCastSharedPtr<SGraphEditor>(FindWidget(Tab->GetContent(), TEXT("SGraphEditor")));
		const UEdGraph* Graph = GraphEditor ? GraphEditor->GetCurrentGraph() : nullptr;
		TestTrue(TEXT("The native graph displays the package that stores the FRPGId"), Graph && Graph->Nodes.ContainsByPredicate(
			[](const UEdGraphNode* Node) { return Node && Node->GetNodeTitle(ENodeTitleType::FullTitle).ToString().Contains(TEXT("AbilityReference")); }));
		if (Tab != PreviousTab)
		{
			Tab->RequestCloseTab();
		}
	}

	AllowedCharacters.Reset();
	if (!TestTrue(TEXT("The package saves after removing the value"), UPackage::SavePackage(Package, Asset, *Filename, SaveArgs))) { return false; }
	Registry.ScanFilesSynchronous({ Filename }, true);
	TestFalse(TEXT("Resaving removes the old searchable name dependency"), IsIndexed(SearchRoot));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRPGIdBlueprintReferenceViewerTest, "IronicRPG.RPGId.ReferenceViewer.BlueprintGraphLiterals",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRPGIdBlueprintReferenceViewerTest::RunTest(const FString&)
{
	const FString Suffix = FGuid::NewGuid().ToString(EGuidFormats::Digits);
	const FString Mount = TEXT("/RPGIdGraphReferences") + Suffix + TEXT("/");
	const FString Directory = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Automation/RPGIdGraphReferences") / Suffix) + TEXT("/");
	const FString PackagePath = Mount + TEXT("BP_GraphReferences");
	const FString Filename = Directory / TEXT("BP_GraphReferences.uasset");
	IFileManager::Get().MakeDirectory(*Directory, true);
	FPackageName::RegisterMountPoint(Mount, Directory);

	UPackage* Package = CreatePackage(*PackagePath);
	UBlueprint* Blueprint = FKismetEditorUtilities::CreateBlueprint(UObject::StaticClass(), Package, TEXT("BP_GraphReferences"),
		BPTYPE_Normal, UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass());
	ON_SCOPE_EXIT
	{
		if (Blueprint) { Blueprint->ClearFlags(RF_Public | RF_Standalone); }
		ResetLoaders(Package);
		FPackageName::UnRegisterMountPoint(Mount, Directory);
		IFileManager::Get().Delete(*Filename);
		IFileManager::Get().DeleteDirectory(*Directory);
	};
	if (!TestNotNull(TEXT("The Blueprint fixture is created"), Blueprint)) { return false; }

	UEdGraph* Graph = FBlueprintEditorUtils::CreateNewGraph(Blueprint, TEXT("CheckIds"), UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
	FBlueprintEditorUtils::AddFunctionGraph<UFunction>(Blueprint, Graph, true, nullptr);
	TArray<UK2Node_FunctionEntry*> Entries;
	Graph->GetNodesOfClass(Entries);
	if (!TestEqual(TEXT("The function has an entry"), Entries.Num(), 1)) { return false; }

	const FString DefinitionId = TEXT("definition_") + Suffix;
	const FString CallId = TEXT("call_") + Suffix;
	const FString MakeId = TEXT("make_") + Suffix;
	const FString ConnectedId = TEXT("connected_") + Suffix;
	const FString UnrelatedName = TEXT("unrelated_") + Suffix;
	auto StructLiteral = [](const FString& Name) { return FString::Printf(TEXT("(Id=\"%s\")"), *Name); };

	FEdGraphPinType IdType;
	IdType.PinCategory = UEdGraphSchema_K2::PC_Struct;
	IdType.PinSubCategoryObject = FRPGId::StaticStruct();
	UK2Node_FunctionEntry* Entry = Entries[0];
	UEdGraphPin* EntryId = Entry->CreateUserDefinedPin(TEXT("InputId"), IdType, EGPD_Output);
	if (!TestNotNull(TEXT("The function input is created"), EntryId)) { return false; }
	const TSharedPtr<FUserPinInfo> EntryDefault = Entry->UserDefinedPins.Last();
	if (!TestTrue(TEXT("The function input default is accepted"),
		Entry->ModifyUserDefinedPinDefaultValue(EntryDefault, StructLiteral(DefinitionId)))) { return false; }

	const UFunction* Function = URPGAssetLibrary::StaticClass()->FindFunctionByName(GET_FUNCTION_NAME_CHECKED(URPGAssetLibrary, IsValidRPGId));
	auto CreateCall = [Graph, Function]()
	{
		FGraphNodeCreator<UK2Node_CallFunction> Creator(*Graph);
		UK2Node_CallFunction* Call = Creator.CreateNode();
		Call->SetFromFunction(Function);
		Creator.Finalize();
		return Call->FindPin(TEXT("Id"), EGPD_Input);
	};
	UEdGraphPin* CallInput = CreateCall();
	UEdGraphPin* ConnectedInput = CreateCall();
	if (!TestTrue(TEXT("Both calls have an RPG ID input"), CallInput && ConnectedInput)) { return false; }
	Graph->GetSchema()->TrySetDefaultValue(*CallInput, StructLiteral(CallId));
	EntryId = Entry->FindPin(TEXT("InputId"), EGPD_Output);
	if (!TestTrue(TEXT("The K2 schema connects the function parameter to the call"),
		EntryId && Graph->GetSchema()->TryCreateConnection(EntryId, ConnectedInput))) { return false; }
	ConnectedInput->DefaultValue = StructLiteral(ConnectedId);

	FGraphNodeCreator<UK2Node_MakeStruct> MakeCreator(*Graph);
	UK2Node_MakeStruct* Make = MakeCreator.CreateNode();
	Make->StructType = FRPGId::StaticStruct();
	MakeCreator.Finalize();
	UEdGraphPin* MakeInput = Make->FindPin(TEXT("Id"), EGPD_Input);
	if (!TestNotNull(TEXT("Make RPGId has a Name input"), MakeInput)) { return false; }
	MakeInput->DefaultValue = MakeId;
	UEdGraphNode* OtherNode = NewObject<UEdGraphNode>(Graph);
	Graph->AddNode(OtherNode);
	OtherNode->CreatePin(EGPD_Input, UEdGraphSchema_K2::PC_Name, TEXT("Id"))->DefaultValue = UnrelatedName;

	const auto Evidence = RPGIdReferencePrivate::ExtractBlueprintEvidence(*Blueprint);
	for (const FString* Value : { &DefinitionId, &CallId, &MakeId })
	{
		TestTrue(FString::Printf(TEXT("Audit includes %s"), **Value), Evidence.References.ContainsByPredicate(
			[Value](const auto& Reference) { return Reference.Id.Id == FName(**Value); }));
	}
	TestFalse(TEXT("Audit excludes the connected input's stale literal"), Evidence.References.ContainsByPredicate(
		[&ConnectedId](const auto& Reference) { return Reference.Id.Id == FName(*ConnectedId); }));

	IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
	Registry.WaitForCompletion();
	auto IsIndexed = [&Registry, &PackagePath](const FString& Value)
	{
		TArray<FAssetIdentifier> Referencers;
		Registry.GetReferencers(FAssetIdentifier(FRPGId::StaticStruct(), FName(*Value)), Referencers, UE::AssetRegistry::EDependencyCategory::SearchableName);
		return Referencers.Contains(FAssetIdentifier(FName(*PackagePath)));
	};
	FSavePackageArgs SaveArgs;
	SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
	if (!TestTrue(TEXT("The Blueprint package saves"), UPackage::SavePackage(Package, Blueprint, *Filename, SaveArgs))) { return false; }
	const auto SavedEvidence = RPGIdReferencePrivate::ExtractBlueprintGraphEvidence(*Blueprint);
	TestFalse(TEXT("The connected literal is also excluded after Blueprint pre-save"), SavedEvidence.References.ContainsByPredicate(
		[&ConnectedId](const auto& Reference) { return Reference.Id.Id == FName(*ConnectedId); }));
	Registry.ScanFilesSynchronous({ Filename }, true);
	TestTrue(TEXT("A function parameter's authored default is indexed even when its output is wired"), IsIndexed(DefinitionId));
	TestTrue(TEXT("A call's FRPGId literal is indexed"), IsIndexed(CallId));
	TestTrue(TEXT("Make RPGId's Name literal is indexed"), IsIndexed(MakeId));
	TestFalse(TEXT("A connected input's stale literal is ignored"), IsIndexed(ConnectedId));
	TestFalse(TEXT("An unrelated Name pin named Id is ignored"), IsIndexed(UnrelatedName));
	TestEqual(TEXT("One Blueprint search extension is present"), Blueprint->GetExtensions().Num(), 1);

	MakeInput->DefaultValue = TEXT("None");
	Graph->GetSchema()->TrySetDefaultValue(*CallInput, TEXT("(Id=None)"));
	Entry->ModifyUserDefinedPinDefaultValue(EntryDefault, TEXT("(Id=None)"));
	if (!TestTrue(TEXT("The Blueprint resaves after clearing graph literals"), UPackage::SavePackage(Package, Blueprint, *Filename, SaveArgs))) { return false; }
	Registry.ScanFilesSynchronous({ Filename }, true);
	TestFalse(TEXT("Resaving clears the old definition default"), IsIndexed(DefinitionId));
	TestFalse(TEXT("Resaving clears the old call default"), IsIndexed(CallId));
	TestFalse(TEXT("Resaving clears the old Make RPGId literal"), IsIndexed(MakeId));
	TestEqual(TEXT("Resaving does not add another extension"), Blueprint->GetExtensions().Num(), 1);
	return true;
}

#endif
