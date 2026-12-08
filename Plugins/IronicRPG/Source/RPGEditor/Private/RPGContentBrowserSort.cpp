// Copyright Ironic Studio. All Rights Reserved.
#include "RPGContentBrowserSort.h"

#include "Algo/Sort.h"
#include "AssetViewSortManager.h"
#include "AssetViewTypes.h"
#include "Containers/Ticker.h"
#include "ContentBrowserDataSubsystem.h"
#include "ContentBrowserMenuContexts.h"
#include "ContentBrowserModule.h"
#include "Experimental/ContentBrowserSearchOverride.h"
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

	bool IsDataAssets(const SAssetView& View);

	PRAGMA_DISABLE_EXPERIMENTAL_WARNINGS
	class FRPGIdSortOverride final : public UE::Editor::ContentBrowser::Extension::ICBSearchOverrideInstance
	{
	public:
		explicit FRPGIdSortOverride(const TSharedRef<SAssetView>& InView) : View(InView) { ToggleOverride(); }

		virtual TSharedRef<SWidget> GetOverrideModeToggleWidget() override { return SNullWidget::NullWidget; }
		virtual void OnSearchTextChanged(const FText& NewText) override {}
		virtual void OnSearchTextCommitted(const FText& NewText, ETextCommit::Type CommitType) override {}

		virtual void OnItemsAvailable(TArrayView<const TSharedPtr<FAssetViewItem>> Items) override
		{
			// The native frontend filters have already run. Publish every result unchanged.
			TArray<TSharedPtr<FAssetViewItem>> Results(Items.GetData(), Items.Num());
			PublishResults(Results);
		}

		virtual bool IsSortOverridden() const override
		{
			const auto AssetView = View.Pin();
			return AssetView && IsDataAssets(*AssetView) && GetMode(*AssetView).IsSet();
		}

		virtual void SortItemList(TArrayView<TSharedPtr<FAssetViewItem>> Items) override
		{
			const auto AssetView = View.Pin();
			if (!AssetView || Items.Num() < 2) { return; }
			const bool bDescending = GetMode(*AssetView) == EColumnSortMode::Descending;

			struct FSortEntry
			{
				TSharedPtr<FAssetViewItem> Item;
				FString Id;
				FString Name;
				FName Path;
				bool bFolder;
			};
			TArray<FSortEntry> Entries;
			Entries.Reserve(Items.Num());
			for (const auto& Row : Items)
			{
				const FContentBrowserItem& Item = Row->GetItem();
				const auto Tag = Item.GetItemAttribute(RPGIdColumn);
				FString Id = Tag.IsValid() ? Tag.GetValue<FString>() : FString();
				if (Id.Equals(TEXT("None"), ESearchCase::IgnoreCase)) { Id.Reset(); }
				Entries.Add({ Row, MoveTemp(Id), Item.GetDisplayName().ToString(), Item.GetVirtualPath(), Item.IsFolder() });
			}
			Algo::Sort(Entries, [bDescending](const FSortEntry& A, const FSortEntry& B)
			{
				if (A.bFolder != B.bFolder) { return A.bFolder; }
				if (!A.bFolder)
				{
					if (A.Id.IsEmpty() != B.Id.IsEmpty()) { return !A.Id.IsEmpty(); }
					const int32 ById = A.Id.Compare(B.Id, ESearchCase::IgnoreCase);
					if (ById != 0) { return bDescending ? ById > 0 : ById < 0; }
				}
				const int32 ByName = A.Name.Compare(B.Name, ESearchCase::IgnoreCase);
				if (ByName != 0) { return ByName < 0; }
				return A.Path.LexicalLess(B.Path);
			});
			for (int32 Index = 0; Index < Entries.Num(); ++Index) { Items[Index] = MoveTemp(Entries[Index].Item); }
		}

		TOptional<EColumnSortMode::Type> TakeModeBeforeRefresh()
		{
			const auto Previous = ModeBeforeRefresh;
			ModeBeforeRefresh.Reset();
			return Previous;
		}

	protected:
		virtual void OnFilteringResetImplementation() override
		{
			const auto AssetView = View.Pin();
			if (AssetView && IsDataAssets(*AssetView))
			{
				if (const auto Mode = GetMode(*AssetView); Mode.IsSet()) { ModeBeforeRefresh = Mode; }
			}
		}

		virtual void OnAllKnownItemsAvailableImplementation() override {}

	private:
		static TOptional<EColumnSortMode::Type> GetMode(SAssetView& AssetView)
		{
			const auto Sort = AssetView.GetSortManager().Pin();
			if (Sort && Sort->GetSortColumnId(EColumnSortPriority::Primary) == RPGIdColumn)
			{
				return Sort->GetSortMode(EColumnSortPriority::Primary);
			}
			return {};
		}

	private:
		TWeakPtr<SAssetView> View;
		TOptional<EColumnSortMode::Type> ModeBeforeRefresh;
	};
	PRAGMA_ENABLE_EXPERIMENTAL_WARNINGS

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
		TSharedPtr<FRPGIdSortOverride> SortOverride;
		TOptional<EColumnSortMode::Type> PendingMode;
		TOptional<EAssetViewType::Type> SavedView;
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

	void SaveView(FViewState& State, const SAssetView& View)
	{
		const auto Browser = State.Browser.Pin();
		const auto* Module = FModuleManager::GetModulePtr<FContentBrowserModule>(TEXT("ContentBrowser"));
		if (!Browser || !Module) { return; }
		// SetCurrentViewType writes AssetView config, but browser startup still reads the legacy per-project ini.
		Module->Get().SaveContentBrowserSettings(Browser);
		State.SavedView = GetViewType(View);
	}

	bool CanAttachSortOverride()
	{
		const auto* Module = FModuleManager::GetModulePtr<FContentBrowserModule>(TEXT("ContentBrowser"));
		PRAGMA_DISABLE_EXPERIMENTAL_WARNINGS
		return Module && !Module->GetActiveAssetSearchOverride();
		PRAGMA_ENABLE_EXPERIMENTAL_WARNINGS
	}

	void QueueRPGIdSort(FViewState& State, const TSharedRef<SAssetView>& View, EColumnSortMode::Type Mode)
	{
		if (!State.SortOverride)
		{
			State.OutsideSort.Capture(*View->GetSortManager().Pin());
			State.SortOverride = MakeShared<FRPGIdSortOverride>(View);
			PRAGMA_DISABLE_EXPERIMENTAL_WARNINGS
			View->SetAssetSearchOverride(State.SortOverride);
			PRAGMA_ENABLE_EXPERIMENTAL_WARNINGS
		}
		State.Paths = View->GetContentSources().GetVirtualPaths();
		State.PendingMode = Mode;
	}

	void DetachSortOverride(FViewState& State, SAssetView& View)
	{
		if (!State.SortOverride) { return; }
		PRAGMA_DISABLE_EXPERIMENTAL_WARNINGS
		View.SetAssetSearchOverride(nullptr);
		PRAGMA_ENABLE_EXPERIMENTAL_WARNINGS
		State.SortOverride.Reset();
		State.PendingMode.Reset();
		State.Paths.Reset();
		State.OutsideSort.Restore(View);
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
				DetachSortOverride(State, *View);
				SaveView(State, *View);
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
			const auto& Paths = View->GetContentSources().GetVirtualPaths();
			if (IsDataAssets(*View) && CanAttachSortOverride())
			{
				if (!State.SortOverride || State.Paths != Paths)
				{
					QueueRPGIdSort(State, View.ToSharedRef(), EColumnSortMode::Ascending);
				}
				if (!View->HasItemsPendingFilter())
				{
					const auto BeforeRefresh = State.SortOverride->TakeModeBeforeRefresh();
					const auto Sort = View->GetSortManager().Pin();
					if (!State.PendingMode.IsSet() && BeforeRefresh.IsSet())
					{
						const auto Column = Sort->GetSortColumnId(EColumnSortPriority::Primary);
						const auto Mode = Sort->GetSortMode(EColumnSortPriority::Primary);
						if (Column == RPGIdColumn)
						{
							// Switching to Columns can sort an empty list first and defer sorting its results for eight seconds.
							State.PendingMode = Mode;
						}
						else if (Column == FAssetViewSortManager::NameColumnId && Mode == EColumnSortMode::Ascending)
						{
							// Columns can reset to Name if filtering temporarily hides the RPGId column.
							State.PendingMode = BeforeRefresh;
						}
					}
					if (State.PendingMode.IsSet())
					{
						SetRPGIdSort(*View, State.PendingMode.GetValue());
						State.PendingMode.Reset();
					}
				}
			}
			else { DetachSortOverride(State, *View); }
			if (State.SavedView != GetViewType(*View)) { SaveView(State, *View); }
		}
		return true;
	}

	void ExtendOptions(UToolMenu* Menu)
	{
		const auto* Context = Menu->FindContext<UContentBrowserAssetViewContextMenuContext>();
		const auto View = Context ? Context->AssetView.Pin() : nullptr;
		if (!View || !Context->OwningContentBrowser.IsValid() || !IsDataAssets(*View) || !CanAttachSortOverride()) { return; }
		FToolMenuSection& Section = Menu->AddSection(TEXT("RPGIdSorting"), LOCTEXT("Section", "RPGId Sorting"));
		for (const auto Mode : { EColumnSortMode::Ascending, EColumnSortMode::Descending })
		{
			const bool bAscending = Mode == EColumnSortMode::Ascending;
			const TWeakPtr<SAssetView> WeakView = View;
			Section.AddMenuEntry(bAscending ? TEXT("RPGIdAscending") : TEXT("RPGIdDescending"),
				bAscending ? LOCTEXT("Ascending", "RPGId (Ascending)") : LOCTEXT("Descending", "RPGId (Descending)"),
				LOCTEXT("Tooltip", "Sort by RPGId in the current view. Applies only to DataAssets folders."), FSlateIcon(),
				FUIAction(FExecuteAction::CreateLambda([WeakView, Mode]()
				{
					if (const auto StrongView = WeakView.Pin(); StrongView && IsDataAssets(*StrongView) && CanAttachSortOverride())
					{
						Tick(0.0f);
						if (FViewState* State = Views.FindByPredicate([&StrongView](const FViewState& Candidate) { return Candidate.View.Pin() == StrongView; }))
						{
							QueueRPGIdSort(*State, StrongView.ToSharedRef(), Mode);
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
