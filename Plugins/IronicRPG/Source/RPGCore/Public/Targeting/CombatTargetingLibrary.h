// Copyright Ironic Studio. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "Targeting/CombatTargetingTypes.h"
#include "CombatTargetingLibrary.generated.h"
class UCombatTargetingProfile;

UCLASS()
class RPGCORE_API UCombatTargetingLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()
public:
	// Explicit empty input stays empty. Queries never change combat state or apply effects.
	UFUNCTION(BlueprintCallable, Category="Combat|Targeting")
	static FCombatTargetingResult QueryTargets(const UCombatTargetingProfile* Profile, const FCombatTargetingContext& Context);

	// Revalidates membership as well as eligibility without acquiring another actor.
	UFUNCTION(BlueprintCallable, Category="Combat|Targeting")
	static bool ValidateTarget(const UCombatTargetingProfile* Profile, const FCombatTargetingContext& Context, AActor* Target);

	// All bounded candidates, deferring facing and LOS until the selected preparation is ready.
	static FCombatTargetingResult QueryPreparationTargets(const UCombatTargetingProfile* Profile, const FCombatTargetingContext& Context);

	// Acquired targets retain eligibility, not the acquisition cone or camera framing.
	static bool ValidateTargetEligibility(const UCombatTargetingProfile* Profile, const FCombatTargetingContext& Context, AActor* Target);
};
