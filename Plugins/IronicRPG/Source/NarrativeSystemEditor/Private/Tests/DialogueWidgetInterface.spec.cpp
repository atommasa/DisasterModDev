// Copyright Ironic Studio. All Rights Reserved.
#if WITH_DEV_AUTOMATION_TESTS
#include "Narrative/DialogueWidgetInterface.h"
#include "NarrativeSystemComponent.h"
#include "Widgets/NavigationWidget.h"
#include "WidgetBlueprint.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Image.h"
#include "Misc/AutomationTest.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "K2Node_Event.h"
#include "K2Node_VariableSet.h"
#include "EdGraphSchema_K2.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"
#include "Editor.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDialogueWidgetBlueprintInterfaceTest, "IronicRPG.Narrative.UI.Interface.BlueprintFocusedAndPassiveWidgets",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDialogueWidgetBlueprintInterfaceTest::RunTest(const FString&)
{
	FEditorScriptExecutionGuard AllowBlueprint;
	for (UClass* Parent : { UNavigationWidget::StaticClass(), UUserWidget::StaticClass() })
	{
		const FName Name = MakeUniqueObjectName(GetTransientPackage(), UWidgetBlueprint::StaticClass(), TEXT("DialogueInterfaceBP"));
		TStrongObjectPtr<UWidgetBlueprint> Blueprint(CastChecked<UWidgetBlueprint>(FKismetEditorUtilities::CreateBlueprint(Parent,
			GetTransientPackage(), Name, BPTYPE_Normal, UWidgetBlueprint::StaticClass(), UWidgetBlueprintGeneratedClass::StaticClass(),
			TEXT("DialogueWidgetInterfaceTest"))));
		Blueprint->WidgetTree = NewObject<UWidgetTree>(Blueprint.Get());
		Blueprint->WidgetTree->RootWidget = Blueprint->WidgetTree->ConstructWidget<UImage>();
		Blueprint->WidgetVariableNameToGuidMap.Add(Blueprint->WidgetTree->RootWidget->GetFName(), FGuid::NewGuid());
		if (!TestTrue(TEXT("Widget Blueprint can add the native interface"), FBlueprintEditorUtils::ImplementNewInterface(Blueprint.Get(),
			FTopLevelAssetPath(UDialogueWidgetInterface::StaticClass())))) { return false; }
		auto* Graph = FBlueprintEditorUtils::FindEventGraph(Blueprint.Get());
		if (!Graph)
		{
			Graph = FBlueprintEditorUtils::CreateNewGraph(Blueprint.Get(), UEdGraphSchema_K2::GN_EventGraph,
				UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
			FBlueprintEditorUtils::AddUbergraphPage(Blueprint.Get(), Graph);
		}
		TSet<FName> Variables;
		auto AddEvent = [&](FName FunctionName, TConstArrayView<FName> Parameters)
		{
			UFunction* Function = UDialogueWidgetInterface::StaticClass()->FindFunctionByName(FunctionName);
			TestTrue(TEXT("Presentation hooks can be implemented as events"), UEdGraphSchema_K2::FunctionCanBePlacedAsEvent(Function));
			FGraphNodeCreator<UK2Node_Event> Creator(*Graph);
			auto* Event = Creator.CreateNode(); Event->EventReference.SetExternalMember(FunctionName, UDialogueWidgetInterface::StaticClass());
			Event->bOverrideFunction = true; Creator.Finalize();
			UEdGraphPin* Previous = Event->FindPinChecked(UEdGraphSchema_K2::PN_Then);
			for (FName Parameter : Parameters)
			{
				const FName Variable(*FString::Printf(TEXT("Observed%s"), *Parameter.ToString()));
				FEdGraphPinType Type;
				GetDefault<UEdGraphSchema_K2>()->ConvertPropertyToPinType(FindFProperty<FProperty>(Function, Parameter), Type);
				Type.bIsReference = false; Type.bIsConst = false;
				if (!Variables.Contains(Variable))
				{ FBlueprintEditorUtils::AddMemberVariable(Blueprint.Get(), Variable, Type); Variables.Add(Variable); }
				FGraphNodeCreator<UK2Node_VariableSet> SetCreator(*Graph);
				auto* Set = SetCreator.CreateNode(); Set->VariableReference.SetSelfMember(Variable); SetCreator.Finalize();
				Previous->MakeLinkTo(Set->GetExecPin()); Previous = Set->GetThenPin();
				Event->FindPinChecked(Parameter)->MakeLinkTo(Set->FindPinChecked(Variable));
			}
			return Previous;
		};
		AddEvent(TEXT("InitializeDialogueWidget"), { FName(TEXT("NarrativeComponent")) });
		AddEvent(TEXT("PresentDialogueLine"), { FName(TEXT("SpeakerName")), FName(TEXT("Line")), FName(TEXT("PresentationTag")) });
		AddEvent(TEXT("PresentDialogueOptions"), { FName(TEXT("Options")), FName(TEXT("PresentationTag")) });
		auto* ClearThen = AddEvent(TEXT("ClearDialogueLine"), {});
		FEdGraphPinType BoolType; BoolType.PinCategory = UEdGraphSchema_K2::PC_Boolean;
		FBlueprintEditorUtils::AddMemberVariable(Blueprint.Get(), TEXT("LineCleared"), BoolType);
		FGraphNodeCreator<UK2Node_VariableSet> ClearCreator(*Graph);
		auto* SetClear = ClearCreator.CreateNode(); SetClear->VariableReference.SetSelfMember(TEXT("LineCleared")); ClearCreator.Finalize();
		SetClear->FindPinChecked(TEXT("LineCleared"))->DefaultValue = TEXT("true"); ClearThen->MakeLinkTo(SetClear->GetExecPin());
		AddEvent(TEXT("EndDialoguePresentation"), { FName(TEXT("Reason")), FName(TEXT("Diagnostic")) });
		FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Blueprint.Get());
		FKismetEditorUtilities::CompileBlueprint(Blueprint.Get());
		if (!TestEqual(TEXT("Actual Widget Blueprint interface events compile"), Blueprint->Status, BS_UpToDate)) { return false; }
		TStrongObjectPtr<UUserWidget> Widget(NewObject<UUserWidget>(GetTransientPackage(), Blueprint->GeneratedClass));
		TStrongObjectPtr<UNarrativeSystemComponent> Component(NewObject<UNarrativeSystemComponent>());
		TestTrue(TEXT("A Blueprint-only interface implementation is recognized"),
			Widget->GetClass()->ImplementsInterface(UDialogueWidgetInterface::StaticClass()));
		IDialogueWidgetInterface::Execute_InitializeDialogueWidget(Widget.Get(), Component.Get());
		const auto* Context = FindFProperty<FObjectProperty>(Blueprint->GeneratedClass, TEXT("ObservedNarrativeComponent"));
		TestEqual(TEXT("Initialization reaches BP"), Context->GetObjectPropertyValue_InContainer(Widget.Get()), static_cast<UObject*>(Component.Get()));
		FDialogueLine Line; Line.DialogueText = FText::FromString(TEXT("Blueprint dialogue")); Line.AutoAdvanceDuration = 3.25f;
		IDialogueWidgetInterface::Execute_PresentDialogueLine(Widget.Get(), FText::FromString(TEXT("Galaxy")), Line, FGameplayTag());
		const auto* Speaker = FindFProperty<FTextProperty>(Blueprint->GeneratedClass, TEXT("ObservedSpeakerName"));
		TestEqual(TEXT("Speaker reaches BP"), Speaker->GetPropertyValue_InContainer(Widget.Get()).ToString(), FString(TEXT("Galaxy")));
		const auto* Text = FindFProperty<FStructProperty>(Blueprint->GeneratedClass, TEXT("ObservedLine"));
		const auto* ReceivedLine = Text->ContainerPtrToValuePtr<FDialogueLine>(Widget.Get());
		TestEqual(TEXT("Complete line reaches BP"), ReceivedLine->DialogueText.ToString(), Line.DialogueText.ToString());
		TestEqual(TEXT("Nontext line settings reach BP"), ReceivedLine->AutoAdvanceDuration, 3.25f);
		FNarrativeOptionView Option; Option.OptionGuid = FGuid::NewGuid(); Option.Line = Line; Option.bPreviouslySelected = true;
		IDialogueWidgetInterface::Execute_PresentDialogueOptions(Widget.Get(), { Option }, FGameplayTag());
		const auto* Choices = FindFProperty<FArrayProperty>(Blueprint->GeneratedClass, TEXT("ObservedOptions"));
		const auto* Received = Choices->ContainerPtrToValuePtr<TArray<FNarrativeOptionView>>(Widget.Get());
		if (TestEqual(TEXT("Option array reaches BP"), Received->Num(), 1))
		{
			TestEqual(TEXT("Option identity reaches BP"), (*Received)[0].OptionGuid, Option.OptionGuid);
			TestFalse(TEXT("Disabled choice remains disabled in BP"), (*Received)[0].bSelectable);
			TestTrue(TEXT("Choice history reaches BP"), (*Received)[0].bPreviouslySelected);
		}
		IDialogueWidgetInterface::Execute_ClearDialogueLine(Widget.Get());
		const auto* Cleared = FindFProperty<FBoolProperty>(Blueprint->GeneratedClass, TEXT("LineCleared"));
		TestTrue(TEXT("Clear event reaches BP"), Cleared->GetPropertyValue_InContainer(Widget.Get()));
		IDialogueWidgetInterface::Execute_EndDialoguePresentation(Widget.Get(), ENarrativeEndReason::Failed, TEXT("Interface test"));
		const auto* Diagnostic = FindFProperty<FStrProperty>(Blueprint->GeneratedClass, TEXT("ObservedDiagnostic"));
		TestEqual(TEXT("End diagnostic reaches BP"), Diagnostic->GetPropertyValue_InContainer(Widget.Get()), FString(TEXT("Interface test")));
		const auto* Reason = FindFProperty<FProperty>(Blueprint->GeneratedClass, TEXT("ObservedReason"));
		const auto* Enum = CastField<FEnumProperty>(Reason);
		const auto* Number = Enum ? Enum->GetUnderlyingProperty() : CastField<FNumericProperty>(Reason);
		TestEqual(TEXT("End reason reaches BP"), Number->GetSignedIntPropertyValue(Reason->ContainerPtrToValuePtr<void>(Widget.Get())),
			int64(ENarrativeEndReason::Failed));
		Blueprint->ClearFlags(RF_Standalone);
	}
	return true;
}
#endif
