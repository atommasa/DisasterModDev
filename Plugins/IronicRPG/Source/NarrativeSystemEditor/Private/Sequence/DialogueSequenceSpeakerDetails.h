// Copyright Ironic Studio. All Rights Reserved.
#pragma once

#include "IDetailCustomization.h"

class FDialogueSequenceSpeakerDetails : public IDetailCustomization
{
public:
	static TSharedRef<IDetailCustomization> MakeInstance();
	virtual void CustomizeDetails(IDetailLayoutBuilder& Builder) override;
};
