// Copyright Ironic Studio. All Rights Reserved.
#pragma once
#include "IPropertyTypeCustomization.h"

class UStateTree;
class IPropertyUtilities;

/** Uses the engine property-bag editor while keeping the serialized tree reference soft. */
class FCharacterStateTreeReferenceCustomization : public IPropertyTypeCustomization
{
public:
	static TSharedRef<IPropertyTypeCustomization> MakeInstance();
	virtual void CustomizeHeader(TSharedRef<IPropertyHandle> Handle, FDetailWidgetRow& Row, IPropertyTypeCustomizationUtils& Utils) override;
	virtual void CustomizeChildren(TSharedRef<IPropertyHandle> Handle, IDetailChildrenBuilder& Builder, IPropertyTypeCustomizationUtils& Utils) override;

private:
	void SyncParameters(const UStateTree* CompiledTree = nullptr);
	void OnTreeChanged();
	void OnTreeCompiled(const UStateTree& Tree);

private:
	TSharedPtr<IPropertyHandle> ReferenceHandle;
	TSharedPtr<IPropertyUtilities> Utilities;
};
