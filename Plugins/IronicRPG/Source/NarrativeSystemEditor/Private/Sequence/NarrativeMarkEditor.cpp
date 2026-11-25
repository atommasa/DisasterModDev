// Copyright Ironic Studio. All Rights Reserved.

#include "Sequence/NarrativeMarkEditor.h"
#include "Narrative/Sequence/NarrativeSequenceMarks.h"
#include "Narrative/Sequence/NarrativeSequenceCameraBlend.h"
#include "LevelSequence.h"
#include "MovieScene.h"
#include "Editor.h"
#include "PropertyEditorModule.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "Sequence/SNarrativeMarkProperties.h"
#include "IDetailCustomization.h"
#include "DetailLayoutBuilder.h"
#include "DetailCategoryBuilder.h"
#include "IDetailGroup.h"
#include "DetailWidgetRow.h"
#include "PropertyHandle.h"
#include "UObject/StructOnScope.h"

namespace
{
	TArray<TWeakPtr<ISequencer>> MarkEditors;

	class FMarkedFrameNarrativeDetails : public IDetailCustomization
	{
	public:
		virtual void CustomizeDetails(IDetailLayoutBuilder& Layout) override
		{
			TArray<TSharedPtr<FStructOnScope>> Structs;
			Layout.GetStructsBeingCustomized(Structs);
			if (Structs.Num() != 1 || !Structs[0] || Structs[0]->GetStruct() != FMovieSceneMarkedFrame::StaticStruct()) { return; }
			const uint8* Memory = Structs[0]->GetStructMemory();
			MarkEditors.RemoveAll([](const auto& Editor) { return !Editor.IsValid(); });
			for (const auto& WeakEditor : MarkEditors)
			{
				const auto Sequencer = WeakEditor.Pin();
				const auto* Sequence = Sequencer ? Cast<ULevelSequence>(Sequencer->GetFocusedMovieSceneSequence()) : nullptr;
				const auto* Scene = Sequence ? Sequence->GetMovieScene() : nullptr;
				if (!Scene) { continue; }
				for (const auto& Mark : Scene->GetMarkedFrames())
				{
					// Match the actual native struct being displayed, rather than guessing from selection or a reused label.
					if (Memory != reinterpret_cast<const uint8*>(&Mark) || FName(*Mark.Label).IsNone()) { continue; }
					auto& Category = Layout.EditCategory(TEXT("Marked Frame"));
					TArray<TSharedRef<IPropertyHandle>> Properties;
					Category.GetDefaultProperties(Properties);
					for (const auto& Property : Properties) { Category.AddProperty(Property); }
					auto& Group = Category.AddGroup(TEXT("Narrative"), NSLOCTEXT("NarrativeMarks", "Group", "Narrative"), false, true);
					Group.AddWidgetRow().RowTag(TEXT("NarrativeMarkProperties"))
					.WholeRowContent()[SNew(SNarrativeMarkProperties, Sequencer.ToSharedRef(), FName(*Mark.Label))];
					return;
				}
			}
		}
	};
}

void FNarrativeMarkEditor::RegisterMarkDetails()
{
	FModuleManager::LoadModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor"))
		.RegisterCustomClassLayout(FMovieSceneMarkedFrame::StaticStruct()->GetFName(), FOnGetDetailCustomizationInstance::CreateLambda([]
		{
			return MakeShared<FMarkedFrameNarrativeDetails>();
		}));
}

void FNarrativeMarkEditor::UnregisterMarkDetails()
{
	if (auto* PropertyEditor = FModuleManager::GetModulePtr<FPropertyEditorModule>(TEXT("PropertyEditor")))
	{
		PropertyEditor->UnregisterCustomClassLayout(FMovieSceneMarkedFrame::StaticStruct()->GetFName());
	}
	MarkEditors.Reset();
}

TSharedRef<ISequencerTrackEditor> FNarrativeMarkEditor::Create(TSharedRef<ISequencer> Sequencer)
{
	MarkEditors.Add(Sequencer);
	const auto Editor = MakeShared<FNarrativeMarkEditor>(Sequencer);
	Sequencer->OnMovieSceneDataChanged().AddSP(Editor, &FNarrativeMarkEditor::HandleMovieSceneChanged);
	return Editor;
}

void FNarrativeMarkEditor::HandleMovieSceneChanged(EMovieSceneDataChangeType Change)
{
	// Native Mark deletions notify Sequencer before their transaction ends. Join it so Undo restores both the marks and their rules.
	if (Change != EMovieSceneDataChangeType::MovieSceneStructureItemsChanged || !GEditor || !GEditor->IsTransactionActive() || !CanEdit())
	{
		return;
	}
	auto* Sequence = CastChecked<ULevelSequence>(GetSequencer()->GetFocusedMovieSceneSequence());
	auto* Data = Sequence->GetAssetUserData<UNarrativeSequenceMarks>();
	if (!Data) { return; }
	TSet<FName> MarkIDs;
	for (const auto& Mark : Sequence->GetMovieScene()->GetMarkedFrames()) { MarkIDs.Add(FName(*Mark.Label)); }
	MarkIDs.Remove(NAME_None);
	const auto IsOrphaned = [&MarkIDs](const FNarrativeMarkRule& Rule) { return !MarkIDs.Contains(Rule.MarkID); };
	const auto HasMissingJump = [&MarkIDs](const FNarrativeMarkRule& Rule)
	{
		return !Rule.JumpToMarkID.IsNone() && !MarkIDs.Contains(Rule.JumpToMarkID);
	};
	if (!Data->Rules.ContainsByPredicate([&](const auto& Rule) { return IsOrphaned(Rule) || HasMissingJump(Rule); })) { return; }
	Data->SetFlags(RF_Transactional);
	Data->Modify();
	Data->Rules.RemoveAll(IsOrphaned);
	for (auto& Rule : Data->Rules)
	{
		if (HasMissingJump(Rule)) { Rule.JumpToMarkID = NAME_None; }
	}
}

FText FNarrativeMarkEditor::GetDisplayName() const { return NSLOCTEXT("NarrativeMarks", "Editor", "Narrative Marks"); }
bool FNarrativeMarkEditor::SupportsSequence(UMovieSceneSequence* Sequence) const { return Sequence && Sequence->IsA<ULevelSequence>(); }
bool FNarrativeMarkEditor::CanEdit() const
{
	const auto Sequencer = GetSequencer();
	const auto* Sequence = Sequencer ? Cast<ULevelSequence>(Sequencer->GetFocusedMovieSceneSequence()) : nullptr;
	return Sequence && Sequence->GetMovieScene() && !Sequence->GetMovieScene()->IsReadOnly();
}

void FNarrativeMarkEditor::BuildAddTrackMenu(FMenuBuilder& Menu)
{
	Menu.AddMenuEntry(NSLOCTEXT("NarrativeMarks", "Add", "Add Narrative Mark"),
		NSLOCTEXT("NarrativeMarks", "AddTip", "Add a native LS marked frame at the playhead. Rename or move it on the ruler."), FSlateIcon(),
		FUIAction(FExecuteAction::CreateSP(this, &FNarrativeMarkEditor::AddNarrativeMark),
			FCanExecuteAction::CreateSP(this, &FNarrativeMarkEditor::CanEdit)));
	Menu.AddMenuEntry(NSLOCTEXT("NarrativeMarks", "Rules", "Narrative Mark Rules..."),
		NSLOCTEXT("NarrativeMarks", "RulesTip", "Edit jumps and Dialogue notifications stored in this LS. IDs come from native mark labels."),
		FSlateIcon(), FUIAction(FExecuteAction::CreateSP(this, &FNarrativeMarkEditor::OpenRules),
			FCanExecuteAction::CreateSP(this, &FNarrativeMarkEditor::CanEdit)));
	Menu.AddMenuEntry(NSLOCTEXT("NarrativeSequence", "CameraBlendOut", "Dialogue Camera Blend Out..."),
		NSLOCTEXT("NarrativeSequence", "CameraBlendOutTip", "Set the duration and curve used when a Play Sequence node hands off to its selected camera."),
		FSlateIcon(), FUIAction(FExecuteAction::CreateSP(this, &FNarrativeMarkEditor::OpenCameraBlendOut),
			FCanExecuteAction::CreateSP(this, &FNarrativeMarkEditor::CanEdit)));
}

void FNarrativeMarkEditor::AddNarrativeMark()
{
	if (!CanEdit()) { return; }
	auto* Scene = GetFocusedMovieScene();
	if (Scene->AreMarkedFramesLocked()) { return; }
	const FFrameNumber Frame = GetTimeForKey();
	if (Scene->GetMarkedFrames().ContainsByPredicate([Frame](const auto& Mark) { return Mark.FrameNumber == Frame; })) { return; }
	const FScopedTransaction Transaction(NSLOCTEXT("NarrativeMarks", "AddTransaction", "Add Narrative Mark"));
	Scene->Modify();
	FMovieSceneMarkedFrame Mark(Frame);
	const auto Names = UNarrativeSequenceMarks::GetMarkIDs(Cast<ULevelSequence>(GetSequencer()->GetFocusedMovieSceneSequence()));
	int32 Suffix = 1;
	do { Mark.Label = FString::Printf(TEXT("Mark_%d"), Suffix++); } while (Names.Contains(Mark.Label));
	Scene->AddMarkedFrame(Mark);
	Scene->SortMarkedFrames();
	GetSequencer()->InvalidateGlobalMarkedFramesCache();
	GetSequencer()->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::MovieSceneStructureItemAdded);
}

UNarrativeSequenceMarks* FNarrativeMarkEditor::EnsureRules()
{
	if (!CanEdit()) { return nullptr; }
	auto* Sequence = CastChecked<ULevelSequence>(GetSequencer()->GetFocusedMovieSceneSequence());
	if (auto* Data = Cast<UNarrativeSequenceMarks>(Sequence->GetAssetUserDataOfClass(UNarrativeSequenceMarks::StaticClass()))) { return Data; }
	const FScopedTransaction Transaction(NSLOCTEXT("NarrativeMarks", "RulesTransaction", "Add Narrative Mark Rules"));
	Sequence->Modify();
	auto* Data = NewObject<UNarrativeSequenceMarks>(Sequence, NAME_None, RF_Transactional);
	Sequence->AddAssetUserData(Data);
	return Data;
}

void FNarrativeMarkEditor::OpenRules()
{
	if (auto* Data = EnsureRules())
	{
		FModuleManager::LoadModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor")).CreateFloatingDetailsView({ Data }, false);
	}
}

void FNarrativeMarkEditor::OpenCameraBlendOut()
{
	if (!CanEdit()) { return; }
	auto* Sequence = CastChecked<ULevelSequence>(GetSequencer()->GetFocusedMovieSceneSequence());
	auto* Data = Sequence->GetAssetUserData<UNarrativeSequenceCameraBlend>();
	if (!Data)
	{
		const FScopedTransaction Transaction(NSLOCTEXT("NarrativeSequence", "AddCameraBlendOut", "Add Dialogue Camera Blend Out Settings"));
		Sequence->Modify();
		Data = NewObject<UNarrativeSequenceCameraBlend>(Sequence, NAME_None, RF_Transactional);
		Sequence->AddAssetUserData(Data);
	}
	FModuleManager::LoadModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor")).CreateFloatingDetailsView({ Data }, false);
}
