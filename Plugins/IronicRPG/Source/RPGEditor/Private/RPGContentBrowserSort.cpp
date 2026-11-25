// Copyright Ironic Studio. All Rights Reserved.
#include "RPGContentBrowserSort.h"

#include "AssetViewSortManager.h"
#include "Containers/Ticker.h"
#include "ContentBrowserDataSubsystem.h"
#include "ContentBrowserMenuContexts.h"
#include "ContentBrowserModule.h"
#include "Framework/Application/SlateApplication.h"
#include "IContentBrowserSingleton.h"
#include "IContentBrowserDataModule.h"
#include "Misc/CoreDelegates.h"
#include "SAssetView.h"
#include "ToolMenus.h"
#include "Widgets/SWindow.h"

#define LOCTEXT_NAMESPACE "RPGContentBrowserSort"

namespace RPGContentBrowserSortPrivate
{
	const FName RPGIdColumn(TEXT("RPGId"));
	const FName MenuOwner(TEXT("RPGContentBrowserSort"));

	struct FSortSnapshot
	{
	public:
		void Capture(const FAssetViewSortManager& Sort)
		{
			for (int32 Index = 0; Index < EColumnSortPriority::Max; ++Index)
			{
				const auto Priority = static_cast<EColumnSortPriority::Type>(Index);
				Columns[Index] = Sort.GetSortColumnId(Priority);
				Modes[Index] = Sort.GetSortMode(Priority);
			}
		}

		void Restore(SAssetView& View) const
		{
			const auto Sort = View.GetSortManager().Pin();
			Sort->ResetSort();
			for (int32 Index = 0; Index < EColumnSortPriority::Max; ++Index)
			{
				const auto Priority = static_cast<EColumnSortPriority::Type>(Index);
				Sort->SetSortColumnId(Priority, Columns[Index]);
				Sort->SetSortMode(Priority, Modes[Index]);
			}
			View.SetSortParameters(EColumnSortPriority::Primary, Columns[0], Modes[0]);
		}

	public:
		FName Columns[EColumnSortPriority::Max];
		EColumnSortMode::Type Modes[EColumnSortPriority::Max] = {};
	};

	struct FViewState
	{
		TWeakPtr<SWidget> Browser;
		TWeakPtr<SAssetView> View;
		TArray<FName> Paths;
		FSortSnapshot OutsideSort;
		EAssetViewType::Type OutsideView = EAssetViewType::Tile;
		bool bInDataAssets = false;
		bool bApplyPending = false;
		EColumnSortMode::Type PendingMode = EColumnSortMode::Ascending;
		TOptional<EAssetViewType::Type> SavedOutsideView;
	};

	TArray<FViewState> Views;
	FTSTicker::FDelegateHandle TickHandle;
	FDelegateHandle MenuStartupHandle;
	FDelegateHandle PreExitHandle;

	bool IsDataAssets(const SAssetView& View)
	{
		const auto& Sources = View.GetContentSources();
		if (!Sources.HasVirtualPaths() || Sources.HasCollections() || Sources.OnEnumerateCustomSourceItemDatas.IsBound()) { return false; }
		const auto* Data = IContentBrowserDataModule::Get().GetSubsystem();
		if (!Data) { return false; }
		for (const FName Path : Sources.GetVirtualPaths())
		{
			FString InternalPath;
			if (Data->TryConvertVirtualPath(Path.ToString(), InternalPath) != EContentBrowserPathType::Internal) { return false; }
			if (!InternalPath.Equals(TEXT("/Game/DataAssets"), ESearchCase::IgnoreCase)
				&& !InternalPath.StartsWith(TEXT("/Game/DataAssets/"), ESearchCase::IgnoreCase)) { return false; }
		}
		return true;
	}

	EAssetViewType::Type GetViewType(const SAssetView& View)
	{
		// UE 5.8 exposes no other mode getter; its new List and Column modes share the same Slate widget type.
		PRAGMA_DISABLE_DEPRECATION_WARNINGS
		for (int32 Index = 0; Index < EAssetViewType::MAX; ++Index)
		{
			const auto Type = static_cast<EAssetViewType::Type>(Index);
			if (View.IsCurrentViewType(Type)) { return Type; }
		}
		PRAGMA_ENABLE_DEPRECATION_WARNINGS
		return EAssetViewType::Tile;
	}

	void SetRPGIdSort(SAssetView& View, EColumnSortMode::Type Mode)
	{
		View.GetSortManager().Pin()->ResetSort();
		View.SetSortParameters(EColumnSortPriority::Primary, RPGIdColumn, Mode);
	}

	void SaveOutsideView(FViewState& State, const SAssetView& View)
	{
		const auto Browser = State.Browser.Pin();
		const auto* Module = FModuleManager::GetModulePtr<FContentBrowserModule>(TEXT("ContentBrowser"));
		if (!Browser || !Module) { return; }
		// SetCurrentViewType writes AssetView config, but browser startup still reads the legacy per-project ini.
		Module->Get().SaveContentBrowserSettings(Browser);
		State.SavedOutsideView = GetViewType(View);
	}

	void Discover(const TSharedRef<SWidget>& Widget, TSharedPtr<SWidget> Browser = nullptr)
	{
		const FName Type = Widget->GetType();
		if (Type == TEXT("SContentBrowser")) { Browser = Widget; }
		if (Type == TEXT("SAssetView"))
		{
			if (Browser)
			{
				const auto View = StaticCastSharedRef<SAssetView>(Widget);
				if (!Views.ContainsByPredicate([&View](const FViewState& State) { return State.View.Pin() == View; }))
				{
					FViewState& State = Views.AddDefaulted_GetRef();
					State.Browser = Browser;
					State.View = View;
				}
			}
			return;
		}
		if (Type == TEXT("SAssetPicker") || Type == TEXT("SDetailsView") || Type == TEXT("SSceneOutliner") || Type == TEXT("SGraphPanel")) { return; }
		FChildren* Children = Widget->GetAllChildren();
		for (int32 Index = 0; Children && Index < Children->Num(); ++Index)
		{
			Discover(Children->GetChildAt(Index), Browser);
		}
	}

	void RestoreAll()
	{
		for (FViewState& State : Views)
		{
			if (const auto View = State.View.Pin())
			{
				if (State.bInDataAssets)
				{
					View->SetCurrentViewType(State.OutsideView);
					State.OutsideSort.Restore(*View);
					State.bInDataAssets = false;
				}
				SaveOutsideView(State, *View);
			}
		}
	}

	void DiscoverWindow(const TSharedRef<SWindow>& Window)
	{
		Discover(Window->GetContent());
		for (const auto& Child : Window->GetChildWindows()) { DiscoverWindow(Child); }
	}

	bool Tick(float DeltaTime)
	{
		if (!FSlateApplication::IsInitialized()) { return true; }
		for (const auto& Window : FSlateApplication::Get().GetTopLevelWindows()) { DiscoverWindow(Window); }
		Views.RemoveAll([](const FViewState& State) { return !State.View.IsValid(); });
		for (FViewState& State : Views)
		{
			const auto View = State.View.Pin();
			const bool bInDataAssets = IsDataAssets(*View);
			const auto& Paths = View->GetContentSources().GetVirtualPaths();
			if (bInDataAssets && (!State.bInDataAssets || State.Paths != Paths))
			{
				if (!State.bInDataAssets)
				{
					State.OutsideSort.Capture(*View->GetSortManager().Pin());
					State.OutsideView = GetViewType(*View);
					SaveOutsideView(State, *View);
				}
				State.bApplyPending = true;
				State.PendingMode = EColumnSortMode::Ascending;
				// UE discovers registry tag types only in Column view. Tile/List silently skip unknown tag sorts.
				View->SetCurrentViewType(EAssetViewType::Column);
			}
			else if (!bInDataAssets && State.bInDataAssets)
			{
				View->SetCurrentViewType(State.OutsideView);
				State.OutsideSort.Restore(*View);
				State.bApplyPending = false;
				SaveOutsideView(State, *View);
				SaveOutsideView(State, *View);
			}
			else if (State.bApplyPending && !View->HasItemsPendingFilter())
			{
				// Apply after the majority class and its columns settle, otherwise UE may reset the sort to Name.
				SetRPGIdSort(*View, State.PendingMode);
				State.bApplyPending = false;
			}
			State.bInDataAssets = bInDataAssets;
			State.Paths = Paths;
			if (!bInDataAssets && State.SavedOutsideView != GetViewType(*View))
			{
				SaveOutsideView(State, *View);
			}
		}
		return true;
	}

	void ExtendOptions(UToolMenu* Menu)
	{
		const auto* Context = Menu->FindContext<UContentBrowserAssetViewContextMenuContext>();
		const auto View = Context ? Context->AssetView.Pin() : nullptr;
		if (!View || !Context->OwningContentBrowser.IsValid() || !IsDataAssets(*View)) { return; }
		FToolMenuSection& Section = Menu->AddSection(TEXT("RPGIdSorting"), LOCTEXT("Section", "RPGId Sorting"));
		for (const auto Mode : { EColumnSortMode::Ascending, EColumnSortMode::Descending })
		{
			const bool bAscending = Mode == EColumnSortMode::Ascending;
			const TWeakPtr<SAssetView> WeakView = View;
			Section.AddMenuEntry(bAscending ? TEXT("RPGIdAscending") : TEXT("RPGIdDescending"),
				bAscending ? LOCTEXT("Ascending", "RPGId (Ascending)") : LOCTEXT("Descending", "RPGId (Descending)"),
				LOCTEXT("Tooltip", "Sort by the asset's RPGId in Columns view. Applies only to DataAssets folders."), FSlateIcon(),
				FUIAction(FExecuteAction::CreateLambda([WeakView, Mode]()
				{
					if (const auto StrongView = WeakView.Pin(); StrongView && IsDataAssets(*StrongView))
					{
						StrongView->SetCurrentViewType(EAssetViewType::Column);
						if (FViewState* State = Views.FindByPredicate([&StrongView](const FViewState& Candidate) { return Candidate.View.Pin() == StrongView; }))
						{
							State->bApplyPending = true;
							State->PendingMode = Mode;
						}
					}
				})), EUserInterfaceActionType::Button);
		}
	}
}

void FRPGContentBrowserSort::Register()
{
	using namespace RPGContentBrowserSortPrivate;
	if (IsRunningCommandlet() || TickHandle.IsValid()) { return; }
	TickHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateStatic(&Tick), 0.25f);
	PreExitHandle = FCoreDelegates::OnEnginePreExit.AddStatic(&RestoreAll);
	MenuStartupHandle = UToolMenus::RegisterStartupCallback(FSimpleMulticastDelegate::FDelegate::CreateLambda([]()
	{
		FToolMenuOwnerScoped Owner(MenuOwner);
		UToolMenus::Get()->ExtendMenu(TEXT("ContentBrowser.AssetViewOptions"))->AddDynamicSection(MenuOwner,
			FNewToolMenuDelegate::CreateStatic(&ExtendOptions));
	}));
}

void FRPGContentBrowserSort::Unregister()
{
	using namespace RPGContentBrowserSortPrivate;
	if (!TickHandle.IsValid()) { return; }
	FTSTicker::GetCoreTicker().RemoveTicker(TickHandle);
	TickHandle.Reset();
	FCoreDelegates::OnEnginePreExit.Remove(PreExitHandle);
	if (FSlateApplication::IsInitialized()) { RestoreAll(); }
	Views.Reset();
	UToolMenus::UnRegisterStartupCallback(MenuStartupHandle);
	UToolMenus::UnregisterOwner(MenuOwner);
}

#undef LOCTEXT_NAMESPACE
