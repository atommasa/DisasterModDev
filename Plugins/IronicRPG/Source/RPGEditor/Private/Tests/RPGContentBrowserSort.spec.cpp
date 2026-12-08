// Copyright Ironic Studio. All Rights Reserved.
#if WITH_DEV_AUTOMATION_TESTS

#include "AssetViewSortManager.h"
#include "AssetViewTypes.h"
#include "AssetViewWidgets.h"
#include "ContentBrowserDataSubsystem.h"
#include "Editor.h"
#include "ContentBrowserModule.h"
#include "Framework/Application/SlateApplication.h"
#include "IContentBrowserSingleton.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/Parse.h"
#include "RPGContentBrowserSort.h"
#include "SAssetView.h"
#include "Widgets/Docking/SDockTab.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/SWindow.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

namespace RPGContentBrowserSortTests
{
	TSharedPtr<SWidget> FindWidget(const TSharedRef<SWidget>& Widget, FName Type)
	{
		if (Widget->GetType() == Type) { return Widget; }
		FChildren* Children = Widget->GetAllChildren();
		for (int32 Index = 0; Children && Index < Children->Num(); ++Index)
		{
			if (auto Found = FindWidget(Children->GetChildAt(Index), Type)) { return Found; }
		}
		return nullptr;
	}

	TSharedPtr<SAssetView> FindView(const TSharedRef<SWidget>& Widget)
	{
		return StaticCastSharedPtr<SAssetView>(FindWidget(Widget, TEXT("SAssetView")));
	}

	FName PrimaryColumn(const TSharedPtr<SAssetView>& View)
	{
		return View->GetSortManager().Pin()->GetSortColumnId(EColumnSortPriority::Primary);
	}

	EColumnSortMode::Type PrimaryMode(const TSharedPtr<SAssetView>& View)
	{
		return View->GetSortManager().Pin()->GetSortMode(EColumnSortPriority::Primary);
	}

	void SetPaths(const TSharedPtr<SAssetView>& View, const TArray<FName>& Paths)
	{
		TArray<FName> VirtualPaths;
		for (const FName Path : Paths)
		{
			VirtualPaths.Add(GEditor->GetEditorSubsystem<UContentBrowserDataSubsystem>()->ConvertInternalPathToVirtual(Path));
		}
		View->SetContentSources(FAssetViewContentSources(VirtualPaths));
	}

	TArray<FString> GetIds(const TSharedPtr<SAssetView>& View)
	{
		auto Table = FindWidget(View.ToSharedRef(), TEXT("SAssetColumnView"));
		if (!Table) { Table = FindWidget(View.ToSharedRef(), TEXT("SAssetListView")); }
		if (!Table) { Table = FindWidget(View.ToSharedRef(), TEXT("SAssetTileView")); }
		TArray<FString> Ids;
		if (Table)
		{
			for (const auto& Row : StaticCastSharedPtr<SListView<TSharedPtr<FAssetViewItem>>>(Table)->GetItems())
			{
				if (!Row->GetItem().IsFile()) { continue; }
				const auto Id = Row->GetItem().GetItemAttribute(TEXT("RPGId"));
				if (Id.IsValid()) { Ids.Add(Id.GetValue<FString>()); }
			}
		}
		return Ids;
	}

	bool IsViewType(const SAssetView& View, EAssetViewType::Type Type)
	{
		PRAGMA_DISABLE_DEPRECATION_WARNINGS
		return View.IsCurrentViewType(Type);
		PRAGMA_ENABLE_DEPRECATION_WARNINGS
	}

	TSharedPtr<SEditableTextBox> FindAssetSearch(const TSharedRef<SWidget>& Browser)
	{
		const auto Search = FindWidget(Browser, TEXT("SAssetSearchBox"));
		return Search ? StaticCastSharedPtr<SEditableTextBox>(FindWidget(Search.ToSharedRef(), TEXT("SFilterSearchBoxImpl"))) : nullptr;
	}

	bool HasText(const TSharedRef<SWidget>& Widget, const FString& Text)
	{
		if (Widget->GetType() == TEXT("STextBlock") && StaticCastSharedRef<STextBlock>(Widget)->GetText().ToString() == Text) { return true; }
		FChildren* Children = Widget->GetAllChildren();
		for (int32 Index = 0; Children && Index < Children->Num(); ++Index)
		{
			if (HasText(Children->GetChildAt(Index), Text)) { return true; }
		}
		return false;
	}

	TSharedPtr<SButton> FindMenuButton(const TSharedRef<SWidget>& Widget, const FString& Label)
	{
		if (Widget->GetType() == TEXT("SMenuEntryButton") && HasText(Widget, Label)) { return StaticCastSharedRef<SButton>(Widget); }
		FChildren* Children = Widget->GetAllChildren();
		for (int32 Index = 0; Children && Index < Children->Num(); ++Index)
		{
			if (auto Button = FindMenuButton(Children->GetChildAt(Index), Label)) { return Button; }
		}
		return nullptr;
	}

	void CheckOrder(FAutomationTestBase& Test, const TSharedPtr<SAssetView>& View, bool bAscending)
	{
		const auto Actual = GetIds(View);
		Test.AddInfo(FString::Printf(TEXT("Displayed RPGIds (%s): %s"),
			bAscending ? TEXT("ascending") : TEXT("descending"), *FString::Join(Actual, TEXT(","))));
		Test.TestTrue(TEXT("The real view contains multiple RPG assets"), Actual.Num() >= 2);
		auto Expected = Actual;
		Expected.Sort([bAscending](const FString& A, const FString& B) { return bAscending ? A < B : B < A; });
		Test.TestTrue(TEXT("Displayed assets are actually ordered by RPGId"), Actual == Expected);
	}

	class FAfterDelay : public IAutomationLatentCommand
	{
	public:
		FAfterDelay(TFunction<void()> InAction, TArray<TSharedPtr<SAssetView>> InViews = {}) : Action(MoveTemp(InAction)), Views(MoveTemp(InViews)) {}
		virtual bool Update() override
		{
			if (Start == 0.0) { Start = FPlatformTime::Seconds(); }
			for (const auto& View : Views)
			{
				View->Tick(FGeometry::MakeRoot(FVector2D(900, 600), FSlateLayoutTransform()), FPlatformTime::Seconds(), 0.016f);
			}
			if (FPlatformTime::Seconds() - Start < 1.0) { return false; }
			Action();
			return true;
		}
	private:
		TFunction<void()> Action;
		TArray<TSharedPtr<SAssetView>> Views;
		double Start = 0.0;
	};

	struct FRestartFixture
	{
	public:
		void UseNativeSettings()
		{
			IniFilename = GEditorPerProjectIni;
		}

		void Open()
		{
			Tab = SNew(SDockTab);
			FContentBrowserConfig Config;
			Config.bCanSetAsPrimaryBrowser = false;
			Config.InitialAssetViewType = EAssetViewType::Column;
			auto& Module = FModuleManager::LoadModuleChecked<FContentBrowserModule>(TEXT("ContentBrowser"));
			Browser = Module.Get().CreateContentBrowser(*Name, Tab, &Config);
			View = FindView(Browser.ToSharedRef());
			SetPaths(View, { TEXT("/Game/Characters") });
			Window = SNew(SWindow).ClientSize(FVector2D(900, 600))[Browser.ToSharedRef()];
			FSlateApplication::Get().AddWindow(Window.ToSharedRef(), false);
		}

		void Close()
		{
			if (Window)
			{
				Window->SetContent(SNullWidget::NullWidget);
				Window->RequestDestroyWindow();
			}
			View.Reset();
			Browser.Reset();
			Tab.Reset();
			Window.Reset();
		}

		~FRestartFixture()
		{
			Close();
			if (!bKeepSettings)
			{
				TArray<FString> Entries;
				GConfig->GetSection(TEXT("ContentBrowser"), Entries, IniFilename);
				for (const FString& Entry : Entries)
				{
					FString Key, Value;
					if (Entry.Split(TEXT("="), &Key, &Value) && Key.StartsWith(Name + TEXT(".")))
					{
						GConfig->RemoveKey(TEXT("ContentBrowser"), *Key, IniFilename);
					}
				}
			}
			GConfig->Flush(false, IniFilename);
		}

	public:
		FString Name = TEXT("RPGSortRestartAutomation");
		FString IniFilename;
		bool bKeepSettings = false;
		TSharedPtr<SDockTab> Tab;
		TSharedPtr<SWidget> Browser;
		TSharedPtr<SAssetView> View;
		TSharedPtr<SWindow> Window;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRPGContentBrowserScopedSortTest, "IronicRPG.RPGId.ContentBrowser.FolderDefault",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRPGContentBrowserScopedSortTest::RunTest(const FString& Parameters)
{
	const bool bBaseline = FParse::Param(FCommandLine::Get(), TEXT("RPGSortBaseline"));
	if (bBaseline) { FRPGContentBrowserSort::Unregister(); }
	if (!TestTrue(TEXT("Slate is available for the real Content Browser"), FSlateApplication::IsInitialized())) { return false; }
	auto& BrowserModule = FModuleManager::LoadModuleChecked<FContentBrowserModule>(TEXT("ContentBrowser"));
	const auto Tab = SNew(SDockTab);
	FContentBrowserConfig Config;
	Config.bCanSetAsPrimaryBrowser = false;
	const auto Browser = BrowserModule.Get().CreateContentBrowser(TEXT("RPGSortAutomation"), Tab, &Config);
	Tab->SetContent(Browser);
	const auto OtherTab = SNew(SDockTab);
	const auto OtherBrowser = BrowserModule.Get().CreateContentBrowser(TEXT("RPGSortAutomationOther"), OtherTab, &Config);
	OtherTab->SetContent(OtherBrowser);
	FAssetPickerConfig PickerConfig;
	PickerConfig.Filter.PackagePaths.Add(TEXT("/Game/DataAssets/Character"));
	const auto Picker = BrowserModule.Get().CreateAssetPicker(PickerConfig);
	const auto Window = SNew(SWindow).Title(FText::FromString(TEXT("RPGId sort automation"))).ClientSize(FVector2D(900, 600))
	[
		SNew(SVerticalBox)
		+ SVerticalBox::Slot()[Browser]
		+ SVerticalBox::Slot()[Picker]
	];
	FSlateApplication::Get().AddWindow(Window, false);
	const auto OtherWindow = SNew(SWindow).ClientSize(FVector2D(600, 400))[OtherBrowser];
	FSlateApplication::Get().AddWindowAsNativeChild(OtherWindow, Window, false);
	const auto View = RPGContentBrowserSortTests::FindView(Browser);
	const auto OtherView = RPGContentBrowserSortTests::FindView(OtherBrowser);
	const auto PickerView = RPGContentBrowserSortTests::FindView(Picker);
	if (!TestTrue(TEXT("A standard Content Browser contains an asset view"), View.IsValid()))
	{
		Window->RequestDestroyWindow();
		return false;
	}
	using namespace RPGContentBrowserSortTests;
	View->SetCurrentViewType(EAssetViewType::Tile);
	View->SetSortParameters(EColumnSortPriority::Primary, FAssetViewSortManager::PathColumnId, EColumnSortMode::Descending);
	View->SetSortParameters(EColumnSortPriority::Secondary, FAssetViewSortManager::NameColumnId, EColumnSortMode::Ascending);
	OtherView->SetCurrentViewType(EAssetViewType::Tile);
	OtherView->SetSortParameters(EColumnSortPriority::Primary, FAssetViewSortManager::NameColumnId, EColumnSortMode::Descending);
	SetPaths(OtherView, { TEXT("/Game/Abilities") });
	SetPaths(View, { TEXT("/Game/DataAssets/Character") });
	const TArray<TSharedPtr<SAssetView>> TestViews = { View, OtherView, PickerView };
	auto Enqueue = [&TestViews](TFunction<void()> Action)
	{
		FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShared<FAfterDelay>(MoveTemp(Action), TestViews));
	};
	Enqueue([this, View, OtherView, PickerView]()
	{
		const auto Sort = View->GetSortManager().Pin();
		TestTrue(TEXT("Entering DataAssets keeps the chosen Tile view"), IsViewType(*View, EAssetViewType::Tile));
		TestEqual(TEXT("Entering DataAssets defaults the real browser to RPGId"), PrimaryColumn(View), FName(TEXT("RPGId")));
		TestEqual(TEXT("RPGId defaults to ascending"), Sort->GetSortMode(EColumnSortPriority::Primary), EColumnSortMode::Ascending);
		CheckOrder(*this, View, true);
		TestTrue(TEXT("DataAssets options offer RPGId sorting"), HasText(View->GetViewButtonContent(), TEXT("RPGId (Ascending)")));
		TestFalse(TEXT("Outside folders have no RPGId menu extension"), HasText(OtherView->GetViewButtonContent(), TEXT("RPGId (Ascending)")));
		TestFalse(TEXT("Asset pickers have no RPGId menu extension"), HasText(PickerView->GetViewButtonContent(), TEXT("RPGId (Ascending)")));
		TestEqual(TEXT("Other browser keeps its own sort"), PrimaryMode(OtherView), EColumnSortMode::Descending);
		TestTrue(TEXT("Other browser keeps Tile view"), FindWidget(OtherView.ToSharedRef(), TEXT("SAssetTileView")).IsValid());
		TestEqual(TEXT("A picker inside DataAssets is not changed"), PrimaryColumn(PickerView), FAssetViewSortManager::NameColumnId);
		const auto Options = View->GetViewButtonContent();
		const auto Descending = FindMenuButton(Options, TEXT("RPGId (Descending)"));
		if (TestTrue(TEXT("The real view options contain the RPGId descending button"), Descending.IsValid()))
		{
			Descending->SimulateClick();
		}
	});
	Enqueue([this, View]()
	{
		CheckOrder(*this, View, false);
		TestTrue(TEXT("Choosing RPGId from the menu retains Tile"), IsViewType(*View, EAssetViewType::Tile));
		TestEqual(TEXT("Manual sort direction is not overwritten in the same folder"), PrimaryMode(View), EColumnSortMode::Descending);
		View->SetCurrentViewType(EAssetViewType::List);
	});
	Enqueue([this, View]()
	{
		TestTrue(TEXT("Changing the view within DataAssets keeps List"), IsViewType(*View, EAssetViewType::List));
		CheckOrder(*this, View, false);
		View->SetCurrentViewType(EAssetViewType::Column);
	});
	Enqueue([this, View, Browser]()
	{
		TestTrue(TEXT("Changing the view within DataAssets keeps Columns"), IsViewType(*View, EAssetViewType::Column));
		CheckOrder(*this, View, false);
		const auto Input = FindAssetSearch(Browser);
		if (TestTrue(TEXT("The native asset search editor exists"), Input.IsValid()))
		{
			Input->SetText(FText::FromString(TEXT("NoRPGSortMatch685832")));
		}
	});
	Enqueue([this, View, Browser]()
	{
		TestTrue(TEXT("Native text search filters the scoped assets"), GetIds(View).IsEmpty());
		if (const auto Input = FindAssetSearch(Browser)) { Input->SetText(FText::GetEmpty()); }
	});
	Enqueue([this, View]()
	{
		CheckOrder(*this, View, false);
		View->SetCurrentViewType(EAssetViewType::List);
		SetPaths(View, { TEXT("/Game/DataAssets/Ability") });
	});
	Enqueue([this, View]()
	{
		TestTrue(TEXT("Changing DataAssets folders keeps the current view"), IsViewType(*View, EAssetViewType::List));
		CheckOrder(*this, View, true);
		SetPaths(View, { TEXT("/Game/DataAssets") });
	});
	Enqueue([this, View]()
	{
		TestEqual(TEXT("The DataAssets root also defaults to RPGId"), PrimaryColumn(View), FName(TEXT("RPGId")));
		SetPaths(View, { TEXT("/Game/DataAssets/SortAutomationEmpty") });
	});
	Enqueue([this, View]()
	{
		TestEqual(TEXT("An empty descendant can use the same default"), PrimaryColumn(View), FName(TEXT("RPGId")));
		SetPaths(View, { TEXT("/Game/DataAssets/Character"), TEXT("/Game/DataAssets/Ability") });
	});
	Enqueue([this, View]()
	{
		TestEqual(TEXT("Multiple paths entirely inside DataAssets use RPGId"), PrimaryColumn(View), FName(TEXT("RPGId")));
		CheckOrder(*this, View, true);
		SetPaths(View, { TEXT("/Game/DataAssets/Character"), TEXT("/Game/Abilities") });
	});
	Enqueue([this, View]()
	{
		const auto Sort = View->GetSortManager().Pin();
		TestEqual(TEXT("Mixed paths restore the original sort"), Sort->GetSortColumnId(EColumnSortPriority::Primary), FAssetViewSortManager::PathColumnId);
		TestEqual(TEXT("Original descending mode is restored"), Sort->GetSortMode(EColumnSortPriority::Primary), EColumnSortMode::Descending);
		TestEqual(TEXT("Original secondary sort is restored"), Sort->GetSortColumnId(EColumnSortPriority::Secondary), FAssetViewSortManager::NameColumnId);
		TestTrue(TEXT("Leaving DataAssets retains the mode chosen within it"), IsViewType(*View, EAssetViewType::List));
		SetPaths(View, { TEXT("/Game/DataAssetsBackup") });
	});
	Enqueue([this, View, OtherView]()
	{
		TestEqual(TEXT("A folder sharing only the DataAssets prefix is excluded"), PrimaryColumn(View), FAssetViewSortManager::PathColumnId);
		SetPaths(View, { TEXT("/Game/DataAssets/Character") });
		SetPaths(OtherView, { TEXT("/Game/DataAssets/Ability") });
	});
	Enqueue([this, View, OtherView]()
	{
		CheckOrder(*this, View, true);
		CheckOrder(*this, OtherView, true);
		SetPaths(View, { TEXT("/Game/Characters") });
		SetPaths(OtherView, { TEXT("/Game/Abilities") });
	});
	Enqueue([this, bBaseline, Window, OtherWindow, Tab, OtherTab, Browser, OtherBrowser, View, OtherView]()
	{
		TestEqual(TEXT("The first browser restores its own original sort"), PrimaryColumn(View), FAssetViewSortManager::PathColumnId);
		TestEqual(TEXT("The second browser restores its own original sort"), PrimaryColumn(OtherView), FAssetViewSortManager::NameColumnId);
		TestEqual(TEXT("The second browser restores its own direction"), PrimaryMode(OtherView), EColumnSortMode::Descending);
		Window->RequestDestroyWindow();
		if (bBaseline) { FRPGContentBrowserSort::Register(); }
	});
	return true;
}

IMPLEMENT_COMPLEX_AUTOMATION_TEST(FRPGContentBrowserRestartTest, "IronicRPG.RPGId.ContentBrowser.OutsideViewSurvivesRestart",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
void FRPGContentBrowserRestartTest::GetTests(TArray<FString>& Names, TArray<FString>& Commands) const
{
	for (const auto& Pair : { TPair<FString, int32>(TEXT("Tile"), EAssetViewType::Tile),
		TPair<FString, int32>(TEXT("List"), EAssetViewType::List), TPair<FString, int32>(TEXT("Columns"), EAssetViewType::Column) })
	{
		Names.Add(Pair.Key);
		Commands.Add(FString::FromInt(Pair.Value));
	}
}

bool FRPGContentBrowserRestartTest::RunTest(const FString& Parameters)
{
	using namespace RPGContentBrowserSortTests;
	const auto RequestedMode = static_cast<EAssetViewType::Type>(FCString::Atoi(*Parameters));
	FString Phase;
	FParse::Value(FCommandLine::Get(), TEXT("RPGSortRestartPhase="), Phase);
	const auto Fixture = MakeShared<FRestartFixture>();
	Fixture->Name += Parameters;
	Fixture->UseNativeSettings();
	if (Phase != TEXT("Read"))
	{
		const auto PreviousMode = RequestedMode == EAssetViewType::Column ? EAssetViewType::List : EAssetViewType::Column;
		GConfig->SetInt(TEXT("ContentBrowser"), *(Fixture->Name + TEXT(".CurrentViewType")), PreviousMode, GEditorPerProjectIni);
	}
	Fixture->Open();
	if (Phase != TEXT("Read")) { Fixture->View->SetCurrentViewType(RequestedMode); }
	if (Phase != TEXT("Read"))
	{
		FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShared<FAfterDelay>([Fixture]()
		{
			SetPaths(Fixture->View, { TEXT("/Game/DataAssets/Character") });
		}, TArray<TSharedPtr<SAssetView>>{ Fixture->View }));
		FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShared<FAfterDelay>([this, Fixture, RequestedMode, Phase]()
		{
			TestEqual(TEXT("A DataAssets visit still applies RPGId ordering"), PrimaryColumn(Fixture->View), FName(TEXT("RPGId")));
			TestTrue(TEXT("The DataAssets visit preserves the chosen view"), IsViewType(*Fixture->View, RequestedMode));
			CheckOrder(*this, Fixture->View, true);
			auto& Module = FModuleManager::LoadModuleChecked<FContentBrowserModule>(TEXT("ContentBrowser"));
			Module.Get().SaveContentBrowserSettings(Fixture->Browser);
			if (Phase != TEXT("Write")) { SetPaths(Fixture->View, { TEXT("/Game/Characters") }); }
		}, TArray<TSharedPtr<SAssetView>>{ Fixture->View }));
	}
	FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShared<FAfterDelay>([this, Fixture, RequestedMode, Phase]()
	{
		PRAGMA_DISABLE_DEPRECATION_WARNINGS
		TestTrue(TEXT("The outside browser displays the user's chosen mode"), Fixture->View->IsCurrentViewType(RequestedMode));
		int32 SavedMode = -1;
		GConfig->GetInt(TEXT("ContentBrowser"), *(Fixture->Name + TEXT(".CurrentViewType")), SavedMode, GEditorPerProjectIni);
		TestEqual(TEXT("The native restart settings contain the user's current outside view"), SavedMode, int32(RequestedMode));
		AddInfo(FString::Printf(TEXT("Restart phase=%s, requested mode=%d, native saved mode=%d"), *Phase, int32(RequestedMode), SavedMode));
		Fixture->bKeepSettings = Phase == TEXT("Write");
		if (!Phase.IsEmpty()) { return; }
		Fixture->Close();
		Fixture->Open();
		TestTrue(TEXT("Reopening the real browser preserves the user's outside mode"), Fixture->View->IsCurrentViewType(RequestedMode));
		PRAGMA_ENABLE_DEPRECATION_WARNINGS
	}, TArray<TSharedPtr<SAssetView>>{ Fixture->View }));
	return true;
}
#endif
