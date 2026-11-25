// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/AssetUserData.h"
#include "NarrativeSequenceSpeakers.generated.h"

class ULevelSequence;

// Local speaker IDs owned by one Level Sequence. An empty binding is a subtitle-only speaker.
UCLASS()
class NARRATIVESYSTEMRUNTIME_API UNarrativeSequenceSpeakers : public UAssetUserData
{
	GENERATED_BODY()

public:
	static const UNarrativeSequenceSpeakers* Find(const ULevelSequence* Sequence);
	static bool IsSpawnable(const ULevelSequence* Sequence, FGuid Binding);
	static bool IsReplaceable(const ULevelSequence* Sequence, FGuid Binding);
	static TSet<FName> GetSubtitleIds(const ULevelSequence* Sequence);

#if WITH_EDITOR
	static UNarrativeSequenceSpeakers* FindOrCreate(ULevelSequence& Sequence);
	static TMap<FName, FGuid> GetEditableBindings(const ULevelSequence& Sequence);
#endif

public:
	UPROPERTY()
	TMap<FName, FGuid> Bindings;
};
