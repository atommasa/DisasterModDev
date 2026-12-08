// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "EdGraphUtilities.h"
#include "SGraphPin.h"
#include "PropertyCustomizationHelpers.h"
#include "DataTypes/RPGId.h"

struct FRPGIdGraphPinFactory : public FGraphPanelPinFactory
{
public:
	virtual TSharedPtr<SGraphPin> CreatePin(UEdGraphPin* InPin) const override;
};

class SRPGAsyncAssetClassGraphPin : public SGraphPin
{
public:
	SLATE_BEGIN_ARGS(SRPGAsyncAssetClassGraphPin) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, UEdGraphPin* InGraphPinObj);
	static TArray<UClass*> GetAssetClassChoices();

protected:
	virtual TSharedRef<SWidget> GetDefaultValueWidget() override;

private:
	TSharedRef<SWidget> BuildClassMenu();
	FText GetSelectedClassLabel() const;
	void SelectClass(TWeakObjectPtr<UClass> Class);
};

class SRPGIdGraphPin : public SGraphPin
{
public:
	SLATE_BEGIN_ARGS(SRPGIdGraphPin) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, UEdGraphPin* InGraphPinObj);

protected:
	virtual TSharedRef<SWidget> GetDefaultValueWidget() override;

private:
	TSharedRef<SWidget> CreatePropertyEntryBox();

	FRPGId GetCurrentRPGId() const;
	void SetCurrentRPGId(const FRPGId& NewValue);
	void UpdatePinValue(const FAssetData& SelectedAsset);

	FString GetObjectPath() const;
	FName GetLimitedType() const;

private:
	UEdGraphPin* IdPin = nullptr;
};
