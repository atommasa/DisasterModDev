// Copyright Ironic Studio. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"
#include "Abilities/AbilityDataTypes.h"
#include "AbilityPreparationTypes.generated.h"

UENUM(BlueprintType)
enum class EAbilityPreparationStrategy : uint8 { Immediate, Melee };
UENUM(BlueprintType)
enum class EAbilityTargetMode : uint8 { Auto, Actor, NoExternalTarget };

/** Skill-owned AI preparation. Runtime state never belongs in this shared setting. */
USTRUCT(BlueprintType)
struct RPGCORE_API FAbilityPreparationSettings
{
	GENERATED_BODY()
public:
	bool IsConfigurationValid() const;
public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	EAbilityPreparationStrategy Strategy = EAbilityPreparationStrategy::Melee;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="0.1", Units="s"))
	float ExecutionTimeout = 10.0f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(EditCondition="Strategy == EAbilityPreparationStrategy::Melee", EditConditionHides, ClampMin="1", Units="cm/s"))
	float ApproachSpeed = 450.0f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(EditCondition="Strategy == EAbilityPreparationStrategy::Melee", EditConditionHides, ClampMin="0.1", Units="s"))
	float ApproachTimeout = 6.0f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(EditCondition="Strategy == EAbilityPreparationStrategy::Melee", EditConditionHides, ClampMin="0.05", Units="s"))
	float MoveUpdateInterval = 0.15f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(EditCondition="Strategy == EAbilityPreparationStrategy::Melee", EditConditionHides, ClampMin="0", ClampMax="90", Units="deg"))
	float FacingTolerance = 15.0f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(EditCondition="Strategy == EAbilityPreparationStrategy::Melee", EditConditionHides, ClampMin="0", Units="cm"))
	float SlotPadding = 20.0f;
};

/** Auto is a request input only; an activation always receives a resolved value. */
USTRUCT(BlueprintType)
struct RPGCORE_API FAbilityTargetContext
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	EAbilityTargetMode Mode = EAbilityTargetMode::Auto;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	TObjectPtr<AActor> Actor = nullptr;
};

USTRUCT(BlueprintType)
struct RPGCORE_API FAbilityTargetSelectionContext
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintReadOnly)
	TObjectPtr<AActor> SourceActor = nullptr;
	UPROPERTY(BlueprintReadOnly)
	FAbilityData Ability;
	UPROPERTY(BlueprintReadOnly)
	TObjectPtr<AActor> EngagementTarget = nullptr;
	UPROPERTY(BlueprintReadOnly)
	TArray<TObjectPtr<AActor>> Candidates;
};

/** Private activation envelope carried by GAS event data, never a shared next-target cache. */
UCLASS(NotBlueprintType)
class RPGCORE_API UAbilityActivationTargetContext : public UObject
{
	GENERATED_BODY()
private:
	friend class URPGAbilitySystemComponent;
	friend class URPGGameplayAbility;
	FAbilityTargetContext Target;
	FGuid RequestId;
	uint32 ActorInfoGeneration = 0;
	TWeakObjectPtr<AActor> Avatar;
	FGameplayAbilitySpecHandle Spec;
	bool bConsumed = false;
};
