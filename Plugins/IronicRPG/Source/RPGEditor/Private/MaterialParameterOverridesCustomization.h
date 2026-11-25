// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "IPropertyTypeCustomization.h"

class FMaterialParameterOverridesCustomization : public IPropertyTypeCustomization
{
public:
	static TSharedRef<IPropertyTypeCustomization> MakeInstance();
	virtual ~FMaterialParameterOverridesCustomization() override;
	virtual void CustomizeHeader(TSharedRef<IPropertyHandle> Handle, FDetailWidgetRow& Row, IPropertyTypeCustomizationUtils& Utils) override;
	virtual void CustomizeChildren(TSharedRef<IPropertyHandle> Handle, IDetailChildrenBuilder& Builder,
		IPropertyTypeCustomizationUtils& Utils) override;

private:
	FDelegateHandle PropertyChanged;
	FDelegateHandle ObjectTransacted;
};
