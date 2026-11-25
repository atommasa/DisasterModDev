// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "Assets/RPGPrimaryAssetCustomization.h"
#include "Characters/CharacterAppearanceAsset.h"
#include "IPropertyTypeCustomization.h"

class FCharacterAppearanceCustomization : public FRPGPrimaryAssetCustomization<UCharacterAppearanceAsset>
{
public:
	static TSharedRef<IDetailCustomization> MakeInstance() { return MakeShared<FCharacterAppearanceCustomization>(); }
	virtual void CustomizeDetails(IDetailLayoutBuilder& DetailBuilder) override;
};

class FCharacterAppearanceStructCustomization : public IPropertyTypeCustomization
{
public:
	static TSharedRef<IPropertyTypeCustomization> MakeInstance() { return MakeShared<FCharacterAppearanceStructCustomization>(); }
	virtual void CustomizeHeader(TSharedRef<IPropertyHandle> Handle, FDetailWidgetRow& Row, IPropertyTypeCustomizationUtils& Utils) override;
	virtual void CustomizeChildren(TSharedRef<IPropertyHandle> Handle, IDetailChildrenBuilder& Builder, IPropertyTypeCustomizationUtils& Utils) override;
};
