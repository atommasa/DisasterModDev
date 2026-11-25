// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "DialogueDataTypes.generated.h"

UENUM(BlueprintType)
enum class EDialogueInteractionMode : uint8 { Focused, FreeMovement };

UENUM(BlueprintType)
enum class EDialogueAdvanceMode : uint8 { Manual, Auto };

UENUM(BlueprintType)
enum class EOptionDisabledDisplayPolicy : uint8
{
	None,
	ShowDisabled,
	Hide
};

UENUM(BlueprintType)
enum class EOptionSelectedDisplayPolicy : uint8
{
	None,
	ShowNormally,
	ShowAsSelected,
	Hide
};

/**
 * 
 */
USTRUCT(BlueprintType)
struct NARRATIVESYSTEMRUNTIME_API FDialogueLine
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Content", meta=(MultiLine="true"))
	FText DialogueText;

	// Negative uses the localized text length estimate.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Auto", meta=(ClampMin="-1"))
	float AutoAdvanceDuration = -1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Audio")
	TSoftObjectPtr<USoundBase> DialogueSound;

	// Legacy payload. Dialogue nodes migrate this to their independent Animation settings.
	UPROPERTY(BlueprintReadOnly, Category="Animation", meta=(DeprecatedProperty, DeprecationMessage="Use DialogueNode.Animation."))
	TSoftObjectPtr<UAnimMontage> DialogueMontage;

	static void ExtractDialogueVariableNames(const FText& Text, TSet<FName>& OutVariableNames)
	{
		const FString SourceString = Text.ToString();

		// Support:
		// {gold}
		// { player.name }
		// {quest:reward-gold}
		FRegexPattern Pattern(
			TEXT("\\{\\s*([A-Za-z_][A-Za-z0-9_\\.:-]*)\\s*\\}")
		);

		FRegexMatcher Matcher(Pattern, SourceString);

		while (Matcher.FindNext())
		{
			const FString VariableString = Matcher.GetCaptureGroup(1);

			if (!VariableString.IsEmpty())
			{
				OutVariableNames.Add(FName(*VariableString));
			}
		}
	}

};

/**
 *
 */
USTRUCT(BlueprintType)
struct NARRATIVESYSTEMRUNTIME_API FOptionLine
{
	GENERATED_BODY()

public:
	UPROPERTY(BlueprintReadOnly, Category="Identity", meta=(IgnoreForMemberInitializationTest))
	FGuid OptionGuid = FGuid::NewGuid();

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Dialogue")
	FDialogueLine DialogueLine;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="History")
	bool bTrackSelected = false;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Display", meta=(DisplayName="Selected Display Policy Overridden"))
	EOptionSelectedDisplayPolicy SelectedDisplayPolicy = EOptionSelectedDisplayPolicy::None;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Display", meta=(DisplayName="Disabled Display Policy Overridden"))
	EOptionDisabledDisplayPolicy DisabledDisplayPolicy = EOptionDisabledDisplayPolicy::None;

};
