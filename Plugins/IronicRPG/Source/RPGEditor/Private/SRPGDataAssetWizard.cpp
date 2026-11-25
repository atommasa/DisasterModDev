// Copyright Ironic Studio. All Rights Reserved.
#include "SRPGDataAssetWizard.h"

#include "ContentBrowserDataMenuContexts.h"
#include "ContentBrowserItemPath.h"
#include "ContentBrowserModule.h"
#include "Framework/Application/SlateApplication.h"
#include "IContentBrowserSingleton.h"
#include "Misc/MessageDialog.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "Editor.h"
#include "Assets/RPGPrimaryAsset.h"
#include "ToolMenus.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SComboBox.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SWindow.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "SRPGDataAssetWizard"

void SRPGDataAssetWizard::Construct(const FArguments& Args)
{
	SourcePaths = Args._SourcePaths;
	OnCreated = Args._OnCreated;
	Context = FRPGDataAssetWizard::ResolveContext(SourcePaths);
	Error = Context.Error;
	for (const auto& Type : Context.AvailableTypes) { Types.Add(MakeShared<FRPGWizardAssetType>(Type)); }
	if (!Context.LockedType.IsNone() && Types.Num() == 1) { SelectedType = Types[0]; }
	ChildSlot
	[
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(10)
		[
			SNew(STextBlock).Text(Context.LockedType.IsNone()
				? LOCTEXT("Choose", "Choose an AssetType.")
				: FText::Format(LOCTEXT("Locked", "AssetType is fixed by this folder: {0}"), FText::FromName(Context.LockedType)))
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(10, 0, 10, 10)
		[
			SNew(SComboBox<TSharedPtr<FRPGWizardAssetType>>)
			.OptionsSource(&Types).InitiallySelectedItem(SelectedType)
			.IsEnabled(Context.Error.IsEmpty() && Context.LockedType.IsNone())
			.OnGenerateWidget_Lambda([](TSharedPtr<FRPGWizardAssetType> Type)
			{
				return SNew(STextBlock).Text(FText::FromName(Type->Type));
			})
			.OnSelectionChanged_Lambda([this](TSharedPtr<FRPGWizardAssetType> Type, ESelectInfo::Type)
			{
				SelectedType = Type;
				EnteredId.Empty();
				Error = FText();
			})
			[
				SNew(STextBlock).Text_Lambda([this]()
				{
					return SelectedType ? FText::FromName(SelectedType->Type) : LOCTEXT("Select", "Select AssetType");
				})
			]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(10, 0, 10, 10)
		[
			SNew(SEditableTextBox).HintText(LOCTEXT("Name", "Asset name (DA_ prefix is added automatically)"))
			.OnTextChanged_Lambda([this](const FText& Text) { AssetName = Text.ToString(); })
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(10, 0, 10, 10)
		[
			SNew(SEditableTextBox).HintText(LOCTEXT("DisplayName", "Display name (optional)"))
			.OnTextChanged_Lambda([this](const FText& Text) { DisplayName = Text; })
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(10, 0, 10, 10)
		[
			SNew(SEditableTextBox).HintText(LOCTEXT("Id", "RPGId (optional; may be claimed later in Details)"))
			.Text_Lambda([this]() { return FText::FromString(EnteredId); })
			.IsEnabled_Lambda([this]() { return SelectedType && SelectedType->bCanClaimOnCreate; })
			.OnTextChanged_Lambda([this](const FText& Text) { EnteredId = Text.ToString(); })
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(10, 0, 10, 10)
		[
			SNew(STextBlock).AutoWrapText(true).Text_Lambda([this]()
			{
				return SelectedType && !SelectedType->bCanClaimOnCreate
					? LOCTEXT("Zone", "For Zone assets, configure the Level binding and claim the RPGId in Details after creation.") : FText();
			})
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(10, 0, 10, 10)
		[
			SNew(STextBlock).AutoWrapText(true).Text(this, &SRPGDataAssetWizard::GetDestination)
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(10, 0, 10, 10)
		[
			SNew(STextBlock).AutoWrapText(true).ColorAndOpacity(FLinearColor(1.f, 0.3f, 0.2f)).Text_Lambda([this]() { return Error; })
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(10).HAlign(HAlign_Right)
		[
			SNew(SButton).Text(LOCTEXT("Create", "Create"))
			.IsEnabled_Lambda([this]() { return Context.Error.IsEmpty() && SelectedType && !AssetName.TrimStartAndEnd().IsEmpty(); })
			.OnClicked(this, &SRPGDataAssetWizard::CreateAsset)
		]
	];
}

FRPGWizardRequest SRPGDataAssetWizard::MakeRequest() const
{
	return { SourcePaths, SelectedType ? SelectedType->Type : NAME_None, AssetName, DisplayName, FRPGId(*EnteredId.TrimStartAndEnd()) };
}

FText SRPGDataAssetWizard::GetDestination() const
{
	return SelectedType
		? FText::FromString(TEXT("Destination: /Game/DataAssets/") + SelectedType->Type.ToString())
		: LOCTEXT("Destination", "Choose an AssetType to see the destination folder.");
}

FReply SRPGDataAssetWizard::CreateAsset()
{
	const auto Result = FRPGDataAssetWizard::Create(MakeRequest(), true);
	Error = Result.Error;
	if (Result.Asset)
	{
		if (!Error.IsEmpty()) { FMessageDialog::Open(EAppMsgType::Ok, Error); }
		OnCreated.ExecuteIfBound(Result.Asset);
	}
	return FReply::Handled();
}

namespace RPGDataAssetWizardMenus
{
	const FName Owner(TEXT("RPGDataAssetWizard"));
	FDelegateHandle StartupHandle;
	TArray<TWeakPtr<SWindow>> OwnedWindows;

	void Open(const TArray<FString>& Paths)
	{
		const auto Window = SNew(SWindow).Title(LOCTEXT("Title", "RPG Data Asset Wizard"))
			.ClientSize(FVector2D(540, 390)).SupportsMaximize(false).SupportsMinimize(false);
		const TWeakPtr<SWindow> WeakWindow = Window;
		Window->SetContent(SNew(SRPGDataAssetWizard).SourcePaths(Paths)
			.OnCreated(FOnRPGWizardCreated::CreateLambda([WeakWindow](URPGPrimaryAsset* Asset)
			{
				FModuleManager::LoadModuleChecked<FContentBrowserModule>(TEXT("ContentBrowser")).Get().SyncBrowserToAssets(TArray<UObject*>{ Asset });
				GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->OpenEditorForAsset(Asset);
				if (const auto Parent = WeakWindow.Pin()) { Parent->RequestDestroyWindow(); }
			})));
		OwnedWindows.RemoveAll([](const auto& Item) { return !Item.IsValid(); });
		OwnedWindows.Add(Window);
		FSlateApplication::Get().AddWindow(Window);
	}

	void Extend(UToolMenu* Menu)
	{
		TArray<FString> Paths;
		if (const auto* Context = Menu->FindContext<UContentBrowserDataMenuContext_AddNewMenu>())
		{
			for (const FName Path : Context->SelectedPaths) { Paths.Add(Path.ToString()); }
		}
		else if (const auto* FolderContext = Menu->FindContext<UContentBrowserDataMenuContext_FolderMenu>())
		{
			for (const auto& Item : FolderContext->SelectedItems) { Paths.Add(Item.GetVirtualPath().ToString()); }
		}
		else
		{
			auto& Browser = FModuleManager::LoadModuleChecked<FContentBrowserModule>(TEXT("ContentBrowser")).Get();
			Paths.Add(Browser.GetCurrentPath().GetInternalPathString());
		}
		const auto Context = FRPGDataAssetWizard::ResolveContext(Paths);
		Menu->FindOrAddSection(TEXT("RPGDataAssets")).AddMenuEntry(Owner, LOCTEXT("Entry", "RPG Data Asset Wizard"),
			Context.Error.IsEmpty() ? LOCTEXT("Tip", "Create an RPG Data Asset in its AssetType folder.") : Context.Error, FSlateIcon(),
			FUIAction(FExecuteAction::CreateLambda([Paths]() { Open(Paths); }),
				FCanExecuteAction::CreateLambda([Error = Context.Error]() { return Error.IsEmpty(); })));
	}
}

void FRPGDataAssetWizard::Register()
{
	using namespace RPGDataAssetWizardMenus;
	if (IsRunningCommandlet() || StartupHandle.IsValid()) { return; }
	StartupHandle = UToolMenus::RegisterStartupCallback(FSimpleMulticastDelegate::FDelegate::CreateLambda([]()
	{
		FToolMenuOwnerScoped Scope(Owner);
		for (const FName Menu : { FName(TEXT("ContentBrowser.AddNewContextMenu")), FName(TEXT("ContentBrowser.FolderContextMenu")) })
		{
			UToolMenus::Get()->ExtendMenu(Menu)->AddDynamicSection(Owner, FNewToolMenuDelegate::CreateStatic(&Extend));
		}
	}));
}

void FRPGDataAssetWizard::Open(const TArray<FString>& SourcePaths)
{
	RPGDataAssetWizardMenus::Open(SourcePaths);
}

void FRPGDataAssetWizard::Unregister()
{
	using namespace RPGDataAssetWizardMenus;
	if (!StartupHandle.IsValid()) { return; }
	UToolMenus::UnRegisterStartupCallback(StartupHandle);
	StartupHandle.Reset();
	UToolMenus::UnregisterOwner(Owner);
	for (const auto& WeakWindow : OwnedWindows) { if (const auto Window = WeakWindow.Pin()) { Window->RequestDestroyWindow(); } }
	OwnedWindows.Reset();
}

#undef LOCTEXT_NAMESPACE
