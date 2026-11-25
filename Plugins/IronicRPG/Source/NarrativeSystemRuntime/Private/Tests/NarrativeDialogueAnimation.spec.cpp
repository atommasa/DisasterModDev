// Copyright Ironic Studio. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "Tests/NarrativeRuntimeTestTypes.h"
#include "Nodes/NarrativeDialogueNodeInfo.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Engine/SkeletalMesh.h"
#include "GameFramework/Character.h"
#include "GameFramework/PlayerController.h"
#include "Misc/AutomationTest.h"
#include "UObject/StrongObjectPtr.h"
#include "HAL/FileManager.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"

namespace DialogueAnimationTests
{
	struct FFixture
	{
		TStrongObjectPtr<UNarrativeRuntimeGraph> Graph{ NewObject<UNarrativeRuntimeGraph>() };
		TStrongObjectPtr<UNarrativeRuntimeGraph> Previous{ GetDefault<UNarrativeRuntimeTestDialogue>()->TestGraph };
		TStrongObjectPtr<UNarrativeRuntimeObserver> Observer{ NewObject<UNarrativeRuntimeObserver>() };
		TStrongObjectPtr<UAnimMontage> Montage;
		UWorld* World = nullptr;
		ACharacter* Character = nullptr;
		APlayerController* Controller = nullptr;
		UNarrativeSystemComponent* Component = nullptr;
		FGuid Speaker = FGuid::NewGuid();

		FFixture()
		{
			const auto Values = UWorld::InitializationValues().AllowAudioPlayback(false).CreatePhysicsScene(true)
				.CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false).CreateFXSystem(false);
			World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &Values);
			GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
			Controller = World->SpawnActor<APlayerController>();
			Character = World->SpawnActor<ACharacter>();
			Character->GetMesh()->SetSkeletalMeshAsset(LoadObject<USkeletalMesh>(nullptr,
				TEXT("/Game/Characters/Mannequins/Meshes/SKM_Quinn.SKM_Quinn")));
			Character->GetMesh()->SetAnimInstanceClass(UAnimInstance::StaticClass());
			Controller->Possess(Character);
			Component = NewObject<UNarrativeSystemComponent>(Controller);
			Controller->AddInstanceComponent(Component);
			Component->RegisterComponent();
			Observer->Component = Component;
			Component->OnLinePresented.AddDynamic(Observer.Get(), &UNarrativeRuntimeObserver::Line);
			Component->OnLinePresentationCleared.AddDynamic(Observer.Get(), &UNarrativeRuntimeObserver::LineCleared);
			Component->OnDialogueEnded.AddDynamic(Observer.Get(), &UNarrativeRuntimeObserver::Ended);
			auto* Original = LoadObject<UAnimMontage>(nullptr,
				TEXT("/Game/Characters/Mannequins/Animations/Quinn/AM_Stretching.AM_Stretching"));
			Montage.Reset(DuplicateObject<UAnimMontage>(Original, GetTransientPackage()));
			Montage->BlendIn.SetBlendTime(0);
			Montage->BlendOut.SetBlendTime(0);
			for (auto& Section : Montage->CompositeSections) { Section.NextSectionName = NAME_None; }
			GetMutableDefault<UNarrativeRuntimeTestDialogue>()->TestGraph = Graph.Get();
			Graph->EntryNode = Add(nullptr);
		}

		~FFixture()
		{
			Observer->OnMontageStarted = nullptr;
			Observer->OnCleared = nullptr;
			Component->StopDialogue();
			GetMutableDefault<UNarrativeRuntimeTestDialogue>()->TestGraph = Previous.Get();
			World->DestroyWorld(false);
			GEngine->DestroyWorldContext(World);
		}

		UAnimInstance* Anim() const { return Character->GetMesh()->GetAnimInstance(); }

		UNarrativeRuntimeNode* Add(UNarrativeNodeInfo* Info)
		{
			auto* Node = NewObject<UNarrativeRuntimeNode>(Graph.Get());
			Node->NodeGuid = FGuid::NewGuid();
			Node->NodeInfo = Info;
			if (Info)
			{
				Info->Rename(nullptr, Node, REN_DontCreateRedirectors | REN_NonTransactional);
				Node->InputPin = NewObject<UNarrativeRuntimePin>(Node);
				Node->InputPin->Parent = Node;
			}
			auto* Output = NewObject<UNarrativeRuntimePin>(Node);
			Output->Parent = Node;
			Node->OutputPins.Add(Output);
			Graph->Nodes.Add(Node);
			return Node;
		}

		UNarrativeRuntimeNode* Action(const TCHAR* Text = TEXT(""))
		{
			auto* Info = NewObject<UNarrativeDialogueNodeInfo>();
			Info->SpeakerGuid = Speaker;
			Info->DialogueLine.DialogueText = FText::FromString(Text);
			Info->Animation.Montage = Montage.Get();
			Info->Animation.bWaitForCompletion = true;
			Info->Animation.CancelBlendOut = 0;
			return Add(Info);
		}

		UNarrativeRuntimeNode* Line(const TCHAR* Text)
		{
			auto* Info = NewObject<UNarrativeDialogueNodeInfo>();
			Info->DialogueLine.DialogueText = FText::FromString(Text);
			return Add(Info);
		}

		void Link(UNarrativeRuntimeNode* From, UNarrativeRuntimeNode* To) { From->OutputPins[0]->Connection = To->InputPin; }
		bool Begin()
		{
			FDialogueStartContext Context;
			Context.SpeakerActors.Add(Speaker, Character);
			return Component->BeginDialogueWithContext(UNarrativeRuntimeTestDialogue::StaticClass(), Context);
		}

		void Tick(float Delta)
		{
			if (Anim()) { Anim()->TickMontageOnly(Delta); }
			FTSTicker::GetCoreTicker().Tick(0);
		}

		void CompleteAnimation()
		{
			for (int32 Index = 0; Index < FMath::CeilToInt(Montage->GetPlayLength() / 0.1f) + 30; ++Index) { Tick(0.1f); }
		}
	};
}
using namespace DialogueAnimationTests;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDialogueAnimationOnlyTest, "IronicRPG.Narrative.Animation.AnimationOnlyNaturalCompletion",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDialogueAnimationOnlyTest::RunTest(const FString&)
{
	FFixture F;
	auto* Action = F.Action();
	auto* Info = CastChecked<UNarrativeDialogueNodeInfo>(Action->NodeInfo);
	Info->Animation.PlayRate = 1.25f;
	Info->Animation.StartTime = 0.1f;
	F.Link(F.Graph->EntryNode, Action);
	F.Link(Action, F.Line(TEXT("after animation")));
	TestTrue(TEXT("An animation-only node is accepted"), F.Begin());
	TestEqual(TEXT("No dummy line is presented"), F.Observer->LineCount, 0);
	TestEqual(TEXT("Animation-only nodes wait for real completion"), F.Component->GetPlaybackState(), ENarrativePlaybackState::PlayingAnimation);
	TestTrue(TEXT("Montage actually plays on the bound speaker"), F.Anim()->Montage_IsPlaying(F.Montage.Get()));
	TestEqual(TEXT("Authored play rate applies"), F.Anim()->Montage_GetPlayRate(F.Montage.Get()), 1.25f);
	TestEqual(TEXT("Authored start time applies"), F.Anim()->Montage_GetPosition(F.Montage.Get()), 0.1f);
	TestFalse(TEXT("Manual advance cannot skip a waiting animation"), F.Component->AdvanceDialogue());
	F.CompleteAnimation();
	TestEqual(TEXT("Natural montage completion reaches the next line once"), F.Observer->LineCount, 1);
	TestEqual(TEXT("The next line is current"), F.Component->GetCurrentLine().DialogueText.ToString(), FString(TEXT("after animation")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDialogueAnimationJoinTest, "IronicRPG.Narrative.Animation.DialogueAndAnimationJoin",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDialogueAnimationJoinTest::RunTest(const FString&)
{
	FFixture F;
	auto* Action = F.Action(TEXT("speak and gesture"));
	F.Link(F.Graph->EntryNode, Action);
	F.Link(Action, F.Line(TEXT("next")));
	TestTrue(TEXT("Dialogue and animation begin together"), F.Begin());
	TestEqual(TEXT("Text is presented immediately"), F.Observer->LineCount, 1);
	TestTrue(TEXT("Animation starts alongside it"), F.Anim()->Montage_IsPlaying(F.Montage.Get()));
	TestTrue(TEXT("User commits the line"), F.Component->AdvanceDialogue());
	TestEqual(TEXT("The presenter is told to clear the previous text"), F.Observer->ClearedCount, 1);
	TestEqual(TEXT("The node still awaits its animation"), F.Component->GetPlaybackState(), ENarrativePlaybackState::PlayingAnimation);
	F.CompleteAnimation();
	TestEqual(TEXT("Both complete before the next line"), F.Observer->LineCount, 2);
	F.Component->StopDialogue();
	TestTrue(TEXT("Start the opposite completion order"), F.Begin());
	F.CompleteAnimation();
	TestEqual(TEXT("Finished animation does not auto-commit a manual line"),
		F.Component->GetPlaybackState(), ENarrativePlaybackState::WaitingForAdvance);
	TestTrue(TEXT("Line commit can now advance immediately"), F.Component->AdvanceDialogue());
	TestEqual(TEXT("The opposite order also advances exactly once"), F.Observer->LineCount, 4);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDialogueAnimationNonWaitTest, "IronicRPG.Narrative.Animation.NonWaitingAndExactCancellation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDialogueAnimationNonWaitTest::RunTest(const FString&)
{
	FFixture F;
	auto* Action = F.Action();
	CastChecked<UNarrativeDialogueNodeInfo>(Action->NodeInfo)->Animation.bWaitForCompletion = false;
	F.Link(F.Graph->EntryNode, Action);
	F.Link(Action, F.Line(TEXT("continues")));
	TestTrue(TEXT("A detached animation is accepted"), F.Begin());
	TestEqual(TEXT("Non-waiting animation immediately reaches the next line"), F.Observer->LineCount, 1);
	TestTrue(TEXT("The montage continues across nodes"), F.Anim()->Montage_IsPlaying(F.Montage.Get()));
	F.Component->StopDialogue();
	TestFalse(TEXT("Session cleanup stops its own detached montage"), F.Anim()->Montage_IsPlaying(F.Montage.Get()));
	TestTrue(TEXT("Restart for replacement ownership"), F.Begin());
	const int32 OwnedId = F.Anim()->GetActiveInstanceForMontage(F.Montage.Get())->GetInstanceID();
	F.Anim()->Montage_Play(F.Montage.Get());
	const int32 Replacement = F.Anim()->GetActiveInstanceForMontage(F.Montage.Get())->GetInstanceID();
	TestTrue(TEXT("The same asset has a different playback identity"), OwnedId != Replacement);
	F.Component->StopDialogue();
	TestTrue(TEXT("Old cleanup cannot stop the replacement"), F.Anim()->GetMontageInstanceForID(Replacement)->IsActive());
	F.Tick(0);
	TestEqual(TEXT("Late callbacks do not reach another line"), F.Observer->LineCount, 2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDialogueAnimationInterruptionTest, "IronicRPG.Narrative.Animation.InterruptionAndActorLoss",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDialogueAnimationInterruptionTest::RunTest(const FString&)
{
	FFixture F;
	auto* Action = F.Action();
	F.Link(F.Graph->EntryNode, Action);
	F.Link(Action, F.Line(TEXT("not reached")));
	TestTrue(TEXT("Start a waiting montage"), F.Begin());
	F.Anim()->Montage_Stop(0, F.Montage.Get());
	F.Tick(0.1f);
	TestEqual(TEXT("External interruption cancels rather than completes the dialogue"), F.Observer->LastReason, ENarrativeEndReason::Cancelled);
	TestEqual(TEXT("Interrupted playback never reaches the next line"), F.Observer->LineCount, 0);
	TestTrue(TEXT("Restart to test actor loss"), F.Begin());
	// The target is a scene participant here, not the pawn whose controller owns this component.
	F.Controller->UnPossess();
	TestTrue(TEXT("The test actor is destroyed"), F.World->DestroyActor(F.Character, true));
	FTSTicker::GetCoreTicker().Tick(0.01f);
	TestFalse(TEXT("Actor loss does not hang the graph"), F.Component->IsDialogueActive());
	TestEqual(TEXT("Actor loss is a failed required action"), F.Observer->LastReason, ENarrativeEndReason::Failed);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDialogueAnimationReentryTest, "IronicRPG.Narrative.Animation.SynchronousCancellationAndLineClear",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDialogueAnimationReentryTest::RunTest(const FString&)
{
	FFixture F;
	auto* Action = F.Action();
	F.Link(F.Graph->EntryNode, Action);
	F.Link(Action, F.Line(TEXT("not reached")));
	F.Anim()->OnMontageStarted.AddDynamic(F.Observer.Get(), &UNarrativeRuntimeObserver::MontageStarted);
	F.Observer->OnMontageStarted = [&F]() { F.Component->StopDialogue(); };
	TestTrue(TEXT("The original request is accepted"), F.Begin());
	TestFalse(TEXT("A start callback can cancel synchronously"), F.Component->IsDialogueActive());
	TestFalse(TEXT("Cancelled creation cannot leave a ghost montage"), F.Anim()->Montage_IsActive(F.Montage.Get()));
	TestEqual(TEXT("Cancelled creation never presents the following line"), F.Observer->LineCount, 0);
	F.Observer->OnMontageStarted = nullptr;
	F.Anim()->OnMontageStarted.RemoveDynamic(F.Observer.Get(), &UNarrativeRuntimeObserver::MontageStarted);
	CastChecked<UNarrativeDialogueNodeInfo>(Action->NodeInfo)->DialogueLine.DialogueText = FText::FromString(TEXT("clear callback"));
	TestTrue(TEXT("Start a line for presenter cancellation"), F.Begin());
	bool bRestarted = true;
	F.Observer->OnCleared = [&F, &bRestarted]() { F.Component->StopDialogue(); bRestarted = F.Begin(); };
	TestFalse(TEXT("Clear callback cancellation stops the old advance"), F.Component->AdvanceDialogue());
	TestFalse(TEXT("A clear callback cannot synchronously restart playback"), bRestarted);
	TestFalse(TEXT("No restarted session remains"), F.Component->IsDialogueActive());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDialogueAnimationTargetTest, "IronicRPG.Narrative.Animation.TargetsValidationAndDisabled",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDialogueAnimationTargetTest::RunTest(const FString&)
{
	FFixture F;
	auto* Action = F.Action();
	auto* Info = CastChecked<UNarrativeDialogueNodeInfo>(Action->NodeInfo);
	F.Link(F.Graph->EntryNode, Action);
	F.Link(Action, F.Line(TEXT("after")));
	Info->Animation.Target = EDialogueAnimationTarget::Player;
	Info->SpeakerGuid.Invalidate();
	TestTrue(TEXT("Player target uses the controller's current pawn"), F.Begin());
	TestTrue(TEXT("Player montage actually plays without a current speaker"), F.Anim()->Montage_IsPlaying(F.Montage.Get()));
	F.Component->StopDialogue();
	Info->Animation.Target = EDialogueAnimationTarget::Speaker;
	Info->Animation.SpeakerGuid = F.Speaker;
	TestTrue(TEXT("Explicit speaker uses its dialogue binding"), F.Begin());
	TestTrue(TEXT("Explicit actor receives the montage"), F.Anim()->Montage_IsPlaying(F.Montage.Get()));
	F.Component->StopDialogue();
	Info->Animation.SpeakerGuid = FGuid::NewGuid();
	TestTrue(TEXT("Missing binding is evaluated"), F.Begin());
	TestEqual(TEXT("An explicitly configured missing target fails clearly"), F.Observer->LastReason, ENarrativeEndReason::Failed);
	Info->Animation.SpeakerGuid = F.Speaker;
	Info->Animation.StartSection = TEXT("MissingSection");
	TestTrue(TEXT("Invalid section is evaluated"), F.Begin());
	TestFalse(TEXT("Invalid section leaves no active dialogue"), F.Component->IsDialogueActive());
	Info->bEnabledInEditor = false;
	TestTrue(TEXT("Disabled nodes skip the animation validation and action"), F.Begin());
	TestEqual(TEXT("Disabled animation-only nodes reach the next line"), F.Observer->LineCount, 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDialogueAnimationOptionalLineTest, "IronicRPG.Narrative.Animation.EmptyLineLegacyAndFreeMovement",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDialogueAnimationOptionalLineTest::RunTest(const FString&)
{
	FFixture F;
	auto* Action = F.Action();
	auto* Info = CastChecked<UNarrativeDialogueNodeInfo>(Action->NodeInfo);
	Info->DialogueLine.DialogueMontage = Info->Animation.Montage;
	Info->Animation.Montage.Reset();
	F.Link(F.Graph->EntryNode, Action);
	F.Link(Action, F.Line(TEXT("legacy")));
	TGuardValue<EDialogueInteractionMode> Mode(GetMutableDefault<UNarrativeRuntimeTestDialogue>()->DefaultInteractionMode,
		EDialogueInteractionMode::FreeMovement);
	TestTrue(TEXT("Legacy montage data can play without text"), F.Begin());
	TestEqual(TEXT("No text presentation is required"), F.Observer->LineCount, 0);
	TestEqual(TEXT("Animation does not force Focused mode"), F.Component->GetInteractionMode(), EDialogueInteractionMode::FreeMovement);
	TestTrue(TEXT("Legacy montage data reaches the same runtime path"), F.Anim()->Montage_IsPlaying(F.Montage.Get()));
	F.Component->StopDialogue();
	Info->DialogueLine.DialogueMontage.Reset();
	TestTrue(TEXT("An entirely empty node is allowed"), F.Begin());
	TestEqual(TEXT("An empty node continues without a dummy line or wait"), F.Observer->LineCount, 1);
	return true;
}

namespace DialogueAnimationTests
{
	struct FColdFixture : FFixture
	{
		FString Mount;
		FString Directory;
		FString Filename;
		FSoftObjectPath Path;
		double Deadline = FPlatformTime::Seconds() + 20;

		bool CreateColdAsset()
		{
			FlushAsyncLoading();
			const FString Id = FGuid::NewGuid().ToString(EGuidFormats::Digits);
			Mount = TEXT("/NarrativeAnimationTest") + Id + TEXT("/");
			Directory = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Automation/DialogueAnimation") / Id) + TEXT("/");
			IFileManager::Get().MakeDirectory(*Directory, true);
			FPackageName::RegisterMountPoint(Mount, Directory);
			UPackage* Package = CreatePackage(*(Mount + TEXT("Cold")));
			UAnimMontage* Cold = DuplicateObject<UAnimMontage>(Montage.Get(), Package, TEXT("Cold"));
			Cold->SetFlags(RF_Public | RF_Standalone);
			Filename = Directory + TEXT("Cold.uasset");
			FSavePackageArgs Args;
			Args.TopLevelFlags = RF_Public | RF_Standalone;
			// This is an isolated loading fixture, not an authored save for deferred Editor validation.
			Args.SaveFlags = SAVE_NoError | SAVE_BulkDataByReference;
			if (!UPackage::SavePackage(Package, Cold, *Filename, Args)) { return false; }
			Path = FSoftObjectPath(Cold);
			Cold->ClearFlags(RF_Standalone);
			Package->SetDirtyFlag(false);
			CollectGarbage(RF_NoFlags);
			return Path.ResolveObject() == nullptr;
		}

		~FColdFixture()
		{
			Component->StopDialogue();
			FlushAsyncLoading();
			if (UPackage* Package = FindPackage(nullptr, *Path.GetLongPackageName())) { ResetLoaders(Package); }
			if (!Mount.IsEmpty()) { FPackageName::UnRegisterMountPoint(Mount, Directory); }
			if (!Filename.IsEmpty()) { IFileManager::Get().Delete(*Filename); }
			if (!Directory.IsEmpty()) { IFileManager::Get().DeleteDirectory(*Directory, false, false); }
		}
	};
}

DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FVerifyDialogueAnimationLoad, TSharedPtr<DialogueAnimationTests::FColdFixture>, F,
	FAutomationTestBase*, Test);
bool FVerifyDialogueAnimationLoad::Update()
{
	if (FPlatformTime::Seconds() > F->Deadline) { Test->AddError(TEXT("Dialogue animation async load timed out.")); return true; }
	auto* Montage = Cast<UAnimMontage>(F->Path.ResolveObject());
	if (!Montage || !F->Anim()->Montage_IsPlaying(Montage)) { return false; }
	Test->TestEqual(TEXT("Cold animation does not manufacture a dialogue line"), F->Observer->LineCount, 0);
	Test->TestEqual(TEXT("The graph waits while the loaded montage plays"), F->Component->GetPlaybackState(), ENarrativePlaybackState::PlayingAnimation);
	F->CompleteAnimation();
	Test->TestEqual(TEXT("Asynchronously loaded animation reaches the next line"), F->Observer->LineCount, 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDialogueAnimationLoadTest, "IronicRPG.Narrative.Animation.AsyncMontageLoad",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDialogueAnimationLoadTest::RunTest(const FString&)
{
	auto F = MakeShared<DialogueAnimationTests::FColdFixture>();
	if (!TestTrue(TEXT("The test montage is genuinely unloaded"), F->CreateColdAsset())) { return false; }
	auto* Action = F->Action();
	CastChecked<UNarrativeDialogueNodeInfo>(Action->NodeInfo)->Animation.Montage = F->Path;
	F->Link(F->Graph->EntryNode, Action);
	F->Link(Action, F->Line(TEXT("loaded")));
	TestTrue(TEXT("Cold animation loading is accepted"), F->Begin());
	TestEqual(TEXT("Loading yields without presenting a dummy line"), F->Observer->LineCount, 0);
	ADD_LATENT_AUTOMATION_COMMAND(FVerifyDialogueAnimationLoad(F, this));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDialogueAnimationLoadCancelTest, "IronicRPG.Narrative.Animation.CancelPendingMontageLoad",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDialogueAnimationLoadCancelTest::RunTest(const FString&)
{
	DialogueAnimationTests::FColdFixture F;
	if (!TestTrue(TEXT("Cancellation fixture starts with an unloaded montage"), F.CreateColdAsset())) { return false; }
	auto* Action = F.Action();
	CastChecked<UNarrativeDialogueNodeInfo>(Action->NodeInfo)->Animation.Montage = F.Path;
	F.Link(F.Graph->EntryNode, Action);
	F.Link(Action, F.Line(TEXT("not reached")));
	int32 Started = 0;
	F.Observer->OnMontageStarted = [&Started]() { ++Started; };
	F.Anim()->OnMontageStarted.AddDynamic(F.Observer.Get(), &UNarrativeRuntimeObserver::MontageStarted);
	TestTrue(TEXT("Pending playback is accepted"), F.Begin());
	F.Component->StopDialogue();
	FlushAsyncLoading();
	FTSTicker::GetCoreTicker().Tick(0);
	TestEqual(TEXT("Cancelled IO can never start a montage later"), Started, 0);
	TestEqual(TEXT("Cancelled IO can never advance the graph later"), F.Observer->LineCount, 0);
	TestEqual(TEXT("Cancellation terminates exactly once"), F.Observer->EndCount, 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDialogueAnimationEndPlayTest, "IronicRPG.Narrative.Animation.ComponentEndPlayCleanup",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDialogueAnimationEndPlayTest::RunTest(const FString&)
{
	FFixture F;
	F.World->SetBegunPlay(true);
	F.Controller->DispatchBeginPlay();
	auto* Action = F.Action();
	F.Link(F.Graph->EntryNode, Action);
	F.Link(Action, F.Line(TEXT("not reached")));
	TestTrue(TEXT("Start an action on a begun-play component"), F.Begin());
	TestTrue(TEXT("Montage starts before EndPlay"), F.Anim()->Montage_IsPlaying(F.Montage.Get()));
	F.Component->DestroyComponent();
	TestFalse(TEXT("EndPlay stops the exact owned montage"), F.Anim()->Montage_IsPlaying(F.Montage.Get()));
	TestEqual(TEXT("EndPlay terminates once with cancellation"), F.Observer->EndCount, 1);
	TestEqual(TEXT("EndPlay never reaches the following line"), F.Observer->LineCount, 0);
	FTSTicker::GetCoreTicker().Tick(0.01f);
	TestEqual(TEXT("EndPlay rejects late animation callbacks"), F.Observer->EndCount, 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDialogueMissingAnimDiagnosticTest, "IronicRPG.Narrative.Animation.MissingAnimInstanceDiagnosticAndRecovery",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDialogueMissingAnimDiagnosticTest::RunTest(const FString&)
{
	FFixture F;
	auto* Action = F.Action(TEXT("speaker line"));
	F.Link(F.Graph->EntryNode, Action);
	F.Link(Action, F.Line(TEXT("next")));
	F.Character->GetMesh()->SetAnimInstanceClass(nullptr);
	TestTrue(TEXT("Accept dialogue with a scene-bound speaker"), F.Begin());
	TestEqual(TEXT("A missing animation instance reports failure once"), F.Observer->EndCount, 1);
	TestEqual(TEXT("Animation configuration failure is not normal completion"), F.Observer->LastReason, ENarrativeEndReason::Failed);
	TestTrue(TEXT("The diagnostic identifies the bound actor"), F.Component->LastDiagnostic.Contains(F.Character->GetName()));
	TestTrue(TEXT("The diagnostic identifies the missing Anim Class setting"), F.Component->LastDiagnostic.Contains(TEXT("Anim Class")));
	F.Character->GetMesh()->SetAnimInstanceClass(UAnimInstance::StaticClass());
	TestTrue(TEXT("Correcting the speaker configuration permits retry"), F.Begin());
	TestEqual(TEXT("A valid speaker animation does not end the dialogue"), F.Observer->EndCount, 1);
	TestEqual(TEXT("Its line is presented"), F.Observer->LineCount, 1);
	TestTrue(TEXT("Its montage actually starts"), F.Anim()->Montage_IsPlaying(F.Montage.Get()));
	F.CompleteAnimation();
	TestEqual(TEXT("Natural animation completion still waits for the manual line"), F.Observer->EndCount, 1);
	TestTrue(TEXT("The user can continue the dialogue"), F.Component->AdvanceDialogue());
	TestEqual(TEXT("The following line is reached"), F.Observer->LineCount, 2);
	return true;
}

#endif
