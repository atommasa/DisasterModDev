// Copyright Ironic Studio. All Rights Reserved.

#include "Sequence/SNarrativeMarkProperties.h"
#include "ISequencer.h"
#include "LevelSequence.h"
#include "MovieScene.h"
#include "ScopedTransaction.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
	UNarrativeSequenceMarks* FindRules(ULevelSequence* Sequence)
	{
		return Sequence ? Cast<UNarrativeSequenceMarks>(Sequence->GetAssetUserDataOfClass(UNarrativeSequenceMarks::StaticClass())) : nullptr;
	}
}

void SNarrativeMarkProperties::Construct(const FArguments&, TSharedRef<ISequencer> Sequencer, FName MarkID)
{
	WeakSequencer = Sequencer;
	WeakSequence = Cast<ULevelSequence>(Sequencer->GetFocusedMovieSceneSequence());
	SelectedMarkID = MarkID;
	ChildSlot
	[
		SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(4)
		[
			SNew(SHorizontalBox).IsEnabled(this, &SNarrativeMarkProperties::CanEdit)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 12, 0)
			[SNew(STextBlock).Text(NSLOCTEXT("NarrativeMarks", "JumpTarget", "Jump To Mark ID"))]
			+ SHorizontalBox::Slot().FillWidth(1)
			[
				SNew(SComboButton).OnGetMenuContent(this, &SNarrativeMarkProperties::BuildJumpMenu)
				.ToolTipText(NSLOCTEXT("NarrativeMarks", "JumpTargetTip",
					"Jump immediately on arrival. None continues. After renaming a mark, reopen properties and update old references."))
				.ButtonContent()[SNew(STextBlock).Text_Lambda([this] { return FText::FromName(GetJumpTarget()); })]
			]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(4)
		[
			SNew(SCheckBox).IsEnabled(this, &SNarrativeMarkProperties::CanEdit)
			.IsChecked_Lambda([this] { return GetAdvanceDialogue() ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
			.OnCheckStateChanged_Lambda([this](ECheckBoxState Value) { SetAdvanceDialogue(Value == ECheckBoxState::Checked); })
			.ToolTipText(NSLOCTEXT("NarrativeMarks", "AdvanceTip", "Advance the originating Dialogue node once per playback request."))
			[SNew(STextBlock).Text(NSLOCTEXT("NarrativeMarks", "AdvanceOnReach", "Advance Dialogue on Reach"))]
		]

	];
}

bool SNarrativeMarkProperties::CanEdit() const
{
	const auto Sequencer = WeakSequencer.Pin();
	const auto* Sequence = WeakSequence.Get();
	const auto* Scene = Sequence ? Sequence->GetMovieScene() : nullptr;
	if (!Sequencer || !Scene || SelectedMarkID.IsNone() || Sequencer->IsReadOnly() ||
		Sequencer->GetFocusedMovieSceneSequence() != Sequence || Scene->IsReadOnly() || Scene->AreMarkedFramesLocked()) { return false; }
	int32 Matches = 0;
	for (const auto& Mark : Scene->GetMarkedFrames()) { Matches += FName(*Mark.Label) == SelectedMarkID; }
	if (Matches != 1) { return false; }
	int32 Rules = 0;
	if (const auto* Data = FindRules(WeakSequence.Get()))
	{
		for (const auto& Rule : Data->Rules) { Rules += Rule.MarkID == SelectedMarkID; }
	}
	return Rules <= 1;
}

FNarrativeMarkRule SNarrativeMarkProperties::ReadRule() const
{
	if (const auto* Data = FindRules(WeakSequence.Get()))
	{
		if (const auto* Rule = Data->Rules.FindByPredicate([this](const auto& Item) { return Item.MarkID == SelectedMarkID; })) { return *Rule; }
	}
	FNarrativeMarkRule Result;
	Result.MarkID = SelectedMarkID;
	return Result;
}

FName SNarrativeMarkProperties::GetJumpTarget() const
{
	const FName Target = ReadRule().JumpToMarkID;
	const auto* Sequence = WeakSequence.Get();
	const auto* Scene = Sequence ? Sequence->GetMovieScene() : nullptr;
	return Scene && Scene->GetMarkedFrames().ContainsByPredicate([Target](const auto& Mark) { return FName(*Mark.Label) == Target; })
		? Target : NAME_None;
}
bool SNarrativeMarkProperties::GetAdvanceDialogue() const { return ReadRule().bAdvanceDialogueOnReach; }

bool SNarrativeMarkProperties::SetJumpTarget(FName Target)
{
	if (!CanEdit() || Target == SelectedMarkID) { return false; }
	int32 Matches = 0;
	for (const auto& Mark : WeakSequence->GetMovieScene()->GetMarkedFrames()) { Matches += FName(*Mark.Label) == Target; }
	if (!Target.IsNone() && Matches != 1) { return false; }
	auto Rule = ReadRule();
	Rule.JumpToMarkID = Target;
	return WriteRule(Rule);
}

bool SNarrativeMarkProperties::SetAdvanceDialogue(bool bAdvance)
{
	auto Rule = ReadRule();
	Rule.bAdvanceDialogueOnReach = bAdvance;
	return WriteRule(Rule);
}

bool SNarrativeMarkProperties::WriteRule(const FNarrativeMarkRule& Rule)
{
	if (!CanEdit()) { return false; }
	const auto Previous = ReadRule();
	if (Previous.JumpToMarkID == Rule.JumpToMarkID && Previous.bAdvanceDialogueOnReach == Rule.bAdvanceDialogueOnReach) { return true; }
	const FScopedTransaction Transaction(NSLOCTEXT("NarrativeMarks", "EditRule", "Edit Narrative Mark Rule"));
	auto* Sequence = WeakSequence.Get();
	auto* Data = FindRules(Sequence);
	if (!Data)
	{
		Sequence->Modify();
		Data = NewObject<UNarrativeSequenceMarks>(Sequence, NAME_None, RF_Transactional);
		Sequence->AddAssetUserData(Data);
	}
	Data->SetFlags(RF_Transactional);
	Data->Modify();
	if (auto* Existing = Data->Rules.FindByPredicate([this](const auto& Item) { return Item.MarkID == SelectedMarkID; })) { *Existing = Rule; }
	else { Data->Rules.Add(Rule); }
	Data->PostEditChange();
	if (const auto Sequencer = WeakSequencer.Pin()) { Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::TrackValueChanged); }
	return true;
}

TSharedRef<SWidget> SNarrativeMarkProperties::BuildJumpMenu()
{
	FMenuBuilder Menu(true, nullptr);
	const auto WeakThis = TWeakPtr<SNarrativeMarkProperties>(SharedThis(this));
	for (const auto& Name : UNarrativeSequenceMarks::GetMarkIDs(WeakSequence.Get()))
	{
		const FName ID(*Name);
		if (ID == SelectedMarkID) { continue; }
		Menu.AddMenuEntry(FText::FromString(Name), FText::GetEmpty(), FSlateIcon(), FUIAction(FExecuteAction::CreateLambda([WeakThis, ID]
		{
			if (const auto Widget = WeakThis.Pin()) { Widget->SetJumpTarget(ID); }
		})));
	}
	return Menu.MakeWidget();
}
