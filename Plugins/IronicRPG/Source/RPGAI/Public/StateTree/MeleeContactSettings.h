// Copyright Ironic Studio. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"
#include "MeleeContactSettings.generated.h"

/** Ordinary positioning yields briefly to an admitted melee action; damage range remains unchanged. */
USTRUCT(BlueprintType)
struct RPGAI_API FMeleeContactSettings
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Melee Contact")
	bool bEnabled = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Melee Contact", meta=(ClampMin="1.0", Units="cm"))
	float PressureDistance = 350.0f;

	/** Fixed world-space movement budget for the entire contact, shared by incoming attackers. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Melee Contact", meta=(ClampMin="0.0", Units="cm"))
	float MaxRetreatDistance = 60.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Melee Contact", meta=(ClampMin="0.0", ClampMax="2.0", Units="s"))
	float ReleaseDelay = 0.35f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Melee Contact", meta=(ClampMin="1.0", Units="cm/s"))
	float RecoverySpeed = 120.0f;

	bool IsValid() const;
};
