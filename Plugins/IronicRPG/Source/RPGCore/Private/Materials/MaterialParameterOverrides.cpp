// Copyright Ironic Studio. All Rights Reserved.

#include "Materials/MaterialParameterOverrides.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/Texture.h"

void FMaterialParameterOverrides::PostSerialize(const FArchive& Ar)
{
	if (Ar.IsLoading()) { MigrateLegacyParameters(); }
}

void FMaterialParameterOverrides::MigrateLegacyParameters()
{
	auto Migrate = [](auto& Entries, auto& Legacy)
	{
		for (const auto& Item : Legacy)
		{
			const FMaterialParameterInfo Info(Item.Key);
			if (!Entries.ContainsByPredicate([&Info](const auto& Entry) { return Entry.Parameter == Info; }))
			{
				auto& Entry = Entries.AddDefaulted_GetRef();
				Entry.Parameter = Info;
				Entry.Value = Item.Value;
			}
		}
		Legacy.Reset();
	};
	Migrate(ScalarParameters, Scalars);
	Migrate(VectorParameters, Vectors);
	Migrate(TextureParameters, Textures);
}

bool FMaterialParameterOverrides::Validate(const UMaterialInterface* Source, FString& Diagnostic) const
{
	if (!Scalars.IsEmpty() || !Vectors.IsEmpty() || !Textures.IsEmpty())
	{
		FMaterialParameterOverrides Copy = *this;
		Copy.MigrateLegacyParameters();
		return Copy.Validate(Source, Diagnostic);
	}
	if (!Source) { Diagnostic = TEXT("The source material must be loaded."); return false; }
	auto Check = [Source, &Diagnostic](const auto& Entries, EMaterialParameterType Type)
	{
		TArray<FMaterialParameterInfo> Available;
		TArray<FGuid> Ids;
		Source->GetAllParameterInfoOfType(Type, Available, Ids);
		TSet<FMaterialParameterInfo> Seen;
		for (const auto& Entry : Entries)
		{
			if (Seen.Contains(Entry.Parameter) || !Available.Contains(Entry.Parameter))
			{
				Diagnostic = FString::Printf(TEXT("Unknown, mistyped or duplicate material parameter: %s."), *Entry.Parameter.ToString());
				return false;
			}
			Seen.Add(Entry.Parameter);
		}
		return true;
	};
	if (!Check(ScalarParameters, EMaterialParameterType::Scalar) || !Check(VectorParameters, EMaterialParameterType::Vector) ||
		!Check(TextureParameters, EMaterialParameterType::Texture)) { return false; }
	for (const auto& Entry : ScalarParameters)
	{
		if (!FMath::IsFinite(Entry.Value))
		{
			Diagnostic = TEXT("Scalar material parameters must be finite.");
			return false;
		}
	}
	for (const auto& Entry : VectorParameters)
	{
		const FLinearColor& Value = Entry.Value;
		if (!FMath::IsFinite(Value.R) || !FMath::IsFinite(Value.G) || !FMath::IsFinite(Value.B) || !FMath::IsFinite(Value.A))
		{
			Diagnostic = TEXT("Vector material parameters must be finite.");
			return false;
		}
	}
	for (const auto& Entry : TextureParameters)
	{
		if (!Entry.Value.IsNull() && !Entry.Value.IsValid()) { Diagnostic = TEXT("An override texture is not loaded."); return false; }
		UTexture* Inherited = nullptr;
		Source->GetTextureParameterValue(Entry.Parameter, Inherited);
		if (Entry.Value.IsValid() && Inherited && Entry.Value->GetMaterialType() != Inherited->GetMaterialType())
		{
			Diagnostic = FString::Printf(TEXT("Texture parameter %s has an incompatible texture type."), *Entry.Parameter.ToString());
			return false;
		}
	}
	Diagnostic.Reset();
	return true;
}

void FMaterialParameterOverrides::ApplyTo(UMaterialInstanceDynamic& Material) const
{
	if (!Scalars.IsEmpty() || !Vectors.IsEmpty() || !Textures.IsEmpty())
	{
		FMaterialParameterOverrides Copy = *this;
		Copy.MigrateLegacyParameters();
		Copy.ApplyTo(Material); return;
	}
	for (const auto& Entry : ScalarParameters) { Material.SetScalarParameterValueByInfo(Entry.Parameter, Entry.Value); }
	for (const auto& Entry : VectorParameters) { Material.SetVectorParameterValueByInfo(Entry.Parameter, Entry.Value); }
	for (const auto& Entry : TextureParameters) { Material.SetTextureParameterValueByInfo(Entry.Parameter, Entry.Value.Get()); }
}

void FMaterialParameterOverrides::MergeOverrides(const FMaterialParameterOverrides& Overrides)
{
	MigrateLegacyParameters();
	FMaterialParameterOverrides Values = Overrides;
	Values.MigrateLegacyParameters();
	auto Merge = [](auto& Base, const auto& Values)
	{
		for (const auto& Entry : Values)
		{
			auto* Existing = Base.FindByPredicate([&Entry](const auto& Item) { return Item.Parameter == Entry.Parameter; });
			if (Existing) { *Existing = Entry; }
			else { Base.Add(Entry); }
		}
	};
	Merge(ScalarParameters, Values.ScalarParameters);
	Merge(VectorParameters, Values.VectorParameters);
	Merge(TextureParameters, Values.TextureParameters);
}

void FMaterialParameterOverrides::GatherResourcePaths(TArray<FSoftObjectPath>& Paths) const
{
	if (!Scalars.IsEmpty() || !Vectors.IsEmpty() || !Textures.IsEmpty())
	{
		FMaterialParameterOverrides Copy = *this;
		Copy.MigrateLegacyParameters();
		Copy.GatherResourcePaths(Paths); return;
	}
	for (const auto& Entry : TextureParameters)
	{
		if (!Entry.Value.IsNull()) { Paths.AddUnique(Entry.Value.ToSoftObjectPath()); }
	}
}

UMaterialInstanceDynamic* FMaterialParameterOverrides::CreateDynamicMaterial(UObject* Outer, UMaterialInterface* Source, FString& Diagnostic) const
{
	if (!Scalars.IsEmpty() || !Vectors.IsEmpty() || !Textures.IsEmpty())
	{
		FMaterialParameterOverrides Copy = *this;
		Copy.MigrateLegacyParameters();
		return Copy.CreateDynamicMaterial(Outer, Source, Diagnostic);
	}
	if (!Validate(Source, Diagnostic)) { return nullptr; }
	UMaterialInstanceDynamic* Instance = UMaterialInstanceDynamic::Create(Source, Outer);
	if (!Instance) { Diagnostic = TEXT("Could not create a dynamic material instance."); return nullptr; }
	Instance->SetFlags(RF_Transient);
	ApplyTo(*Instance);
	return Instance;
}
