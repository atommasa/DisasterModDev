// Copyright Ironic Studio. All Rights Reserved.
#if WITH_DEV_AUTOMATION_TESTS
#include "Tests/DialogueWidgetInterfaceTestTypes.h"
#include "NarrativeSystemComponent.h"
#include "Misc/AutomationTest.h"
#include "NativeGameplayTags.h"
#include "UObject/StrongObjectPtr.h"

namespace DialogueWidgetTests
{
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Style, "Narrative.Test.Widget.Interface");
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDialogueWidgetNativeInterfaceTest, "IronicRPG.Narrative.UI.Interface.NativePresentationContract",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDialogueWidgetNativeInterfaceTest::RunTest(const FString&)
{
	TStrongObjectPtr<UDialogueWidgetInterfaceTestWidget> Widget(NewObject<UDialogueWidgetInterfaceTestWidget>());
	TStrongObjectPtr<UNarrativeSystemComponent> Component(NewObject<UNarrativeSystemComponent>());
	TestTrue(TEXT("A plain UserWidget can implement the contract"), Widget->GetClass()->ImplementsInterface(UDialogueWidgetInterface::StaticClass()));
	IDialogueWidgetInterface::Execute_InitializeDialogueWidget(Widget.Get(), Component.Get());
	TestEqual(TEXT("Typed component reaches the widget"), Widget->Component.Get(), Component.Get());
	FDialogueLine Line; Line.DialogueText = FText::FromString(TEXT("Hello {player}")); Line.AutoAdvanceDuration = 2.5f;
	IDialogueWidgetInterface::Execute_PresentDialogueLine(Widget.Get(), FText::FromString(TEXT("Atom")), Line, DialogueWidgetTests::Style);
	TestEqual(TEXT("Resolved speaker reaches the widget"), Widget->Speaker.ToString(), FString(TEXT("Atom")));
	TestEqual(TEXT("Text payload is preserved"), Widget->CurrentLine.DialogueText.ToString(), Line.DialogueText.ToString());
	TestEqual(TEXT("Full line settings remain available"), Widget->CurrentLine.AutoAdvanceDuration, 2.5f);
	TestEqual(TEXT("Presentation tag is preserved"), Widget->PresentationTag, DialogueWidgetTests::Style.GetTag());
	FNarrativeOptionView First; First.OptionGuid = FGuid::NewGuid(); First.Line = Line; First.bSelectable = true;
	FNarrativeOptionView Second = First; Second.OptionGuid = FGuid::NewGuid(); Second.bSelectable = false; Second.bPreviouslySelected = true;
	const TArray<FNarrativeOptionView> Options{ First, Second };
	IDialogueWidgetInterface::Execute_PresentDialogueOptions(Widget.Get(), Options, DialogueWidgetTests::Style);
	TestEqual(TEXT("Complete option list reaches the widget"), Widget->Options.Num(), 2);
	TestEqual(TEXT("Selection uses original identity"), Widget->Options[1].OptionGuid, Second.OptionGuid);
	TestFalse(TEXT("Disabled state preserved"), Widget->Options[1].bSelectable);
	TestTrue(TEXT("Selection history preserved"), Widget->Options[1].bPreviouslySelected);
	IDialogueWidgetInterface::Execute_ClearDialogueLine(Widget.Get());
	TestTrue(TEXT("Line cleared"), Widget->CurrentLine.DialogueText.IsEmpty());
	TestEqual(TEXT("Clearing a line preserves choices"), Widget->Options.Num(), 2);
	IDialogueWidgetInterface::Execute_PresentDialogueOptions(Widget.Get(), {}, DialogueWidgetTests::Style);
	TestTrue(TEXT("An empty option list clears choices"), Widget->Options.IsEmpty());
	IDialogueWidgetInterface::Execute_EndDialoguePresentation(Widget.Get(), ENarrativeEndReason::Cancelled, TEXT("Test cancellation"));
	TestEqual(TEXT("End reason reaches the widget"), Widget->LastReason, ENarrativeEndReason::Cancelled);
	TestEqual(TEXT("Diagnostic reaches the widget"), Widget->LastDiagnostic, FString(TEXT("Test cancellation")));
	TestFalse(TEXT("Interface does not start a narrative session"), Component->IsDialogueActive());
	TStrongObjectPtr<UDialogueWidgetInterfaceMinimalTestWidget> Minimal(NewObject<UDialogueWidgetInterfaceMinimalTestWidget>());
	IDialogueWidgetInterface::Execute_InitializeDialogueWidget(Minimal.Get(), nullptr);
	IDialogueWidgetInterface::Execute_PresentDialogueLine(Minimal.Get(), FText(), FDialogueLine(), FGameplayTag());
	IDialogueWidgetInterface::Execute_PresentDialogueOptions(Minimal.Get(), {}, FGameplayTag());
	IDialogueWidgetInterface::Execute_ClearDialogueLine(Minimal.Get());
	IDialogueWidgetInterface::Execute_EndDialoguePresentation(Minimal.Get(), ENarrativeEndReason::Completed, FString());
	return true;
}
#endif
