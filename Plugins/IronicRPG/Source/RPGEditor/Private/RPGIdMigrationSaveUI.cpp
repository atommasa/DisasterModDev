// Copyright Ironic Studio. All Rights Reserved.

#include "RPGIdMigrationSaveUI.h"

#include "RPGIdManagerUI.h"
#include "RPGIdMigrationSave.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

TSharedRef<SWidget> FRPGIdMigrationSaveUI::CreateContent()
{
	const TSharedPtr<FRPGIdMigrationSaveStore> Store = FRPGIdMigrationSave::GetStore();
	if (!Store) { return SNew(STextBlock).Text(FText::FromString(TEXT("Migration save tracking is unavailable."))); }
	const TSharedRef<STextBlock> Result = SNew(STextBlock).AutoWrapText(true);
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 4)
		[SNew(STextBlock).AutoWrapText(true).Text_Lambda([Store]() { return Store->Describe(); })]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 4)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth()
			[SNew(SButton).Text(FText::FromString(TEXT("Save All Migration Packages"))).OnClicked_Lambda([Store, Result]()
			{
				FText Error;
				Result->SetText(Store->SaveAll(Error) ? Store->Describe() : Error);
				return FReply::Handled();
			})]
			+ SHorizontalBox::Slot().AutoWidth().Padding(8, 0)
			[SNew(SButton).Text(FText::FromString(TEXT("Refresh Save Status"))).OnClicked_Lambda([Store, Result]()
			{
				FText Error;
				Result->SetText(Store->CheckReady(Error) ? Store->Describe() : Error);
				return FReply::Handled();
			})]
		]
		+ SVerticalBox::Slot().AutoHeight()[Result]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 4)
		[SNew(STextBlock).AutoWrapText(true).Text(FText::FromString(
			TEXT("UE Save All is also supported. After Undo or Redo, save every affected package again. "
				"If a partial save survives restart, close the Editor and run RPGIdMigrationSave -RestoreOriginal "
				"to restore verified backups.")))];
}

void FRPGIdMigrationSaveUI::Open()
{
	FRPGIdManagerUI::Open();
}
