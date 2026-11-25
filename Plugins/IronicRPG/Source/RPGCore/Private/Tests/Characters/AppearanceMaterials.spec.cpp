// Copyright Ironic Studio. All Rights Reserved.
#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "Characters/BaseCharacter.h"
#include "Characters/CharacterAppearanceAsset.h"
#include "Characters/Components/CharacterAppearanceComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/Texture2D.h"
#include "Engine/TextureCube.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Materials/MaterialExpressionTextureSampleParameter2D.h"
#include "Misc/AutomationTest.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "Serialization/ObjectAndNameAsStringProxyArchive.h"
#include "UObject/StrongObjectPtr.h"

namespace AppearanceMaterialsTests
{
	struct FFixture
	{
		TStrongObjectPtr<UMaterial> Base{ NewObject<UMaterial>() };
		TStrongObjectPtr<UMaterialInstanceConstant> Source{ NewObject<UMaterialInstanceConstant>() };
		TStrongObjectPtr<UCharacterAppearanceAsset> Preset{ NewObject<UCharacterAppearanceAsset>() };
		TStrongObjectPtr<UTexture2D> TextureA{ UTexture2D::CreateTransient(2, 2) };
		TStrongObjectPtr<UTexture2D> TextureB{ UTexture2D::CreateTransient(2, 2) };
		UWorld* World;
		ABaseCharacter* First;
		ABaseCharacter* Second;

		FFixture()
		{
			auto* Scalar = NewObject<UMaterialExpressionScalarParameter>(Base.Get());
			Scalar->ParameterName = TEXT("FabricRoughness");
			Scalar->DefaultValue = 0.25f;
			auto* Vector = NewObject<UMaterialExpressionVectorParameter>(Base.Get());
			Vector->ParameterName = TEXT("FabricTint");
			Vector->DefaultValue = FLinearColor::White;
			auto* Texture = NewObject<UMaterialExpressionTextureSampleParameter2D>(Base.Get());
			Texture->ParameterName = TEXT("FabricTexture");
			Texture->Texture = TextureA.Get();
			Base->GetExpressionCollection().AddExpression(Scalar);
			Base->GetExpressionCollection().AddExpression(Vector);
			Base->GetExpressionCollection().AddExpression(Texture);
			Base->UpdateCachedExpressionData();
			Source->SetParentEditorOnly(Base.Get());
			Source->SetScalarParameterValueEditorOnly(FMaterialParameterInfo(TEXT("FabricRoughness")), 0.6f);
			const auto Values = UWorld::InitializationValues().AllowAudioPlayback(false).CreatePhysicsScene(true)
				.CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false).CreateFXSystem(false);
			World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &Values);
			GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
			First = World->SpawnActor<ABaseCharacter>();
			Second = World->SpawnActor<ABaseCharacter>();
			Preset->MainMesh = LoadObject<USkeletalMesh>(nullptr, TEXT("/Game/Characters/Mannequins/Meshes/SKM_Quinn.SKM_Quinn"));
			auto& Entry = Preset->MaterialOverrides.AddDefaulted_GetRef();
			Entry.MaterialSlotName = Preset->MainMesh->GetMaterials()[0].MaterialSlotName;
			Entry.Material = Source.Get();
		}

		~FFixture()
		{
			World->DestroyWorld(false);
			GEngine->DestroyWorldContext(World);
		}
	};
}
using namespace AppearanceMaterialsTests;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAppearanceMIDIsolation, "IronicRPG.Appearance.Materials.PerCharacterAndSlotIsolation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAppearanceMIDIsolation::RunTest(const FString& Parameters)
{
	FFixture Fixture;
	auto& Entry = Fixture.Preset->MaterialOverrides[0];
	Entry.Parameters.ScalarParameters.Add({ FMaterialParameterInfo(TEXT("FabricRoughness")), 0.8f });
	Entry.Parameters.VectorParameters.Add({ FMaterialParameterInfo(TEXT("FabricTint")), FLinearColor::Red });
	Entry.Parameters.TextureParameters.Add({ FMaterialParameterInfo(TEXT("FabricTexture")), Fixture.TextureB.Get() });
	FString Error;
	TestTrue(TEXT("Published MI parameters validate"), Fixture.Preset->ValidateLoadedResources(Error));
	TestTrue(TEXT("First character applies the preset"), Fixture.First->AppearanceComponent->ApplyLoadedAppearance(Fixture.Preset.Get(), Error));
	TestTrue(TEXT("Second character applies the preset"), Fixture.Second->AppearanceComponent->ApplyLoadedAppearance(Fixture.Preset.Get(), Error));
	const int32 Slot = Fixture.First->GetMesh()->GetMaterialIndex(Entry.MaterialSlotName);
	auto* FirstMID = Cast<UMaterialInstanceDynamic>(Fixture.First->GetMesh()->GetMaterial(Slot));
	auto* SecondMID = Cast<UMaterialInstanceDynamic>(Fixture.Second->GetMesh()->GetMaterial(Slot));
	if (!TestNotNull(TEXT("The selected slot receives a MID"), FirstMID) || !TestNotNull(TEXT("Second MID exists"), SecondMID)) { return false; }
	TestTrue(TEXT("Characters do not share their MID"), FirstMID != SecondMID);
	TestTrue(TEXT("MIDs are transient"), FirstMID->HasAnyFlags(RF_Transient));
	float Value = 0.f;
	FirstMID->GetScalarParameterValue(TEXT("FabricRoughness"), Value);
	TestEqual(TEXT("The appearance overrides the source MI value"), Value, 0.8f);
	FirstMID->SetScalarParameterValue(TEXT("FabricRoughness"), 0.1f);
	SecondMID->GetScalarParameterValue(TEXT("FabricRoughness"), Value);
	TestEqual(TEXT("Changing one character cannot recolor another"), Value, 0.8f);
	Fixture.Source->GetScalarParameterValue(TEXT("FabricRoughness"), Value);
	TestEqual(TEXT("The shared source MI is unchanged"), Value, 0.6f);
	FLinearColor Color;
	SecondMID->GetVectorParameterValue(TEXT("FabricTint"), Color);
	TestTrue(TEXT("Vector values apply"), Color.Equals(FLinearColor::Red));
	UTexture* Texture = nullptr;
	SecondMID->GetTextureParameterValue(TEXT("FabricTexture"), Texture);
	TestTrue(TEXT("Texture override applies"), Texture == Fixture.TextureB.Get());
	Fixture.Preset->AssemblyMode = ECharacterAppearanceAssembly::Modular;
	auto& Part = Fixture.Preset->Parts.AddDefaulted_GetRef();
	Part.SlotTag = FGameplayTag::RequestGameplayTag(TEXT("Test.Appearance.UpperBody"));
	Part.Mesh = Fixture.Preset->MainMesh;
	Part.MaterialOverrides = Fixture.Preset->MaterialOverrides;
	Part.MaterialOverrides[0].Parameters.ScalarParameters[0].Value = 0.4f;
	TestTrue(TEXT("Modular parts use the same material pipeline"), Fixture.First->AppearanceComponent->ApplyLoadedAppearance(Fixture.Preset.Get(), Error));
	TArray<USkeletalMeshComponent*> Components;
	Fixture.First->GetComponents(Components);
	for (auto* Component : Components)
	{
		if (Component == Fixture.First->GetMesh()) { continue; }
		auto* PartMID = Cast<UMaterialInstanceDynamic>(Component->GetMaterial(Slot));
		if (!TestNotNull(TEXT("A part has its own MID"), PartMID)) { return false; }
		TestTrue(TEXT("Main and part do not share their MID"), PartMID != Fixture.First->GetMesh()->GetMaterial(Slot));
		PartMID->GetScalarParameterValue(TEXT("FabricRoughness"), Value);
		TestEqual(TEXT("Part-specific values are independent"), Value, 0.4f);
	}
	Fixture.Preset->AssemblyMode = ECharacterAppearanceAssembly::Whole;
	Entry.Parameters.ScalarParameters.Reset(); Entry.Parameters.VectorParameters.Reset(); Entry.Parameters.TextureParameters.Reset();
	TestTrue(TEXT("Returning to an inherited preset succeeds"), Fixture.First->AppearanceComponent->ApplyLoadedAppearance(Fixture.Preset.Get(), Error));
	Fixture.First->GetMesh()->GetMaterial(Slot)->GetScalarParameterValue(TEXT("FabricRoughness"), Value);
	TestEqual(TEXT("Old MID overrides do not leak into the next outfit"), Value, 0.6f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAppearanceMIDValidation, "IronicRPG.Appearance.Materials.ValidationAndSerialization",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAppearanceMIDValidation::RunTest(const FString& Parameters)
{
	FFixture Fixture;
	auto& Entry = Fixture.Preset->MaterialOverrides[0];
	FString Error;
	TestTrue(TEXT("A source-only material is valid"), Entry.ValidateParameters(Error));
	Entry.Parameters.ScalarParameters.Add({ FMaterialParameterInfo(TEXT("FabricTint")), 1.f });
	TestFalse(TEXT("A vector name cannot be used as a scalar"), Entry.ValidateParameters(Error));
	Entry.Parameters.ScalarParameters[0].Parameter = FMaterialParameterInfo(TEXT("FabricRoughness"));
	TestTrue(TEXT("Correct parameter type is valid"), Entry.ValidateParameters(Error));
	const FMaterialScalarOverride Duplicate = Entry.Parameters.ScalarParameters[0];
	Entry.Parameters.ScalarParameters.Add(Duplicate);
	TestFalse(TEXT("Duplicate parameter identities are rejected"), Entry.ValidateParameters(Error));
	Entry.Parameters.ScalarParameters.RemoveAt(1);
	Entry.Parameters.ScalarParameters[0].Parameter.Association = EMaterialParameterAssociation::LayerParameter;
	Entry.Parameters.ScalarParameters[0].Parameter.Index = 0;
	TestFalse(TEXT("A global parameter cannot accidentally target a same-name layer parameter"), Entry.ValidateParameters(Error));
	Entry.Parameters.ScalarParameters[0].Parameter = FMaterialParameterInfo(TEXT("FabricRoughness"));
	Entry.Parameters.TextureParameters.Add({ FMaterialParameterInfo(TEXT("FabricTexture")), Fixture.TextureB.Get() });
	TArray<uint8> Bytes;
	FMemoryWriter Writer(Bytes);
	FObjectAndNameAsStringProxyArchive Save(Writer, false);
	FCharacterAppearanceMaterial::StaticStruct()->SerializeItem(Save, &Entry, nullptr);
	FCharacterAppearanceMaterial Loaded;
	FMemoryReader Reader(Bytes);
	FObjectAndNameAsStringProxyArchive Load(Reader, true);
	FCharacterAppearanceMaterial::StaticStruct()->SerializeItem(Load, &Loaded, nullptr);
	TestTrue(TEXT("Override identities and values round trip"), FCharacterAppearanceMaterial::StaticStruct()->CompareScriptStruct(&Entry, &Loaded, 0));
	Entry.Parameters.TextureParameters[0].Value = NewObject<UTextureCube>();
	TestFalse(TEXT("A cube texture cannot replace a 2D texture parameter"), Entry.ValidateParameters(Error));
	Entry.Parameters.TextureParameters[0].Value = FSoftObjectPath(TEXT("/Game/MissingTexture.MissingTexture"));
	TArray<FSoftObjectPath> Resources;
	Fixture.Preset->GatherResourcePaths(Resources);
	TestTrue(TEXT("Override textures participate in async loading"), Resources.Contains(Entry.Parameters.TextureParameters[0].Value.ToSoftObjectPath()));
	TestFalse(TEXT("Unloaded override textures cannot partially apply"), Fixture.Preset->ValidateLoadedResources(Error));
	return true;
}
#endif
