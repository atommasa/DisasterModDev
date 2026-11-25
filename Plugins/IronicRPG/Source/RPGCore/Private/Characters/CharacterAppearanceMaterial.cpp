// Copyright Ironic Studio. All Rights Reserved.

#include "Characters/CharacterAppearanceAsset.h"
#include "Materials/MaterialInterface.h"

void FCharacterAppearanceMaterial::PostSerialize(const FArchive& Ar)
{
	if (!Ar.IsLoading()) { return; }
	auto Migrate = [](auto& Current, auto& Legacy)
	{
		// Preserve duplicate legacy entries for validation; only explicit modern identities take precedence.
		TSet<FMaterialParameterInfo> Modern;
		for (const auto& Entry : Current) { Modern.Add(Entry.Parameter); }
		for (const auto& Entry : Legacy) { if (!Modern.Contains(Entry.Parameter)) { Current.Add(Entry); } }
		Legacy.Reset();
	};
	Migrate(Parameters.ScalarParameters, ScalarParameters);
	Migrate(Parameters.VectorParameters, VectorParameters);
	Migrate(Parameters.TextureParameters, TextureParameters);
}

bool FCharacterAppearanceMaterial::ValidateParameters(FString& OutError) const
{
	return Parameters.Validate(Material.Get(), OutError);
}

UMaterialInstanceDynamic* FCharacterAppearanceMaterial::CreateDynamicMaterial(UObject* Outer) const
{
	FString Error;
	return Parameters.CreateDynamicMaterial(Outer, Material.Get(), Error);
}
