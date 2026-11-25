// Copyright Ironic Studio. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "RPGIdManagerUI.h"
#include "RPGIdMigrationSaveUI.h"
#include "RPGIdReferenceIndexUI.h"
#include "RPGIdBlueprintReferenceIndex.h"
#include "Editor.h"
#include "Editor/Transactor.h"
#include "Framework/Docking/TabManager.h"
#include "Misc/AutomationTest.h"
#include "ToolMenus.h"
#include "Widgets/Docking/SDockTab.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SExpandableArea.h"
#include "Widgets/Text/STextBlock.h"

namespace RPGIdManagerTests
{
	FString Label(const TSharedRef<SWidget>& Widget)
	{
		if (Widget->GetType() == TEXT("STextBlock")) { return StaticCastSharedRef<STextBlock>(Widget)->GetText().ToString(); }
		FChildren* Children = Widget->GetAllChildren();
		for (int32 Index = 0; Children && Index < Children->Num(); ++Index)
		{
			const FString Text = Label(Children->GetChildAt(Index));
			if (!Text.IsEmpty()) { return Text; }
		}
		return {};
	}

	template <typename WidgetType>
	TSharedPtr<WidgetType> Find(const TSharedRef<SWidget>& Widget, const FName Type, const FString& Text = {})
	{
		if (Widget->GetType() == Type && (Text.IsEmpty() || Label(Widget) == Text)) { return StaticCastSharedRef<WidgetType>(Widget); }
		FChildren* Children = Widget->GetAllChildren();
		for (int32 Index = 0; Children && Index < Children->Num(); ++Index)
		{
			if (auto Found = Find<WidgetType>(Children->GetChildAt(Index), Type, Text)) { return Found; }
		}
		return nullptr;
	}

	FToolMenuEntry* Entry(UToolMenu* Menu, FName Name)
	{
		if (!Menu) { return nullptr; }
		for (auto& Section : Menu->Sections) { if (auto* Found = Section.FindEntry(Name)) { return Found; } }
		return nullptr;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRPGIdManagerRoutingTest, "IronicRPG.RPGId.Manager.SingleEntryAndPersistentDraft",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRPGIdManagerRoutingTest::RunTest(const FString& Parameters)
{
	using namespace RPGIdManagerTests;
	UToolMenu* Menu = UToolMenus::Get()->GenerateMenu(TEXT("LevelEditor.MainMenu.Tools"), FToolMenuContext());
	TestNotNull(TEXT("Tools has the manager entry"), Entry(Menu, TEXT("RPGIdManager")));
	for (const FName Legacy : { FName(TEXT("RPGIdMigrationSaves")), FName(TEXT("RPGReleaseSeal")),
		FName(TEXT("RPGIdReferenceIndexStatus")), FName(TEXT("RPGIdReferenceIndexRebuild")),
		FName(TEXT("RPGIdReferenceIndexCancel")), FName(TEXT("RPGDataAssetWizard")) })
	{
		TestNull(*FString::Printf(TEXT("No duplicate Tools entry: %s"), *Legacy.ToString()), Entry(Menu, Legacy));
	}
	const auto Existing = FGlobalTabmanager::Get()->FindExistingLiveTab(FTabId(TEXT("RPGIdManager")));
	const int32 Transactions = GEditor->Trans->GetQueueLength();
	const auto Tab = FRPGIdManagerUI::Open();
	if (!TestTrue(TEXT("The real manager tab opens"), Tab.IsValid())) { return false; }
	TestTrue(TEXT("Opening again focuses the same tab"), Tab == FRPGIdManagerUI::Open());
	FRPGIdMigrationSaveUI::Open();
	TestTrue(TEXT("The Claim save shortcut routes to that same tab"),
		Tab == FGlobalTabmanager::Get()->FindExistingLiveTab(FTabId(TEXT("RPGIdManager"))));
	const auto Body = Tab->GetContent();
	TestTrue(TEXT("The save action is in the manager"), Find<SButton>(Body, TEXT("SButton"), TEXT("Save All Migration Packages")).IsValid());
	TestTrue(TEXT("The category shortcut remains available"), Find<SButton>(Body, TEXT("SButton"), TEXT("Category Settings")).IsValid());
	TestTrue(TEXT("Creation remains available without a second Tools entry"), Find<SButton>(Body, TEXT("SButton"), TEXT("Create RPG Asset")).IsValid());
	const auto Release = Find<SExpandableArea>(Body, TEXT("SExpandableArea"), TEXT("Advanced: Release"));
	if (TestTrue(TEXT("Release has an expandable advanced area"), Release.IsValid()))
	{
		Release->SetExpanded(true);
		const auto Draft = Find<SEditableTextBox>(Body, TEXT("SEditableTextBox"));
		if (TestTrue(TEXT("Expanding creates the real release form"), Draft.IsValid()))
		{
			const FText Original = Draft->GetText();
			Draft->SetText(FText::FromString(TEXT("manager_draft_only")));
			Release->SetExpanded(false);
			FRPGIdManagerUI::Open();
			Release->SetExpanded(true);
			TestEqual(TEXT("Collapse and refocus preserve the draft"), Draft->GetText().ToString(), FString(TEXT("manager_draft_only")));
			Draft->SetText(Original);
		}
	}
	TestEqual(TEXT("Opening and editing the UI does not create an asset transaction"), GEditor->Trans->GetQueueLength(), Transactions);
	if (!Existing) { Tab->RequestCloseTab(); }
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRPGIdManagerIndexActionsTest, "IronicRPG.RPGId.Manager.IndexActionsInvalidateEvidence",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRPGIdManagerIndexActionsTest::RunTest(const FString& Parameters)
{
	const auto Widget = FRPGIdReferenceIndexUI::CreateContent();
	const auto Rebuild = RPGIdManagerTests::Find<SButton>(Widget, TEXT("SButton"), TEXT("Rebuild Reference Index"));
	if (!TestTrue(TEXT("The integrated diagnostic offers rebuild"), Rebuild.IsValid())) { return false; }
	const int32 Transactions = GEditor->Trans->GetQueueLength();
	const uint64 Generation = FRPGIdBlueprintReferenceIndex::GetGeneration();
	Rebuild->SimulateClick();
	TestFalse(TEXT("Rebuild invalidates previously checked evidence"), FRPGIdBlueprintReferenceIndex::IsGenerationCurrent(Generation));
	TestEqual(TEXT("Index maintenance creates no asset transaction"), GEditor->Trans->GetQueueLength(), Transactions);
	TestTrue(TEXT("Cancellation remains available in the integrated diagnostic"),
		RPGIdManagerTests::Find<SButton>(Widget, TEXT("SButton"), TEXT("Cancel Index Build")).IsValid());
	// Leave the normal background rebuild queued for subsequent audits.
	return true;
}

#endif
