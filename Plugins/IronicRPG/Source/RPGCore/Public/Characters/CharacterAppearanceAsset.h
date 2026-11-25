// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Assets/RPGPrimaryAsset.h"
#include "GameplayTagContainer.h"
#include "Materials/MaterialParameterOverrides.h"
#include "CharacterAppearanceAsset.generated.h"

class USkeletalMesh;
class USkeleton;
class UStaticMesh;
class UMaterialInterface;
class UMaterialInstanceDynamic;

UENUM(BlueprintType)
enum class ECharacterAppearanceAssembly : uint8
{
	Whole,
	Modular
};

USTRUCT(BlueprintType)
struct RPGCORE_API FCharacterAppearanceMaterial
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	FName MaterialSlotName;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(AssetBundles="Appearance"))
	TSoftObjectPtr<UMaterialInterface> Material;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(MaterialSource="Material"))
	FMaterialParameterOverrides Parameters;

	// Read-only migration payloads retain the old serialized field paths.
	UPROPERTY()
	TArray<FMaterialScalarOverride> ScalarParameters;

	UPROPERTY()
	TArray<FMaterialVectorOverride> VectorParameters;

	UPROPERTY()
	TArray<FMaterialTextureOverride> TextureParameters;

public:
	void PostSerialize(const FArchive& Ar);
	bool ValidateParameters(FString& OutError) const;
	UMaterialInstanceDynamic* CreateDynamicMaterial(UObject* Outer) const;
};

template<>
struct TStructOpsTypeTraits<FCharacterAppearanceMaterial> : public TStructOpsTypeTraitsBase2<FCharacterAppearanceMaterial>
{
	enum { WithPostSerialize = true };
};

USTRUCT(BlueprintType)
struct RPGCORE_API FCharacterAppearancePart
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	FGameplayTag SlotTag;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(AssetBundles="Appearance"))
	TSoftObjectPtr<USkeletalMesh> Mesh;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(TitleProperty="MaterialSlotName"))
	TArray<FCharacterAppearanceMaterial> MaterialOverrides;

	// Additional occupied slots must not overlap another part in this preset.
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	FGameplayTagContainer CoveredSlots;
};

USTRUCT(BlueprintType)
struct RPGCORE_API FCharacterAppearanceAttachment
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	FName AttachmentId;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(AssetBundles="Appearance"))
	TSoftObjectPtr<UStaticMesh> Mesh;

	// An empty slot attaches to the main mesh.
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	FGameplayTag ParentSlot;

	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	FName SocketName;

	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	FTransform RelativeTransform;
};

// A complete visual preset. Gameplay dimensions and animation policy remain on the character.
UCLASS(BlueprintType)
class RPGCORE_API UCharacterAppearanceAsset : public URPGPrimaryAsset
{
	GENERATED_BODY()
	DEFINE_ASSET_TYPE(Appearance, ap)

public:
	void GatherResourcePaths(TArray<FSoftObjectPath>& OutPaths) const;
	bool ValidateLoadedResources(FString& OutError, const USkeleton* RequiredSkeleton = nullptr) const;

public:
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Appearance")
	ECharacterAppearanceAssembly AssemblyMode = ECharacterAppearanceAssembly::Whole;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Compatibility", meta=(AssetBundles="Appearance"))
	TSoftObjectPtr<USkeleton> ExpectedSkeleton;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Appearance", meta=(AssetBundles="Appearance"))
	TSoftObjectPtr<USkeletalMesh> MainMesh;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Appearance")
	FTransform VisualOffset;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Appearance", meta=(TitleProperty="MaterialSlotName"))
	TArray<FCharacterAppearanceMaterial> MaterialOverrides;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Modular",
		meta=(EditCondition="AssemblyMode == ECharacterAppearanceAssembly::Modular", EditConditionHides))
	bool bMainMeshVisible = true;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Modular",
		meta=(TitleProperty="SlotTag", EditCondition="AssemblyMode == ECharacterAppearanceAssembly::Modular", EditConditionHides))
	TArray<FCharacterAppearancePart> Parts;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Attachments", meta=(TitleProperty="AttachmentId"))
	TArray<FCharacterAppearanceAttachment> Attachments;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="UI", meta=(AssetBundles="UI"))
	TSoftObjectPtr<UTexture2D> Icon;

protected:
#if WITH_EDITOR
	virtual EDataValidationResult IsDataValid(FDataValidationContext& Context) const override;
#endif
#if WITH_EDITORONLY_DATA
public:
	virtual void UpdateAssetBundleData() override;
#endif
};
