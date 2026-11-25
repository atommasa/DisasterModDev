// Copyright Ironic Studio. All Rights Reserved.
#include "SaveGame/RPGSaveGame.h"
#include "Serialization/ObjectAndNameAsStringProxyArchive.h"

void URPGSaveGame::Serialize(FArchive& Ar)
{
	// Persistent save payloads use string object references. Package loads,
	// transactions and reference collection retain their native archive format.
	if (Ar.IsLoading() && Ar.IsPersistent() && !Ar.GetLinker() && !Ar.IsTransacting() && !Ar.IsObjectReferenceCollector())
	{
		FObjectAndNameAsStringProxyArchive RedirectArchive(Ar, true);
		RedirectArchive.bResolveCoreRedirects = true;
		Super::Serialize(RedirectArchive);
		return;
	}

	Super::Serialize(Ar);
}
