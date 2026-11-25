// Copyright Ironic Studio. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Sequence/NarrativeMarkEditor.h"
#include "Sequence/DialogueSequenceSpeakerIdEditor.h"
#include "Sequence/SNarrativeMarkProperties.h"
#include "Narrative/Sequence/NarrativeSequenceMarks.h"
#include "Narrative/Sequence/MovieSceneDialogueSubtitleTrack.h"
#include "Narrative/Sequence/NarrativeSequenceSpeakers.h"
#include "Nodes/NarrativeCutsceneNodeInfo.h"
#include "NarrativeSystemComponent.h"
#include "ISequencerModule.h"
#include "ISequencerSection.h"
#include "ISequencerTrackEditor.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "Framework/MultiBox/MultiBox.h"
#include "UObject/StructOnScope.h"
#include "LevelSequence.h"
#include "Bindings/MovieSceneReplaceableActorBinding.h"
#include "MovieScene.h"
#include "MovieSceneBindingReferences.h"
#include "Editor.h"
#include "ScopedTransaction.h"
#include "IDetailTreeNode.h"
#include "IPropertyRowGenerator.h"
#include "PropertyEditorModule.h"
#include "PropertyHandle.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/SWindow.h"

namespace MarkEditorTests
{
	TSharedPtr<IDetailTreeNode> FindNode(const TArray<TSharedRef<IDetailTreeNode>>& Nodes, FName Name)
	{
		for (const auto& Node : Nodes)
		{
			if (Node->GetNodeName() == Name) { return Node; }
			TArray<TSharedRef<IDetailTreeNode>> Children;
			Node->GetChildren(Children, true);
			if (auto Result = FindNode(Children, Name)) { return Result; }
		}
		return nullptr;
	}

	TSharedPtr<SWidget> FindWidget(const TSharedPtr<SWidget>& Widget, FName Type, FName Tag = NAME_None)
	{
		if (!Widget) { return nullptr; }
		if (Widget->GetType() == Type && (Tag.IsNone() || Widget->GetTag() == Tag)) { return Widget; }
		FChildren* Children = Widget->GetChildren();
		for (int32 Index = 0; Children && Index < Children->Num(); ++Index)
		{
			if (auto Result = FindWidget(Children->GetChildAt(Index), Type, Tag)) { return Result; }
		}
		return nullptr;
	}

	bool HasWidget(const TSharedPtr<SWidget>& Widget, FName Type) { return FindWidget(Widget, Type).IsValid(); }

}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSequenceSpeakerSlotsDetailsTest, "IronicRPG.Narrative.Editor.SequenceSpeakerSlotsDetails",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSequenceSpeakerSlotsDetailsTest::RunTest(const FString&)
{
	using namespace MarkEditorTests;
	TStrongObjectPtr<ULevelSequence> Sequence(NewObject<ULevelSequence>(GetTransientPackage(), NAME_None, RF_Transactional));
	Sequence->Initialize();
	auto* Scene = Sequence->GetMovieScene();
	for (const FName Tag : { FName(TEXT("Speaker.Guide")), FName(TEXT("Speaker.Messenger")) })
	{
		const FGuid Binding = Scene->AddSpawnable(Tag.ToString(), *GetMutableDefault<AActor>());
		Scene->TagBinding(Tag, UE::MovieScene::FFixedObjectBindingID(Binding, MovieSceneSequenceID::Root));
	}
	Scene->AddNewBindingTag(TEXT("Camera.Main"));
	TStrongObjectPtr<UNarrativeCutsceneNodeInfo> Info(NewObject<UNarrativeCutsceneNodeInfo>());
	Info->Cutscene = Sequence.Get();
	const auto Rows = FModuleManager::LoadModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor"))
		.CreatePropertyRowGenerator(FPropertyRowGeneratorArgs());
	Rows->SetObjects({ Info.Get() });
	const auto& Roots = Rows->GetRootTreeNodes();
	const auto Category = FindNode(Roots, TEXT("Sequence Speakers"));
	if (!TestTrue(TEXT("Play Sequence details exposes the Sequence Speakers category"), Category.IsValid())) { return false; }
	TArray<TSharedRef<IDetailTreeNode>> Children;
	Category->GetChildren(Children, true);
	int32 Pickers = 0;
	for (const auto& Row : Children)
	{
		if (HasWidget(Row->CreateNodeWidgets().ValueWidget, TEXT("SComboButton"))) { ++Pickers; }
	}
	TestEqual(TEXT("Only declared Speaker slots receive dropdown rows"), Pickers, 2);
	TestFalse(TEXT("The raw map is hidden"), FindNode(Roots, TEXT("SpeakerAssignments")).IsValid());
	TestTrue(TEXT("Opening Details does not author a mapping"), Info->SpeakerAssignments.IsEmpty());

	auto* Track = Scene->AddTrack<UMovieSceneDialogueSubtitleTrack>();
	auto* Clip = CastChecked<UMovieSceneDialogueSubtitleSection>(Track->CreateNewSection());
	Track->AddSection(*Clip);
	Rows->SetObjects({ Clip });
	const auto& SubtitleRoots = Rows->GetRootTreeNodes();
	const auto LocalId = FindNode(SubtitleRoots, GET_MEMBER_NAME_CHECKED(FDialogueSequenceSubtitle, SequenceSpeakerId));
	TestTrue(TEXT("Subtitle details exposes the editable local ID"), LocalId.IsValid());
	if (LocalId)
	{
		const auto Widget = LocalId->CreateNodeWidgets().ValueWidget;
		TestTrue(TEXT("The subtitle ID can be typed or picked"), HasWidget(Widget, TEXT("SEditableTextBox")) && HasWidget(Widget, TEXT("SComboButton")));
	}
	TestFalse(TEXT("The old Character ID is hidden on subtitle clips"), FindNode(SubtitleRoots, GET_MEMBER_NAME_CHECKED(FDialogueSequenceSubtitle, SpeakerId)).IsValid());
	TestFalse(TEXT("The old Speaker Guid is hidden on subtitle clips"), FindNode(SubtitleRoots, GET_MEMBER_NAME_CHECKED(FDialogueSequenceSubtitle, SpeakerGuid)).IsValid());
	TestNull(TEXT("Opening subtitle properties does not attach a table"), UNarrativeSequenceSpeakers::Find(Sequence.Get()));

	const FName Hero(TEXT("Hero"));
	const FGuid Binding = Scene->AddPossessable(TEXT("Hero"), AActor::StaticClass());
	auto* Replaceable = NewObject<UMovieSceneReplaceableActorBinding>(Scene);
	static_cast<UMovieSceneSequence*>(Sequence.Get())->GetBindingReferences()->AddOrReplaceBinding(Binding, Replaceable, 0);
	auto* SpeakerTable = UNarrativeSequenceSpeakers::FindOrCreate(*Sequence);
	SpeakerTable->Bindings.Reset();
	SpeakerTable->Bindings.Add(Hero, Binding);
	FMenuBuilder ActorMenu(true, nullptr);
	DialogueSequenceSpeakerIdEditor::AddBindingPicker(ActorMenu, *Sequence, Binding);
	const auto* EditCommand = ActorMenu.GetMultiBox()->GetBlocks().FindByPredicate([](const auto& Block)
	{
		return Block->GetDirectActions().ExecuteAction.IsBound();
	});
	if (!TestTrue(TEXT("Replaceable exposes a menu command to open a dedicated ID editor"), EditCommand != nullptr)) { return false; }
	auto& Slate = FSlateApplication::Get();
	const auto ExistingWindows = Slate.GetTopLevelWindows();
	(*EditCommand)->GetDirectActions().ExecuteAction.Execute();
	const auto* Opened = Slate.GetTopLevelWindows().FindByPredicate([&ExistingWindows](const auto& Window) { return !ExistingWindows.Contains(Window); });
	if (!TestTrue(TEXT("The command opens a separate editor window"), Opened != nullptr)) { return false; }
	const TSharedRef<SWindow> Dialog = *Opened;
	const auto Input = StaticCastSharedPtr<SEditableTextBox>(FindWidget(Dialog, TEXT("SEditableTextBox")));
	const auto Apply = StaticCastSharedPtr<SButton>(FindWidget(Dialog, TEXT("SButton"), TEXT("ApplySequenceSpeakerId")));
	if (!TestTrue(TEXT("The editor exposes a field and explicit Apply button"), Input.IsValid() && Apply.IsValid()))
	{
		Dialog->RequestDestroyWindow();
		return false;
	}
	const FName Leader(TEXT("Leader"));
	Input->SetText(FText::FromName(Leader));
	const auto* Table = UNarrativeSequenceSpeakers::Find(Sequence.Get());
	TestEqual(TEXT("Editing text does not alter the saved ID before Apply"), Table->Bindings.FindRef(Hero), Binding);
	Apply->SimulateClick();
	TestEqual(TEXT("Apply persists the entered ID to the Replaceable binding"), Table->Bindings.FindRef(Leader), Binding);
	TestFalse(TEXT("The previous ID is no longer bound to this Actor"), Table->Bindings.FindRef(Hero).IsValid());
	GEditor->UndoTransaction();
	TestEqual(TEXT("One Undo restores the previous assignment"), Table->Bindings.FindRef(Hero), Binding);

	Rows->SetObjects({ Info.Get() });
	const auto ReplaceableCategory = FindNode(Rows->GetRootTreeNodes(), TEXT("Sequence Speakers"));
	if (!TestTrue(TEXT("Replaceable speaker settings appear in Details"), ReplaceableCategory.IsValid())) { return false; }
	TArray<TSharedRef<IDetailTreeNode>> ReplaceableRows;
	ReplaceableCategory->GetChildren(ReplaceableRows, true);
	int32 ComboBoxes = 0;
	int32 TextBoxes = 0;
	for (const auto& Row : ReplaceableRows)
	{
		const auto Widget = Row->CreateNodeWidgets().ValueWidget;
		if (HasWidget(Widget, TEXT("SComboButton"))) { ++ComboBoxes; }
		if (HasWidget(Widget, TEXT("SEditableTextBox"))) { ++TextBoxes; }
	}
	TestEqual(TEXT("Replaceable has only the Dialogue Speaker selector"), ComboBoxes, 1);
	TestEqual(TEXT("Replaceable has no Actor source settings"), TextBoxes, 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeMarkDeletionUndoTest, "IronicRPG.Narrative.Editor.MarkDeletionUndo",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeMarkDeletionUndoTest::RunTest(const FString&)
{
	TStrongObjectPtr<ULevelSequence> Sequence(NewObject<ULevelSequence>(GetTransientPackage(), NAME_None, RF_Transactional));
	Sequence->Initialize();
	auto* Scene = Sequence->GetMovieScene();
	Scene->SetFlags(RF_Transactional);
	Scene->SetPlaybackRange(0, 240);
	FMovieSceneMarkedFrame Start(FFrameNumber(12));
	Start.Label = TEXT("Start");
	FMovieSceneMarkedFrame End(FFrameNumber(120));
	End.Label = TEXT("End");
	Scene->AddMarkedFrame(Start);
	Scene->AddMarkedFrame(End);
	auto* Rules = NewObject<UNarrativeSequenceMarks>(Sequence.Get(), NAME_None, RF_Transactional);
	Rules->Rules.Add({ TEXT("Start"), NAME_None, true });
	Rules->Rules.Add({ TEXT("End"), TEXT("Start"), true });
	Sequence->AddAssetUserData(Rules);
	FSequencerInitParams Params;
	Params.RootSequence = Sequence.Get();
	Params.ViewParams.UniqueName = TEXT("NarrativeMarkDeletionUndo");
	const auto Sequencer = FModuleManager::LoadModuleChecked<ISequencerModule>(TEXT("Sequencer")).CreateSequencer(Params);
	{
		const FScopedTransaction Delete(FText::FromString(TEXT("Delete Marked Frame")));
		Scene->Modify();
		Scene->DeleteMarkedFrame(Scene->FindMarkedFrameByLabel(TEXT("Start")));
		Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::MovieSceneStructureItemsChanged);
	}
	const auto CheckRemainingRule = [&]()
	{
		return Rules->Rules.Num() == 1 && Rules->Rules[0].MarkID == TEXT("End") && Rules->Rules[0].JumpToMarkID.IsNone() &&
			Rules->Rules[0].bAdvanceDialogueOnReach;
	};
	TestTrue(TEXT("Deletion cleans its rule and the surviving jump in the native transaction"), CheckRemainingRule());
	GEditor->UndoTransaction();
	TestTrue(TEXT("Undo restores the mark and its rules"), Scene->GetMarkedFrames().Num() == 2 && Rules->Rules.Num() == 2 &&
		Rules->Rules[1].JumpToMarkID == TEXT("Start"));
	GEditor->RedoTransaction();
	TestTrue(TEXT("Redo deletes the mark and clears the same references"), Scene->GetMarkedFrames().Num() == 1 && CheckRemainingRule());
	Sequencer->Close();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeMarkAuthoringTest, "IronicRPG.Narrative.Editor.MarkAuthoringUndo",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeMarkAuthoringTest::RunTest(const FString&)
{
	TStrongObjectPtr<ULevelSequence> Sequence(NewObject<ULevelSequence>(GetTransientPackage(), NAME_None, RF_Transactional));
	Sequence->Initialize();
	auto* Scene = Sequence->GetMovieScene();
	Scene->SetFlags(RF_Transactional);
	Scene->SetTickResolutionDirectly(FFrameRate(24, 1));
	Scene->SetPlaybackRange(0, 240);
	FSequencerInitParams Params;
	Params.RootSequence = Sequence.Get();
	Params.ViewParams.UniqueName = TEXT("NarrativeMarkAutomation");
	const auto Sequencer = FModuleManager::LoadModuleChecked<ISequencerModule>(TEXT("Sequencer")).CreateSequencer(Params);
	const auto Editor = MakeShared<FNarrativeMarkEditor>(Sequencer);
	Editor->AddNarrativeMark();
	if (!TestEqual(TEXT("Command creates one native point"), Scene->GetMarkedFrames().Num(), 1)) { Sequencer->Close(); return false; }
	TestEqual(TEXT("Generated ID"), Scene->GetMarkedFrames()[0].Label, FString(TEXT("Mark_1")));
	TestEqual(TEXT("No range track created"), Scene->GetTracks().Num(), 0);
	GEditor->UndoTransaction();
	TestEqual(TEXT("One Undo removes point"), Scene->GetMarkedFrames().Num(), 0);
	GEditor->RedoTransaction();
	TestEqual(TEXT("One Redo restores point"), Scene->GetMarkedFrames().Num(), 1);
	Sequencer->SetLocalTimeDirectly(FFrameTime(48));
	Editor->AddNarrativeMark();
	TestEqual(TEXT("New playhead point"), Scene->GetMarkedFrames().Num(), 2);
	TestEqual(TEXT("Unique ID"), Scene->GetMarkedFrames()[1].Label, FString(TEXT("Mark_2")));
	auto* Data = Editor->EnsureRules();
	if (!TestNotNull(TEXT("Rules attached to LS"), Data)) { Sequencer->Close(); return false; }
	GEditor->UndoTransaction();
	TestNull(TEXT("One Undo removes rules attachment"), Sequence->GetAssetUserDataOfClass(UNarrativeSequenceMarks::StaticClass()));
	GEditor->RedoTransaction();
	TestEqual(TEXT("One Redo restores rules"), Sequence->GetAssetUserDataOfClass(UNarrativeSequenceMarks::StaticClass()),
	 static_cast<UAssetUserData*>(Data));
	{
	 const FScopedTransaction Edit(FText::FromString(TEXT("Edit Narrative Mark Rule")));
	 Data->Modify();
	 auto& Rule = Data->Rules.AddDefaulted_GetRef();
	 Rule.MarkID = TEXT("Mark_2");
	 Rule.JumpToMarkID = TEXT("Mark_1");
	 Rule.bAdvanceDialogueOnReach = true;
	}
	GEditor->UndoTransaction();
	TestEqual(TEXT("One Undo removes rule"), Data->Rules.Num(), 0);
	GEditor->RedoTransaction();
	TestEqual(TEXT("One Redo restores rule"), Data->Rules.Num(), 1);
	Scene->SetReadOnly(true);
	Sequencer->SetLocalTimeDirectly(FFrameTime(96));
	Editor->AddNarrativeMark();
	TestEqual(TEXT("Read-only LS rejects edits"), Scene->GetMarkedFrames().Num(), 2);
	Scene->SetReadOnly(false);
	Scene->SetMarkedFramesLocked(true);
	Editor->AddNarrativeMark();
	TestEqual(TEXT("Locked native marks reject edits"), Scene->GetMarkedFrames().Num(), 2);
	Scene->SetMarkedFramesLocked(false);
	TStrongObjectPtr<ULevelSequence> Copy(DuplicateObject<ULevelSequence>(Sequence.Get(), GetTransientPackage()));
	TestEqual(TEXT("Native points survive duplication"), Copy->GetMovieScene()->GetMarkedFrames().Num(), 2);
	auto* CopiedRules = Cast<UNarrativeSequenceMarks>(Copy->GetAssetUserDataOfClass(UNarrativeSequenceMarks::StaticClass()));
	TestTrue(TEXT("Same-asset rules survive duplication"), CopiedRules && CopiedRules->GetOuter() == Copy.Get() &&
	 CopiedRules->Rules.Num() == 1 && CopiedRules->Rules[0].JumpToMarkID == TEXT("Mark_1"));
	Sequencer->Close();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeMarkPickerTest, "IronicRPG.Narrative.Editor.MarkPickerFromAsset",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeMarkPickerTest::RunTest(const FString&)
{
	using namespace MarkEditorTests;
	TStrongObjectPtr<ULevelSequence> A(NewObject<ULevelSequence>());
	TStrongObjectPtr<ULevelSequence> B(NewObject<ULevelSequence>());
	auto Add = [](ULevelSequence* Sequence, const TCHAR* Name)
	{
	 Sequence->Initialize();
	 Sequence->GetMovieScene()->SetPlaybackRange(0, 24000);
	 FMovieSceneMarkedFrame Mark(FFrameNumber(0));
	 Mark.Label = Name;
	 Sequence->GetMovieScene()->AddMarkedFrame(Mark);
	};
	Add(A.Get(), TEXT("Intro"));
	Add(B.Get(), TEXT("OtherSequence"));
	TStrongObjectPtr<UNarrativeCutsceneNodeInfo> Info(NewObject<UNarrativeCutsceneNodeInfo>(GetTransientPackage(), NAME_None, RF_Transactional));
	Info->Cutscene = A.Get();
	auto& PropertyEditor = FModuleManager::LoadModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor"));
	const auto Rows = PropertyEditor.CreatePropertyRowGenerator(FPropertyRowGeneratorArgs());
	Rows->SetObjects({ Info.Get() });
	const auto Node = FindNode(Rows->GetRootTreeNodes(), TEXT("StartMarkID"));
	if (!TestTrue(TEXT("Start Mark field visible"), Node.IsValid())) { return false; }
	const auto Handle = Node->CreatePropertyHandle();
	TestTrue(TEXT("Mark ID uses native selection widget"), HasWidget(Node->CreateNodeWidgets().ValueWidget, TEXT("SPropertyEditorCombo")));
	TArray<FString> Options;
	TArray<FText> Tips;
	TArray<bool> Restricted;
	auto Refresh = [&]()
	{
	 Options.Reset(); Tips.Reset(); Restricted.Reset();
	 Handle->GeneratePossibleValues(Options, Tips, Restricted, nullptr);
	};
	Refresh();
	TestTrue(TEXT("Assigned LS supplies Mark choices"), Options.Contains(TEXT("Intro")) && Options.Contains(TEXT("None")));
	auto Marks = A->GetMovieScene()->GetMarkedFrames();
	A->GetMovieScene()->DeleteMarkedFrames();
	Marks[0].Label = TEXT("Renamed");
	A->GetMovieScene()->AddMarkedFrame(Marks[0]);
	Refresh();
	TestTrue(TEXT("Native rename refreshes dropdown"), Options.Contains(TEXT("Renamed")) && !Options.Contains(TEXT("Intro")));
	Info->Cutscene = B.Get();
	Refresh();
	TestTrue(TEXT("LS change refreshes dropdown"), Options.Contains(TEXT("OtherSequence")) && !Options.Contains(TEXT("Renamed")));
	Info->Cutscene = A.Get();
	TestEqual(TEXT("Selecting writes Start Mark"), Handle->SetValue(FName(TEXT("Renamed"))), FPropertyAccess::Success);
	GEditor->UndoTransaction();
	TestTrue(TEXT("One Undo clears selection"), Info->StartMarkID.IsNone());
	GEditor->RedoTransaction();
	TestEqual(TEXT("One Redo restores selection"), Info->StartMarkID, FName(TEXT("Renamed")));
	for (const TCHAR* Hidden : { TEXT("StartSection"), TEXT("PlaybackSection"), TEXT("IdleLoopSection"), TEXT("CompletionBehavior"),
	 TEXT("IdleLoopStartFrame"), TEXT("IdleLoopEndFrame") })
	{
	 TestFalse(TEXT("Range authoring fields retired"), FindNode(Rows->GetRootTreeNodes(), Hidden).IsValid());
	  TestNull(TEXT("Retired sequence properties are removed from reflection"), FindFProperty<FProperty>(Info->GetClass(), Hidden));
	}
	auto* Data = NewObject<UNarrativeSequenceMarks>(A.Get());
	A->AddAssetUserData(Data);
	Data->Rules.AddDefaulted();
	const auto RuleRows = PropertyEditor.CreatePropertyRowGenerator(FPropertyRowGeneratorArgs());
	RuleRows->SetObjects({ Data });
	const auto RuleNode = FindNode(RuleRows->GetRootTreeNodes(), TEXT("Rules"));
	if (!TestTrue(TEXT("Rules array editable"), RuleNode.IsValid())) { return false; }
	const auto Item = RuleNode->CreatePropertyHandle()->AsArray()->GetElement(0);
	for (const TCHAR* Field : { TEXT("MarkID"), TEXT("JumpToMarkID") })
	{
	 Options.Reset(); Tips.Reset(); Restricted.Reset();
	 Item->GetChildHandle(Field)->GeneratePossibleValues(Options, Tips, Restricted, nullptr);
	 TestTrue(TEXT("Nested rule selectors resolve same LS native labels"),
	  Options.Contains(TEXT("Renamed")) && Options.Contains(TEXT("None")) && !Options.Contains(TEXT("OtherSequence")));
	}
	RuleRows->SetObjects({});
	Rows->SetObjects({});
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeMarkSequenceTabTest, "IronicRPG.Narrative.Editor.MarkSequenceTabReopen",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeMarkSequenceTabTest::RunTest(const FString&)
{
	TStrongObjectPtr<ULevelSequence> Sequence(NewObject<ULevelSequence>(GetTransientPackage(), NAME_None, RF_Transactional));
	Sequence->Initialize();
	auto* Scene = Sequence->GetMovieScene();
	Scene->SetPlaybackRange(0, 24000);
	auto* Track = Scene->AddTrack<UMovieSceneDialogueSubtitleTrack>();
	auto* Section = CastChecked<UMovieSceneDialogueSubtitleSection>(Track->CreateNewSection());
	Section->Subtitle.Text = FText::FromString(TEXT("Subtitle sections remain supported"));
	Section->SetRange(TRange<FFrameNumber>(6000, 12000));
	Track->AddSection(*Section);
	FMovieSceneMarkedFrame NativeMark(FFrameNumber(6000));
	NativeMark.Label = TEXT("ActualMark");
	Scene->AddMarkedFrame(NativeMark);
	auto* Rules = NewObject<UNarrativeSequenceMarks>(Sequence.Get());
	Sequence->AddAssetUserData(Rules);
	auto& Rule = Rules->Rules.AddDefaulted_GetRef();
	Rule.MarkID = TEXT("ActualMark");
	Rule.bAdvanceDialogueOnReach = true;
	for (int32 Index = 0; Index < 2; ++Index)
	{
		FSequencerInitParams Params;
		Params.RootSequence = Sequence.Get();
		Params.ViewParams.UniqueName = TEXT("NarrativeMarkSequenceTabAutomation");
		const auto Sequencer = FModuleManager::LoadModuleChecked<ISequencerModule>(TEXT("Sequencer")).CreateSequencer(Params);
		const auto Editor = Sequencer->GetTrackEditor(Track);
		if (!TestTrue(TEXT("Subtitle track still has its renderer"), Editor.IsValid())) { Sequencer->Close(); return false; }
		TestEqual(TEXT("Subtitle section retained across reopening"), Track->GetAllSections().Num(), 1);
		TestEqual(TEXT("Subtitle content retained"), Section->Subtitle.Text.ToString(), FString(TEXT("Subtitle sections remain supported")));
		FDialogueSequenceMarkPlan Plan;
		FString Diagnostic;
		TestTrue(TEXT("Native marks resolve after reopening"), UNarrativeSequenceMarks::BuildPlan(Sequence.Get(), TEXT("ActualMark"), Plan, Diagnostic));
		TestEqual(TEXT("Native point remains the playback entry"), Plan.StartFrame, 6000);
		TestTrue(TEXT("Mark notification retained"), Plan.Marks.Num() == 1 && Plan.Marks[0].bAdvance);
		Sequencer->Close();
	}
	TestNull(TEXT("Retired Narrative Sections class is removed"),
		FindObject<UClass>(nullptr, TEXT("/Script/NarrativeSystemRuntime.MovieSceneNarrativeSectionTrack")));
	TestNull(TEXT("Retired range section class is removed"),
		FindObject<UClass>(nullptr, TEXT("/Script/NarrativeSystemRuntime.MovieSceneNarrativeSection")));
	TestNull(TEXT("Retired completion enum is removed"),
		FindObject<UEnum>(nullptr, TEXT("/Script/NarrativeSystemRuntime.EDialogueSequenceCompletionBehavior")));
	TestNull(TEXT("Retired Section query is removed"),
		UNarrativeSystemComponent::StaticClass()->FindFunctionByName(TEXT("GetActiveSequenceSection")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeMarkDetailsGroupingTest, "IronicRPG.Narrative.Editor.MarkDetailsGrouping",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeMarkDetailsGroupingTest::RunTest(const FString&)
{
	using namespace MarkEditorTests;
	TStrongObjectPtr<ULevelSequence> A(NewObject<ULevelSequence>(GetTransientPackage(), NAME_None, RF_Transactional));
	TStrongObjectPtr<ULevelSequence> B(NewObject<ULevelSequence>(GetTransientPackage(), NAME_None, RF_Transactional));
	TArray<TSharedPtr<ISequencer>> Editors;
	for (auto* Sequence : { A.Get(), B.Get() })
	{
		Sequence->Initialize();
		Sequence->GetMovieScene()->SetPlaybackRange(0, 24000);
		FMovieSceneMarkedFrame Mark(FFrameNumber(0));
		Mark.Label = TEXT("SharedLabel");
		Sequence->GetMovieScene()->AddMarkedFrame(Mark);
		FSequencerInitParams Params;
		Params.RootSequence = Sequence;
		Params.ViewParams.UniqueName = TEXT("NarrativeMarkDetailsGroupingAutomation");
		Editors.Add(FModuleManager::LoadModuleChecked<ISequencerModule>(TEXT("Sequencer")).CreateSequencer(Params));
	}
	auto* Memory = const_cast<FMovieSceneMarkedFrame*>(&B->GetMovieScene()->GetMarkedFrames()[0]);
	const auto Scope = MakeShared<FStructOnScope>(FMovieSceneMarkedFrame::StaticStruct(), reinterpret_cast<uint8*>(Memory));
	const auto Rows = FModuleManager::LoadModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor"))
		.CreatePropertyRowGenerator(FPropertyRowGeneratorArgs());
	Rows->SetStructure(Scope);
	const auto& Roots = Rows->GetRootTreeNodes();
	const auto Category = FindNode(Roots, TEXT("Marked Frame"));
	bool bFound = TestTrue(TEXT("Native Marked Frame category exists"), Category.IsValid());
	if (Category)
	{
		TArray<TSharedRef<IDetailTreeNode>> Children;
		Category->GetChildren(Children, true);
		TestTrue(TEXT("Native Label remains in the same category"), FindNode(Children, TEXT("Label")).IsValid());
		const auto Group = FindNode(Children, TEXT("Narrative"));
		bFound &= TestTrue(TEXT("Narrative is a child of Marked Frame, not an outside menu section"), Group.IsValid());
		if (Group)
		{
			TArray<TSharedRef<IDetailTreeNode>> GroupChildren;
			Group->GetChildren(GroupChildren, true);
			const auto RuleRow = FindNode(GroupChildren, TEXT("NarrativeMarkProperties"));
			bFound &= TestTrue(TEXT("Both controls are contained by the Narrative subgroup"), RuleRow.IsValid());
			if (RuleRow)
			{
				const auto Widget = FindWidget(RuleRow->CreateNodeWidgets().WholeRowWidget, TEXT("SNarrativeMarkProperties"));
				bFound &= TestTrue(TEXT("Native struct Details builds the real editing widget"), Widget.IsValid());
				if (Widget)
				{
					TestTrue(TEXT("Jump and notification controls remain available"),
						HasWidget(Widget, TEXT("SComboButton")) && HasWidget(Widget, TEXT("SCheckBox")));
					TestNull(TEXT("Opening native Details does not attach data"),
						B->GetAssetUserDataOfClass(UNarrativeSequenceMarks::StaticClass()));
					TestTrue(TEXT("Edit rule through the native Details widget"),
						StaticCastSharedPtr<SNarrativeMarkProperties>(Widget)->SetAdvanceDialogue(true));
					TestNotNull(TEXT("The actual displayed LS receives its rule"),
						B->GetAssetUserDataOfClass(UNarrativeSequenceMarks::StaticClass()));
					TestNull(TEXT("Another LS with an identical label is untouched"),
						A->GetAssetUserDataOfClass(UNarrativeSequenceMarks::StaticClass()));
				}
			}
		}
	}
	for (const auto& Root : Roots)
	{
		TestFalse(TEXT("No independent top-level Narrative category"), Root->GetNodeName() == TEXT("Narrative"));
	}
	// An unrelated standalone copy must not acquire controls for a different asset just because its label matches.
	const auto Copy = MakeShared<FStructOnScope>(FMovieSceneMarkedFrame::StaticStruct());
	*reinterpret_cast<FMovieSceneMarkedFrame*>(Copy->GetStructMemory()) = *Memory;
	Rows->SetStructure(Copy);
	TestFalse(TEXT("Standalone mark copies remain native-only"), FindNode(Rows->GetRootTreeNodes(), TEXT("Narrative")).IsValid());
	Rows->SetStructure(TSharedPtr<FStructOnScope>());
	for (const auto& Editor : Editors) { Editor->Close(); }
	return bFound;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeMarkPropertyEditingTest, "IronicRPG.Narrative.Editor.MarkPropertyEditingUndo",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeMarkPropertyEditingTest::RunTest(const FString&)
{
	TStrongObjectPtr<ULevelSequence> Sequence(NewObject<ULevelSequence>(GetTransientPackage(), NAME_None, RF_Transactional));
	Sequence->Initialize();
	auto* Scene = Sequence->GetMovieScene();
	Scene->SetPlaybackRange(0, 24000);
	for (auto Pair : { TPair<const TCHAR*, int32>(TEXT("Intro"), 0), TPair<const TCHAR*, int32>(TEXT("End"), 12000) })
	{
		FMovieSceneMarkedFrame Mark(FFrameNumber(Pair.Value));
		Mark.Label = Pair.Key;
		Scene->AddMarkedFrame(Mark);
	}
	FSequencerInitParams Params;
	Params.RootSequence = Sequence.Get();
	Params.ViewParams.UniqueName = TEXT("NarrativeMarkPropertyEditingAutomation");
	const auto Sequencer = FModuleManager::LoadModuleChecked<ISequencerModule>(TEXT("Sequencer")).CreateSequencer(Params);
	const auto Widget = SNew(SNarrativeMarkProperties, Sequencer, TEXT("End"));
	TestTrue(TEXT("Named native point is editable"), Widget->CanEdit());
	TestTrue(TEXT("Real properties contain jump selector and notification checkbox"),
		MarkEditorTests::HasWidget(Widget, TEXT("SComboButton")) && MarkEditorTests::HasWidget(Widget, TEXT("SCheckBox")));
	TestTrue(TEXT("No-op default edit succeeds"), Widget->SetJumpTarget(NAME_None));
	TestNull(TEXT("No-op does not attach data"), Sequence->GetAssetUserDataOfClass(UNarrativeSequenceMarks::StaticClass()));
	TestTrue(TEXT("Choose same-LS jump target"), Widget->SetJumpTarget(TEXT("Intro")));
	TestEqual(TEXT("Selected value appears in properties"), Widget->GetJumpTarget(), FName(TEXT("Intro")));
	GEditor->UndoTransaction();
	TestNull(TEXT("One Undo removes new rule attachment"), Sequence->GetAssetUserDataOfClass(UNarrativeSequenceMarks::StaticClass()));
	TestTrue(TEXT("Widget reads current data after Undo"), Widget->GetJumpTarget().IsNone());
	GEditor->RedoTransaction();
	TestEqual(TEXT("One Redo restores target"), Widget->GetJumpTarget(), FName(TEXT("Intro")));
	TestTrue(TEXT("Notification toggle is editable"), Widget->SetAdvanceDialogue(true));
	GEditor->UndoTransaction();
	TestFalse(TEXT("One Undo restores notification only"), Widget->GetAdvanceDialogue());
	TestEqual(TEXT("Jump stays intact"), Widget->GetJumpTarget(), FName(TEXT("Intro")));
	GEditor->RedoTransaction();
	FDialogueSequenceMarkPlan Plan;
	FString Diagnostic;
	TestTrue(TEXT("Widget writes the actual runtime plan data"), UNarrativeSequenceMarks::BuildPlan(Sequence.Get(), NAME_None, Plan, Diagnostic));
	TestEqual(TEXT("End jumps back to Intro"), Plan.Marks[1].JumpIndex, 0);
	TestTrue(TEXT("Notification retained in runtime plan"), Plan.Marks[1].bAdvance);
	TestFalse(TEXT("Self jump is not authorable"), Widget->SetJumpTarget(TEXT("End")));
	TestFalse(TEXT("Missing target rejected"), Widget->SetJumpTarget(TEXT("Unknown")));
	Scene->SetReadOnly(true);
	TestFalse(TEXT("Read-only LS disables properties"), Widget->CanEdit());
	TestFalse(TEXT("Read-only LS rejects changes"), Widget->SetAdvanceDialogue(false));
	Scene->SetReadOnly(false);
	Scene->SetMarkedFramesLocked(true);
	TestFalse(TEXT("Locked native marks reject changes"), Widget->SetJumpTarget(NAME_None));
	Scene->SetMarkedFramesLocked(false);
	Scene->DeleteMarkedFrame(1);
	TestFalse(TEXT("Deleted source never edits a different point"), Widget->SetAdvanceDialogue(false));
	TestTrue(TEXT("Existing notification remains intact"), Widget->GetAdvanceDialogue());
	Sequencer->Close();
	return true;
}

#endif
