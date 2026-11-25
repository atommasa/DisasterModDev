// Copyright Ironic Studio. All Rights Reserved.


#include "Assets/RPGPrimaryAsset.h"
#include "UObject/AssetRegistryTagsContext.h"
#include "Engine/Blueprint.h"

URPGPrimaryAsset* URPGPrimaryAsset::ResolveDefinition(UObject* Object)
{
	if (auto* Asset = Cast<URPGPrimaryAsset>(Object)) { return Asset; }
	if (auto* Class = Cast<UClass>(Object))
	{
		auto* Definition = Cast<URPGPrimaryAsset>(Class->GetDefaultObject());
		return Definition && Definition->UsesBlueprintAssets() ? Definition : nullptr;
	}
#if WITH_EDITOR
	if (auto* Blueprint = Cast<UBlueprint>(Object); Blueprint && Blueprint->GeneratedClass)
	{ return ResolveDefinition(Blueprint->GeneratedClass.Get()); }
#endif
	return nullptr;
}

UObject* URPGPrimaryAsset::GetAssetOwner() const
{
	if (!UsesBlueprintAssets()) { return const_cast<URPGPrimaryAsset*>(this); }
#if WITH_EDITOR
	const UClass* Class = GetClass();
	auto* Blueprint = Cast<UBlueprint>(Class->ClassGeneratedBy);
	if (Blueprint && Blueprint->GeneratedClass == Class && Class->GetDefaultObject(false) == this &&
		!Class->HasAnyClassFlags(CLASS_NewerVersionExists)) { return Blueprint; }
#endif
	return nullptr;
}

void URPGPrimaryAsset::GetAssetRegistryTags(FAssetRegistryTagsContext Context) const
{
	Super::GetAssetRegistryTags(Context);

	Context.AddTag(FAssetRegistryTag(
		TEXT("RPGId"),
		Id.ToString(),
		UObject::FAssetRegistryTag::TT_Alphabetical
	));
}

#if WITH_EDITOR
void URPGPrimaryAsset::PostDuplicate(const EDuplicateMode::Type DuplicateMode)
{
	Super::PostDuplicate(DuplicateMode);

	if (DuplicateMode != EDuplicateMode::Normal || HasAnyFlags(RF_ClassDefaultObject | RF_ArchetypeObject))
	{
		return;
	}

	// A normal duplicate is a new authored owner. PIE duplicates keep the runtime identity copied from their source.
	Id = {};
	UObject* Owner = GetAssetOwner();
	if (UAssetManager::IsInitialized() && Owner && Owner->IsAsset() && !Owner->IsTemplate())
	{
		UAssetManager::Get().RefreshAssetData(Owner);
	}
	MarkPackageDirty();
}

void URPGPrimaryAsset::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	// UObject's Undo/Redo path also reaches this hook. Keep identity lookup in sync before notifying consumers.
	UObject* Owner = GetAssetOwner();
	if (UAssetManager::IsInitialized() && Owner && Owner->IsAsset() && !Owner->IsTemplate())
	{
		UAssetManager::Get().RefreshAssetData(Owner);
	}

	OnRPGAssetModified.Broadcast(Id);
}
#endif // WITH_EDITOR

#if WITH_EDITORONLY_DATA
void URPGPrimaryAsset::UpdateAssetBundleData()
{
	Super::UpdateAssetBundleData();

	//for (TFieldIterator<FProperty> PropIt(GetClass()); PropIt; ++PropIt)
	//{
	//	FProperty* Property = *PropIt;
	//	
	//	if (!Property->HasMetaData(TEXT("AssetBundles")))
	//	{
	//		continue;
	//	}

	//	if (FStructProperty* StructProp = CastField<FStructProperty>(Property))
	//	{
	//		void* StructPtr = StructProp->ContainerPtrToValuePtr<void>(this);

	//		AddStructSoftObjectToBundle(
	//			*Property->GetMetaData(TEXT("AssetBundles")),
	//			StructPtr,
	//			StructProp->Struct
	//		);
	//	}
	//	else if (FArrayProperty* ArrayProp = CastField<FArrayProperty>(Property))
	//	{
	//		FScriptArrayHelper ArrayHelper(ArrayProp, ArrayProp->ContainerPtrToValuePtr<void>(this));
	//		FProperty* ElementProp = ArrayProp->Inner;

	//		if (FStructProperty* ElementStruct = CastField<FStructProperty>(ElementProp))
	//		{
	//			for (int32 i = 0; i < ArrayHelper.Num(); ++i)
	//			{
	//				void* ElementPtr = ArrayHelper.GetRawPtr(i);

	//				AddStructSoftObjectToBundle(
	//					*Property->GetMetaData(TEXT("AssetBundles")),
	//					ElementPtr,
	//					ElementStruct->Struct
	//				);
	//			}
	//		}
	//	}
	//	else if (FSetProperty* SetProp = CastField<FSetProperty>(Property))
	//	{
	//		FScriptSetHelper SetHelper(SetProp, SetProp->ContainerPtrToValuePtr<void>(this));
	//		FProperty* ElementProp = SetProp->ElementProp;

	//		if (FStructProperty* ElementStruct = CastField<FStructProperty>(ElementProp))
	//		{
	//			for (int32 i = 0; i < SetHelper.GetMaxIndex(); ++i)
	//			{
	//				void* ElementPtr = SetHelper.GetElementPtr(i);

	//				AddStructSoftObjectToBundle(
	//					*Property->GetMetaData(TEXT("AssetBundles")),
	//					ElementPtr,
	//					ElementStruct->Struct
	//				);
	//			}
	//		}
	//	}
	//	else if (FMapProperty* MapProp = CastField<FMapProperty>(Property))
	//	{
	//		FScriptMapHelper MapHelper(MapProp, MapProp->ContainerPtrToValuePtr<void>(this));
	//		FProperty* KeyProp = MapProp->KeyProp;
	//		FProperty* ValueProp = MapProp->ValueProp;

	//		// Only process struct keys
	//		if (FStructProperty* KeyStruct = CastField<FStructProperty>(KeyProp))
	//		{
	//			for (int32 i = 0; i < MapHelper.GetMaxIndex(); ++i)
	//			{
	//				void* KeyPtr = MapHelper.GetKeyPtr(i);

	//				AddStructSoftObjectToBundle(
	//					*Property->GetMetaData(TEXT("AssetBundles")),
	//					KeyPtr,
	//					KeyStruct->Struct
	//				);
	//			}
	//		}

	//		// Only process struct values
	//		if (FStructProperty* ValueStruct = CastField<FStructProperty>(ValueProp))
	//		{
	//			for (int32 i = 0; i < MapHelper.GetMaxIndex(); ++i)
	//			{
	//				void* ValuePtr = MapHelper.GetValuePtr(i);

	//				AddStructSoftObjectToBundle(
	//					*Property->GetMetaData(TEXT("AssetBundles")),
	//					ValuePtr,
	//					ValueStruct->Struct
	//				);
	//			}
	//		}
	//	}
	//}
}

void URPGPrimaryAsset::AddStructSoftObjectToBundle(FName BundleName, const void* StructPtr, const UStruct* StructType)
{
	for (TFieldIterator<FProperty> It(StructType); It; ++It)
	{
		FProperty* InnerProp = *It;

		if (FSoftObjectProperty* SoftProp = CastField<FSoftObjectProperty>(InnerProp))
		{
			FSoftObjectPtr SoftObj = SoftProp->GetPropertyValue_InContainer(StructPtr);

			if (!SoftObj.IsNull())
			{
				AssetBundleData.AddBundleAssetTruncated(BundleName, SoftObj.ToSoftObjectPath());
			}
		}
	}
}
#endif // WITH_EDITORONLY_DATA
