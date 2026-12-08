// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Camera/CameraTypes.h"
#include "TimerManager.h"
#include "Containers/Ticker.h"
#include "Controllers/PlayerActionPolicy.h"
#include "UObject/StrongObjectPtr.h"
#include "Narrative/NarrativePlaybackTypes.h"
#include "Narrative/DialogueStartContext.h"
#include "Narrative/DialogueSequenceSubtitle.h"
#include "Nodes/NarrativeNodeInfo.h"
#include "Nodes/NarrativeInteractionModeNodeInfo.h"
#include "Nodes/NarrativeCutsceneNodeInfo.h"
#include "Transitions/ScreenTransitionTypes.h"
#include "Narrative/NarrativeQTETypes.h"
#include "Narrative/NarrativeNodeEvents.h"
#include "Input/TaggedInputCapture.h"
#include "UIDataTypes.h"
#include "NarrativeSystemComponent.generated.h"

class UDialogue;
class ARPGAIController;
class AController;
class APawn;
class UBrainComponent;
class UCharacterMovementComponent;
class AEnemyGroup;
class UNarrativeRuntimeGraph;
class UNarrativeRuntimeNode;
class UNarrativePlayerOptionsNodeInfo;
class ULevelSequencePlayer;
class UMovieSceneSequencePlayer;
struct FFrameTime;
class ALevelSequenceActor;
class UNarrativeSequenceCallbacks;
class UUserWidget;
class UWidgetBase;
class UUIWidgetStack;
class UUIControlComponent;
class UNarrativeCameraDirector;
class UDialogueCameraProfile;
class UDialogueSubsystem;
class UDialogueTransitionStyle;
class UScreenTransitionSubsystem;
class UNarrativeFadeNodeInfo;
class UNarrativeDialogueNodeInfo;
class UNarrativeDialogueAnimation;
class UNarrativeQTERequest;
class UNarrativeQTENodeInfo;
class UNarrativeUIRequest;
class UNarrativeShowUINodeInfo;
class UNarrativeMoveSpeakerNodeInfo;
struct FNarrativeSpeakerMove;
enum class ENarrativeUIResult : uint8;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FNarrativeInteractionChanged, EDialogueInteractionMode, Mode);

UCLASS(ClassGroup = NarrativeSystem, hidecategories=(Object, LOD, Lighting, Transform, Sockets, TextureStreaming), editinlinenew, meta=(BlueprintSpawnableComponent))
class NARRATIVESYSTEMRUNTIME_API UNarrativeSystemComponent : public UActorComponent, public IPlayerDialogueState
{
	GENERATED_BODY()
	friend class UNarrativeSequenceCallbacks;
	friend class UNarrativeSequenceLibrary;
	friend class UNarrativeQTERequest;
	friend class UNarrativeUIRequest;

protected:
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

public:
	// True means the request was accepted. An immediate graph may already have ended.
	UFUNCTION(BlueprintCallable, Category="Narrative")
	bool BeginDialogue(TSubclassOf<UDialogue> DialogueClass);

	UFUNCTION(BlueprintCallable, Category="Narrative")
	bool BeginDialogueWithContext(TSubclassOf<UDialogue> DialogueClass, const FDialogueStartContext& Context);

	// Native callers can track accepted playback, even if it ends before this call returns.
	bool BeginDialogueWithContext(TSubclassOf<UDialogue> DialogueClass, const FDialogueStartContext& Context, FGuid& OutPlaybackId);
	UFUNCTION(BlueprintPure, Category="Narrative")
	FGuid GetActivePlaybackId() const { return ActivePlayback.PlaybackId; }

	UFUNCTION(BlueprintPure, Category="Narrative")
	AActor* GetDialogueSource() const;

	UFUNCTION(BlueprintPure, Category="Narrative|Points")
	bool TryGetDialoguePointTransform(FName PointName, FTransform& WorldTransform) const;

	UFUNCTION(BlueprintPure, Category="Narrative")
	AActor* GetSpeakerActor(FGuid SpeakerGuid) const;

	// Only this playback can change its speaker bindings. Passing no Actor clears an unstaged binding.
	UFUNCTION(BlueprintCallable, Category="Narrative|Speaker")
	bool BindSpeakerActor(FGuid PlaybackId, FGuid SpeakerGuid, AActor* Actor);

	UFUNCTION(BlueprintCallable, Category="Narrative|Speaker")
	bool SetSpeakerStaged(FGuid PlaybackId, FGuid SpeakerGuid, bool bStaged);

	// Sends a story-mode request to an RPG AI controller. Its StateTree chooses whether to enter a story state.
	UFUNCTION(BlueprintCallable, Category="Narrative|AI")
	bool SetActorStoryMode(FGuid PlaybackId, AActor* Actor, bool bRequested);

	// Each caller owns one handle. Participation lasts until explicitly removed or this playback ends.
	// Returns an invalid handle for an invalid actor/playback or synchronous cancellation.
	UFUNCTION(BlueprintCallable, Category="Narrative|Participants")
	FGuid AddDialogueParticipant(FGuid PlaybackId, AActor* Actor);

	// Releases only this registration; other registrations and speaker bindings continue to hold story mode.
	UFUNCTION(BlueprintCallable, Category="Narrative|Participants")
	bool RemoveDialogueParticipant(FGuid PlaybackId, FGuid ParticipantHandle);

	UFUNCTION(BlueprintPure, Category="Narrative")
	FGuid GetCurrentSpeakerGuid() const;

	UFUNCTION(BlueprintPure, Category="Narrative")
	AActor* GetCurrentSpeakerActor() const;

	UFUNCTION(BlueprintCallable, Category="Narrative")
	bool AdvanceDialogue();

	UFUNCTION(BlueprintCallable, Category="Narrative")
	bool SelectOption(FGuid OptionGuid);

	UFUNCTION(BlueprintCallable, Category="Narrative")
	bool RefreshOptions();

	UFUNCTION(BlueprintCallable, Category="Narrative")
	void StopDialogue();

	UFUNCTION(BlueprintPure, Category="Narrative")
	bool IsDialogueActive() const { return State != ENarrativePlaybackState::Idle; }
	virtual bool IsPlayerDialogueActive() const override { return IsDialogueActive(); }

	UFUNCTION(BlueprintPure, Category="Narrative")
	UDialogue* GetActiveDialogue() const { return ActiveDialogue; }

	UFUNCTION(BlueprintPure, Category="Narrative")
	ENarrativePlaybackState GetPlaybackState() const { return State; }

	UFUNCTION(BlueprintPure, Category="Narrative")
	UNarrativeNodeInfo* GetCurrentNodeInfo() const;

	UFUNCTION(BlueprintPure, Category="Narrative")
	FDialogueLine GetCurrentLine() const { return CurrentLine; }

	// Sequence subtitles share presentation events but never wait for AdvanceDialogue or presenter completion.
	UFUNCTION(BlueprintPure, Category="Narrative|Sequence")
	bool IsSequenceSubtitleShowing() const { return bSequenceSubtitlePresented; }

	UFUNCTION(BlueprintPure, Category="Narrative|Sequence")
	FName GetSequenceSubtitleId() const { return SequenceSubtitleId; }

	UFUNCTION(BlueprintPure, Category="Narrative|Sequence")
	ULevelSequencePlayer* GetActiveSequencePlayer() const
	{
		return SequencePlayer.Get();
	}

	// Whether the most recently entered mark belongs to a time-advancing cycle; handoff is queried separately.
	UFUNCTION(BlueprintPure, Category="Narrative|Sequence")
	bool IsSequenceIdleLooping() const { return bSequenceIdleLoop; }

	UFUNCTION(BlueprintPure, Category="Narrative|Sequence")
	bool IsSequencePlayingInBackground() const { return bSequenceGraphYielded; }

	UFUNCTION(BlueprintPure, Category="Narrative|Sequence")
	FName GetActiveSequenceMark() const;


	UFUNCTION(BlueprintPure, Category="Narrative")
	TArray<FNarrativeOptionView> GetCurrentOptions() const { return CurrentOptions; }

	// Returns the tag of the current presentation node, or an empty tag outside presentation nodes.
	UFUNCTION(BlueprintPure, Category="Narrative|UI")
	FGameplayTag GetCurrentPresentationTag() const;

	// Resolves an exact tag override or default for the effective interaction mode. Modes never share fallbacks.
	UFUNCTION(BlueprintPure, Category="Narrative|UI")
	TSubclassOf<UUserWidget> ResolveDialogueWidgetClass(FGameplayTag PresentationTag) const;

	// Typed Focused lookup for UIControlComponent.PushWidget.
	UFUNCTION(BlueprintPure, Category="Narrative|UI")
	TSubclassOf<UWidgetBase> ResolveFocusedDialogueWidgetClass(FGameplayTag PresentationTag) const;

	// The automatically managed dialogue page/subtitle. Null when unconfigured or after cleanup.
	UFUNCTION(BlueprintPure, Category="Narrative|UI")
	UUserWidget* GetDialogueWidget() const { return ManagedDialogueWidget; }

	// True only while restoring current content after a mode/class change; do not restart voice or entry effects.
	UFUNCTION(BlueprintPure, Category="Narrative|UI")
	bool IsRefreshingDialogueWidget() const { return bRefreshingDialogueWidget; }


public:
	UFUNCTION(BlueprintPure, Category="Narrative|Interaction")
	EDialogueInteractionMode GetInteractionMode() const { return bOptionFocus ? EDialogueInteractionMode::Focused : InteractionMode; }

	UFUNCTION(BlueprintCallable, Category="Narrative|Interaction")
	void SetInteractionMode(EDialogueInteractionMode Mode);

	UFUNCTION(BlueprintPure, Category="Narrative|Auto")
	EDialogueAdvanceMode GetAdvanceMode() const;

	UFUNCTION(BlueprintCallable, Category="Narrative|Auto")
	void SetAdvanceMode(EDialogueAdvanceMode Mode);

	UFUNCTION(BlueprintPure, Category="Narrative|Auto")
	int64 GetLinePresentationToken() const { return PresentationToken; }

	// Call during OnLinePresented before launching asynchronous text/audio work.
	UFUNCTION(BlueprintCallable, Category="Narrative|Auto")
	bool BeginLinePresentation(int64 Token, bool bWaitForText, bool bWaitForVoice);

	UFUNCTION(BlueprintCallable, Category="Narrative|Auto")
	void ReportLineTextCompleted(int64 Token);

	// A failed/interrupted voice also releases its wait; cancellation never reports normal dialogue completion.
	UFUNCTION(BlueprintCallable, Category="Narrative|Auto")
	void ReportLineVoiceCompleted(int64 Token);

	UPROPERTY(BlueprintAssignable, Category="Narrative|Interaction")
	FNarrativeInteractionChanged OnInteractionModeChanged;

public:
	UFUNCTION(BlueprintPure, Category="Narrative|Camera")
	UNarrativeCameraDirector* GetCameraDirector() const { return CameraDirector; }

	// Transfers a fully covered overlay. The old dialogue can no longer release the returned lease.
	UFUNCTION(BlueprintCallable, Category="Narrative|Transition")
	FScreenTransitionHandle TransferDialogueTransition(UObject* NewOwner);

public:
	// Null provides solid-black fading without requiring a Widget Blueprint or material asset.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Narrative|Transition")
	TObjectPtr<UDialogueTransitionStyle> DefaultTransitionStyle;

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Narrative|Camera")
	bool bEnableDialogueCamera = false;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Narrative|Camera")
	TObjectPtr<UDialogueCameraProfile> DefaultCameraProfile;

	// Null uses the native director. Blueprint subclasses may customize actor framing.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Narrative|Camera", meta=(AllowAbstract="false"))
	TSubclassOf<UNarrativeCameraDirector> CameraDirectorClass;

public:
	// Focused dialogue box used for both dialogue lines and player options.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Narrative|UI", meta=(AllowAbstract="false"))
	TSubclassOf<UWidgetBase> DefaultDialogueWidgetClass;

	// Focused dialogue box classes selected by an exact presentation tag match.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Narrative|UI", meta=(AllowAbstract="false"))
	TMap<FGameplayTag, TSubclassOf<UWidgetBase>> DialogueWidgetClassOverrides;

	// Passive dialogue box used while gameplay controls remain available.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Narrative|UI|FreeMovement", meta=(AllowAbstract="false"))
	TSubclassOf<UUserWidget> DefaultFreeMovementDialogueWidgetClass;

	// FreeMovement overrides are independent of the Focused dialogue box settings.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Narrative|UI|FreeMovement", meta=(AllowAbstract="false"))
	TMap<FGameplayTag, TSubclassOf<UUserWidget>> FreeMovementDialogueWidgetClassOverrides;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Narrative|UI", AdvancedDisplay)
	ERPGUILayer DialogueWidgetLayer = ERPGUILayer::Modal;

	// Passive player-screen overlay; the default sits below the default Root Layout Z-order.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Narrative|UI|FreeMovement", AdvancedDisplay)
	int32 FreeMovementDialogueZOrder = -1;

	// UI configuration/creation failures do not terminate the narrative or suppress observation events.
	UPROPERTY(BlueprintReadOnly, Transient, Category="Narrative|UI")
	FString DialogueWidgetDiagnostic;


public:
	UFUNCTION(BlueprintPure, Category="Narrative|QTE")
	FNarrativeQTEView GetQTEView() const;
	UFUNCTION(BlueprintPure, Category="Narrative|QTE")
	TSubclassOf<UWidgetBase> ResolveQTEWidgetClass(FGameplayTag PresentationTag) const;

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Narrative|QTE")
	FTaggedInputCaptureSettings QTEInputSettings;
	// Null uses the native prompt/countdown widget. Custom classes can query GetQTEView.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Narrative|QTE", meta=(AllowAbstract="false"))
	TSubclassOf<UWidgetBase> DefaultQTEWidgetClass;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Narrative|QTE", meta=(AllowAbstract="false"))
	TMap<FGameplayTag, TSubclassOf<UWidgetBase>> QTEWidgetClassOverrides;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Narrative|QTE")
	ERPGUILayer QTEWidgetLayer = ERPGUILayer::Modal;
	UPROPERTY(BlueprintAssignable, Category="Narrative|QTE")
	FNarrativeQTEPresented OnQTEPresented;
	UPROPERTY(BlueprintAssignable, Category="Narrative|QTE")
	FNarrativeQTEEnded OnQTEEnded;

public:
	UPROPERTY(BlueprintAssignable, Category="Narrative")
	FNarrativeLinePresented OnLinePresented;

	// Presenters can hide the previous line when an animation-only node follows it.
	UPROPERTY(BlueprintAssignable, Category="Narrative")
	FNarrativeLineCleared OnLinePresentationCleared;

	UPROPERTY(BlueprintAssignable, Category="Narrative")
	FNarrativeOptionsPresented OnOptionsPresented;

	UPROPERTY(BlueprintAssignable, Category="Narrative")
	FNarrativePlaybackEnded OnDialogueEnded;

	UPROPERTY(BlueprintReadOnly, Transient, Category="Narrative")
	FString LastDiagnostic;

private:
	void StartSpeakerMove(const UNarrativeMoveSpeakerNodeInfo& Info);
	void PollSpeakerMove();
	void ResolveSpeakerMove(bool bArrived, const FString& Diagnostic = FString());
	void ReleaseSpeakerMove();
	void StartQuestGrant(const class UNarrativeGrantQuestNodeInfo& Info);
	void ResolveQuestGrant(bool bAccepted, const FString& Diagnostic, uint64 Request);
	void ReleaseQuestGrant();
	void ReleaseLoadingPresentation();
	void StartUI(const UNarrativeShowUINodeInfo* Info);
	void ReleaseUI(ENarrativeUIResult Result, bool bNotify = true);
	void HandleUIResolved(UNarrativeUIRequest* Request, ENarrativeUIResult Result, const FString& Diagnostic);
	void StartQTE(const UNarrativeQTENodeInfo* Info);
	void ReleaseQTE(bool bNotifyCancelled = true);
	void NotifyQTEReady(UNarrativeQTERequest* Request);
	void HandleQTEResolved(UNarrativeQTERequest* Request, ENarrativeQTEResult Result, const FString& Diagnostic);
	void ApplyInteraction(bool bForceNotify = false);
	void ReleaseUIControl();
	UUserWidget* EnsureDialogueWidget(FGameplayTag Tag);
	void ReleaseDialogueWidget(ENarrativeEndReason Reason, const FString& Diagnostic = FString());
	void PublishLinePresentation(const FText& Speaker, const FDialogueLine& Line, FGameplayTag Tag);
	void PublishOptionPresentation(const TArray<FNarrativeOptionView>& Options, FGameplayTag Tag);
	void ClearDialogueWidgetLine();
	void ClearDialogueWidgetOptions();
	void RefreshDialogueWidget();
	void UpdateDialogueWidgetVisibility();

	void StartLinePresentation();
	void ClearLinePresentation();
	void ArmAutoAdvance();
	void TickAutoAdvance();

	UNarrativeRuntimeNode* SelectDialogueStart(const FDialogueStartSelection& Selection, UDialogueSubsystem* Progress,
		FGuid DialogueId, bool bAllowReplay, FGuid& StartId);
	bool ValidateGraph(FString& Diagnostic) const;
	void Pump();
	void ExecuteCurrentNode();
	bool StartDialogueAnimation(const UNarrativeDialogueNodeInfo* Info);
	void CompleteDialogueNode();
	void HandleDialogueAnimationFinished(UNarrativeDialogueAnimation* Player);
	void ReleaseDialogueAnimations();
	void FollowOutput(int32 Index, bool bNotifyFinished = true);
	// Hold end notifications until the outermost playback operation has unwound its guards.
	class FScopedDialogueOperation
	{
	public:
		explicit FScopedDialogueOperation(UNarrativeSystemComponent& Component);
		~FScopedDialogueOperation();
		FScopedDialogueOperation(const FScopedDialogueOperation&) = delete;
		FScopedDialogueOperation& operator=(const FScopedDialogueOperation&) = delete;

	private:
		TStrongObjectPtr<UNarrativeSystemComponent> Owner;
	};

	void Finish(ENarrativeEndReason Reason, const FString& Diagnostic = FString());
	void DispatchPendingDialogueEnd();
	bool IsCurrentSpeakerRequest(FGuid PlaybackId) const;
	void RestoreStagedSpeaker(FGuid SpeakerGuid);
	void ReleaseSpeakerPresentation(FGuid PlaybackId);
	void RefreshParticipantStoryRequests();
	void ReleaseParticipantStoryRequests();
	void SetInteractionModeWithParticipants(EDialogueInteractionMode Mode, const TArray<FDialogueStoryModeParticipant>& Participants);

	UFUNCTION()
	void HandleParticipantControllerChanged(APawn* Pawn, AController* OldController, AController* NewController);

	UFUNCTION()
	void HandleParticipantPossessionChanged(APawn* OldPawn, APawn* NewPawn);

	UFUNCTION()
	void HandleParticipantEndPlay(AActor* Actor, EEndPlayReason::Type EndPlayReason);

	UFUNCTION()
	void HandleStagedPawnControllerChanged(APawn* Pawn, AController* OldController, AController* NewController);
	bool InvokePredicate(FName Name, UNarrativePlayerOptionsNodeInfo* Options, int32 Index, bool& Result);
	bool NotifyDialogueEvent(EDialogueEventType EventType);
	bool NotifyNodeEvent(UNarrativeNodeInfo* Info, const FNarrativeNodeEventData& Data = FNarrativeNodeEventData());
	bool BuildOptions(UNarrativePlayerOptionsNodeInfo* Info);
	FDialogueLine ResolveLine(const FDialogueLine& Source);
	void ReleaseCutscene(bool bResumeCamera = true, ENarrativeSequenceEventType Result = ENarrativeSequenceEventType::Cancelled);
	void CaptureSequenceExitCamera(ULevelSequencePlayer& Player);
	void HandoffSequenceCamera(const UNarrativeCutsceneNodeInfo* Info, AActor* EntryView, AActor* ExitView,
		const TOptional<FMinimalViewInfo>& ExitPOV);
	bool BindReplaceableSequenceSpeakers(ALevelSequenceActor& Actor, const TArray<FDialogueSequenceSpeakerBinding>& Plan, FString& Diagnostic);
	void StartCutscene(const class UNarrativeCutsceneNodeInfo* Info);
	void QueueSequenceTransition(uint64 Request, ULevelSequencePlayer* Source);
	void ContinueSequenceAtMark(uint64 Request, ULevelSequencePlayer* Source, int32 Index, bool bAllowInitialAdvance);
	void ExecuteFade(const UNarrativeFadeNodeInfo* Info);
	void ReleaseTransition(EScreenTransitionResult Result = EScreenTransitionResult::Cancelled);
	void HandleTransitionFinished(FScreenTransitionHandle Handle, FGuid PlaybackId, EScreenTransitionResult Result, const FString& Diagnostic);

	void HandleCutsceneFinished(uint64 Request, ULevelSequencePlayer* Source);
	void HandleCutsceneStopped(uint64 Request, ULevelSequencePlayer* Source);
	bool IsSequenceSubtitleSource(const ULevelSequencePlayer* Source) const;
	bool PresentSequenceSubtitle(ULevelSequencePlayer* Source, const FDialogueSequenceSubtitle& Subtitle);
	bool ClearSequenceSubtitle(ULevelSequencePlayer* Source, FName SubtitleId);
	bool RegisterSubtitleSection(ULevelSequencePlayer* Source, FGuid Handle, FGuid SectionKey, uint32 SequenceId,
		int32 Priority, const FDialogueSequenceSubtitle& Subtitle);
	void UnregisterSubtitleSection(ULevelSequencePlayer* Source, FGuid Handle);
	void RefreshSubtitleSections(const UMovieSceneSequencePlayer& Source, FFrameTime CurrentTime, FFrameTime PreviousTime);
	void RefreshSequenceEvaluation(const UMovieSceneSequencePlayer& Source, FFrameTime CurrentTime, FFrameTime PreviousTime);
	void RefreshSequenceSpeakers(ULevelSequencePlayer& Source);
	void ReleaseSequenceSpeakers();
	bool PrepareSequenceEnemyGroups(const UNarrativeCutsceneNodeInfo& Info, FString& Diagnostic);
	void RefreshSequenceEnemyGroups(ULevelSequencePlayer& Source);
	void ReleaseSequenceEnemyGroups();

private:
	UPROPERTY(Transient)
	FDialogueStartContext SessionContext;

	TSharedPtr<FNarrativeSpeakerMove> ActiveSpeakerMove;
	FSimpleDelegate CancelQuestGrant;
	FSimpleDelegate LoadingPresentationRelease;

	EDialogueInteractionMode InteractionMode = EDialogueInteractionMode::Focused;
	EDialogueInteractionMode NotifiedMode = EDialogueInteractionMode::Focused;
	EDialogueAdvanceMode AdvanceMode = EDialogueAdvanceMode::Manual;
	bool bOptionFocus = false;
	bool bChangingInteraction = false;
	int64 PresentationToken = 0;
	bool bWaitText = false;
	bool bWaitVoice = false;
	double LineStarted = 0;
	double ReadyAt = -1;
	float ReadingDuration = 1;
	float LineDelay = 0.5f;
	FTimerHandle AutoTimer;
	UPROPERTY(Transient)
	TObjectPtr<UUserWidget> ManagedDialogueWidget;
	TWeakObjectPtr<UUIControlComponent> ManagedDialogueUI;
	TWeakObjectPtr<UUIWidgetStack> ManagedDialogueStack;
	ERPGUILayer ManagedDialogueLayer = ERPGUILayer::Modal;
	bool bManagedDialogueFocused = true;
	bool bUpdatingDialogueWidget = false;
	bool bRefreshingDialogueWidget = false;
	bool bWidgetOptionsPresented = false;
	FText ManagedSpeakerName;
	FGameplayTag ManagedPresentationTag;
	bool bHasPresentedLine = false;
	bool bSequenceSubtitlePresented = false;
	bool bChangingSequenceSubtitle = false;
	FGuid SequenceSpeakerGuid;
	FGameplayTag SequenceSubtitleTag;
	FName SequenceSubtitleId;
	FGuid ActiveSubtitleSection;
	bool bApplyingSubtitleSection = false;
	bool bRefreshingSubtitleSections = false;
	FDelegateHandle SequenceUpdatedHandle;
	FTSTicker::FDelegateHandle SequenceTransitionTickHandle;
	uint64 SequenceRequest = 0;
	bool bSequenceIdleLoop = false;
	bool bSequenceGraphYielded = false;
	FDialogueSequenceMarkPlan SequenceMarkPlan;
	TWeakObjectPtr<AActor> SequenceEntryView;
	TWeakObjectPtr<AActor> SequenceExitView;
	TOptional<FMinimalViewInfo> SequenceExitPOV;
	int32 SequencePendingMark = INDEX_NONE;
	TWeakObjectPtr<UNarrativeRuntimeNode> SequenceOwnerNode;

	struct FSubtitleSectionClaim
	{
		FGuid Handle;
		FGuid SectionKey;
		uint32 SequenceId = 0;
		int32 Priority = 0;
		FDialogueSequenceSubtitle Subtitle;
		bool bRejected = false;
	};
	TArray<FSubtitleSectionClaim> SubtitleSections;
	TArray<FDialogueSequenceSpeakerBinding> SequenceSpeakerPlan;
	struct FSequenceEnemyReservation
	{
		TWeakObjectPtr<AEnemyGroup> Group;
		FGuid Binding;
		FGuid Reservation;
	};
	TArray<FSequenceEnemyReservation> SequenceEnemyReservations;
	TMap<FGuid, TWeakObjectPtr<AActor>> SequenceOwnedSpeakers;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UNarrativeDialogueAnimation>> DialogueAnimations;

	TWeakObjectPtr<UNarrativeDialogueAnimation> WaitingAnimation;

	TWeakObjectPtr<UUIControlComponent> DialogueUIControl;
	TWeakObjectPtr<UScreenTransitionSubsystem> TransitionSubsystem;
	FScreenTransitionHandle TransitionLease;
	FGuid TransitionPlayback;
	TWeakObjectPtr<UNarrativeNodeInfo> TransitionOwnerInfo;
	bool bTransitionWaiting = false;
	FDelegateHandle TransitionFinishedHandle;

	TWeakObjectPtr<UDialogueSubsystem> ActiveProgress;
	FDelegateHandle ProgressReplacedHandle;
	FGuid ActiveDialogueId;

	struct FPendingDialogueEnd
	{
		FDialoguePlaybackInfo Playback;
		// Keep the definition alive if a callback collects garbage before we can publish the snapshot.
		TStrongObjectPtr<UClass> DialogueClass;
		TWeakObjectPtr<UDialogueSubsystem> Progress;
		ENarrativeEndReason Reason;
		FString Diagnostic;
	};
	TOptional<FPendingDialogueEnd> PendingDialogueEnd;
	int32 DialogueOperationDepth = 0;
	bool bDispatchingDialogueEnd = false;

	UPROPERTY(Transient, DuplicateTransient)
	FDialoguePlaybackInfo ActivePlayback;
	uint64 ActiveProgressRevision = 0;

	UPROPERTY(Transient)
	TObjectPtr<UNarrativeQTERequest> ActiveQTE;

	UPROPERTY(Transient)
	TObjectPtr<UNarrativeUIRequest> ActiveUI;

	UPROPERTY(Transient)
	TObjectPtr<UNarrativeCameraDirector> CameraDirector;

	UPROPERTY(Transient)
	TWeakObjectPtr<AActor> DialogueSource;

	UPROPERTY(Transient)
	TMap<FGuid, TWeakObjectPtr<AActor>> SpeakerActors;

	// Separate source handles share the same per-Pawn story-mode request with speaker bindings.
	TMap<FGuid, TWeakObjectPtr<AActor>> DialogueParticipants;
	TArray<FDialogueStoryModeParticipant> RetainedStoryModeParticipants;
	// Retained native LS actors can still satisfy role selectors after their sequence binding retires.
	TMap<FGuid, TWeakObjectPtr<AActor>> SequenceParticipantSpeakers;
	// Native LS pawns remain participants for this dialogue even after their sequence retires.
	TSet<TWeakObjectPtr<APawn>> SequenceSpawnedParticipants;

	struct FStagedSpeaker
	{
		TWeakObjectPtr<AActor> Actor;
		TWeakObjectPtr<UBrainComponent> PausedBrain;
		TWeakObjectPtr<UCharacterMovementComponent> DisabledMovement;
		uint8 PreviousMovementMode = 0;
		uint8 PreviousCustomMovementMode = 0;
		bool bWasHidden = false;
		bool bHadCollision = false;
	};
	TMap<FGuid, FStagedSpeaker> StagedSpeakers;
	TMap<TWeakObjectPtr<AActor>, TWeakObjectPtr<ARPGAIController>> StoryControllers;
	struct FParticipantStoryRequest
	{
		FGuid RequestId;
		TWeakObjectPtr<ARPGAIController> Controller;
	};
	TMap<TWeakObjectPtr<APawn>, FParticipantStoryRequest> ParticipantStoryRequests;
	TSet<TWeakObjectPtr<AActor>> ParticipantObservedActors;
	TSet<TWeakObjectPtr<ARPGAIController>> ParticipantObservedControllers;
	bool bRefreshingParticipantStoryRequests = false;
	bool bParticipantStoryRefreshPending = false;
	bool bUpdatingSpeakerStage = false;

	TMap<FName, FTransform> DialoguePoints;

	UPROPERTY(Transient)
	TObjectPtr<UDialogue> ActiveDialogue;

	UPROPERTY(Transient)
	TObjectPtr<UNarrativeRuntimeGraph> ActiveGraph;

	UPROPERTY(Transient)
	TObjectPtr<UNarrativeRuntimeNode> CurrentNode;

	UPROPERTY(Transient)
	TObjectPtr<ULevelSequencePlayer> SequencePlayer;

	UPROPERTY(Transient)
	TObjectPtr<ALevelSequenceActor> SequenceActor;

	UPROPERTY(Transient)
	TObjectPtr<UNarrativeSequenceCallbacks> SequenceCallbacks;

	UPROPERTY(Transient)
	FDialogueLine CurrentLine;

	UPROPERTY(Transient)
	TArray<FNarrativeOptionView> CurrentOptions;

	ENarrativePlaybackState State = ENarrativePlaybackState::Idle;
	TMap<FGuid, TSet<FGuid>> SelectedOptions;
	uint64 Generation = 0;
	bool bPumping = false;
	bool bFinishing = false;
	bool bNotifyingNodeEvent = false;
	bool bEndingPlay = false;

};
