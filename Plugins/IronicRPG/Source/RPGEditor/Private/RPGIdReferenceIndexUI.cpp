// Copyright Ironic Studio. All Rights Reserved.

#include "RPGIdReferenceIndexUI.h"

#include "RPGIdBlueprintReferenceIndex.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SExpandableArea.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
	FString StateToString(const RPGIdReferenceIndexPrivate::ERPGIdReferenceIndexState State)
	{
		switch (State)
		{
		case RPGIdReferenceIndexPrivate::ERPGIdReferenceIndexState::Building: return TEXT("Building");
		case RPGIdReferenceIndexPrivate::ERPGIdReferenceIndexState::Ready: return TEXT("Ready");
		case RPGIdReferenceIndexPrivate::ERPGIdReferenceIndexState::Stale: return TEXT("Stale");
		default: return TEXT("Unavailable");
		}
	}
}

TSharedRef<SWidget> FRPGIdReferenceIndexUI::CreateContent()
{
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 4)
		[SNew(STextBlock).Text_Lambda([]()
		{
			const auto Status = FRPGIdBlueprintReferenceIndex::GetStatus();
			return FText::FromString(FString::Printf(TEXT("Reference index: %s (%d / %d packages)"),
				*StateToString(Status.State), Status.IndexedPackageCount, Status.TotalPackageCount));
		})]
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SExpandableArea).AreaTitle(FText::FromString(TEXT("Advanced: Diagnostics"))).InitiallyCollapsed(true)
			.BodyContent()
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().Padding(4)
				[SNew(STextBlock).AutoWrapText(true).Text_Lambda([]()
				{
					const auto Status = FRPGIdBlueprintReferenceIndex::GetStatus();
					return FText::FromString(FString::Printf(
						TEXT("Last successful build: %s\nExact shadow comparisons: %d\nLast shadow comparison: %s\n"
							"Last shadow target: %s\nLast reason: %s\nCache: %s\n\n"
							"Interactive Check uses the verified index and live Blueprint data. "
							"Rebuild completion requires a new Check."),
						Status.LastBuildTime.GetTicks() ? *Status.LastBuildTime.ToString() : TEXT("Never"),
						Status.SuccessfulShadowComparisonCount,
						Status.LastShadowComparisonTime.GetTicks() ? *Status.LastShadowComparisonTime.ToString() : TEXT("Never"),
						Status.LastShadowTarget.IsEmpty() ? TEXT("None") : *Status.LastShadowTarget,
						Status.LastFailure.IsEmpty() ? TEXT("None") : *Status.LastFailure,
						*FRPGIdBlueprintReferenceIndex::GetCachePath()));
				})]
				+ SVerticalBox::Slot().AutoHeight().Padding(4)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth()
					[SNew(SButton).Text(FText::FromString(TEXT("Rebuild Reference Index"))).OnClicked_Lambda([]()
					{
						FRPGIdBlueprintReferenceIndex::RequestRebuild();
						return FReply::Handled();
					})]
					+ SHorizontalBox::Slot().AutoWidth().Padding(8, 0)
					[SNew(SButton).Text(FText::FromString(TEXT("Cancel Index Build")))
						.Visibility_Lambda([]()
						{
							return FRPGIdBlueprintReferenceIndex::GetStatus().State
								== RPGIdReferenceIndexPrivate::ERPGIdReferenceIndexState::Building
								? EVisibility::Visible : EVisibility::Collapsed;
						})
						.OnClicked_Lambda([]()
						{
							FRPGIdBlueprintReferenceIndex::CancelBuild();
							return FReply::Handled();
						})]
				]
			]
		];
}
