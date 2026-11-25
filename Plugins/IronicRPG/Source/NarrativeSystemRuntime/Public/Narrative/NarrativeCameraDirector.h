// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Narrative/DialogueCameraTypes.h"
#include "Narrative/DialogueStartContext.h"
#include "NarrativeCameraDirector.generated.h"

class UNarrativeSystemComponent;
class APlayerController;
class ACameraActor;
class APawn;

// Owns camera presentation for one dialogue request. The camera manager remains the final view authority.
UCLASS(BlueprintType, Blueprintable)
class NARRATIVESYSTEMRUNTIME_API UNarrativeCameraDirector : public UObject
{
	GENERATED_BODY()

public:
	virtual UWorld* GetWorld() const override;
	virtual void BeginDestroy() override;
	void Initialize(UNarrativeSystemComponent* InComponent, const FDialogueStartContext& Context, const UDialogueCameraProfile* Profile);
	bool ApplyShot(const FDialogueCameraShot& Shot, ACameraActor* BlendSource = nullptr, const struct FViewTargetTransitionParams* Transition = nullptr);
	// Resolve Default through this session's profile; KeepCurrent never replaces a retained sequence.
	bool RequestsCameraChange(const FDialogueCameraShot& Shot) const;
	void SuspendForCutscene();
	void ResumeAfterCutscene(bool bResetView = false);
	void End(bool bRestoreView = true);

	UFUNCTION(BlueprintNativeEvent, Category="Narrative|Camera")
	bool CalculateActorShot(AActor* Target, const FDialogueCameraShot& Shot, FTransform& Transform, float& FieldOfView) const;
	virtual bool CalculateActorShot_Implementation(AActor* Target, const FDialogueCameraShot& Shot, FTransform& Transform, float& FieldOfView) const;

public:
	UPROPERTY(BlueprintReadOnly, Transient, Category="Narrative|Camera")
	FString LastDiagnostic;

private:
	bool Update(float DeltaTime);
	bool OwnsView() const;
	bool AcquireControl();
	void ReleaseControl();
	void SetView(AActor* Target, float BlendTime, bool bLockOutgoing = true);
	void SetView(AActor* Target, const FViewTargetTransitionParams& Transition);
	void RetireCamera(float Delay);
	AActor* ResolveTarget(const FDialogueCameraShot& Shot) const;
	bool UpdateActorCamera(AActor* Target, const FDialogueCameraShot& Shot);

private:
	TWeakObjectPtr<UNarrativeSystemComponent> Component;
	TWeakObjectPtr<APlayerController> Controller;
	TWeakObjectPtr<APawn> OriginalPawn;
	TWeakObjectPtr<AActor> OriginalView;
	TWeakObjectPtr<AActor> ExpectedView;
	TWeakObjectPtr<AActor> TrackedActor;
	TWeakObjectPtr<ACameraActor> ActorCamera;
	TMap<FGameplayTag, TWeakObjectPtr<AActor>> SceneCameras;
	FDialogueCameraShot DefaultShot;
	FDialogueCameraShot ActiveShot;
	FTSTicker::FDelegateHandle TickHandle;
	uint64 ControlToken = 0;
	float BlendInTime = 0.25f;
	float BlendOutTime = 0.25f;
	bool bEnded = false;
	bool bRevoked = false;
	bool bSuspended = false;
	bool bHasView = false;
};
