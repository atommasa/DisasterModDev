// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "Blueprint/BlueprintExtension.h"
#include "RPGIdBlueprintSearchExtension.generated.h"

/** Registers RPG ID graph literals with the package's searchable names during editor saves. */
UCLASS()
class URPGIdBlueprintSearchExtension : public UBlueprintExtension
{
	GENERATED_BODY()

public:
	static void Register();
	static void Unregister();

	virtual bool IsEditorOnly() const override { return true; }
	virtual void Serialize(FArchive& Ar) override;
};
