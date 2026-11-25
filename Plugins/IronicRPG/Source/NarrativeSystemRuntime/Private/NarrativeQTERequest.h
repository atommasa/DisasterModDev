// Copyright Ironic Studio. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Misc/FrameRate.h"
#include "Narrative/NarrativeQTETypes.h"
#include "Input/TaggedInputCapture.h"
#include "NarrativeQTERequest.generated.h"

class UNarrativeSystemComponent;
class UNarrativeQTENodeInfo;
class UNarrativeRuntimeNode;
class URPGAbilitySystemComponent;
class UUIControlComponent;
class UWidgetBase;
class APawn;
class ULevelSequencePlayer;
class ULevelSequence;
class UMovieSceneSequencePlayer;
enum class ENarrativeSequenceEventType : uint8;
enum class ERPGUILayer : uint8;
enum class EInputRouteResult : uint8;

UCLASS()
class UNarrativeQTERequest : public UObject
{
	GENERATED_BODY()
	friend class UNarrativeSystemComponent;

public:
	bool Start(UNarrativeSystemComponent* Owner, const UNarrativeQTENodeInfo* Info, TSubclassOf<UWidgetBase> WidgetClass,
		const FTaggedInputCaptureSettings& InputSettings, ERPGUILayer Layer, FString& Diagnostic);
	void Stop();
	FNarrativeQTEView GetView() const;
	virtual UWorld* GetWorld() const override;
	virtual void BeginDestroy() override;

private:
	bool Tick(float DeltaTime);
	void Capture(const FTaggedInputEvent& Event);
	EInputRouteResult Input(const FTaggedInputEvent& Event);
	double GetInputClock() const;
 double GetDeadlineClock() const;
 bool AdvanceChallenge(FTaggedInputChallenge& Sample, double Clock) const;
 void ResolveChallengeResult();
 void ResolveDeadline();
 void SampleChallenge(double Clock, bool bNaturalEnd = false);
 bool IsChallengeActive(bool bNaturalEnd = false) const;
 void ResolveLater(ENarrativeQTEResult Result, const FString& Diagnostic = FString());
	bool HasIdentity() const;
 bool BindSequenceSource(FString& Diagnostic);
 bool BindSequenceWindow(const UNarrativeQTENodeInfo* Info, FString& Diagnostic);
 bool HasSequenceIdentity() const;
 bool IsSequenceInputActive() const;
 FFrameTime GetSequenceTime() const;
 void ObserveSequenceTime(FFrameTime Time);
 void SequenceUpdated(const UMovieSceneSequencePlayer& Source, FFrameTime CurrentTime, FFrameTime PreviousTime);
 void SequenceRetiring(ULevelSequencePlayer* Source, ENarrativeSequenceEventType Result);
 void UpdateSequencePause();
 void ResumeSequencePlayback();

private:
	FGuid ID;
	uint64 OwnerGeneration = 0;
	TWeakObjectPtr<UNarrativeSystemComponent> Component;
	TWeakObjectPtr<UNarrativeRuntimeNode> OwnerNode;
	TWeakObjectPtr<APawn> Pawn;
	TWeakObjectPtr<URPGAbilitySystemComponent> ASC;
	uint32 ASCGeneration = 0;
	TWeakObjectPtr<UUIControlComponent> UI;
	UPROPERTY(Transient)
	TObjectPtr<UWidgetBase> Page;
	ERPGUILayer UILayer;
	ENarrativeQTEWindowMode WindowMode = ENarrativeQTEWindowMode::TimeLimit;
 TWeakObjectPtr<ULevelSequencePlayer> Sequence;
 TWeakObjectPtr<ULevelSequence> SequenceAsset;
 uint64 SequenceRequest = 0;
 FFrameRate SequenceRate;
 int32 WindowStart = 0;
 int32 WindowEnd = 0;
 FFrameTime LastSequenceTime;
 FDelegateHandle SequenceUpdateHandle;
 bool bSequenceBound = false;
 bool bDeadlineReached = false;
 bool bSequenceRetiredAtEnd = false;
 bool bOwnsSequencePause = false;
 FDelegateHandle InputListener;
	FGuid CaptureHandle;
	FTSTicker::FDelegateHandle Ticker;
	FNarrativeQTEView View;
 FTaggedInputChallenge Challenge;
 double LastInputClock = 0;
 bool bInputWasActive = false;
 bool bWindowActivated = false;
	ENarrativeQTEWrongInputPolicy WrongInputPolicy = ENarrativeQTEWrongInputPolicy::Ignore;
	ENarrativeQTEResult PendingResult = ENarrativeQTEResult::Cancelled;
	FString PendingDiagnostic;
	double LastWorldTime = 0;
	double Elapsed = 0;
	double PreparationElapsed = 0;
	bool bLive = false;
	bool bReady = false;
	bool bWasActive = false;
	bool bWasTop = false;
	bool bPending = false;
	bool bRoutingCapture = false;
};
