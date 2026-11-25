// Copyright Ironic Studio. All Rights Reserved.
#include "QuestPlayDialogueDetails.h"
#include "DetailLayoutBuilder.h"
#include "DetailWidgetRow.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "IDetailPropertyRow.h"
#include "Narrative/Dialogue.h"
#include "PropertyHandle.h"
#include "QuestNodeInfo.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Text/STextBlock.h"

void FQuestPlayDialogueDetails::CustomizeDetails(IDetailLayoutBuilder& DetailBuilder)
{
	TArray<TWeakObjectPtr<UObject>> Objects;
	DetailBuilder.GetObjectsBeingCustomized(Objects);
	if (Objects.Num() != 1) { return; }
	const TWeakObjectPtr<UQuestPlayDialogueNodeInfo> Info(Cast<UQuestPlayDialogueNodeInfo>(Objects[0].Get()));
	const auto Handle = DetailBuilder.GetProperty(GET_MEMBER_NAME_CHECKED(UQuestPlayDialogueNodeInfo, StartId));
	IDetailPropertyRow* Row = DetailBuilder.EditDefaultProperty(Handle);
	if (!Row) { return; }

	Row->CustomWidget().NameContent()[Handle->CreatePropertyNameWidget()]
	.ValueContent().MinDesiredWidth(180)
	[
		SNew(SComboButton)
		.OnGetMenuContent_Lambda([Info, Handle]()
		{
			FMenuBuilder Menu(true, nullptr);
			if (const auto* Current = Info.Get())
			{
				for (const auto& Option : UDialogue::GetDialogueStarts(Current->DialogueClass))
				{
					Menu.AddMenuEntry(FText::FromName(Option.Name), FText(), FSlateIcon(),
						FUIAction(FExecuteAction::CreateLambda([Handle, Id = Option.StartId]()
						{
							Handle->SetValueFromFormattedString(Id.ToString());
						})));
				}
			}
			return Menu.MakeWidget();
		})
		.ButtonContent()
		[
			SNew(STextBlock).Text_Lambda([Info]()
			{
				const auto* Current = Info.Get();
				if (!Current || !Current->StartId.IsValid()) { return NSLOCTEXT("QuestEditor", "SelectStart", "Select Start"); }
				for (const auto& Option : UDialogue::GetDialogueStarts(Current->DialogueClass))
				{
					if (Option.StartId == Current->StartId) { return FText::FromName(Option.Name); }
				}
				return NSLOCTEXT("QuestEditor", "MissingStart", "Missing Start");
			})
		]
	];
}
