// Copyright Ironic Studio. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Narrative/NarrativePresentationWidget.h"
#include "UIDataTypes.h"
#include "NarrativeUIRequest.generated.h"

class UNarrativeSystemComponent;
class UNarrativeRuntimeNode;
class UNarrativeShowUINodeInfo;
class UUIControlComponent;
class URPGRootUILayout;

UCLASS()
class UNarrativeUIRequest : public UObject
{
	GENERATED_BODY()
	friend class UNarrativeSystemComponent;
	friend class UNarrativePresentationWidget;

public:
	bool Start(UNarrativeSystemComponent* Owner, const UNarrativeShowUINodeInfo* Info, FString& Diagnostic);
	void Stop();
	bool IsForeground() const;
	void Resolve(ENarrativeUIResult Result);
	virtual UWorld* GetWorld() const override;
	virtual void BeginDestroy() override;

private:
	bool HasIdentity() const;
	bool HasPage() const;
	bool Tick(float DeltaTime);

private:
	TWeakObjectPtr<UNarrativeSystemComponent> Component;
	TWeakObjectPtr<UNarrativeRuntimeNode> Node;
	TWeakObjectPtr<UUIControlComponent> UI;
	TWeakObjectPtr<URPGRootUILayout> Root;
	UPROPERTY(Transient)
	TObjectPtr<UNarrativePresentationWidget> Page;
	FTSTicker::FDelegateHandle Ticker;
	ERPGUILayer Layer = ERPGUILayer::Modal;
	uint64 Generation = 0;
	bool bLive = false;
	bool bOwnsControl = false;
	bool bPending = false;
	ENarrativeUIResult PendingResult = ENarrativeUIResult::Completed;
};
