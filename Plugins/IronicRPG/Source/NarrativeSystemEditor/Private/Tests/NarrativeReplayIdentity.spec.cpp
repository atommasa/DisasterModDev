// Copyright Ironic Studio. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "NarrativeAsset.h"
#include "NarrativeGraphSchema.h"
#include "Blueprints/DialogueBlueprintGeneratedClass.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "UObject/StrongObjectPtr.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeReplayIdentityTest, "IronicRPG.Narrative.Editor.ReplayIdentityStability",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeReplayIdentityTest::RunTest(const FString&)
{
	const FName Name = MakeUniqueObjectName(GetTransientPackage(), UDialogueBlueprint::StaticClass(), TEXT("DialogueReplayIdentity"));
	TStrongObjectPtr<UDialogueBlueprint> Blueprint(CastChecked<UDialogueBlueprint>(FKismetEditorUtilities::CreateBlueprint(
		UDialogue::StaticClass(), GetTransientPackage(), Name, BPTYPE_Normal, UDialogueBlueprint::StaticClass(),
		UDialogueBlueprintGeneratedClass::StaticClass(), TEXT("DialogueReplayIdentity"))));
	UEdGraph* Graph = FBlueprintEditorUtils::CreateNewGraph(Blueprint.Get(), UDialogueBlueprint::DialogueGraphName,
		UEdGraph::StaticClass(), UNarrativeGraphSchema::StaticClass());
	FBlueprintEditorUtils::AddUbergraphPage(Blueprint.Get(), Graph);
	Graph->GetSchema()->CreateDefaultNodesForGraph(*Graph);
	FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Blueprint.Get());
	FKismetEditorUtilities::CompileBlueprint(Blueprint.Get());
	TestEqual(TEXT("Definition compiles"), Blueprint->Status, BS_UpToDate);
	UDialogue* Definition = Blueprint->GeneratedClass->GetDefaultObject<UDialogue>();
	const FGuid Id = Definition->DialogueId;
	TestTrue(TEXT("Compiled definition receives a stable identity"), Id.IsValid());
	TestFalse(TEXT("Compiled definition disallows replay by default"), Definition->bAllowReplay);
	TestEqual(TEXT("Runtime identity comes from serialized source Blueprint identity"), Id, Blueprint->GetBlueprintGuid());
	FKismetEditorUtilities::CompileBlueprint(Blueprint.Get());
	TestEqual(TEXT("Recompile preserves identity"), Blueprint->GeneratedClass->GetDefaultObject<UDialogue>()->DialogueId, Id);
	const FName Renamed = MakeUniqueObjectName(GetTransientPackage(), UDialogueBlueprint::StaticClass(), TEXT("RenamedDialogueReplayIdentity"));
	Blueprint->Rename(*Renamed.ToString(), GetTransientPackage(), REN_DontCreateRedirectors | REN_NonTransactional);
	FKismetEditorUtilities::CompileBlueprint(Blueprint.Get());
	TestEqual(TEXT("Rename and recompile preserve identity"), Blueprint->GeneratedClass->GetDefaultObject<UDialogue>()->DialogueId, Id);
	const FName CopyName = MakeUniqueObjectName(GetTransientPackage(), UDialogueBlueprint::StaticClass(), TEXT("CopiedDialogueReplayIdentity"));
	TStrongObjectPtr<UDialogueBlueprint> Copy(DuplicateObject<UDialogueBlueprint>(Blueprint.Get(), GetTransientPackage(), CopyName));
	TestNotEqual(TEXT("Duplicate is independent before explicit recompile"), Copy->GeneratedClass->GetDefaultObject<UDialogue>()->DialogueId, Id);
	FKismetEditorUtilities::CompileBlueprint(Copy.Get());
	TestEqual(TEXT("Duplicated definition compiles"), Copy->Status, BS_UpToDate);
	const FGuid CopyId = Copy->GeneratedClass->GetDefaultObject<UDialogue>()->DialogueId;
	TestTrue(TEXT("Duplicate has a valid identity"), CopyId.IsValid());
	TestNotEqual(TEXT("Duplicate is separate content with its own history"), CopyId, Id);
	TestEqual(TEXT("Duplicate's runtime identity matches its source"), CopyId, Copy->GetBlueprintGuid());
	TestEqual(TEXT("Duplicating does not alter original content identity"), Blueprint->GeneratedClass->GetDefaultObject<UDialogue>()->DialogueId, Id);
	return true;
}

#endif
