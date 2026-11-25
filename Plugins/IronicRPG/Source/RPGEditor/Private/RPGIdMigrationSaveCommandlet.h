// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "Commandlets/Commandlet.h"
#include "RPGIdMigrationSaveCommandlet.generated.h"

UCLASS()
class URPGIdMigrationSaveCommandlet final : public UCommandlet
{
	GENERATED_BODY()

public:
	URPGIdMigrationSaveCommandlet();
	virtual int32 Main(const FString& Params) override;
};
