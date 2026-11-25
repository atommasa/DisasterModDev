// Copyright Ironic Studio. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "Materials/MaterialParameterOverrides.h"
#include <limits>
#include "Characters/CharacterAppearanceAsset.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Engine/Texture2D.h"
#include "Misc/AutomationTest.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "Serialization/ObjectAndNameAsStringProxyArchive.h"
#include "UObject/CoreRedirects.h"
#include "UObject/StrongObjectPtr.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSharedMaterialParametersTest, "IronicRPG.MaterialParameters.ValidationMergeAndInstance",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSharedMaterialParametersTest::RunTest(const FString&)
{
	TStrongObjectPtr<UMaterial> Material(NewObject<UMaterial>());
	auto* Scalar = NewObject<UMaterialExpressionScalarParameter>(Material.Get());
	Scalar->ParameterName = TEXT("Amount");
	Scalar->DefaultValue = 0.1f;
	Material->GetExpressionCollection().AddExpression(Scalar);
	Material->UpdateCachedExpressionData();
	TStrongObjectPtr<UMaterialInstanceConstant> Source(NewObject<UMaterialInstanceConstant>());
	Source->SetParentEditorOnly(Material.Get());
	Source->SetScalarParameterValueEditorOnly(FMaterialParameterInfo(TEXT("Amount")), 0.4f);
	FMaterialParameterOverrides Parameters;
	FString Error;
	TestFalse(TEXT("An unloaded source fails clearly"), Parameters.Validate(nullptr, Error));
	UMaterialInstanceDynamic* First = Parameters.CreateDynamicMaterial(GetTransientPackage(), Source.Get(), Error);
	if (!TestNotNull(TEXT("Inherited values create an independent MID"), First)) { return false; }
	TStrongObjectPtr<UMaterialInstanceDynamic> Hold(First);
	float Value = 0;
	First->GetScalarParameterValue(FMaterialParameterInfo(TEXT("Amount")), Value);
	TestEqual(TEXT("An empty override set inherits the MI"), Value, 0.4f);
	Parameters.ScalarParameters.Add({ FMaterialParameterInfo(TEXT("Amount")), 0.7f });
	FMaterialParameterOverrides Node;
	Node.ScalarParameters.Add({ FMaterialParameterInfo(TEXT("Amount")), 0.9f });
	Parameters.MergeOverrides(Node);
	TestEqual(TEXT("Merging a matching identity replaces one value"), Parameters.ScalarParameters.Num(), 1);
	UMaterialInstanceDynamic* Second = Parameters.CreateDynamicMaterial(GetTransientPackage(), Source.Get(), Error);
	if (!TestNotNull(TEXT("The merged override creates its own MID"), Second)) { return false; }
	TStrongObjectPtr<UMaterialInstanceDynamic> HoldSecond(Second);
	Second->GetScalarParameterValue(FMaterialParameterInfo(TEXT("Amount")), Value);
	TestEqual(TEXT("The highest-priority value applies"), Value, 0.9f);
	TestTrue(TEXT("Each result is a transient independent MID"), First != Second && Second->HasAnyFlags(RF_Transient));
	Source->GetScalarParameterValue(FMaterialParameterInfo(TEXT("Amount")), Value);
	TestEqual(TEXT("Creating instances never mutates the source"), Value, 0.4f);
	const FMaterialScalarOverride Duplicate = Parameters.ScalarParameters[0];
	Parameters.ScalarParameters.Add(Duplicate);
	TestFalse(TEXT("Duplicate identities are rejected"), Parameters.Validate(Source.Get(), Error));
	TestNull(TEXT("Invalid authoring cannot produce a partially configured MID"),
		Parameters.CreateDynamicMaterial(GetTransientPackage(), Source.Get(), Error));
	Parameters.ScalarParameters.Pop();
	Parameters.ScalarParameters[0].Value = std::numeric_limits<float>::infinity();
	TestFalse(TEXT("Non-finite scalar values are rejected"), Parameters.Validate(Source.Get(), Error));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMaterialParametersMigrationTest, "IronicRPG.MaterialParameters.AppearanceLegacyMigrationAndRedirects",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMaterialParametersMigrationTest::RunTest(const FString&)
{
	FCharacterAppearanceMaterial Legacy;
	Legacy.MaterialSlotName = TEXT("Fabric");
	Legacy.ScalarParameters.Add({ FMaterialParameterInfo(TEXT("Amount")), 0.6f });
	Legacy.VectorParameters.Add({ FMaterialParameterInfo(TEXT("Tint")), FLinearColor::Red });
	TStrongObjectPtr<UTexture2D> Texture(UTexture2D::CreateTransient(1, 1));
	Legacy.TextureParameters.Add({ FMaterialParameterInfo(TEXT("Mask")), Texture.Get() });
	Legacy.Parameters.ScalarParameters.Add({ FMaterialParameterInfo(TEXT("Amount")), 0.8f });
	TArray<uint8> Bytes;
	FMemoryWriter Writer(Bytes);
	FObjectAndNameAsStringProxyArchive Save(Writer, false);
	FCharacterAppearanceMaterial::StaticStruct()->SerializeItem(Save, &Legacy, nullptr);
	FCharacterAppearanceMaterial Loaded;
	FMemoryReader Reader(Bytes);
	FObjectAndNameAsStringProxyArchive Load(Reader, false);
	FCharacterAppearanceMaterial::StaticStruct()->SerializeItem(Load, &Loaded, nullptr);
	if (!TestEqual(TEXT("Legacy and modern fields migrate to one common scalar entry"), Loaded.Parameters.ScalarParameters.Num(), 1) ||
		!TestEqual(TEXT("Legacy vectors migrate"), Loaded.Parameters.VectorParameters.Num(), 1) ||
		!TestEqual(TEXT("Legacy textures migrate"), Loaded.Parameters.TextureParameters.Num(), 1)) { return false; }
	TestEqual(TEXT("Explicit modern values win"), Loaded.Parameters.ScalarParameters[0].Value, 0.8f);
	TestEqual(TEXT("Vector values survive migration"), Loaded.Parameters.VectorParameters[0].Value, FLinearColor::Red);
	TestTrue(TEXT("Soft texture paths survive migration"), Loaded.Parameters.TextureParameters[0].Value.Get() == Texture.Get());
	TestTrue(TEXT("Legacy arrays are cleared"),
		Loaded.ScalarParameters.IsEmpty() && Loaded.VectorParameters.IsEmpty() && Loaded.TextureParameters.IsEmpty());
	const TPair<const TCHAR*, const TCHAR*> Redirects[] = {
		{ TEXT("/Script/UIFramework.ScreenTransitionParameters"), TEXT("/Script/RPGCore.MaterialParameterOverrides") },
		{ TEXT("/Script/UIFramework.ScreenTransitionScalarParameter"), TEXT("/Script/RPGCore.MaterialScalarOverride") },
		{ TEXT("/Script/UIFramework.ScreenTransitionVectorParameter"), TEXT("/Script/RPGCore.MaterialVectorOverride") },
		{ TEXT("/Script/UIFramework.ScreenTransitionTextureParameter"), TEXT("/Script/RPGCore.MaterialTextureOverride") },
		{ TEXT("/Script/RPGCore.AppearanceScalarParameter"), TEXT("/Script/RPGCore.MaterialScalarOverride") },
		{ TEXT("/Script/RPGCore.AppearanceVectorParameter"), TEXT("/Script/RPGCore.MaterialVectorOverride") },
		{ TEXT("/Script/RPGCore.AppearanceTextureParameter"), TEXT("/Script/RPGCore.MaterialTextureOverride") }
	};
	for (const auto& Item : Redirects)
	{
		const FCoreRedirectObjectName Old(Item.Key);
		TestEqual(TEXT("Old parameter struct paths redirect to the shared types"),
			FCoreRedirects::GetRedirectedName(ECoreRedirectFlags::Type_Struct, Old).ToString(), FString(Item.Value));
	}
	return true;
}

#endif
