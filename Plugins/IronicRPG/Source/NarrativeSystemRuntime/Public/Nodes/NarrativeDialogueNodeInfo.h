

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "UObject/NoExportTypes.h"
#include "Nodes/DialogueVariableParsable.h"
#include "Kismet/GameplayStatics.h"
#include "NarrativeNodeInfo.h"
#include "Narrative/DialogueDataTypes.h"
#include "Narrative/DialogueCameraTypes.h"
#include "Narrative/DialogueAnimationTypes.h"
#include "NarrativeDialogueNodeInfo.generated.h"

UCLASS()
class NARRATIVESYSTEMRUNTIME_API ANarrativeAudioHelper : public AActor
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category = "Narrative|Audio")
	void Play2DSound(USoundBase* Sound)
	{
		if (Sound)
		{
			UGameplayStatics::PlaySound2D(this, Sound);
		}
	}
};

/**
 * 
 */
UCLASS(BlueprintType)
class NARRATIVESYSTEMRUNTIME_API UNarrativeDialogueNodeInfo : public UNarrativeNodeInfo, public IDialogueVariableParsable
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Camera")
	FDialogueCameraShot CameraShot;

	// Selected speaker identity; the display name remains a fallback for legacy content.
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Speaker", AdvancedDisplay)
	FGuid SpeakerGuid;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="UI")
	FGameplayTag PresentationTag;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Speaker")
	FText SpeakerName;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Speaker")
	FText OverriddenName;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Dialogue")
	FDialogueLine DialogueLine;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Animation")
	FDialogueAnimationSettings Animation;

public:
	bool HasDialogueLine() const { return !DialogueLine.DialogueText.IsEmpty() || !DialogueLine.DialogueSound.IsNull(); }
	FDialogueAnimationSettings GetAnimationSettings() const;
	virtual void PostLoad() override;

public: // IDialogueVariableParsable interface
	virtual void GetDialogueLinesForVariableParsing(TArray<FDialogueLine>& OutDialogueLines) const override
	{
		if (HasDialogueLine()) { OutDialogueLines.Add(DialogueLine); }
	}

public:
	FText GetSpeakerDisplayName(const class UDialogue* Definition) const;

#if WITH_EDITOR
public:
	// Only an unambiguous legacy name may acquire an identity. Missing valid identities are never rebound by name.
	bool SynchronizeSpeaker(const UDialogue* Definition);

	UFUNCTION(CallInEditor, Category="Audio Preview")
	void TestDialogueSound()
	{
		for (TObjectIterator<UWorld> It; It; ++It)
		{
			UWorld* World = *It;
			if (World->WorldType == EWorldType::Editor)
			{
				TWeakObjectPtr<ANarrativeAudioHelper> Helper = World->SpawnActor<ANarrativeAudioHelper>();
				if (Helper.IsValid())
				{
					Helper->Play2DSound(DialogueLine.DialogueSound.Get());
					Helper->SetLifeSpan(3.0f);
				}

				break;
			}
		}
	}

#endif

};
