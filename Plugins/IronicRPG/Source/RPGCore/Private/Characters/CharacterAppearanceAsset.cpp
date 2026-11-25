// Copyright Ironic Studio. All Rights Reserved.

#include "Characters/CharacterAppearanceAsset.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Animation/Skeleton.h"
#include "Materials/MaterialInterface.h"
#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

void UCharacterAppearanceAsset::GatherResourcePaths(TArray<FSoftObjectPath>& OutPaths) const
{
	auto Add = [&OutPaths](const auto& Reference)
	{
		if (!Reference.IsNull()) { OutPaths.AddUnique(Reference.ToSoftObjectPath()); }
	};
	auto AddMaterials = [&Add, &OutPaths](const TArray<FCharacterAppearanceMaterial>& Materials)
	{
		for (const FCharacterAppearanceMaterial& Entry : Materials)
		{
			Add(Entry.Material);
			Entry.Parameters.GatherResourcePaths(OutPaths);
		}
	};
	Add(MainMesh);
	Add(ExpectedSkeleton);
	AddMaterials(MaterialOverrides);
	if (AssemblyMode == ECharacterAppearanceAssembly::Modular)
	{
		for (const FCharacterAppearancePart& Part : Parts)
		{
			Add(Part.Mesh);
			AddMaterials(Part.MaterialOverrides);
		}
	}
	for (const FCharacterAppearanceAttachment& Attachment : Attachments) { Add(Attachment.Mesh); }
}

bool UCharacterAppearanceAsset::ValidateLoadedResources(FString& OutError, const USkeleton* RequiredSkeleton) const
{
	OutError.Reset();
	auto Fail = [&OutError](const FString& Message) { OutError = Message; return false; };
	const USkeletalMesh* Main = MainMesh.Get();
	if (!Main || !Main->GetSkeleton()) { return Fail(TEXT("Main Mesh must be loaded and have a skeleton.")); }
	if ((!ExpectedSkeleton.IsNull() && (!ExpectedSkeleton.IsValid() || ExpectedSkeleton.Get() != Main->GetSkeleton())) ||
		(RequiredSkeleton && RequiredSkeleton != Main->GetSkeleton()))
	{
		return Fail(TEXT("The appearance skeleton does not match its expected skeleton or the character animation skeleton."));
	}
	if (VisualOffset.ContainsNaN()) { return Fail(TEXT("Visual Offset must be finite.")); }
	auto CheckMaterials = [&Fail](const USkeletalMesh* Mesh, const TArray<FCharacterAppearanceMaterial>& Materials)
	{
		TSet<FName> Slots;
		for (const FCharacterAppearanceMaterial& Entry : Materials)
		{
			if (Entry.MaterialSlotName.IsNone() || Slots.Contains(Entry.MaterialSlotName) || !Entry.Material.IsValid() ||
				!Mesh->GetMaterials().ContainsByPredicate([&Entry](const FSkeletalMaterial& Item) { return Item.MaterialSlotName == Entry.MaterialSlotName; }))
			{
				return Fail(FString::Printf(TEXT("Invalid, duplicate or unloaded material override: %s."), *Entry.MaterialSlotName.ToString()));
			}
			Slots.Add(Entry.MaterialSlotName);
			FString ParameterError;
			if (!Entry.ValidateParameters(ParameterError))
			{
				return Fail(FString::Printf(TEXT("Material slot %s: %s"), *Entry.MaterialSlotName.ToString(), *ParameterError));
			}
		}
		return true;
	};
	if (!CheckMaterials(Main, MaterialOverrides)) { return false; }
	TMap<FGameplayTag, const USkeletalMesh*> SlotMeshes;
	TSet<FGameplayTag> OccupiedSlots;
	if (AssemblyMode == ECharacterAppearanceAssembly::Modular)
	{
		if (Parts.IsEmpty()) { return Fail(TEXT("Modular appearances require at least one part.")); }
		for (const FCharacterAppearancePart& Part : Parts)
		{
			const USkeletalMesh* Mesh = Part.Mesh.Get();
			if (!Part.SlotTag.IsValid() || OccupiedSlots.Contains(Part.SlotTag) || !Mesh || Mesh->GetSkeleton() != Main->GetSkeleton())
			{
				return Fail(FString::Printf(TEXT("Part %s requires a unique unoccupied slot and a loaded mesh using the main skeleton."), *Part.SlotTag.ToString()));
			}
			OccupiedSlots.Add(Part.SlotTag);
			for (const FGameplayTag& Covered : Part.CoveredSlots)
			{
				if (OccupiedSlots.Contains(Covered)) { return Fail(TEXT("Covered Slots overlap another occupied slot or the part's own slot.")); }
				OccupiedSlots.Add(Covered);
			}
			const FReferenceSkeleton& Ref = Mesh->GetRefSkeleton();
			const FReferenceSkeleton& Leader = Main->GetRefSkeleton();
			for (int32 Index = 0; Index < Ref.GetNum(); ++Index)
			{
				const int32 LeaderIndex = Leader.FindBoneIndex(Ref.GetBoneName(Index));
				const int32 Parent = Ref.GetParentIndex(Index);
				const int32 ExpectedParent = Parent == INDEX_NONE ? INDEX_NONE : Leader.FindBoneIndex(Ref.GetBoneName(Parent));
				if (LeaderIndex == INDEX_NONE || Leader.GetParentIndex(LeaderIndex) != ExpectedParent)
				{
					return Fail(FString::Printf(TEXT("Part %s has incompatible Leader Pose bones."), *Part.SlotTag.ToString()));
				}
			}
			if (!CheckMaterials(Mesh, Part.MaterialOverrides)) { return false; }
			SlotMeshes.Add(Part.SlotTag, Mesh);
		}
	}
	TSet<FName> AttachmentIds;
	for (const FCharacterAppearanceAttachment& Attachment : Attachments)
	{
		const USkeletalMesh* Parent = Attachment.ParentSlot.IsValid() ? SlotMeshes.FindRef(Attachment.ParentSlot) : Main;
		if (Attachment.AttachmentId.IsNone() || AttachmentIds.Contains(Attachment.AttachmentId) || !Attachment.Mesh.IsValid() ||
			!Parent || Attachment.RelativeTransform.ContainsNaN() || (!Attachment.SocketName.IsNone() &&
			!Parent->FindSocket(Attachment.SocketName) && Parent->GetRefSkeleton().FindBoneIndex(Attachment.SocketName) == INDEX_NONE))
		{
			return Fail(FString::Printf(TEXT("Invalid attachment identity, mesh, parent slot, transform or socket: %s."), *Attachment.AttachmentId.ToString()));
		}
		AttachmentIds.Add(Attachment.AttachmentId);
	}
	return true;
}

#if WITH_EDITOR
EDataValidationResult UCharacterAppearanceAsset::IsDataValid(FDataValidationContext& Context) const
{
	const EDataValidationResult Base = Super::IsDataValid(Context);
	TArray<FSoftObjectPath> Paths;
	GatherResourcePaths(Paths);
	for (const FSoftObjectPath& Path : Paths) { Path.TryLoad(); }
	FString Error;
	if (!ValidateLoadedResources(Error))
	{
		Context.AddError(FText::FromString(Error));
		return EDataValidationResult::Invalid;
	}
	return Base == EDataValidationResult::Invalid ? Base : EDataValidationResult::Valid;
}
#endif

#if WITH_EDITORONLY_DATA
void UCharacterAppearanceAsset::UpdateAssetBundleData()
{
	Super::UpdateAssetBundleData();
	TArray<FSoftObjectPath> Paths;
	GatherResourcePaths(Paths);
	// Enumerate nested part and attachment references explicitly.
	for (const FSoftObjectPath& Path : Paths) { AssetBundleData.AddBundleAssetTruncated(TEXT("Appearance"), Path); }
}
#endif
