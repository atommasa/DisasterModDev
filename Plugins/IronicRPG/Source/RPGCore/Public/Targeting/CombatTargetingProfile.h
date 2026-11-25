// Copyright Ironic Studio. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Targeting/CombatTargetingTypes.h"
#include "CombatTargetingProfile.generated.h"

/** Immutable query policy. Runtime results never live on this shared asset. */
UCLASS(BlueprintType)
class RPGCORE_API UCombatTargetingProfile : public UDataAsset
{
	GENERATED_BODY()
public:
	bool IsConfigurationValid() const;
public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="1", Units="cm"))
	float AcquisitionRange = 350.0f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="0", ClampMax="180", Units="deg"))
	float HalfAngle = 60.0f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="0", Units="cm"))
	float MaxHeightDifference = 150.0f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	ECombatTargetRelation Relation = ECombatTargetRelation::Hostile;
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	bool bRequiresAbilitySystem = true;
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	FGameplayTagContainer RequiredTags;
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	FGameplayTagContainer BlockedTags;
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	bool bRequireLineOfSight = true;
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	TEnumAsByte<ECollisionChannel> LineOfSightChannel = ECC_Visibility;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="0"))
	float DistanceWeight = 1.0f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="0"))
	float DirectionWeight = 2.0f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="0", ClampMax="1"))
	float SwitchScoreMargin = 0.1f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="1"))
	int32 MaxResults = 1;
};
