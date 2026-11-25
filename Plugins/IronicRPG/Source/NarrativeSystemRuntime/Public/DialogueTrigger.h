// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "GameplayTagContainer.h"
#include "DataTypes/RPGId.h"
#include "Narrative/DialogueStartContext.h"
#include "DialogueTrigger.generated.h"

class UDialogue;
class UBoxComponent;
class UPrimitiveComponent;
class APlayerController;
class APawn;
class UCharacterSubsystem;
class ABaseCharacter;

UENUM(BlueprintType)
enum class EDialogueSceneMissingPolicy : uint8 { RequireExisting, SpawnIfMissing };

USTRUCT(BlueprintType)
struct NARRATIVESYSTEMRUNTIME_API FDialogueScenePoint
{
	GENERATED_BODY()

public:
	// Unique local key. Bindings use this name, never the array index.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Point")
	FName PointName;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Point", meta=(MakeEditWidget))
	FTransform RelativeTransform;

	// YawOnly keeps upright characters; FullRotation applies the entire authored orientation.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Point")
	EDialoguePointRotationMode RotationMode = EDialoguePointRotationMode::YawOnly;
};

UENUM(BlueprintType)
enum class EDialogueSpeakerBindingSource : uint8
{
	SceneActor,
	PartyMember,
	PlayerPawn UMETA(DisplayName="Player Pawn")
};

UENUM(BlueprintType)
enum class EDialogueMissingPartyMember : uint8
{
	LeaveUnbound,
	AddToParty,
	ReplacePartySlot
};

USTRUCT(BlueprintType)
struct NARRATIVESYSTEMRUNTIME_API FDialogueSpeakerBinding
{
	GENERATED_BODY()

public:
	UPROPERTY(BlueprintReadOnly, Category="Dialogue")
	FGuid SpeakerGuid;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Dialogue")
	FText SpeakerName;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Dialogue")
	EDialogueSpeakerBindingSource Source = EDialogueSpeakerBindingSource::SceneActor;

	// Optional scene reference. Unloaded actors are not resolved automatically.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Dialogue",
		meta=(EditCondition="Source == EDialogueSpeakerBindingSource::SceneActor", EditConditionHides))
	TSoftObjectPtr<AActor> Actor;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Dialogue", meta=(EditCondition="Source == EDialogueSpeakerBindingSource::SceneActor", EditConditionHides))
	EDialogueSceneMissingPolicy MissingSceneActor = EDialogueSceneMissingPolicy::RequireExisting;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Dialogue", meta=(Type="Character", EditCondition="Source == EDialogueSpeakerBindingSource::SceneActor && MissingSceneActor == EDialogueSceneMissingPolicy::SpawnIfMissing", EditConditionHides))
	FRPGId SpawnCharacterId;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Dialogue", meta=(EditCondition="Source == EDialogueSpeakerBindingSource::SceneActor && MissingSceneActor == EDialogueSceneMissingPolicy::SpawnIfMissing", EditConditionHides))
	TSubclassOf<ABaseCharacter> SpawnCharacterClass;

	// Leave empty to use the Character ID authored on the Dialogue speaker.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Dialogue",
		meta=(Type="Character", EditCondition="Source == EDialogueSpeakerBindingSource::PartyMember", EditConditionHides))
	FRPGId PartyCharacterId;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Dialogue",
		meta=(EditCondition="Source == EDialogueSpeakerBindingSource::PartyMember", EditConditionHides))
	EDialogueMissingPartyMember IfMissing = EDialogueMissingPartyMember::LeaveUnbound;

	// One-based index in the current roster, including the player. The controlled slot cannot be replaced.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Dialogue",
		meta=(ClampMin="1", EditConditionHides,
			EditCondition="Source == EDialogueSpeakerBindingSource::PartyMember && IfMissing == EDialogueMissingPartyMember::ReplacePartySlot"))
	int32 PartySlot = 1;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Dialogue",
		meta=(GetOptions="GetPointNames", EditCondition="Source != EDialogueSpeakerBindingSource::PlayerPawn", EditConditionHides))
	FName StartPoint;

	// Stage an actor only if this speaker is already bound when playback starts.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Dialogue",
		meta=(EditCondition="Source != EDialogueSpeakerBindingSource::PlayerPawn", EditConditionHides))
	bool bStageForEntrance = false;
};

// Scene-authored dialogue, optional speaker bindings and opt-in player overlap activation.
UCLASS(BlueprintType, Blueprintable, ClassGroup=Narrative)
class NARRATIVESYSTEMRUNTIME_API ADialogueTrigger : public AActor
{
	GENERATED_BODY()

public:
	ADialogueTrigger();
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UFUNCTION(BlueprintPure, Category="Dialogue")
	AActor* GetBoundSpeakerActor(FGuid SpeakerGuid, APlayerController* PlayerController = nullptr) const;

	// Synchronizes authored rows by speaker identity while preserving existing scene references.
	UFUNCTION(CallInEditor, Category="Dialogue")
	void RefreshSpeakerBindings();

	UFUNCTION(BlueprintCallable, Category="Dialogue|Trigger")
	void SetOverlapTriggerEnabled(bool bEnabled);

	// Uses the requesting local player's Narrative component. Collision activation is optional.
	UFUNCTION(BlueprintCallable, Category="Dialogue|Trigger")
	bool TryStartDialogue(APlayerController* PlayerController);

	UFUNCTION(BlueprintCallable, Category="Dialogue|Trigger")
	bool TryStartDialogueWithSelection(APlayerController* PlayerController, FDialogueStartSelection Selection);

	bool TryStartDialogueWithSelection(APlayerController* PlayerController, FDialogueStartSelection Selection, FGuid& OutPlaybackId);

	// Prepares missing party speakers asynchronously before using this Trigger's configured Start.
	UFUNCTION(BlueprintCallable, Category="Dialogue|Trigger")
	void RequestStartDialogue(APlayerController* PlayerController);

	// Completion may run synchronously when the current party already satisfies the bindings.
	void PrepareDialogueParty(APlayerController* PlayerController, TFunction<void(bool)> Completion, TFunction<bool()> IsRequestCurrent = {});

#if WITH_EDITOR
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
	virtual void PostEditUndo() override;
#endif

	// Returns false for missing, unnamed, duplicate or invalid points.
	UFUNCTION(BlueprintPure, Category="Dialogue|Points")
	bool TryGetPointTransform(FName PointName, FTransform& WorldTransform) const;

	UFUNCTION()
	TArray<FString> GetPointNames() const;

	FDialogueStartContext BuildStartContext(APlayerController* PlayerController, const TArray<AActor*>& PartyMembers) const;

public:
	// All point uses share this array. Transforms are relative to the Trigger.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Dialogue|Points", meta=(TitleProperty="PointName"))
	TArray<FDialogueScenePoint> Points;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Dialogue|Points", meta=(GetOptions="GetPointNames"))
	FName PlayerStartPoint;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Dialogue|Points", meta=(GetOptions="GetPointNames"))
	TArray<FName> PartyStartPoints;

public:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Dialogue|Trigger")
	TObjectPtr<UBoxComponent> TriggerVolume;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Dialogue|Trigger")
	bool bEnableOverlapTrigger = false;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Dialogue", meta=(AllowAbstract="false"))
	TSubclassOf<UDialogue> DialogueClass;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Dialogue")
	EDialogueStartMode StartMode = EDialogueStartMode::Auto;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Dialogue",
		meta=(DisplayName="Dialogue Start", EditCondition="StartMode == EDialogueStartMode::Specific", EditConditionHides))
	FGuid StartId;

	// Rows are derived from Dialogue.Speakers; every actor assignment is optional.
	UPROPERTY(EditInstanceOnly, BlueprintReadOnly, Category="Dialogue", EditFixedSize, meta=(TitleProperty="SpeakerName", NoResetToDefault))
	TArray<FDialogueSpeakerBinding> SpeakerBindings;

	// Loaded scene actors that stay in story mode for the entire dialogue, without requiring speaker slots.
	UPROPERTY(EditInstanceOnly, BlueprintReadOnly, Category="Dialogue|Participants")
	TArray<TSoftObjectPtr<AActor>> AdditionalParticipants;

	// Each actor must provide an active CameraComponent. References are never loaded automatically.
	UPROPERTY(EditInstanceOnly, BlueprintReadOnly, Category="Dialogue|Camera")
	TMap<FGameplayTag, TSoftObjectPtr<AActor>> CameraBindings;

#if WITH_EDITOR
	FSimpleMulticastDelegate OnSpeakerBindingsChanged;
#endif

private:
	void PrepareDialoguePartyRoster(APlayerController* Player, TFunction<void(bool)> Completion, TFunction<bool()> IsCurrent);
	void PrepareSceneSpeakers(APlayerController* Player, TFunction<void(bool)> Completion, TFunction<bool()> IsCurrent, int32 Index = 0);
	UCharacterSubsystem* GetCharacters() const;
	FRPGId ResolvePartyCharacterId(const FDialogueSpeakerBinding& Binding) const;
	AActor* ResolveSpeakerActor(const FDialogueSpeakerBinding& Binding, const TArray<AActor*>& PartyMembers, const APlayerController* PlayerController) const;
	void RequestStartDialogue(APlayerController* PlayerController, APawn* OverlappingPawn);
	void ApplyOverlapSettings();
	void HandlePlayerEntry(AActor* Actor);

	UFUNCTION()
	void HandleVolumeBeginOverlap(UPrimitiveComponent* Component, AActor* OtherActor, UPrimitiveComponent* OtherComponent,
		int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult);

	UFUNCTION()
	void HandleVolumeEndOverlap(UPrimitiveComponent* Component, AActor* OtherActor, UPrimitiveComponent* OtherComponent, int32 OtherBodyIndex);

private:
	TMap<FGuid, TWeakObjectPtr<AActor>> GeneratedSceneSpeakers;
	bool bPreparingSceneSpeakers = false;
	TSet<TWeakObjectPtr<APawn>> EnteredPlayers;
	bool bPreparingDialogueParty = false;
	bool bDialogueTriggerEndedPlay = false;
};
