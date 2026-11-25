// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Narrative/DialogueAnimationTypes.h"
#include "NarrativeDialogueAnimation.generated.h"

class AActor;
class UAnimInstance;
class USkeletalMeshComponent;
struct FStreamableHandle;
class UNarrativeDialogueAnimation;

enum class EDialogueAnimationResult : uint8 { Running, Completed, Interrupted, Failed, Cancelled };
DECLARE_MULTICAST_DELEGATE_OneParam(FDialogueAnimationFinished, UNarrativeDialogueAnimation*);

// Owns asynchronous loading and one exact montage instance. Notifications are deferred out of animation evaluation.
UCLASS()
class UNarrativeDialogueAnimation : public UObject
{
	GENERATED_BODY()

public:
	bool Start(AActor* Actor, const FDialogueAnimationSettings& Settings);
	void Cancel();
	EDialogueAnimationResult GetResult() const { return Result; }
	const FString& GetDiagnostic() const { return Diagnostic; }
	FDialogueAnimationFinished OnFinished;

protected:
	virtual void BeginDestroy() override;

private:
	void StartLoadedMontage();
	bool Tick(float DeltaTime);
	void StopOwnedInstance();

private:
	UPROPERTY(Transient)
	FDialogueAnimationSettings Config;

	TWeakObjectPtr<AActor> Target;
	TWeakObjectPtr<USkeletalMeshComponent> Mesh;
	TWeakObjectPtr<UAnimInstance> AnimInstance;
	TSharedPtr<FStreamableHandle> LoadHandle;
	FTSTicker::FDelegateHandle Ticker;
	int32 InstanceId = INDEX_NONE;
	EDialogueAnimationResult Result = EDialogueAnimationResult::Running;
	FString Diagnostic;
};
