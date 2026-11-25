// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

struct FEdGraphPinType;
class UK2Node_FunctionEntry;
class UBlueprint;
class UFunction;
class UUserDefinedStruct;
class SWidget;

namespace RPGIdBlueprintAssetType
{
	void Register();
	void Unregister();

	bool IsSingleRPGId(const FEdGraphPinType& Type);
	void SetMemberType(UBlueprint& Blueprint, FName MemberName, FName Type);
	FName GetInputType(const UK2Node_FunctionEntry& Entry, FName PinName);
	FName GetInputType(const UFunction& Function, FName PinName);
	void SetInputType(UK2Node_FunctionEntry& Entry, FName PinName, FName Type);
	bool SetStructMemberType(UUserDefinedStruct& Struct, FGuid MemberGuid, FName Type);

	TSharedRef<SWidget> CreateTypeSelector(TFunction<FName()> Read, TFunction<void(FName)> Write, TAttribute<bool> IsEnabled = true);
	TSharedRef<SWidget> CreateInputTypeSelector(UK2Node_FunctionEntry& Entry, FName PinName, TAttribute<bool> IsEnabled = true);
}
