// Copyright Ironic Studio. All Rights Reserved.
#include "Sequence/DialogueSequenceSpeakerDetails.h"

#include "DetailCategoryBuilder.h"
#include "DetailLayoutBuilder.h"
#include "DetailWidgetRow.h"
#include "Engine/Blueprint.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "IPropertyUtilities.h"
#include "Narrative/Dialogue.h"
#include "Nodes/NarrativeCutsceneNodeInfo.h"
#include "PropertyHandle.h"
#include "ScopedTransaction.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "DialogueSequenceSpeakerDetails"

namespace
{
	const UDialogue* FindDefinition(const UNarrativeCutsceneNodeInfo* Info)
	{
		const UBlueprint* Blueprint = Info ? Info->GetTypedOuter<UBlueprint>() : nullptr;
		return Blueprint && Blueprint->GeneratedClass ? Blueprint->GeneratedClass->GetDefaultObject<UDialogue>() : nullptr;
	}

	FText GetSelection(const UNarrativeCutsceneNodeInfo* Info, FName Slot)
	{
		const FGuid Id = Info ? Info->GetSpeakerAssignment(Slot) : FGuid();
		if (!Id.IsValid()) { return LOCTEXT("ChooseSpeaker", "Select Speaker"); }
		const UDialogue* Definition = FindDefinition(Info);
		const FSpeakerData* Speaker = Definition ? Definition->Speakers.FindByPredicate([Id](const auto& Item) { return Item.SpeakerGuid == Id; }) : nullptr;
		if (!Speaker) { return LOCTEXT("MissingSpeaker", "Missing Speaker"); }
		return Speaker->SpeakerName.IsEmpty() ? FText::FromString(Speaker->SpeakerId.ToString()) : Speaker->SpeakerName;
	}
}

TSharedRef<IDetailCustomization> FDialogueSequenceSpeakerDetails::MakeInstance()
{
	return MakeShared<FDialogueSequenceSpeakerDetails>();
}

void FDialogueSequenceSpeakerDetails::CustomizeDetails(IDetailLayoutBuilder& Builder)
{
	const auto Map = Builder.GetProperty(GET_MEMBER_NAME_CHECKED(UNarrativeCutsceneNodeInfo, SpeakerAssignments));
	Builder.HideProperty(Map);
	TArray<TWeakObjectPtr<UObject>> Objects;
	Builder.GetObjectsBeingCustomized(Objects);
	if (Objects.Num() != 1) { return; }
	auto* Info = Cast<UNarrativeCutsceneNodeInfo>(Objects[0].Get());
	if (!Info) { return; }

	const TWeakObjectPtr<UNarrativeCutsceneNodeInfo> WeakInfo(Info);
	const TWeakPtr<IPropertyUtilities> Utilities = Builder.GetPropertyUtilities();
	const auto Refresh = [Utilities]()
	{
		if (const auto View = Utilities.Pin()) { View->RequestForceRefresh(); }
	};
	const auto Sequence = Builder.GetProperty(GET_MEMBER_NAME_CHECKED(UNarrativeCutsceneNodeInfo, Cutscene));
	Sequence->SetOnPropertyValueChanged(FSimpleDelegate::CreateLambda(Refresh));
	if (!Info->Cutscene) { return; }

	auto& Category = Builder.EditCategory(TEXT("Sequence Speakers"));
	Category.AddCustomRow(LOCTEXT("RefreshSlots", "Refresh Speaker Slots"))
	.WholeRowContent()
	[
		SNew(SButton)
		.Text(LOCTEXT("RefreshSlots", "Refresh Speaker Slots"))
		.ToolTipText(LOCTEXT("SlotHelp", "Create Speaker IDs on Actor bindings or subtitle clips in Sequencer, then assign a Dialogue Speaker."))
		.OnClicked_Lambda([Refresh]() { Refresh(); return FReply::Handled(); })
	];

	for (FName Slot : Info->GetSpeakerSlotNames())
	{
		const FText SlotLabel = FText::FromName(Slot);
		Category.AddCustomRow(SlotLabel)
		.NameContent()[SNew(STextBlock).Text(SlotLabel).Font(IDetailLayoutBuilder::GetDetailFont())]
		.ValueContent().MinDesiredWidth(180)
		[
			SNew(SComboButton)
			.OnGetMenuContent_Lambda([WeakInfo, Slot, Map]()
			{
				FMenuBuilder Menu(true, nullptr);
				auto AddChoice = [&Menu, WeakInfo, Slot, Map](const FText& Label, FGuid Id)
				{
					Menu.AddMenuEntry(Label, FText::GetEmpty(), FSlateIcon(), FUIAction(FExecuteAction::CreateLambda([WeakInfo, Slot, Map, Id]()
					{
						auto* Current = WeakInfo.Get();
						if (!Current || !Map->IsValidHandle() || Current->GetSpeakerAssignment(Slot) == Id ||
							!Current->GetSpeakerSlotNames().Contains(Slot)) { return; }
						const FScopedTransaction Transaction(LOCTEXT("AssignSpeaker", "Assign Sequence Speaker"));
						Map->NotifyPreChange();
						Current->Modify();
						if (Id.IsValid()) { Current->SpeakerAssignments.Add(Slot, Id); }
						else { Current->SpeakerAssignments.Add(Slot, FGuid()); }
						Map->NotifyPostChange(EPropertyChangeType::ValueSet);
						Map->NotifyFinishedChangingProperties();
					})));
				};
				AddChoice(LOCTEXT("NoSpeaker", "None"), FGuid());
				if (const UDialogue* Definition = FindDefinition(WeakInfo.Get()))
				{
					for (const FSpeakerData& Speaker : Definition->Speakers)
					{
						if (Speaker.SpeakerGuid.IsValid()) { AddChoice(Speaker.GetSpeakerDisplayName(), Speaker.SpeakerGuid); }
					}
				}
				return Menu.MakeWidget();
			})
			.ButtonContent()
			[
				SNew(STextBlock).Text_Lambda([WeakInfo, Slot]() { return GetSelection(WeakInfo.Get(), Slot); })
			]
		];
	}
}

#undef LOCTEXT_NAMESPACE
