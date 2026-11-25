// Copyright Ironic Studio. All Rights Reserved.

#include "RPGSubsystemClassSelection.h"

#include "Engine/AssetManagerSettings.h"
#include "UObject/UObjectHash.h"

namespace
{
	UClass* GetNativeSubsystemClass(UClass* SubsystemClass)
	{
		while (SubsystemClass->HasAnyClassFlags(CLASS_CompiledFromBlueprint))
		{
			SubsystemClass = SubsystemClass->GetSuperClass();
		}
		return SubsystemClass;
	}

	bool IsEligibleBlueprint(UClass* Candidate, const UClass* NativeClass)
	{
		return Candidate && Candidate->HasAnyClassFlags(CLASS_CompiledFromBlueprint) && Candidate->GetAuthoritativeClass() == Candidate &&
			!Candidate->HasAnyFlags(RF_Transient) && !Candidate->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists) &&
			GetNativeSubsystemClass(Candidate) == NativeClass;
	}
}

bool ShouldCreateRPGSubsystemClass(UClass* SubsystemClass)
{
	UClass* NativeClass = GetNativeSubsystemClass(SubsystemClass);
	// Prefer the implementation loaded by the project's Asset Manager configuration.
	for (const FPrimaryAssetTypeInfo& AssetType : GetDefault<UAssetManagerSettings>()->PrimaryAssetTypesToScan)
	{
		if (UClass* Candidate = AssetType.GetAssetBaseClass().Get(); IsEligibleBlueprint(Candidate, NativeClass))
		{
			return SubsystemClass == Candidate;
		}
	}

	TArray<UClass*> DerivedClasses;
	GetDerivedClasses(NativeClass, DerivedClasses, true);
	const UClass* SelectedClass = NativeClass;
	for (UClass* Candidate : DerivedClasses)
	{
		if (!IsEligibleBlueprint(Candidate, NativeClass)) { continue; }
		if (SelectedClass == NativeClass || Candidate->GetPathName().Compare(SelectedClass->GetPathName()) < 0)
		{
			SelectedClass = Candidate;
		}
	}
	return SubsystemClass == SelectedClass;
}
