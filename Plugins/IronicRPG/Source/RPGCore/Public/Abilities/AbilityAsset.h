// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Assets/RPGPrimaryAsset.h"
#include "DataTypes/RPGId.h"
#include "Abilities/GameplayAbility.h"
#include "AbilityDataTypes.h"
#include "Abilities/AbilityPreparationTypes.h"
#include "Targeting/CombatTargetingProfile.h"
#include "Targeting/AbilityApproachTypes.h"
#include "Misc/SynchronousTableMaster.h"
#include "AbilityAsset.generated.h"

class URPGGameplayAbility;

UENUM(BlueprintType)
enum class EAbilityEquipEligibility : uint8
{
	Allowed,
	NotEquippable,
	CharacterNotAllowed
};

/**
 * The Ability Asset class represents a skill ability in the RPG game, including its properties and default data.
 */
UCLASS()
class RPGCORE_API UAbilityAsset : public URPGPrimaryAsset
{
	GENERATED_BODY()
	DEFINE_ASSET_TYPE(Ability, a)
	DEFINE_ASSET_BUNDLES("Ability")

public:
	UAbilityAsset(const FObjectInitializer& ObjectInitializer);
	~UAbilityAsset();

	// Evaluates the asset's equipment rules for a character, independent of the character's learned skills.
	UFUNCTION(BlueprintPure, Category="Ability|Eligibility")
	EAbilityEquipEligibility EvaluateEquipEligibility(UPARAM(meta=(IdType="Character")) FRPGId CharacterId) const;

	EAbilitySlotResult GetEquipSlotResult(FRPGId CharacterId) const;
	bool AllowsLearningForCharacter(FRPGId CharacterId) const { return AllowedCharacters.IsEmpty() || AllowedCharacters.Contains(CharacterId); }

protected:
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="AI|Preparation")
	FAbilityPreparationSettings PreparationSettings;
	ASSET_PROP_GETTER(FAbilityPreparationSettings, PreparationSettings)

	// Opt-in combat targeting. Null preserves existing ability behavior.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Ability|Targeting")
	TObjectPtr<UCombatTargetingProfile> TargetingProfile = nullptr;
	ASSET_PROP_GETTER(TObjectPtr<UCombatTargetingProfile>, TargetingProfile)

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Ability|Targeting", meta=(ClampMin="1", Units="cm"))
	float StartRange = 220.0f;
	ASSET_PROP_GETTER(float, StartRange)

	// Requires an actor target. Explicit AI requests may target independently from engagement selection.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Ability|Targeting")
	bool bRequiresActionTarget = false;
	ASSET_PROP_GETTER(bool, bRequiresActionTarget)

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Ability|Targeting")
	FAbilityAimAssistSettings AimAssistSettings;
	ASSET_PROP_GETTER(FAbilityAimAssistSettings, AimAssistSettings)

	// Player-only, ground-based windup movement. Independent from angular assistance.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Ability|Targeting")
	FAbilityApproachAssistSettings ApproachAssistSettings;
	ASSET_PROP_GETTER(FAbilityApproachAssistSettings, ApproachAssistSettings)

	// Opt-in for genuinely single-target effects; ordinary melee can hit other eligible actors.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Ability|Targeting")
	bool bRestrictHitsToActionTarget = false;
	ASSET_PROP_GETTER(bool, bRestrictHitsToActionTarget)

	// -----------------------------
	// -----------------------------
	//	Gameplay Ability Properties
	// -----------------------------

	// The class of the gameplay ability.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Ability", meta=(AssetBundles = "Ability"))
	TSoftClassPtr<URPGGameplayAbility> AbilityClass;
	ASSET_PROP_GETTER(TSoftClassPtr<URPGGameplayAbility>, AbilityClass)

	// 
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Ability")
	TArray<FAbilityEffectSpec> EffectSpecs;
	ASSET_PROP_GETTER(TArray<FAbilityEffectSpec>, EffectSpecs)

	// Allows this ability to be assigned to an input slot; does not restrict event-driven activation.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Ability|Eligibility")
	bool bCanBeEquipped = true;
	ASSET_PROP_GETTER(bool, bCanBeEquipped)

	// An empty list allows any character that has this ability. Otherwise the character ID must match an entry.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Ability|Eligibility", meta=(IdType="Character", DisplayName="Allowed Characters"))
	TArray<FRPGId> AllowedCharacterIds;

	// Allows deliberate AI actions; event-driven death, hit reactions, and other GAS activation remain independent.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AI|Eligibility")
	bool bCanBeUsedByAI = true;
	ASSET_PROP_GETTER(bool, bCanBeUsedByAI)

	// AI coordination metadata; independent from mana, stamina, and GAS cost effects.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AI|Attack Tokens")
	bool bRequiresAttackToken = true;
	ASSET_PROP_GETTER(bool, bRequiresAttackToken)

	// Reserved once for the entire activation, including all combo phases.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AI|Attack Tokens", meta=(ClampMin="1", EditCondition="bRequiresAttackToken"))
	int32 AttackTokenCost = 1;
	ASSET_PROP_GETTER(int32, AttackTokenCost)

	// The default cost specification for the ability.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Cost")
	FAbilityCostSpec DefaultCostSpec;
	ASSET_PROP_GETTER(FAbilityCostSpec, DefaultCostSpec)

	// The animation tags associated with the ability.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Animation", EditFixedSize)
	TArray<FGameplayTagContainer> RequireAnimTagContainers;
	ASSET_PROP_GETTER(TArray<FGameplayTagContainer>, RequireAnimTagContainers)

	// If empty, all characters can use it.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Ability", meta=(IdType = "Character"))
	TSet<FRPGId> AllowedCharacters;
	ASSET_PROP_GETTER(TSet<FRPGId>, AllowedCharacters)

	// Can move while casting this ability.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Ability")
	bool bCanMoveWhileCasting = false;
	ASSET_PROP_GETTER(bool, bCanMoveWhileCasting)

	// Can be interrupted while casting this ability.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Ability")
	bool bCanBeInterrupted = true;
	ASSET_PROP_GETTER(bool, bCanBeInterrupted)

	// -----------------------------
	//	Tag Properties
	// -----------------------------

	// The gameplay tags associated with this ability.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Tags")
	FGameplayTagContainer AbilityTags;
	ASSET_PROP_GETTER(FGameplayTagContainer, AbilityTags)

	// The gameplay tags that will cancel other abilities with these tags when this ability is activated.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Tags")
	FGameplayTagContainer CancelWithTags;
	ASSET_PROP_GETTER(FGameplayTagContainer, CancelWithTags)

	// The gameplay tags that will block other abilities with these tags when this ability is active.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Tags")
	FGameplayTagContainer BlockWithTags;
	ASSET_PROP_GETTER(FGameplayTagContainer, BlockWithTags)

	// The gameplay tags required to activate this ability, extending for the gameplay ability's own activation tags.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Tags")
	FGameplayTagContainer ActivationRequiredTags;
	ASSET_PROP_GETTER(FGameplayTagContainer, ActivationRequiredTags)

	// The gameplay tags that will block the activation of this ability, extending for the gameplay ability's own blocking tags.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Tags")
	FGameplayTagContainer ActivationBlockedTags;
	ASSET_PROP_GETTER(FGameplayTagContainer, ActivationBlockedTags)

	// The gameplay tags applied to the owner when this ability is active.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Tags")
	FGameplayTagContainer ActivationOwnedTags;
	ASSET_PROP_GETTER(FGameplayTagContainer, ActivationOwnedTags)

	// The gameplay tags required on the source to activate this ability.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Tags")
	FGameplayTagContainer SourceRequiredTags;
	ASSET_PROP_GETTER(FGameplayTagContainer, SourceRequiredTags)

	//  The gameplay tags blocked on the source to activate this ability.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Tags")
	FGameplayTagContainer SourceBlockedTags;
	ASSET_PROP_GETTER(FGameplayTagContainer, SourceBlockedTags)

	// The gameplay tags required on the target to activate this ability.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Tags")
	FGameplayTagContainer TargetRequiredTags;
	ASSET_PROP_GETTER(FGameplayTagContainer, TargetRequiredTags)

	// The gameplay tags blocked on the target to activate this ability.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Tags")
	FGameplayTagContainer TargetBlockedTags;
	ASSET_PROP_GETTER(FGameplayTagContainer, TargetBlockedTags)

	// -----------------------------
	//	UI Properties
	// -----------------------------

	// The icon representing the ability.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "UI", meta=(AssetBundles = "UI"))
	TSoftObjectPtr<UTexture2D> Icon;
	ASSET_PROP_GETTER(TSoftObjectPtr<UTexture2D>, Icon)

#if WITH_EDITOR
public:
	virtual EDataValidationResult IsDataValid(FDataValidationContext& Context) const override;

protected:
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;

private:
	void OnObjectTransacted(UObject* Object, const FTransactionObjectEvent& Event);
#endif // WITH_EDITOR
};
