// Copyright Ironic Studio. All Rights Reserved.
#pragma once

#include "Factories/BlueprintFactory.h"
#include "QuestBlueprintFactory.generated.h"

UCLASS()
class UQuestBlueprintFactory : public UBlueprintFactory
{
	GENERATED_BODY()

public:
	UQuestBlueprintFactory();
	virtual bool ConfigureProperties() override;
	virtual bool ShouldShowInNewMenu() const override { return true; }
	virtual UObject* FactoryCreateNew(UClass* Class, UObject* Parent, FName Name, EObjectFlags Flags,
		UObject* Context, FFeedbackContext* Warn, FName CallingContext) override;
};
