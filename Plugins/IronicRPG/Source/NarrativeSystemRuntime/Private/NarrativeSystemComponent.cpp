// Copyright Ironic Studio. All Rights Reserved.


#include "NarrativeSystemComponent.h"
#include "Nodes/NarrativeConditionalStartInfo.h"
#include "Blueprint/UserWidget.h"
#include "Widgets/WidgetBase.h"
#include "Narrative/Dialogue.h"
#include "Narrative/NarrativeCameraDirector.h"
#include "Narrative/DialogueSubsystem.h"
#include "Engine/World.h"
#include "Engine/GameInstance.h"
#include "NarrativeRuntimeGraph.h"
#include "NarrativeSequenceCallbacks.h"
#include "NarrativeDialogueAnimation.h"
#include "NarrativeQTERequest.h"
#include "NarrativeUIRequest.h"
#include "Nodes/NarrativeShowUINodeInfo.h"
#include "Nodes/NarrativeMoveSpeakerNodeInfo.h"
#include "Nodes/NarrativeGrantQuestNodeInfo.h"
#include "Narrative/NarrativeQTEWidget.h"
#include "Nodes/NarrativeQTENodeInfo.h"
#include "Nodes/NarrativeBranchNodeInfo.h"
#include "Nodes/NarrativeCutsceneNodeInfo.h"
#include "Nodes/NarrativeDialogueNodeInfo.h"
#include "Nodes/NarrativePlayerOptionsNodeInfo.h"
#include "Nodes/NarrativeSetVariablesNodeInfo.h"
#include "Nodes/NarrativeInteractionModeNodeInfo.h"
#include "Nodes/NarrativeSetCameraNodeInfo.h"
#include "Nodes/NarrativeFadeNodeInfo.h"
#include "Transitions/ScreenTransitionSubsystem.h"
#include "LevelSequenceActor.h"
#include "LevelSequencePlayer.h"
#include "Containers/Ticker.h"
#include "UI/LoadingPresentationProvider.h"
#include "UObject/StructOnScope.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PawnMovementComponent.h"

DEFINE_LOG_CATEGORY_STATIC(LogNarrativePlayback, Log, All);

void UNarrativeSystemComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	FScopedDialogueOperation Operation(*this);
	bEndingPlay = true;
	StopDialogue();
	Super::EndPlay(EndPlayReason);
}

bool UNarrativeSystemComponent::BeginDialogue(TSubclassOf<UDialogue> DialogueClass)
{
	return BeginDialogueWithContext(DialogueClass, FDialogueStartContext());
}

bool UNarrativeSystemComponent::BeginDialogueWithContext(TSubclassOf<UDialogue> DialogueClass, const FDialogueStartContext& Context)
{
	FGuid PlaybackId;
	return BeginDialogueWithContext(DialogueClass, Context, PlaybackId);
}

bool UNarrativeSystemComponent::BeginDialogueWithContext(
	TSubclassOf<UDialogue> DialogueClass, const FDialogueStartContext& Context, FGuid& OutPlaybackId)
{
	OutPlaybackId.Invalidate();
	if (IsDialogueActive() || bPumping || bFinishing || bEndingPlay || bChangingInteraction || bUpdatingDialogueWidget ||
		PendingDialogueEnd.IsSet())
	{
		return false;
	}
	FScopedDialogueOperation Operation(*this);
	LastDiagnostic.Reset();
	if (!DialogueClass || DialogueClass->HasAnyClassFlags(CLASS_Abstract))
	{
		LastDiagnostic = TEXT("A concrete Dialogue class is required.");
		return false;
	}
	const UDialogue* Definition = DialogueClass->GetDefaultObject<UDialogue>();
	UGameInstance* Instance = GetWorld() ? GetWorld()->GetGameInstance() : nullptr;
	UDialogueSubsystem* Progress = Instance ? Instance->GetSubsystem<UDialogueSubsystem>() : nullptr;
	const FDialogueStartSelection Selection = Context.StartSelection;
	const auto ReplayDiagnostic = [Definition, Progress](bool bAllowReplay) -> const TCHAR*
	{
		if (bAllowReplay) { return nullptr; }
		if (!Definition->DialogueId.IsValid())
		{
			return TEXT("DialogueId is missing. Compile and save the Dialogue Blueprint, or assign a stable Id in the native class constructor.");
		}
		return Progress ? nullptr : TEXT("A GameInstance with DialogueSubsystem is required for a non-replayable Dialogue.");
	};
	const auto* DefinitionGraph = Definition->GetRuntimeGraph();
	const bool bDefaultOnly = Selection.Mode == EDialogueStartMode::Default ||
		(Selection.Mode == EDialogueStartMode::Auto && (!DefinitionGraph || DefinitionGraph->ConditionalStarts.IsEmpty()));
	if (bDefaultOnly && !Definition->bAllowReplay && !Definition->DialogueId.IsValid())
	{
		LastDiagnostic = ReplayDiagnostic(false);
		return false;
	}
	if (Progress && !Progress->IsReadyForDialogue())
	{
		LastDiagnostic = TEXT("Dialogue progress is being replaced or save providers are still loading.");
		return false;
	}
	if (bDefaultOnly)
	{
		if (const TCHAR* Diagnostic = ReplayDiagnostic(Definition->bAllowReplay))
		{
			LastDiagnostic = Diagnostic;
			return false;
		}
	}
	const auto Reject = [this]()
	{
		ActiveGraph = nullptr;
		ActiveDialogue = nullptr;
		return false;
	};

	ActiveDialogue = NewObject<UDialogue>(this, DialogueClass);
	const UNarrativeRuntimeGraph* TemplateGraph = ActiveDialogue->GetRuntimeGraph();
	if (!TemplateGraph)
	{
		LastDiagnostic = TEXT("Dialogue has no compiled runtime graph. Compile and save the Dialogue Blueprint.");
		return Reject();
	}
	ActiveGraph = DuplicateObject<UNarrativeRuntimeGraph>(TemplateGraph, ActiveDialogue);
	if (!ValidateGraph(LastDiagnostic)) { return Reject(); }

	TStrongObjectPtr<UNarrativeSystemComponent> KeepAlive(this);
	TStrongObjectPtr<UDialogue> SessionAlive(ActiveDialogue);
	TStrongObjectPtr<UNarrativeRuntimeGraph> GraphAlive(ActiveGraph);
	TStrongObjectPtr<UDialogueSubsystem> ProgressAlive(Progress);
	FGuid StartId;
	UNarrativeRuntimeNode* Start = SelectDialogueStart(Selection, Progress, Definition->DialogueId, Definition->bAllowReplay, StartId);
	if (!Start) { return Reject(); }
	const auto* StartInfo = Cast<UNarrativeConditionalStartInfo>(Start->NodeInfo);
	const bool bAllowReplay = StartInfo ? StartInfo->AllowsReplay(Definition->bAllowReplay) : Definition->bAllowReplay;
	if (const TCHAR* Diagnostic = ReplayDiagnostic(bAllowReplay))
	{
		LastDiagnostic = Diagnostic;
		return Reject();
	}
	if (!bAllowReplay && !Progress->TryReserveDialogue(Definition->DialogueId, this, StartId))
	{
		LastDiagnostic = Progress->GetStartCompletionCount(Definition->DialogueId, StartId) > 0 ?
			TEXT("Dialogue has already completed and replay is disabled.") :
			TEXT("This non-replayable Dialogue is already playing for another caller.");
		return Reject();
	}
	ActiveProgress = Progress;
	ActiveDialogueId = Definition->DialogueId;
	ActiveProgressRevision = Progress ? Progress->GetProgressRevision() : 0;
	if (Progress) { ProgressReplacedHandle = Progress->OnProgressReplaced().AddUObject(this, &UNarrativeSystemComponent::StopDialogue); }
	// Snapshot loaded same-world actors before any node or presentation callback can run.
	DialogueSource.Reset();
	SpeakerActors.Reset();
	DialogueParticipants.Reset();
	auto IsSceneActor = [this](AActor* Actor)
	{
		return GetWorld() && IsValid(Actor) && !Actor->IsActorBeingDestroyed() && Actor->GetWorld() == GetWorld();
	};
	if (IsSceneActor(Context.SourceActor.Get())) { DialogueSource = Context.SourceActor.Get(); }
	for (const auto& Binding : Context.SpeakerActors)
	{
		if (Binding.Key.IsValid() && IsSceneActor(Binding.Value.Get())) { SpeakerActors.Add(Binding.Key, Binding.Value.Get()); }
	}
	TSet<AActor*> InitialParticipants;
	for (const auto& Reference : Context.AdditionalParticipants)
	{
		AActor* Actor = Reference.Get();
		if (IsSceneActor(Actor) && !InitialParticipants.Contains(Actor))
		{
			InitialParticipants.Add(Actor);
			DialogueParticipants.Add(FGuid::NewGuid(), Actor);
		}
	}
	++Generation;
	DialogueWidgetDiagnostic.Reset();
	SelectedOptions.Reset();
	CurrentNode = Start;
	State = ENarrativePlaybackState::Executing;
	InteractionMode = Definition->DefaultInteractionMode;
	AdvanceMode = Definition->DefaultAdvanceMode;
	bOptionFocus = false;
	SessionContext = Context;
	DialoguePoints.Reset();
	for (const auto& Point : Context.Points)
	{
		if (!Point.Key.IsNone() && !Point.Value.ContainsNaN()) { DialoguePoints.Add(Point.Key, Point.Value); }
	}
	ActivePlayback.PlaybackId = FGuid::NewGuid();
	OutPlaybackId = ActivePlayback.PlaybackId;
	ActivePlayback.DialogueId = ActiveDialogueId;
	ActivePlayback.StartId = StartId;
	ActivePlayback.DialogueClass = DialogueClass;
	ActivePlayback.Component = this;
	const FDialoguePlaybackInfo Started = ActivePlayback;
	// Copy before callbacks: teleports may trigger overlap events and cancel playback.
	const TArray<FDialogueActorPlacement> Placements = Context.Placements;
	const TArray<FGuid> SpeakersStagedAtStart = Context.SpeakersStagedAtStart;
	const uint64 Request = Generation;
	FSimpleDelegate ReleasePresentation = ILoadingPresentationProvider::RetainFor(this);
	if (Generation != Request)
	{
		ReleasePresentation.ExecuteIfBound();
		return true;
	}
	LoadingPresentationRelease = MoveTemp(ReleasePresentation);
	{
		TGuardValue<bool> Guard(bPumping, true);
		if (Progress) { Progress->NotifyDialogueStarted(Started); }
		if (Generation != Request) { return true; }
		RefreshParticipantStoryRequests();
		if (Generation != Request) { return true; }
		for (const FGuid& SpeakerGuid : SpeakersStagedAtStart)
		{
			SetSpeakerStaged(Started.PlaybackId, SpeakerGuid, true);
			if (Generation != Request) { return true; }
		}
		TSet<AActor*> Moved;
		for (const FDialogueActorPlacement& Placement : InteractionMode == EDialogueInteractionMode::FreeMovement ? TArray<FDialogueActorPlacement>() : Placements)
		{
			AActor* Actor = Placement.Actor.Get();
			if (!IsSceneActor(Actor) || Moved.Contains(Actor) || Placement.WorldTransform.ContainsNaN()) { continue; }
			Moved.Add(Actor);
			const FRotator PointRotation = Placement.WorldTransform.Rotator();
			const FRotator Rotation = Placement.RotationMode == EDialoguePointRotationMode::FullRotation ?
				PointRotation : FRotator(0, PointRotation.Yaw, 0);
			if (APawn* Pawn = Cast<APawn>(Actor))
			{
				if (AController* Controller = Pawn->GetController()) { Controller->StopMovement(); }
				if (UPawnMovementComponent* Movement = Pawn->GetMovementComponent()) { Movement->StopMovementImmediately(); }
			}
			if (Generation != Request) { return true; }
			if (!IsSceneActor(Actor)) { continue; }
			Actor->SetActorLocationAndRotation(Placement.WorldTransform.GetLocation(), Rotation, false, nullptr, ETeleportType::TeleportPhysics);
			if (Generation != Request) { return true; }
			if (APawn* Pawn = Cast<APawn>(Actor))
			{
				if (AController* Controller = Pawn->GetController()) { Controller->SetControlRotation(Rotation); }
			}
		}
	}
	ApplyInteraction(true);
	if (Generation != Request) { return true; }
	Pump();
	if (ActivePlayback.PlaybackId == Started.PlaybackId && !SequencePlayer) { ReleaseLoadingPresentation(); }
	return true;
}

void UNarrativeSystemComponent::ReleaseLoadingPresentation()
{
	FSimpleDelegate Release = MoveTemp(LoadingPresentationRelease);
	Release.ExecuteIfBound();
}

bool UNarrativeSystemComponent::TryGetDialoguePointTransform(FName PointName, FTransform& WorldTransform) const
{
	WorldTransform = FTransform::Identity;
	const FTransform* Point = IsDialogueActive() ? DialoguePoints.Find(PointName) : nullptr;
	if (!Point) { return false; }
	WorldTransform = *Point;
	return true;
}

AActor* UNarrativeSystemComponent::GetDialogueSource() const
{
	AActor* Actor = DialogueSource.Get();
	return IsDialogueActive() && IsValid(Actor) && !Actor->IsActorBeingDestroyed() && Actor->GetWorld() == GetWorld() ? Actor : nullptr;
}

AActor* UNarrativeSystemComponent::GetSpeakerActor(FGuid SpeakerGuid) const
{
	const TWeakObjectPtr<AActor>* Binding = SpeakerActors.Find(SpeakerGuid);
	AActor* Actor = Binding ? Binding->Get() : nullptr;
	return IsDialogueActive() && IsValid(Actor) && !Actor->IsActorBeingDestroyed() && Actor->GetWorld() == GetWorld() ? Actor : nullptr;
}

FGuid UNarrativeSystemComponent::GetCurrentSpeakerGuid() const
{
	if (bSequenceSubtitlePresented) { return SequenceSpeakerGuid; }
	const auto* Info = Cast<UNarrativeDialogueNodeInfo>(GetCurrentNodeInfo());
	return Info ? Info->SpeakerGuid : FGuid();
}

AActor* UNarrativeSystemComponent::GetCurrentSpeakerActor() const
{
	return GetSpeakerActor(GetCurrentSpeakerGuid());
}

UNarrativeNodeInfo* UNarrativeSystemComponent::GetCurrentNodeInfo() const
{
	return CurrentNode ? CurrentNode->NodeInfo : nullptr;
}

FGameplayTag UNarrativeSystemComponent::GetCurrentPresentationTag() const
{
	if (bSequenceSubtitlePresented) { return SequenceSubtitleTag; }
	if (const UNarrativeDialogueNodeInfo* Info = Cast<UNarrativeDialogueNodeInfo>(GetCurrentNodeInfo()))
	{
		return Info->PresentationTag;
	}
	if (const UNarrativePlayerOptionsNodeInfo* Info = Cast<UNarrativePlayerOptionsNodeInfo>(GetCurrentNodeInfo()))
	{
		return Info->PresentationTag;
	}
	if (const auto* QTE = Cast<UNarrativeQTENodeInfo>(GetCurrentNodeInfo())) { return QTE->PresentationTag; }
	if (const auto* UI = Cast<UNarrativeShowUINodeInfo>(GetCurrentNodeInfo())) { return UI->PresentationTag; }
	return FGameplayTag();
}

namespace NarrativeWidgetClasses
{
	template<typename TWidget>
	TSubclassOf<TWidget> Resolve(FGameplayTag Tag, const TMap<FGameplayTag, TSubclassOf<TWidget>>& Overrides, TSubclassOf<TWidget> DefaultClass)
	{
		if (Tag.IsValid())
		{
			if (const auto* WidgetClass = Overrides.Find(Tag))
			{
				if (*WidgetClass && !WidgetClass->Get()->HasAnyClassFlags(CLASS_Abstract)) { return *WidgetClass; }
			}
		}
		return DefaultClass && !DefaultClass->HasAnyClassFlags(CLASS_Abstract) ? DefaultClass : nullptr;
	}
}

TSubclassOf<UUserWidget> UNarrativeSystemComponent::ResolveDialogueWidgetClass(FGameplayTag PresentationTag) const
{
	if (GetInteractionMode() == EDialogueInteractionMode::FreeMovement)
	{
		return NarrativeWidgetClasses::Resolve(PresentationTag, FreeMovementDialogueWidgetClassOverrides, DefaultFreeMovementDialogueWidgetClass);
	}
	return ResolveFocusedDialogueWidgetClass(PresentationTag);
}

TSubclassOf<UWidgetBase> UNarrativeSystemComponent::ResolveFocusedDialogueWidgetClass(FGameplayTag PresentationTag) const
{
	return NarrativeWidgetClasses::Resolve(PresentationTag, DialogueWidgetClassOverrides, DefaultDialogueWidgetClass);
}

bool UNarrativeSystemComponent::ValidateGraph(FString& Diagnostic) const
{
	auto Reject = [&Diagnostic](const TCHAR* Message) { Diagnostic = Message; return false; };
	if (!ActiveGraph || !ActiveGraph->EntryNode || !ActiveGraph->Nodes.Contains(ActiveGraph->EntryNode))
	{
		return Reject(TEXT("Runtime graph has no valid entry node."));
	}
	TSet<FGuid> NodeIds;
	for (const UNarrativeRuntimeNode* Node : ActiveGraph->Nodes)
	{
		if (!Node || !Node->NodeGuid.IsValid() || NodeIds.Contains(Node->NodeGuid))
		{
			return Reject(TEXT("Runtime graph contains a null node or duplicate/invalid node id."));
		}
		NodeIds.Add(Node->NodeGuid);
		if (!Node->NodeInfo && Node != ActiveGraph->EntryNode)
		{
			return Reject(TEXT("Only the entry node may have no NodeInfo."));
		}
		for (const UNarrativeRuntimePin* Pin : Node->OutputPins)
		{
			if (!Pin || Pin->Parent != Node)
			{
				return Reject(TEXT("Runtime graph contains an invalid output pin."));
			}
			if (Pin->Connection && (!ActiveGraph->Nodes.Contains(Pin->Connection->Parent) ||
				Pin->Connection->Parent->InputPin != Pin->Connection))
			{
				return Reject(TEXT("Runtime edge does not target an input in this graph."));
			}
		}
		if (const UNarrativePlayerOptionsNodeInfo* Options = Cast<UNarrativePlayerOptionsNodeInfo>(Node->NodeInfo))
		{
			TSet<FGuid> OptionIds;
			if (Options->Options.IsEmpty() || Options->Options.Num() != Node->OutputPins.Num())
			{
				return Reject(TEXT("Options must have one output for each option."));
			}
			for (int32 Index = 0; Index < Options->Options.Num(); ++Index)
			{
				const FGuid Id = Options->Options[Index].OptionGuid;
				if (!Id.IsValid() || OptionIds.Contains(Id) || Node->OutputPins[Index]->OptionGuid != Id)
				{
					return Reject(TEXT("Option identity is invalid, duplicated or does not match its output."));
				}
				OptionIds.Add(Id);
			}
		}
		else if (Cast<UNarrativeBranchNodeInfo>(Node->NodeInfo))
		{
			if (Node->OutputPins.Num() != 2 || Node->OutputPins[0]->PinName != TEXT("True") || Node->OutputPins[1]->PinName != TEXT("False"))
			{
				return Reject(TEXT("Branch outputs must be True and False."));
			}
		}
		else if (Cast<UNarrativeQTENodeInfo>(Node->NodeInfo))
		{
			if (Node->OutputPins.Num() != 2 || Node->OutputPins[0]->PinName != TEXT("Success") ||
				Node->OutputPins[1]->PinName != TEXT("Failed")) { return Reject(TEXT("QTE outputs must be Success and Failed.")); }
		}
		else if (Cast<UNarrativeMoveSpeakerNodeInfo>(Node->NodeInfo))
		{
			if (Node->OutputPins.Num() != 2 || Node->OutputPins[0]->PinName != TEXT("Arrived") ||
				Node->OutputPins[1]->PinName != TEXT("Failed")) { return Reject(TEXT("Move Speaker outputs must be Arrived and Failed.")); }
		}
		else if (Cast<UNarrativeGrantQuestNodeInfo>(Node->NodeInfo))
		{
			if (Node->OutputPins.Num() != 2 || Node->OutputPins[0]->PinName != TEXT("Accepted") ||
				Node->OutputPins[1]->PinName != TEXT("Failed")) { return Reject(TEXT("Grant Quest outputs must be Accepted and Failed.")); }
		}
		else if (Node->OutputPins.Num() != 1)
		{
			return Reject(TEXT("This node type requires one output."));
		}
	}
	return true;
}

void UNarrativeSystemComponent::Pump()
{
	FScopedDialogueOperation Operation(*this);
	if (bPumping || bFinishing)
	{
		return;
	}
	TGuardValue<bool> Guard(bPumping, true);
	// Keep the session alive even if a Blueprint callback stops it and collects garbage.
	TStrongObjectPtr<UDialogue> Session(ActiveDialogue);
	TStrongObjectPtr<UNarrativeRuntimeGraph> Graph(ActiveGraph);
	int32 Steps = 0;
	while (State == ENarrativePlaybackState::Executing)
	{
		if (++Steps > 1024)
		{
			Finish(ENarrativeEndReason::Failed, TEXT("Dialogue exceeded 1024 immediate nodes without yielding."));
			return;
		}
		ExecuteCurrentNode();
	}
}

void UNarrativeSystemComponent::ExecuteCurrentNode()
{
	if (!CurrentNode)
	{
		Finish(ENarrativeEndReason::Completed);
		return;
	}
	const uint64 Request = Generation;
	UNarrativeNodeInfo* Info = CurrentNode->NodeInfo;
#if WITH_EDITOR
	if (Info && !Info->bEnabledInEditor)
	{
		FollowOutput(0, false);
		return;
	}
#endif
	UpdateDialogueWidgetVisibility();
	if (Generation != Request) { return; }
	CurrentNode->OnNodeStarted.Broadcast(Info);
	if (Generation != Request || State != ENarrativePlaybackState::Executing)
	{
		return;
	}
	const auto* DialogueInfo = Cast<UNarrativeDialogueNodeInfo>(Info);
	const auto* OptionsInfo = Cast<UNarrativePlayerOptionsNodeInfo>(Info);
	const auto* QTEInfo = Cast<UNarrativeQTENodeInfo>(Info);
	const FDialogueCameraShot* RequestedShot = DialogueInfo ? &DialogueInfo->CameraShot :
		OptionsInfo ? &OptionsInfo->CameraShot :
  QTEInfo && QTEInfo->WindowMode == ENarrativeQTEWindowMode::TimeLimit ? &QTEInfo->CameraShot : nullptr;
	// KeepCurrent retains the sequence for either presenter; an effective camera override hands control back to the director.
	if (bSequenceGraphYielded && (Cast<UNarrativeSetCameraNodeInfo>(Info) ||
		(RequestedShot && CameraDirector && CameraDirector->RequestsCameraChange(*RequestedShot))))
	{
		ReleaseCutscene();
		if (Generation != Request || State != ENarrativePlaybackState::Executing) { return; }
	}
	if (CurrentNode == ActiveGraph->EntryNode || Cast<UNarrativeConditionalStartInfo>(Info))
	{
		FollowOutput(0);
	}
	else if (UNarrativeDialogueNodeInfo* Dialogue = Cast<UNarrativeDialogueNodeInfo>(Info))
	{
		TStrongObjectPtr<UNarrativeCameraDirector> Director(CameraDirector);
		if (Director.IsValid()) { Director->ApplyShot(Dialogue->CameraShot); }
		if (Generation != Request) { return; }
		if (!NotifyDialogueEvent(EDialogueEventType::Starts) || Generation != Request)
		{
			return;
		}
		if (!StartDialogueAnimation(Dialogue) || Generation != Request) { return; }
		if (!Dialogue->HasDialogueLine())
		{
			if (!NotifyDialogueEvent(EDialogueEventType::Commits) || Generation != Request) { return; }
			if (WaitingAnimation.IsValid()) { State = ENarrativePlaybackState::PlayingAnimation; }
			else { CompleteDialogueNode(); }
			return;
		}
		CurrentLine = ResolveLine(Dialogue->DialogueLine);
		// Runtime owns animation playback; the legacy presenter field must not trigger a duplicate play.
		CurrentLine.DialogueMontage.Reset();
		if (Generation != Request)
		{
			return;
		}
		State = ENarrativePlaybackState::WaitingForAdvance;
		StartLinePresentation();
		const FDialogueLine Line = CurrentLine;
		const FText Speaker = Dialogue->OverriddenName.IsEmpty() ? Dialogue->SpeakerName : Dialogue->OverriddenName;
		bHasPresentedLine = true;
		PublishLinePresentation(Speaker, Line, Dialogue->PresentationTag);
		if (Generation == Request) { ArmAutoAdvance(); }
	}
	else if (UNarrativePlayerOptionsNodeInfo* Options = Cast<UNarrativePlayerOptionsNodeInfo>(Info))
	{
		bOptionFocus = true;
		ApplyInteraction();
		if (Generation != Request) { return; }
		TStrongObjectPtr<UNarrativeCameraDirector> Director(CameraDirector);
		if (Director.IsValid()) { Director->ApplyShot(Options->CameraShot); }
		if (Generation != Request) { return; }
		if (BuildOptions(Options) && Generation == Request)
		{
			State = ENarrativePlaybackState::WaitingForOption;
			const TArray<FNarrativeOptionView> Views = CurrentOptions;
			PublishOptionPresentation(Views, GetCurrentPresentationTag());
		}
	}
	else if (const auto* Move = Cast<UNarrativeMoveSpeakerNodeInfo>(Info))
	{
		StartSpeakerMove(*Move);
	}
	else if (const auto* Grant = Cast<UNarrativeGrantQuestNodeInfo>(Info))
	{
		StartQuestGrant(*Grant);
	}
	else if (const auto* UI = Cast<UNarrativeShowUINodeInfo>(Info))
	{
		StartUI(UI);
	}
	else if (const auto* QTE = Cast<UNarrativeQTENodeInfo>(Info))
	{
		StartQTE(QTE);
	}
	else if (const auto* Fade = Cast<UNarrativeFadeNodeInfo>(Info))
	{
		ExecuteFade(Fade);
	}
	else if (const auto* ModeNode = Cast<UNarrativeInteractionModeNodeInfo>(Info))
	{
		FString Diagnostic;
		if (!ModeNode->Validate(ActiveDialogue, Diagnostic)) { Finish(ENarrativeEndReason::Failed, Diagnostic); return; }
		FNarrativeNodeEventData Event;
  Event.PreviousMode = GetInteractionMode();
  SetInteractionModeWithParticipants(ModeNode->InteractionMode, ModeNode->KeepStoryModeParticipants);
  Event.NewMode = GetInteractionMode();
  if (Generation == Request && NotifyNodeEvent(Info, Event)) { FollowOutput(0); }
	}
	else if (const auto* Camera = Cast<UNarrativeSetCameraNodeInfo>(Info))
	{
		if (GetInteractionMode() != EDialogueInteractionMode::Focused)
		{
			Finish(ENarrativeEndReason::Failed, TEXT("Set Camera requires an explicit Focused interaction mode."));
			return;
		}
		const FDialogueCameraShot& Shot = Camera->CameraShot;
		if ((Shot.Mode != EDialogueCameraMode::SceneCamera && Shot.Mode != EDialogueCameraMode::Actor) ||
			(Shot.Mode == EDialogueCameraMode::Actor && Shot.Target != EDialogueCameraTarget::Player && Shot.Target != EDialogueCameraTarget::Speaker))
		{
			Finish(ENarrativeEndReason::Failed, TEXT("Set Camera requires a scene camera or an explicit Player/Speaker actor target."));
			return;
		}
		TStrongObjectPtr<UNarrativeCameraDirector> Director(CameraDirector);
		const bool bApplied = Director.IsValid() && Director->ApplyShot(Shot);
  if (Generation == Request && (!bApplied || NotifyNodeEvent(Info))) { FollowOutput(0); }
	}
	else if (UNarrativeBranchNodeInfo* Branch = Cast<UNarrativeBranchNodeInfo>(Info))
	{
#if WITH_EDITOR
		if (Branch->EditorResultOverride != ENarrativeBranchPreviewResult::UseCondition)
		{
			FollowOutput(Branch->EditorResultOverride == ENarrativeBranchPreviewResult::ForceTrue ? 0 : 1);
			return;
		}
#endif
		bool Result = false;
		if (Branch->ImplementationType == EConditionImplementationType::CIT_ConditionObject)
		{
			if (!Branch->Condition)
			{
				Finish(ENarrativeEndReason::Failed, TEXT("Branch condition object is missing."));
				return;
			}
			if (!Branch->Condition->Evaluate(ActiveDialogue, GetOwner(), Result))
			{
				if (Generation == Request) { Finish(ENarrativeEndReason::Failed, TEXT("Branch condition object could not be evaluated.")); }
				return;
			}
			Result = Branch->bInverse ? !Result : Result;
		}
		else if (!InvokePredicate(Branch->CallableBindingName, nullptr, INDEX_NONE, Result))
		{
			return;
		}
		if (Generation == Request)
		{
			FollowOutput(Result ? 0 : 1);
		}
	}
	else if (UNarrativeSetVariablesNodeInfo* Variables = Cast<UNarrativeSetVariablesNodeInfo>(Info))
	{
		if (!Variables->ApplyVariablesToObject(ActiveDialogue))
		{
			Finish(ENarrativeEndReason::Failed, TEXT("SetVariables contains an unknown variable or incompatible value."));
			return;
		}
		if (NotifyNodeEvent(Info)) { FollowOutput(0); }
	}
	else if (UNarrativeCutsceneNodeInfo* Cutscene = Cast<UNarrativeCutsceneNodeInfo>(Info))
	{
		StartCutscene(Cutscene);
	}
	else
	{
		Finish(ENarrativeEndReason::Failed, TEXT("Runtime graph contains an unsupported node type."));
	}
}

void UNarrativeSystemComponent::FollowOutput(int32 Index, bool bNotifyFinished)
{
	if (!CurrentNode || !CurrentNode->OutputPins.IsValidIndex(Index))
	{
		Finish(ENarrativeEndReason::Failed, TEXT("Requested output does not exist."));
		return;
	}
	const uint64 Request = Generation;
	UNarrativeRuntimePin* Output = CurrentNode->OutputPins[Index];
	if (bNotifyFinished) { CurrentNode->OnNodeFinished.Broadcast(CurrentNode->NodeInfo); }
	if (Generation != Request)
	{
		return;
	}
	ClearLinePresentation();
	if (Generation != Request) { return; }
	ClearDialogueWidgetOptions();
	if (Generation != Request) { return; }
	WaitingAnimation.Reset();
	CurrentLine = FDialogueLine();
	CurrentOptions.Reset();
	++Generation;
	CurrentNode = Output->Connection ? Output->Connection->Parent : nullptr;
	State = ENarrativePlaybackState::Executing;
	if (bOptionFocus) { bOptionFocus = false; ApplyInteraction(); }
}

bool UNarrativeSystemComponent::AdvanceDialogue()
{
	FScopedDialogueOperation Operation(*this);
	if (bFinishing || bEndingPlay || bNotifyingNodeEvent || bChangingInteraction || bUpdatingDialogueWidget ||
		State != ENarrativePlaybackState::WaitingForAdvance)
	{
		return false;
	}
	TStrongObjectPtr<UDialogue> Session(ActiveDialogue);
	TStrongObjectPtr<UNarrativeRuntimeGraph> Graph(ActiveGraph);
	const uint64 Request = Generation;
	State = ENarrativePlaybackState::Executing;
	if (!NotifyDialogueEvent(EDialogueEventType::Commits) || Generation != Request) { return false; }
	ClearLinePresentation();
	if (Generation != Request) { return false; }
	if (WaitingAnimation.IsValid()) { State = ENarrativePlaybackState::PlayingAnimation; }
	else { CompleteDialogueNode(); }
	Pump();
	return true;
}

bool UNarrativeSystemComponent::InvokePredicate(FName Name, UNarrativePlayerOptionsNodeInfo* Options, int32 Index, bool& Result)
{
	UFunction* Function = ActiveDialogue ? ActiveDialogue->FindFunction(Name) : nullptr;
	UFunction* Signature = Options ? Options->FindFunction(GET_FUNCTION_NAME_CHECKED(UNarrativePlayerOptionsNodeInfo, IsOptionSelectable)) :
		UNarrativeBranchNodeInfo::StaticClass()->FindFunctionByName(GET_FUNCTION_NAME_CHECKED(UNarrativeBranchNodeInfo, IsConditionMet));
	if (!Function || !Signature || !Function->IsSignatureCompatibleWith(Signature))
	{
		Finish(ENarrativeEndReason::Failed, FString::Printf(TEXT("Missing or incompatible Dialogue predicate: %s"), *Name.ToString()));
		return false;
	}
	FStructOnScope Parameters(Function);
	if (Options)
	{
		FObjectPropertyBase* NodeProperty = FindFProperty<FObjectPropertyBase>(Function, TEXT("NodeInfo"));
		FIntProperty* IndexProperty = FindFProperty<FIntProperty>(Function, TEXT("OptionIndex"));
		if (!NodeProperty || !IndexProperty)
		{
			Finish(ENarrativeEndReason::Failed, TEXT("Option predicate must expose NodeInfo and OptionIndex parameters."));
			return false;
		}
		NodeProperty->SetObjectPropertyValue_InContainer(Parameters.GetStructMemory(), Options);
		IndexProperty->SetPropertyValue_InContainer(Parameters.GetStructMemory(), Index);
	}
	const uint64 Request = Generation;
	ActiveDialogue->ProcessEvent(Function, Parameters.GetStructMemory());
	if (Generation != Request)
	{
		return false;
	}
	FBoolProperty* Return = CastField<FBoolProperty>(Function->GetReturnProperty());
	Result = Return && Return->GetPropertyValue_InContainer(Parameters.GetStructMemory());
	return true;
}

bool UNarrativeSystemComponent::BuildOptions(UNarrativePlayerOptionsNodeInfo* Info)
{
	CurrentOptions.Reset();
	bool bAnySelectable = false;
	const uint64 Request = Generation;
	for (int32 Index = 0; Index < Info->Options.Num(); ++Index)
	{
		const FOptionLine& Option = Info->Options[Index];
		bool bSelectable = true;
		// No authored predicate means an unconditional option.
		if (ActiveDialogue->FindFunction(Info->CallableBindingName) && !InvokePredicate(Info->CallableBindingName, Info, Index, bSelectable))
		{
			return false;
		}
		const TSet<FGuid>* NodeSelections = SelectedOptions.Find(CurrentNode->NodeGuid);
		const bool bSelected = Option.bTrackSelected && NodeSelections && NodeSelections->Contains(Option.OptionGuid);
		const EOptionSelectedDisplayPolicy SelectedPolicy = Option.SelectedDisplayPolicy == EOptionSelectedDisplayPolicy::None ?
			Info->SelectedDisplayPolicy : Option.SelectedDisplayPolicy;
		const EOptionDisabledDisplayPolicy DisabledPolicy = Option.DisabledDisplayPolicy == EOptionDisabledDisplayPolicy::None ?
			Info->DisabledDisplayPolicy : Option.DisabledDisplayPolicy;
		if ((bSelected && SelectedPolicy == EOptionSelectedDisplayPolicy::Hide) ||
			(!bSelectable && DisabledPolicy == EOptionDisabledDisplayPolicy::Hide))
		{
			continue;
		}
		FNarrativeOptionView View;
		View.OptionGuid = Option.OptionGuid;
		View.Line = ResolveLine(Option.DialogueLine);
		if (Generation != Request)
		{
			return false;
		}
		View.bSelectable = bSelectable;
		View.bPreviouslySelected = bSelected && SelectedPolicy == EOptionSelectedDisplayPolicy::ShowAsSelected;
		CurrentOptions.Add(View);
		bAnySelectable |= bSelectable;
	}
	if (!bAnySelectable)
	{
		Finish(ENarrativeEndReason::Failed, TEXT("Options node has no visible selectable options."));
		return false;
	}
	return true;
}

bool UNarrativeSystemComponent::SelectOption(FGuid OptionGuid)
{
	FScopedDialogueOperation Operation(*this);
	if (bNotifyingNodeEvent || bChangingInteraction || bUpdatingDialogueWidget || State != ENarrativePlaybackState::WaitingForOption)
	{
		return false;
	}
	const FNarrativeOptionView* View = CurrentOptions.FindByPredicate([OptionGuid](const auto& Item) { return Item.OptionGuid == OptionGuid; });
	if (!View || !View->bSelectable)
	{
		return false;
	}
	TStrongObjectPtr<UDialogue> Session(ActiveDialogue);
	TStrongObjectPtr<UNarrativeRuntimeGraph> Graph(ActiveGraph);
	UNarrativePlayerOptionsNodeInfo* Info = CastChecked<UNarrativePlayerOptionsNodeInfo>(CurrentNode->NodeInfo);
	const int32 Index = Info->Options.IndexOfByPredicate([OptionGuid](const FOptionLine& Item) { return Item.OptionGuid == OptionGuid; });
	if (Index == INDEX_NONE)
	{
		return false;
	}
	State = ENarrativePlaybackState::Executing;
	bool bSelectable = true;
	if (ActiveDialogue->FindFunction(Info->CallableBindingName) && !InvokePredicate(Info->CallableBindingName, Info, Index, bSelectable))
	{
		return false;
	}
	if (!bSelectable)
	{
		if (BuildOptions(Info))
		{
			State = ENarrativePlaybackState::WaitingForOption;
			const TArray<FNarrativeOptionView> Views = CurrentOptions;
			PublishOptionPresentation(Views, GetCurrentPresentationTag());
		}
		return false;
	}
	if (Info->Options[Index].bTrackSelected)
	{
		SelectedOptions.FindOrAdd(CurrentNode->NodeGuid).Add(OptionGuid);
	}
	FollowOutput(Index);
	Pump();
	return true;
}

bool UNarrativeSystemComponent::RefreshOptions()
{
	FScopedDialogueOperation Operation(*this);
	if (bNotifyingNodeEvent || bChangingInteraction || bUpdatingDialogueWidget || State != ENarrativePlaybackState::WaitingForOption)
	{
		return false;
	}
	TStrongObjectPtr<UDialogue> Session(ActiveDialogue);
	TStrongObjectPtr<UNarrativeRuntimeGraph> Graph(ActiveGraph);
	State = ENarrativePlaybackState::Executing;
	if (!BuildOptions(CastChecked<UNarrativePlayerOptionsNodeInfo>(CurrentNode->NodeInfo)))
	{
		return false;
	}
	State = ENarrativePlaybackState::WaitingForOption;
	const TArray<FNarrativeOptionView> Views = CurrentOptions;
	PublishOptionPresentation(Views, GetCurrentPresentationTag());
	return true;
}

FDialogueLine UNarrativeSystemComponent::ResolveLine(const FDialogueLine& Source)
{
	FDialogueLine Result = Source;
	TSet<FName> Names;
	FDialogueLine::ExtractDialogueVariableNames(Source.DialogueText, Names);
	FFormatNamedArguments Arguments;
	const uint64 Request = Generation;
	for (FName Name : Names)
	{
		Arguments.Add(Name.ToString(), ActiveDialogue->GetDialogueVariable(CurrentNode->NodeInfo, Source, Name));
		if (Generation != Request)
		{
			return Result;
		}
	}
	if (!Names.IsEmpty())
	{
		Result.DialogueText = FText::Format(Source.DialogueText, Arguments);
	}
	return Result;
}

bool UNarrativeSystemComponent::NotifyDialogueEvent(EDialogueEventType EventType)
{
	UNarrativeNodeInfo* Info = GetCurrentNodeInfo();
	UFunction* Function = ActiveDialogue && Info ? ActiveDialogue->FindFunction(Info->CallableBindingName) : nullptr;
	if (!Function)
	{
		return true;
	}
	FProperty* Parameter = FindFProperty<FProperty>(Function, TEXT("DialogueEventType"));
	FByteProperty* Byte = CastField<FByteProperty>(Parameter);
	FEnumProperty* Enum = CastField<FEnumProperty>(Parameter);
	if (Function->NumParms != 1 || ((!Byte || Byte->Enum != StaticEnum<EDialogueEventType>()) &&
		(!Enum || Enum->GetEnum() != StaticEnum<EDialogueEventType>())))
	{
		Finish(ENarrativeEndReason::Failed, TEXT("Dialogue event must expose only an EDialogueEventType parameter named DialogueEventType."));
		return false;
	}
	FStructOnScope Parameters(Function);
	if (Byte)
	{
		Byte->SetPropertyValue_InContainer(Parameters.GetStructMemory(), static_cast<uint8>(EventType));
	}
	else
	{
		Enum->GetUnderlyingProperty()->SetIntPropertyValue(
			Enum->ContainerPtrToValuePtr<void>(Parameters.GetStructMemory()), static_cast<uint64>(EventType));
	}
	const uint64 Request = Generation;
	ActiveDialogue->ProcessEvent(Function, Parameters.GetStructMemory());
	return Generation == Request;
}

void UNarrativeSystemComponent::StopDialogue()
{
	if (IsDialogueActive())
	{
		Finish(ENarrativeEndReason::Cancelled);
	}
}

UNarrativeSystemComponent::FScopedDialogueOperation::FScopedDialogueOperation(UNarrativeSystemComponent& Component)
	: Owner(&Component)
{
	++Owner->DialogueOperationDepth;
}

UNarrativeSystemComponent::FScopedDialogueOperation::~FScopedDialogueOperation()
{
	if (--Owner->DialogueOperationDepth == 0) { Owner->DispatchPendingDialogueEnd(); }
}

void UNarrativeSystemComponent::DispatchPendingDialogueEnd()
{
	if (DialogueOperationDepth != 0 || !PendingDialogueEnd.IsSet() || bDispatchingDialogueEnd || bPumping || bFinishing ||
		bChangingInteraction || bUpdatingDialogueWidget)
	{ return; }

	TStrongObjectPtr<UNarrativeSystemComponent> KeepAlive(this);
	TGuardValue<bool> Dispatching(bDispatchingDialogueEnd, true);
	// An end listener may start and immediately finish another dialogue. Deliver each pair in order.
	for (int32 Count = 0; Count < 32 && PendingDialogueEnd.IsSet(); ++Count)
	{
		const FPendingDialogueEnd End = MoveTemp(PendingDialogueEnd.GetValue());
		PendingDialogueEnd.Reset();
		if (UDialogueSubsystem* Progress = End.Progress.Get(); Progress && End.Playback.PlaybackId.IsValid())
		{
			Progress->NotifyDialogueEnded(End.Playback, End.Reason, End.Diagnostic);
		}
		OnDialogueEnded.Broadcast(End.Reason, End.Diagnostic);
	}
	if (PendingDialogueEnd.IsSet())
	{
		// Yield to the game thread when listeners build a chain of immediately completing dialogues.
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this, [this](float)
		{
			DispatchPendingDialogueEnd();
			return false;
		}));
	}
}

void UNarrativeSystemComponent::Finish(ENarrativeEndReason Reason, const FString& Diagnostic)
{
	FScopedDialogueOperation Operation(*this);
	if (bFinishing || State == ENarrativePlaybackState::Idle)
	{
		return;
	}
	TStrongObjectPtr<UDialogue> SessionAlive(ActiveDialogue);
	TStrongObjectPtr<UDialogueSubsystem> ServiceAlive(ActiveProgress.Get());
	const FDialoguePlaybackInfo Finished = ActivePlayback;
	TGuardValue<bool> Guard(bFinishing, true);
	ClearLinePresentation();
	++Generation;
	State = ENarrativePlaybackState::Idle;
	ReleaseLoadingPresentation();
	ReleaseSpeakerMove();
	ReleaseQuestGrant();
	ReleaseUI(Reason == ENarrativeEndReason::Failed ? ENarrativeUIResult::Failed : ENarrativeUIResult::Cancelled);
	ReleaseQTE();
	ReleaseTransition(Reason == ENarrativeEndReason::Failed ? EScreenTransitionResult::Failed : EScreenTransitionResult::Cancelled);
 ReleaseDialogueAnimations();
 ReleaseCutscene(true, Reason == ENarrativeEndReason::Failed ? ENarrativeSequenceEventType::Failed : ENarrativeSequenceEventType::Cancelled);
	CurrentNode = nullptr;
	if (CameraDirector) { CameraDirector->End(); CameraDirector = nullptr; }
	ReleaseDialogueWidget(Reason, Diagnostic);
	ReleaseUIControl();
	ReleaseSpeakerPresentation(Finished.PlaybackId);
	if (UDialogueSubsystem* Progress = ActiveProgress.Get())
	{
		Progress->OnProgressReplaced().Remove(ProgressReplacedHandle);
		if (Reason == ENarrativeEndReason::Completed)
		{
			Progress->RecordCompletion(ActiveDialogueId, ActiveProgressRevision, Finished.StartId);
		}
		Progress->ReleaseDialogue(ActiveDialogueId, this, Finished.StartId);
	}
	bOptionFocus = false;
	InteractionMode = EDialogueInteractionMode::Focused;
	AdvanceMode = EDialogueAdvanceMode::Manual;
	SessionContext = FDialogueStartContext();
	ActiveProgress.Reset();
	ProgressReplacedHandle.Reset();
	ActiveDialogueId.Invalidate();
	ActivePlayback = FDialoguePlaybackInfo();
	ActiveGraph = nullptr;
	ActiveDialogue = nullptr;
	CurrentLine = FDialogueLine();
	DialogueSource.Reset();
	SpeakerActors.Reset();
	DialoguePoints.Reset();
	CurrentOptions.Reset();
	bWidgetOptionsPresented = false;
	ManagedSpeakerName = FText();
	ManagedPresentationTag = FGameplayTag();
	SelectedOptions.Reset();
	LastDiagnostic = Diagnostic;
	if (Reason == ENarrativeEndReason::Failed)
	{
		UE_LOG(LogNarrativePlayback, Warning, TEXT("Dialogue failed on %s: %s"), *GetPathName(), *Diagnostic);
	}
	PendingDialogueEnd.Emplace(FPendingDialogueEnd{ Finished, TStrongObjectPtr<UClass>(Finished.DialogueClass.Get()),
		ServiceAlive.Get(), Reason, Diagnostic });
}


void UNarrativeSystemComponent::ExecuteFade(const UNarrativeFadeNodeInfo* Info)
{
 auto FailStart = [this, Info](const FString& Diagnostic)
 {
  FNarrativeNodeEventData Event;
  Event.FadeResult = EScreenTransitionResult::Failed;
  if (NotifyNodeEvent(const_cast<UNarrativeFadeNodeInfo*>(Info), Event)) { Finish(ENarrativeEndReason::Failed, Diagnostic); }
 };
	UGameInstance* Game = GetWorld() ? GetWorld()->GetGameInstance() : nullptr;
	UScreenTransitionSubsystem* Manager = Game ? Game->GetSubsystem<UScreenTransitionSubsystem>() : nullptr;
	APlayerController* Player = Cast<APlayerController>(GetOwner());
	if (!Manager || !Player)
	{
		FailStart(TEXT("Fade requires a local PlayerController, GameInstance and screen transition subsystem."));
		return;
	}
	if (TransitionSubsystem.Get() != Manager)
	{
		ReleaseTransition();
		TransitionSubsystem = Manager;
	}
	FString Diagnostic;
	if (!Manager->IsTransitionValid(TransitionLease))
	{
		TransitionLease = Manager->AcquireTransition(this, Player, Diagnostic);
		if (!TransitionLease.IsValid()) { FailStart(Diagnostic); return; }
	}
	if (!TransitionFinishedHandle.IsValid())
	{
		TransitionFinishedHandle = Manager->OnFinished().AddUObject(this, &UNarrativeSystemComponent::HandleTransitionFinished);
	}
	if (TransitionOwnerInfo.IsValid())
 { FailStart(TEXT("A previous Fade is still playing.")); return; }
 TransitionPlayback = FGuid::NewGuid();
 TransitionOwnerInfo = const_cast<UNarrativeFadeNodeInfo*>(Info);
 bTransitionWaiting = Info->bWaitForCompletion;
 const uint64 Request = Generation;
	if (Info->bWaitForCompletion) { State = ENarrativePlaybackState::PlayingTransition; }
	UDialogueTransitionStyle* Style = Info->StyleOverride ? Info->StyleOverride.Get() : DefaultTransitionStyle.Get();
	const bool bAccepted = Manager->PlayTransition(TransitionLease, TransitionPlayback, Info->Direction, Style,
		Info->Playback, Info->ParameterOverrides, Diagnostic);
	if (Generation != Request) { return; }
	if (!bAccepted)
 {
  ReleaseTransition(EScreenTransitionResult::Failed);
  if (Generation == Request) { Finish(ENarrativeEndReason::Failed, Diagnostic); }
  return;
 }
 if (!Info->bWaitForCompletion) { FollowOutput(0); }
}

void UNarrativeSystemComponent::HandleTransitionFinished(FScreenTransitionHandle Handle, FGuid PlaybackId,
	EScreenTransitionResult Result, const FString& Diagnostic)
{
 FScopedDialogueOperation Operation(*this);
 if (Handle != TransitionLease || PlaybackId != TransitionPlayback || !IsDialogueActive() || !TransitionOwnerInfo.IsValid()) { return; }
 TStrongObjectPtr<UNarrativeSystemComponent> KeepAlive(this);
 TStrongObjectPtr<UDialogue> Session(ActiveDialogue);
 TStrongObjectPtr<UNarrativeRuntimeGraph> Graph(ActiveGraph);
 TStrongObjectPtr<UNarrativeNodeInfo> OwnerInfo(TransitionOwnerInfo.Get());
 TransitionOwnerInfo.Reset();
 const bool bWaiting = bTransitionWaiting;
 bTransitionWaiting = false;
 const uint64 Expected = Generation;
 const bool bWasPumping = bPumping;
 {
  TGuardValue<bool> Guard(bPumping, true);
  FNarrativeNodeEventData Event;
  Event.FadeResult = Result;
  if (!NotifyNodeEvent(OwnerInfo.Get(), Event) || Expected != Generation || PlaybackId != TransitionPlayback) { return; }
  if (Result == EScreenTransitionResult::Failed) { Finish(ENarrativeEndReason::Failed, Diagnostic); return; }
  if (Result == EScreenTransitionResult::Cancelled)
  {
   if (bWaiting) { Finish(ENarrativeEndReason::Cancelled, Diagnostic); }
   return;
  }
  if (!bWaiting || State != ENarrativePlaybackState::PlayingTransition) { return; }
  State = ENarrativePlaybackState::Executing;
  FollowOutput(0);
 }
 if (!bWasPumping) { Pump(); }
}

void UNarrativeSystemComponent::ReleaseTransition(EScreenTransitionResult Result)
{
 TStrongObjectPtr<UNarrativeSystemComponent> Self(this);
 TStrongObjectPtr<UDialogue> Session(ActiveDialogue);
 TGuardValue<bool> Guard(bPumping, true);
	TStrongObjectPtr<UNarrativeNodeInfo> OwnerInfo(TransitionOwnerInfo.Get());
 TransitionOwnerInfo.Reset();
 bTransitionWaiting = false;
 UScreenTransitionSubsystem* Manager = TransitionSubsystem.Get();
 if (Manager) { Manager->OnFinished().Remove(TransitionFinishedHandle); }
	TransitionFinishedHandle.Reset();
	const FScreenTransitionHandle PreviousLease = TransitionLease;
	TransitionLease = FScreenTransitionHandle();
	TransitionPlayback.Invalidate();
	TransitionSubsystem.Reset();
	if (Manager) { Manager->ReleaseTransition(PreviousLease); }
 if (OwnerInfo)
 {
  FNarrativeNodeEventData Event;
  Event.FadeResult = Result;
  NotifyNodeEvent(OwnerInfo.Get(), Event);
 }
}

FScreenTransitionHandle UNarrativeSystemComponent::TransferDialogueTransition(UObject* NewOwner)
{
	UScreenTransitionSubsystem* Manager = TransitionSubsystem.Get();
	const FScreenTransitionHandle Transferred = Manager ? Manager->TransferTransition(TransitionLease, NewOwner) : FScreenTransitionHandle();
	if (Transferred.IsValid())
	{
		Manager->OnFinished().Remove(TransitionFinishedHandle);
		TransitionFinishedHandle.Reset();
		TransitionLease = FScreenTransitionHandle();
		TransitionPlayback.Invalidate();
	}
	return Transferred;
}
