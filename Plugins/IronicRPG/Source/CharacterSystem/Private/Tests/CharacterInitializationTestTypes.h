// Copyright Ironic Studio. All Rights Reserved.
#pragma once

#include "Characters/BaseCharacter.h"
#include "CharacterInitializationTestTypes.generated.h"

UCLASS()
class ACharacterInitializationTestCharacter : public ABaseCharacter
{
	GENERATED_BODY()

public:
	void SetPlacedId(const FRPGId& Id) { CharacterId = Id; }
	void SetInstanceId(const FGuid& Guid) { InstanceId = Guid; }
	virtual void PreloadAnimData(TFunction<void()> Callback) override { PendingPreload = MoveTemp(Callback); ++PreloadCount; }
	TFunction<void()> TakePreload() { return MoveTemp(PendingPreload); }
	void CompletePreload()
	{
		TFunction<void()> Callback = TakePreload();
		if (Callback) { Callback(); }
	}

public:
	int32 PreloadCount = 0;

private:
	TFunction<void()> PendingPreload;
};
