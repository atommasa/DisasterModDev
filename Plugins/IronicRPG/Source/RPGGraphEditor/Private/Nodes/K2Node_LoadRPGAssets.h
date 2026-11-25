// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "K2Node_AsyncAction.h"
#include "K2Node_LoadRPGAssets.generated.h"

UCLASS()
class UK2Node_LoadRPGAssets : public UK2Node_AsyncAction
{
	GENERATED_BODY()

public:
	virtual void GetMenuActions(FBlueprintActionDatabaseRegistrar& ActionRegistrar) const override;
	virtual void AllocateDefaultPins() override;
	virtual void ReallocatePinsDuringReconstruction(TArray<UEdGraphPin*>& OldPins) override;
	virtual void PostReconstructNode() override;
	virtual void PinDefaultValueChanged(UEdGraphPin* Pin) override;
	virtual void NotifyPinConnectionListChanged(UEdGraphPin* Pin) override;
	virtual void ExpandNode(FKismetCompilerContext& CompilerContext, UEdGraph* SourceGraph) override;

private:
	void RefreshAssetOutputType(const UEdGraphPin* ClassPin);
	UEdGraphPin* GetAssetOutputPin() const;
};
