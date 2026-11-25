// Copyright Ironic Studio. All Rights Reserved.

#include "DialogueTriggerDetails.h"
#include "DialogueTrigger.h"
#include "DetailLayoutBuilder.h"
#include "IPropertyUtilities.h"
#include "Narrative/Dialogue.h"
#include "DetailWidgetRow.h"
#include "IDetailPropertyRow.h"
#include "PropertyHandle.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Text/STextBlock.h"

FDialogueTriggerDetails::~FDialogueTriggerDetails()
{
	for (const auto& Binding : Bindings)
	{
		if (ADialogueTrigger* Trigger = Binding.Key.Get()) { Trigger->OnSpeakerBindingsChanged.Remove(Binding.Value); }
	}
}

void FDialogueTriggerDetails::CustomizeDetails(IDetailLayoutBuilder& DetailBuilder)
{
	TArray<TWeakObjectPtr<UObject>> Objects;
	DetailBuilder.GetObjectsBeingCustomized(Objects);
	const TWeakPtr<IPropertyUtilities> Utilities = DetailBuilder.GetPropertyUtilities();
	if (Objects.Num() == 1)
	{
		const TWeakObjectPtr<ADialogueTrigger> Trigger(Cast<ADialogueTrigger>(Objects[0].Get()));
		const auto Handle = DetailBuilder.GetProperty(GET_MEMBER_NAME_CHECKED(ADialogueTrigger, StartId));
		if (IDetailPropertyRow* Row = DetailBuilder.EditDefaultProperty(Handle))
		{
			Row->CustomWidget().NameContent()[Handle->CreatePropertyNameWidget()]
			.ValueContent().MinDesiredWidth(180)
			[
				SNew(SComboButton)
				.OnGetMenuContent_Lambda([Trigger, Handle]()
				{
					FMenuBuilder Menu(true, nullptr);
					if (const ADialogueTrigger* Current = Trigger.Get())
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
					SNew(STextBlock).Text_Lambda([Trigger]()
					{
						const ADialogueTrigger* Current = Trigger.Get();
						if (!Current || !Current->StartId.IsValid()) { return NSLOCTEXT("DialogueTrigger", "SelectStart", "Select Start"); }
						for (const auto& Option : UDialogue::GetDialogueStarts(Current->DialogueClass))
						{
							if (Option.StartId == Current->StartId) { return FText::FromName(Option.Name); }
						}
						return NSLOCTEXT("DialogueTrigger", "MissingStart", "Missing Start");
					})
				]
			];
		}
	}
	for (const TWeakObjectPtr<UObject>& Object : Objects)
	{
		if (ADialogueTrigger* Trigger = Cast<ADialogueTrigger>(Object.Get()))
		{
			Trigger->RefreshSpeakerBindings();
			const FDelegateHandle Handle = Trigger->OnSpeakerBindingsChanged.AddLambda([Utilities]()
			{
				if (const TSharedPtr<IPropertyUtilities> Pinned = Utilities.Pin()) { Pinned->RequestForceRefresh(); }
			});
			Bindings.Emplace(Trigger, Handle);
		}
	}
}
