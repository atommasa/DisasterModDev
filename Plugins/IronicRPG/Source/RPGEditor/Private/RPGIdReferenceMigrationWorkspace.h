// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "RPGIdReferenceMigrationApply.h"

class FRPGIdMigrationSaveStore;

namespace RPGIdReferenceMigrationPrivate
{
	TUniquePtr<IRPGIdReferenceMigrationApplyWorkspace> CreateProductionWorkspace(const FString& ConfigFilenameOverride = FString(),
		TSharedPtr<FRPGIdMigrationSaveStore> SaveStore = nullptr,
		TFunction<bool(const FRPGIdReferenceMigrationArtifact&, FString&)> ResolveFile = {});
}
