// Copyright Ironic Studio. All Rights Reserved.
#include "Tests/NarrativeQTETestTypes.h"
#include "Blueprint/WidgetTree.h"
#include "Widgets/UIWidgetStack.h"

void UNarrativeQTETestRoot::NativeOnInitialized()
{
 Super::NativeOnInitialized();
 auto* Overlay = WidgetTree->ConstructWidget<UOverlay>();
 MenuStack = WidgetTree->ConstructWidget<UUIWidgetStack>();
 ModalStack = WidgetTree->ConstructWidget<UUIWidgetStack>();
 SystemStack = WidgetTree->ConstructWidget<UUIWidgetStack>();
 Overlay->AddChildToOverlay(MenuStack);
 Overlay->AddChildToOverlay(ModalStack);
 Overlay->AddChildToOverlay(SystemStack);
 WidgetTree->RootWidget = Overlay;
}
