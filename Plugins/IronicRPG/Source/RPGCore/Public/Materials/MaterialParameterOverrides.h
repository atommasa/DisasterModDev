// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Materials/MaterialParameters.h"
#include "MaterialParameterOverrides.generated.h"

class UTexture;
class UMaterialInterface;
class UMaterialInstanceDynamic;

USTRUCT(BlueprintType)
struct RPGCORE_API FMaterialScalarOverride
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Material")
	FMaterialParameterInfo Parameter;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Material")
	float Value = 0;
};

USTRUCT(BlueprintType)
struct RPGCORE_API FMaterialVectorOverride
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Material")
	FMaterialParameterInfo Parameter;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Material")
	FLinearColor Value = FLinearColor::White;
};

USTRUCT(BlueprintType)
struct RPGCORE_API FMaterialTextureOverride
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Material")
	FMaterialParameterInfo Parameter;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Material")
	TSoftObjectPtr<UTexture> Value;
};

// Reusable dynamic material overrides. Missing entries inherit the source material or an optional defaults layer.
// Editor metadata: MaterialSource="SiblingOrRoot.Path" and optional MaterialParameterDefaults="Defaults.Path".
USTRUCT(BlueprintType)
struct RPGCORE_API FMaterialParameterOverrides
{
	GENERATED_BODY()

public:
	void PostSerialize(const FArchive& Ar);
	bool Validate(const UMaterialInterface* Source, FString& Diagnostic) const;
	void GatherResourcePaths(TArray<FSoftObjectPath>& Paths) const;
	UMaterialInstanceDynamic* CreateDynamicMaterial(UObject* Outer, UMaterialInterface* Source, FString& Diagnostic) const;
	void ApplyTo(UMaterialInstanceDynamic& Material) const;
	void MergeOverrides(const FMaterialParameterOverrides& Overrides);

private:
	void MigrateLegacyParameters();

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Material", meta=(TitleProperty="Parameter.Name"))
	TArray<FMaterialScalarOverride> ScalarParameters;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Material", meta=(TitleProperty="Parameter.Name"))
	TArray<FMaterialVectorOverride> VectorParameters;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Material", meta=(TitleProperty="Parameter.Name"))
	TArray<FMaterialTextureOverride> TextureParameters;

	// Legacy Blueprint and serialized maps remain readable; new authoring uses full parameter identities.
	UPROPERTY(BlueprintReadWrite, Category="Material", meta=(DeprecatedProperty, DeprecationMessage="Use ScalarParameters."))
	TMap<FName, float> Scalars;

	UPROPERTY(BlueprintReadWrite, Category="Material", meta=(DeprecatedProperty, DeprecationMessage="Use VectorParameters."))
	TMap<FName, FLinearColor> Vectors;

	UPROPERTY(BlueprintReadWrite, Category="Material", meta=(DeprecatedProperty, DeprecationMessage="Use TextureParameters."))
	TMap<FName, TObjectPtr<UTexture>> Textures;
};

template<>
struct TStructOpsTypeTraits<FMaterialParameterOverrides> : public TStructOpsTypeTraitsBase2<FMaterialParameterOverrides>
{
	enum { WithPostSerialize = true };
};

