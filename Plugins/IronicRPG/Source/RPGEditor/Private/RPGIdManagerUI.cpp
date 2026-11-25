// Copyright Ironic Studio. All Rights Reserved.

#include "RPGIdManagerUI.h"

#include "RPGIdMigrationSaveUI.h"
#include "RPGIdReferenceIndexUI.h"
#include "RPGReleaseSealUI.h"
#include "RPGDataAssetWizard.h"
#include "Developer/Settings/Public/ISettingsModule.h"
#include "Framework/Docking/TabManager.h"
#include "ToolMenus.h"
#include "Widgets/Docking/SDockTab.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SExpandableArea.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "RPGIdManager"

namespace
{
	const FName ManagerName(TEXT("RPGIdManager"));
	FDelegateHandle StartupHandle;
	TWeakPtr<SDockTab> ManagerTab;

	TSharedRef<SDockTab> SpawnManager(const FSpawnTabArgs& Args)
	{
		const TSharedRef<SBox> ReleaseHost = SNew(SBox);
		const TSharedRef<bool> ReleaseCreated = MakeShared<bool>(false);
		const TSharedRef<SDockTab> Tab = SNew(SDockTab).TabRole(ETabRole::NomadTab)
		[
			SNew(SScrollBox)
			+ SScrollBox::Slot().Padding(12)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 10)
				[SNew(STextBlock).AutoWrapText(true).Text(LOCTEXT("Help",
					"Change RPG Ids in Asset Details. Save all affected packages after applying a rename. "
					"Development renames do not require a Release Seal."))]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 10)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth()
					[SNew(SButton).Text(LOCTEXT("Create", "Create RPG Asset")).OnClicked_Lambda([]()
					{
						FRPGDataAssetWizard::Open({ TEXT("/Game/DataAssets") });
						return FReply::Handled();
					})]
					+ SHorizontalBox::Slot().AutoWidth().Padding(8, 0)
					[SNew(SButton).Text(LOCTEXT("Categories", "Category Settings")).OnClicked_Lambda([]()
					{
						if (auto* Settings = FModuleManager::LoadModulePtr<ISettingsModule>(TEXT("Settings")))
						{
							Settings->ShowViewer(TEXT("Project"), TEXT("Ironic"), TEXT("RPGIdCategoryEditorSettings"));
						}
						return FReply::Handled();
					})]
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 8)
				[SNew(STextBlock).Text(LOCTEXT("Pending", "Pending changes"))]
				+ SVerticalBox::Slot().AutoHeight()[FRPGIdMigrationSaveUI::CreateContent()]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 12)
				[
					SNew(SExpandableArea).AreaTitle(LOCTEXT("Release", "Advanced: Release"))
					.InitiallyCollapsed(true).OnAreaExpansionChanged_Lambda([ReleaseHost, ReleaseCreated](bool bExpanded)
					{
						// Inspect history only on first expansion; re-focusing the tab preserves the draft.
						if (bExpanded && !*ReleaseCreated)
						{
							ReleaseHost->SetContent(FRPGReleaseSealUI::CreateContent());
							*ReleaseCreated = true;
						}
					}).BodyContent()[ReleaseHost]
				]
				+ SVerticalBox::Slot().AutoHeight()[FRPGIdReferenceIndexUI::CreateContent()]
			]
		];
		ManagerTab = Tab;
		return Tab;
	}
}

void FRPGIdManagerUI::Register()
{
	if (IsRunningCommandlet() || StartupHandle.IsValid()) { return; }
	FGlobalTabmanager::Get()->RegisterNomadTabSpawner(ManagerName, FOnSpawnTab::CreateStatic(&SpawnManager))
		.SetDisplayName(LOCTEXT("Title", "RPGId Manager")).SetMenuType(ETabSpawnerMenuType::Hidden);
	StartupHandle = UToolMenus::RegisterStartupCallback(FSimpleMulticastDelegate::FDelegate::CreateLambda([]()
	{
		FToolMenuOwnerScoped Owner(ManagerName);
		UToolMenus::Get()->ExtendMenu(TEXT("LevelEditor.MainMenu.Tools"))->FindOrAddSection(TEXT("IronicRPG"))
			.AddMenuEntry(ManagerName, LOCTEXT("Title", "RPGId Manager"),
				LOCTEXT("Tip", "Manage pending RPG Id saves, Release Seal and reference index diagnostics."), FSlateIcon(),
				FUIAction(FExecuteAction::CreateLambda([]() { FRPGIdManagerUI::Open(); })));
	}));
}

TSharedPtr<SDockTab> FRPGIdManagerUI::Open()
{
	return FGlobalTabmanager::Get()->TryInvokeTab(ManagerName);
}

void FRPGIdManagerUI::Unregister()
{
	if (!StartupHandle.IsValid()) { return; }
	UToolMenus::UnRegisterStartupCallback(StartupHandle);
	StartupHandle.Reset();
	UToolMenus::UnregisterOwner(ManagerName);
	if (const auto Tab = ManagerTab.Pin()) { Tab->RequestCloseTab(); }
	ManagerTab.Reset();
	FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(ManagerName);
}

#undef LOCTEXT_NAMESPACE
