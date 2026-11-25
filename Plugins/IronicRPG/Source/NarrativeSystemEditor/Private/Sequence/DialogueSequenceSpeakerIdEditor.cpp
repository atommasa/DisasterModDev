// Copyright Ironic Studio. All Rights Reserved.

#include "Sequence/DialogueSequenceSpeakerIdEditor.h"

#include "Algo/AllOf.h"
#include "DetailWidgetRow.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "IDetailChildrenBuilder.h"
#include "IDetailPropertyRow.h"
#include "LevelSequence.h"
#include "MovieScene.h"
#include "Narrative/Sequence/MovieSceneDialogueSubtitleTrack.h"
#include "Narrative/Sequence/NarrativeSequenceSpeakers.h"
#include "PropertyHandle.h"
#include "ScopedTransaction.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SWindow.h"

#define LOCTEXT_NAMESPACE "DialogueSequenceSpeakerIdEditor"

namespace
{
	// A picker targets an Actor binding or a subtitle clip in the same asset.
	struct FSpeakerIdTarget
	{
		TWeakObjectPtr<ULevelSequence> Sequence;
		TWeakObjectPtr<UMovieSceneDialogueSubtitleSection> Clip;
		FGuid Binding;

		FName GetId() const
		{
			if (const auto* Section = Clip.Get()) { return Section->Subtitle.SequenceSpeakerId; }
			if (const auto* Asset = Sequence.Get(); Asset && Binding.IsValid())
			{
				if (const auto* Table = UNarrativeSequenceSpeakers::Find(Asset))
				{
					const FName* Id = Table->Bindings.FindKey(Binding);
					return Id ? *Id : NAME_None;
				}
				for (const auto& [Id, Actor] : UNarrativeSequenceSpeakers::GetEditableBindings(*Asset))
				{
					if (Actor == Binding) { return Id; }
				}
			}
			return NAME_None;
		}

		bool CanEdit() const
		{
			const auto* Asset = Sequence.Get();
			return Asset && Asset->GetMovieScene() && !Asset->GetMovieScene()->IsReadOnly() &&
				(Clip.IsValid() ? !Clip->IsReadOnly() :
					(UNarrativeSequenceSpeakers::IsSpawnable(Asset, Binding) || UNarrativeSequenceSpeakers::IsReplaceable(Asset, Binding)));
		}

		bool CanUse(FGuid Actor) const
		{
			return !Binding.IsValid() || !Actor.IsValid() || Actor == Binding || !Sequence->GetMovieScene()->FindBinding(Actor);
		}

		TArray<FName> GetChoices() const
		{
			const auto* Asset = Sequence.Get();
			if (!Asset) { return {}; }
			TSet<FName> Choices = UNarrativeSequenceSpeakers::GetSubtitleIds(Asset);
			for (const auto& [Id, Actor] : UNarrativeSequenceSpeakers::GetEditableBindings(*Asset))
			{
				if (CanUse(Actor)) { Choices.Add(Id); }
				else { Choices.Remove(Id); }
			}
			TArray<FName> Result = Choices.Array();
			Result.Sort(FNameLexicalLess());
			Result.Insert(NAME_None, 0);
			return Result;
		}

		FText SetId(FName Id) const
		{
			if (!CanEdit()) { return LOCTEXT("ReadOnly", "This Sequence is read-only."); }
			ULevelSequence& Asset = *Sequence.Get();
			if (!CanUse(UNarrativeSequenceSpeakers::GetEditableBindings(Asset).FindRef(Id)))
			{
				return LOCTEXT("IdInUse", "This Speaker ID already belongs to another Actor.");
			}

			if (auto* Section = Clip.Get())
			{
				if (Section->Subtitle.SequenceSpeakerId == Id && !Section->Subtitle.SpeakerId.IsValid() && !Section->Subtitle.SpeakerGuid.IsValid())
				{
					return FText::GetEmpty();
				}
				const FScopedTransaction Transaction(LOCTEXT("ChangeClipId", "Set Subtitle Speaker ID"));
				if (!Section->TryModify()) { return LOCTEXT("ReadOnlyClip", "This subtitle clip is read-only."); }
				if (!Id.IsNone())
				{
					auto* Data = UNarrativeSequenceSpeakers::FindOrCreate(Asset);
					Data->Modify();
					Data->Bindings.FindOrAdd(Id);
				}
				Section->Subtitle.SequenceSpeakerId = Id;
				Section->Subtitle.SpeakerId = FRPGId();
				Section->Subtitle.SpeakerGuid.Invalidate();
				FPropertyChangedEvent Event(FindFProperty<FProperty>(UMovieSceneDialogueSubtitleSection::StaticClass(),
					GET_MEMBER_NAME_CHECKED(UMovieSceneDialogueSubtitleSection, Subtitle)), EPropertyChangeType::ValueSet);
				Section->PostEditChangeProperty(Event);
			}
			else
			{
				if (GetId() == Id && UNarrativeSequenceSpeakers::Find(&Asset)) { return FText::GetEmpty(); }
				if (Id.IsNone() && GetId().IsNone()) { return FText::GetEmpty(); }
				const FScopedTransaction Transaction(LOCTEXT("ChangeBindingId", "Set Actor Binding Speaker ID"));
				auto* Data = UNarrativeSequenceSpeakers::FindOrCreate(Asset);
				Data->Modify();
				for (auto& [ExistingId, Actor] : Data->Bindings)
				{
					if (Actor == Binding) { Actor.Invalidate(); }
				}
				if (!Id.IsNone()) { Data->Bindings.Add(Id, Binding); }
			}
			return FText::GetEmpty();
		}
	};

	class SSequenceSpeakerIdPicker : public SCompoundWidget
	{
	public:
		SLATE_BEGIN_ARGS(SSequenceSpeakerIdPicker) {}
			SLATE_EVENT(FSimpleDelegate, OnApplied)
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs, FSpeakerIdTarget InTarget)
		{
			Target = InTarget;
			OnApplied = InArgs._OnApplied;
			SetEnabled(TAttribute<bool>::CreateLambda([this]() { return Target.CanEdit(); }));
			ChildSlot
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1)
				[
					SAssignNew(Input, SEditableTextBox)
					.Text(this, &SSequenceSpeakerIdPicker::GetText)
					.HintText(OnApplied.IsBound() ? LOCTEXT("DialogIdHint", "Enter a local Speaker ID") : LOCTEXT("IdHint", "Type an ID and press Enter"))
					.SelectAllTextWhenFocused(OnApplied.IsBound())
					.OnTextCommitted(this, &SSequenceSpeakerIdPicker::CommitText)
				]
				+ SHorizontalBox::Slot().AutoWidth()
				[
					SNew(SComboButton).HasDownArrow(true)
					.ToolTipText(LOCTEXT("SelectExistingId", "Select an existing Speaker ID"))
					.OnGetMenuContent(this, &SSequenceSpeakerIdPicker::BuildMenu)
				]
			];
		}

		TSharedPtr<SEditableTextBox> GetInput() const { return Input; }

		FReply Apply()
		{
			CommitText(Input->GetText(), ETextCommit::OnEnter);
			return FReply::Handled();
		}

	private:
		FText GetText() const
		{
			const FName Id = Target.GetId();
			return Id.IsNone() ? FText::GetEmpty() : FText::FromName(Id);
		}

		void CommitText(const FText& Text, ETextCommit::Type Commit)
		{
			if (Commit != ETextCommit::OnEnter) { return; }
			const FString Id = Text.ToString().TrimStartAndEnd();
			if (Id.Len() >= NAME_SIZE)
			{
				Input->SetError(LOCTEXT("IdTooLong", "The Speaker ID is too long."));
				return;
			}
			if (Id.StartsWith(TEXT("Speaker.")))
			{
				Input->SetError(LOCTEXT("LegacyPrefix", "Enter the local ID without the old Speaker. prefix."));
				return;
			}
			Select(FName(*Id));
		}

		TSharedRef<SWidget> BuildMenu()
		{
			FMenuBuilder Menu(true, nullptr);
			for (const FName Id : Target.GetChoices())
			{
				Menu.AddMenuEntry(FText::FromName(Id), FText::GetEmpty(), FSlateIcon(),
					FUIAction(FExecuteAction::CreateSP(this, &SSequenceSpeakerIdPicker::ChooseId, Id)));
			}
			return Menu.MakeWidget();
		}

		void ChooseId(FName Id)
		{
			if (OnApplied.IsBound()) { Input->SetText(Id.IsNone() ? FText::GetEmpty() : FText::FromName(Id)); }
			else { Select(Id); }
		}

		void Select(FName Id)
		{
			const FText Error = Target.SetId(Id);
			Input->SetError(Error);
			if (!Error.IsEmpty()) { return; }
			if (OnApplied.IsBound()) { OnApplied.Execute(); }
			else { Input->SetText(TAttribute<FText>::CreateSP(this, &SSequenceSpeakerIdPicker::GetText)); }
		}

		FSpeakerIdTarget Target;
		TSharedPtr<SEditableTextBox> Input;
		FSimpleDelegate OnApplied;
	};

	void OpenBindingIdEditor(FSpeakerIdTarget Target)
	{
		if (!Target.CanEdit()) { return; }
		const auto Window = SNew(SWindow)
			.Title(LOCTEXT("EditSpeakerIdTitle", "Edit Speaker ID"))
			.ClientSize(FVector2D(360, 104))
			.SupportsMaximize(false)
			.SupportsMinimize(false)
			.SizingRule(ESizingRule::Autosized);
		const auto Close = [WeakWindow = TWeakPtr<SWindow>(Window)]()
		{
			if (const auto Pinned = WeakWindow.Pin()) { Pinned->RequestDestroyWindow(); }
		};
		const auto Picker = SNew(SSequenceSpeakerIdPicker, Target)
			.OnApplied(FSimpleDelegate::CreateLambda(Close));
		Window->SetContent(
			SNew(SBorder).Padding(12)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()
				[
					Picker
				]
				+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Right).Padding(0, 10, 0, 0)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 6, 0)
					[
						SNew(SButton).Tag(TEXT("ApplySequenceSpeakerId"))
						.Text(LOCTEXT("ApplySpeakerId", "Apply"))
						.OnClicked(Picker, &SSequenceSpeakerIdPicker::Apply)
					]
					+ SHorizontalBox::Slot().AutoWidth()
					[
						SNew(SButton).Text(LOCTEXT("CancelSpeakerId", "Cancel"))
						.OnClicked_Lambda([Close]() { Close(); return FReply::Handled(); })
					]
				]
			]);
		Window->SetWidgetToFocusOnActivate(Picker->GetInput());
		FSlateApplication::Get().AddWindow(Window);
	}
}

void DialogueSequenceSpeakerIdEditor::AddBindingPicker(FMenuBuilder& Menu, ULevelSequence& Sequence, FGuid Binding)
{
	if (!UNarrativeSequenceSpeakers::IsSpawnable(&Sequence, Binding) && !UNarrativeSequenceSpeakers::IsReplaceable(&Sequence, Binding)) { return; }
	const FSpeakerIdTarget Target{ &Sequence, nullptr, Binding };
	Menu.BeginSection(TEXT("NarrativeSequenceSpeaker"), LOCTEXT("Dialogue", "Dialogue"));
	Menu.AddMenuEntry(LOCTEXT("EditSpeakerId", "Edit Speaker ID..."),
		LOCTEXT("EditSpeakerIdTip", "Create or select a local Speaker ID for this Actor binding."), FSlateIcon(),
		FUIAction(FExecuteAction::CreateStatic(&OpenBindingIdEditor, Target), FCanExecuteAction::CreateLambda([Target]() { return Target.CanEdit(); })));
	Menu.EndSection();
}

TSharedRef<IPropertyTypeCustomization> FDialogueSequenceSubtitleDetails::MakeInstance()
{
	return MakeShared<FDialogueSequenceSubtitleDetails>();
}

void FDialogueSequenceSubtitleDetails::CustomizeHeader(TSharedRef<IPropertyHandle> Handle, FDetailWidgetRow& Row, IPropertyTypeCustomizationUtils&)
{
	Row.NameContent()[Handle->CreatePropertyNameWidget()];
}

void FDialogueSequenceSubtitleDetails::CustomizeChildren(TSharedRef<IPropertyHandle> Handle, IDetailChildrenBuilder& Builder, IPropertyTypeCustomizationUtils&)
{
	TArray<UObject*> Objects;
	Handle->GetOuterObjects(Objects);
	const bool bSubtitleSections = !Objects.IsEmpty() && Algo::AllOf(Objects, [](const UObject* Object)
	{
		return Object && Object->IsA<UMovieSceneDialogueSubtitleSection>();
	});
	auto* Section = Objects.Num() == 1 ? Cast<UMovieSceneDialogueSubtitleSection>(Objects[0]) : nullptr;
	auto* Asset = Section ? Section->GetTypedOuter<ULevelSequence>() : nullptr;
	uint32 Count = 0;
	Handle->GetNumChildren(Count);
	for (uint32 Index = 0; Index < Count; ++Index)
	{
		const auto Child = Handle->GetChildHandle(Index);
		if (!Child) { continue; }
		const FName Name = Child->GetProperty()->GetFName();
		if (Name == GET_MEMBER_NAME_CHECKED(FDialogueSequenceSubtitle, SequenceSpeakerId))
		{
			if (Asset)
			{
				Builder.AddProperty(Child.ToSharedRef()).CustomWidget()
					.NameContent()[Child->CreatePropertyNameWidget()]
					.ValueContent().MinDesiredWidth(210)
					[SNew(SSequenceSpeakerIdPicker, (FSpeakerIdTarget{Asset, Section, FGuid()}))];
			}
		}
		else if (!bSubtitleSections || (Name != GET_MEMBER_NAME_CHECKED(FDialogueSequenceSubtitle, SpeakerId) &&
			Name != GET_MEMBER_NAME_CHECKED(FDialogueSequenceSubtitle, SpeakerGuid)))
		{
			Builder.AddProperty(Child.ToSharedRef());
		}
	}
}

#undef LOCTEXT_NAMESPACE
