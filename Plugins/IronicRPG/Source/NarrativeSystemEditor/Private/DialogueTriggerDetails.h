// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "IDetailCustomization.h"

class ADialogueTrigger;

class FDialogueTriggerDetails : public IDetailCustomization
{
public:
	static TSharedRef<IDetailCustomization> MakeInstance() { return MakeShared<FDialogueTriggerDetails>(); }
	virtual ~FDialogueTriggerDetails() override;
	virtual void CustomizeDetails(IDetailLayoutBuilder& DetailBuilder) override;

private:
	TArray<TPair<TWeakObjectPtr<ADialogueTrigger>, FDelegateHandle>> Bindings;
};
