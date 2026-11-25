// Copyright Ironic Studio. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "StateTreeReference.h"
#include "Characters/StateTreeSlotContracts.h"
#include "CharacterStateTreeConfig.generated.h"

/** A soft StateTree reference with per-definition parameter overrides identified by the tree's property IDs. */
USTRUCT(BlueprintType)
struct RPGCORE_API FRPGStateTreeReference
{
	GENERATED_BODY()
public:
	/** Resolves only an already loaded tree; never loads synchronously or modifies this configuration. */
	bool BuildReference(FStateTreeReference& OutReference, FString& OutError) const;
	/** Refreshes editor values from a loaded tree and reports overrides removed by a schema change. */
	void SyncParameters(const UStateTree& Tree, TArray<FString>& OutChanges);
	void SetPropertyOverridden(FGuid Id, bool bOverridden);

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "StateTree", meta=(AssetBundles="Character"))
	TSoftObjectPtr<UStateTree> StateTree;

	UPROPERTY(EditAnywhere, Category = "StateTree", meta=(FixedLayout))
	FInstancedPropertyBag Parameters;

	UPROPERTY()
	TArray<FGuid> PropertyOverrides;
};

UENUM(BlueprintType)
enum class EStateTreeSlotMode : uint8
{
	// Zero preserves existing serialized overrides that predate the mode field.
	Replace = 0,
	Inherit,
	Disabled
};

struct RPGCORE_API FCharacterStateTreeSlotDescription
{
	FGameplayTag StateTag;
	FString StatePath;
	EStateTreeSlotRequirement Requirement = EStateTreeSlotRequirement::Required;
	TSoftObjectPtr<UStateTree> DefaultAsset;
	bool bCanOverride = true;
};

USTRUCT(BlueprintType)
struct RPGCORE_API FRPGLinkedStateTreeOverride
{
	GENERATED_BODY()
public:
	/** Exact tag of an overridable Linked Asset state in the reachable tree hierarchy. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "StateTree")
	FGameplayTag StateTag;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "StateTree")
	FRPGStateTreeReference Reference;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "StateTree")
	EStateTreeSlotMode Mode = EStateTreeSlotMode::Replace;

#if WITH_EDITORONLY_DATA
	bool bSlotRequired = true;
	bool bSlotCanOverride = true;
	TSoftObjectPtr<UStateTree> SlotDefaultAsset;
	FString SlotLabel;
#endif
};

/** Shared root behavior plus optional role-specific Linked Asset substitutions. */
USTRUCT(BlueprintType)
struct RPGCORE_API FCharacterStateTreeConfig
{
	GENERATED_BODY()
public:
	void GetAssetPaths(TArray<FSoftObjectPath>& OutPaths) const;
	// Descriptions use already loaded compiled assets. Editor callers may load soft references before querying.
	bool GetSlotDescriptions(TArray<FCharacterStateTreeSlotDescription>& OutSlots, FString& OutError) const;
	/** Validates the complete effective hierarchy before producing an execution-only configuration. */
	bool BuildReferences(FStateTreeReference& OutRoot, FStateTreeReferenceOverrides& OutOverrides, FString& OutError) const;

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "StateTree")
	FRPGStateTreeReference Root;

	UPROPERTY(EditAnywhere, EditFixedSize, BlueprintReadOnly, Category = "StateTree", meta=(TitleProperty="StateTag"))
	TArray<FRPGLinkedStateTreeOverride> LinkedOverrides;
};
