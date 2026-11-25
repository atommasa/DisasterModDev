// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "IPropertyTypeCustomization.h"

class FMenuBuilder;
class ULevelSequence;

class FDialogueSequenceSubtitleDetails : public IPropertyTypeCustomization
{
public:
	static TSharedRef<IPropertyTypeCustomization> MakeInstance();
	virtual void CustomizeHeader(TSharedRef<IPropertyHandle> Handle, FDetailWidgetRow& Row, IPropertyTypeCustomizationUtils& Utils) override;
	virtual void CustomizeChildren(TSharedRef<IPropertyHandle> Handle, IDetailChildrenBuilder& Builder, IPropertyTypeCustomizationUtils& Utils) override;
};

namespace DialogueSequenceSpeakerIdEditor
{
	void AddBindingPicker(FMenuBuilder& Menu, ULevelSequence& Sequence, FGuid Binding);
}
