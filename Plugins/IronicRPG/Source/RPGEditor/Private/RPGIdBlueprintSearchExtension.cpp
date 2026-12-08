// Copyright Ironic Studio. All Rights Reserved.

#include "RPGIdBlueprintSearchExtension.h"

#include "Engine/Blueprint.h"
#include "RPGIdReferenceAudit.h"
#include "Serialization/Archive.h"
#include "UObject/ObjectSaveContext.h"
#include "UObject/UObjectGlobals.h"

namespace
{
	FDelegateHandle PreSaveHandle;

	void AttachSearchExtension(UObject* Object, FObjectPreSaveContext Context)
	{
		UBlueprint* Blueprint = Cast<UBlueprint>(Object);
		if (!Blueprint || Blueprint->IsTemplate() || Context.IsCooking() || Context.IsProceduralSave() || Context.IsFromAutoSave())
		{
			return;
		}

		for (const UBlueprintExtension* Extension : Blueprint->GetExtensions())
		{
			if (Extension && Extension->IsA<URPGIdBlueprintSearchExtension>())
			{
				return;
			}
		}

		const auto Evidence = RPGIdReferencePrivate::ExtractBlueprintGraphEvidence(*Blueprint);
		if (Evidence.References.ContainsByPredicate([](const auto& Reference) { return Reference.Id.IsValid(); }))
		{
			Blueprint->AddExtension(NewObject<URPGIdBlueprintSearchExtension>(Blueprint));
		}
	}
}

void URPGIdBlueprintSearchExtension::Register()
{
	PreSaveHandle = FCoreUObjectDelegates::OnObjectPreSave.AddStatic(&AttachSearchExtension);
}

void URPGIdBlueprintSearchExtension::Unregister()
{
	FCoreUObjectDelegates::OnObjectPreSave.Remove(PreSaveHandle);
}

void URPGIdBlueprintSearchExtension::Serialize(FArchive& Ar)
{
	Super::Serialize(Ar);
	if (!Ar.IsSaving() || !Ar.IsPersistent() || Ar.IsCooking() || !Ar.IsObjectReferenceCollector())
	{
		return;
	}

	const UBlueprint* Blueprint = Cast<UBlueprint>(GetOuter());
	if (!Blueprint)
	{
		return;
	}

	for (const auto& Reference : RPGIdReferencePrivate::ExtractBlueprintGraphEvidence(*Blueprint).References)
	{
		if (Reference.Id.IsValid())
		{
			Ar.MarkSearchableName(FRPGId::StaticStruct(), Reference.Id.Id);
		}
	}
}
