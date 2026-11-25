// Copyright Ironic Studio. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "DialogueTrigger.h"
#include "Tools/LegacyEdModeWidgetHelpers.h"
#include "DialogueTriggerDetails.h"
#include "DetailLayoutBuilder.h"
#include "PropertyHandle.h"
#include "Containers/Ticker.h"
#include "NarrativeAsset.h"
#include "NarrativeGraphSchema.h"
#include "Blueprints/DialogueBlueprintGeneratedClass.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "IDetailsView.h"
#include "PropertyEditorModule.h"
#include "PropertyPath.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Text/STextBlock.h"

namespace DialogueTriggerTests
{
	UDialogueBlueprint* MakeDialogue()
	{
		const FName Name = MakeUniqueObjectName(GetTransientPackage(), UDialogueBlueprint::StaticClass(), TEXT("TriggerDialogue"));
		auto* Blueprint = CastChecked<UDialogueBlueprint>(FKismetEditorUtilities::CreateBlueprint(UDialogue::StaticClass(), GetTransientPackage(),
			Name, BPTYPE_Normal, UDialogueBlueprint::StaticClass(), UDialogueBlueprintGeneratedClass::StaticClass(), TEXT("DialogueTriggerTest")));
		UEdGraph* Graph = FBlueprintEditorUtils::CreateNewGraph(Blueprint, UDialogueBlueprint::DialogueGraphName,
			UEdGraph::StaticClass(), UNarrativeGraphSchema::StaticClass());
		FBlueprintEditorUtils::AddUbergraphPage(Blueprint, Graph);
		Graph->GetSchema()->CreateDefaultNodesForGraph(*Graph);
		return Blueprint;
	}

	FSpeakerData Speaker(const TCHAR* Name)
	{
		FSpeakerData Result;
		Result.SpeakerSource = ESpeakerSource::LiteralName;
		Result.SpeakerName = FText::FromString(Name);
		return Result;
	}

	void NotifySpeakers(UDialogue* Definition)
	{
		FPropertyChangedEvent Event(FindFProperty<FProperty>(UDialogue::StaticClass(), GET_MEMBER_NAME_CHECKED(UDialogue, Speakers)));
		Definition->PostEditChangeProperty(Event);
		FTSTicker::GetCoreTicker().Tick(0.0f);
	}

	void SetDialogue(ADialogueTrigger* Trigger, UClass* Class)
	{
		Trigger->DialogueClass = Class;
		FPropertyChangedEvent Event(FindFProperty<FProperty>(ADialogueTrigger::StaticClass(), GET_MEMBER_NAME_CHECKED(ADialogueTrigger, DialogueClass)));
		Trigger->PostEditChangeProperty(Event);
	}

	bool HasText(const TSharedRef<SWidget>& Widget, const FString& Text)
	{
		if (Widget->GetType() == FName(TEXT("STextBlock")) && StaticCastSharedRef<STextBlock>(Widget)->GetText().ToString() == Text) { return true; }
		FChildren* Children = Widget->GetChildren();
		for (int32 Index = 0; Index < Children->Num(); ++Index) { if (HasText(Children->GetChildAt(Index), Text)) { return true; } }
		return false;
	}

	TSharedPtr<SCheckBox> FindSectionButton(const TSharedRef<SWidget>& Widget, const FString& Label)
	{
		if (Widget->GetType() == FName(TEXT("SCheckBox")) && HasText(Widget, Label)) { return StaticCastSharedRef<SCheckBox>(Widget); }
		FChildren* Children = Widget->GetChildren();
		for (int32 Index = 0; Index < Children->Num(); ++Index)
		{
			if (auto Button = FindSectionButton(Children->GetChildAt(Index), Label)) { return Button; }
		}
		return nullptr;
	}

	struct FFixture
	{
		TStrongObjectPtr<UDialogueBlueprint> Blueprint{ MakeDialogue() };
		UWorld* World = UWorld::CreateWorld(EWorldType::Editor, false);
		ADialogueTrigger* Trigger = nullptr;

		FFixture()
		{
			GEngine->CreateNewWorldContext(EWorldType::Editor).SetCurrentWorld(World);
			Trigger = World->SpawnActor<ADialogueTrigger>();
		}

		~FFixture()
		{
			World->DestroyWorld(false);
			GEngine->DestroyWorldContext(World);
		}

		UDialogue* Definition() const { return Blueprint->GeneratedClass->GetDefaultObject<UDialogue>(); }
	};
}

using namespace DialogueTriggerTests;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDialogueTriggerBindingsTest, "IronicRPG.Narrative.Editor.TriggerSpeakerBindings",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDialogueTriggerBindingsTest::RunTest(const FString&)
{
	FFixture F;
	F.Definition()->Speakers = { Speaker(TEXT("Guide")), Speaker(TEXT("Witness")) };
	SetDialogue(F.Trigger, F.Blueprint->GeneratedClass);
	if (!TestEqual(TEXT("Selecting a Dialogue creates its speaker rows"), F.Trigger->SpeakerBindings.Num(), 2)) { return false; }
	const FGuid GuideId = F.Trigger->SpeakerBindings[0].SpeakerGuid;
	const FGuid WitnessId = F.Trigger->SpeakerBindings[1].SpeakerGuid;
	TestTrue(TEXT("Legacy speaker receives an identity"), GuideId.IsValid());
	TestNotEqual(TEXT("Speakers have distinct identities"), GuideId, WitnessId);
	TestNull(TEXT("Unbound speaker is allowed"), F.Trigger->GetBoundSpeakerActor(GuideId));
	AActor* Guide = F.World->SpawnActor<AActor>();
	F.Trigger->SpeakerBindings[0].Actor = Guide;
	TestEqual(TEXT("Explicit scene actor resolves"), F.Trigger->GetBoundSpeakerActor(GuideId), Guide);
	TestNull(TEXT("Other roles need not be captured"), F.Trigger->GetBoundSpeakerActor(WitnessId));
	F.Definition()->Speakers[0].SpeakerName = FText::FromString(TEXT("Renamed guide"));
	F.Definition()->Speakers.Swap(0, 1);
	NotifySpeakers(F.Definition());
	TestEqual(TEXT("Source edits automatically reorder trigger rows"), F.Trigger->SpeakerBindings[1].SpeakerGuid, GuideId);
	TestEqual(TEXT("Rename updates the row label"), F.Trigger->SpeakerBindings[1].SpeakerName.ToString(), FString(TEXT("Renamed guide")));
	TestEqual(TEXT("Reorder and rename preserve the actor"), F.Trigger->GetBoundSpeakerActor(GuideId), Guide);
	const FSpeakerData CopiedSpeaker = F.Definition()->Speakers[1];
	F.Definition()->Speakers.Add(CopiedSpeaker);
	NotifySpeakers(F.Definition());
	if (!TestEqual(TEXT("Source addition creates a row"), F.Trigger->SpeakerBindings.Num(), 3)) { return false; }
	TestNotEqual(TEXT("Duplicated speaker receives a new identity"), F.Trigger->SpeakerBindings[2].SpeakerGuid, GuideId);
	TestNull(TEXT("Duplicate does not steal the original binding"), F.Trigger->GetBoundSpeakerActor(F.Trigger->SpeakerBindings[2].SpeakerGuid));
	F.Definition()->Speakers.RemoveAt(0);
	NotifySpeakers(F.Definition());
	TestEqual(TEXT("Removed speaker row is removed"), F.Trigger->SpeakerBindings.Num(), 2);
	TestNull(TEXT("Removed role cannot resolve"), F.Trigger->GetBoundSpeakerActor(WitnessId));
	F.Definition()->Speakers.Add(Speaker(TEXT("Added before compile")));
	FKismetEditorUtilities::CompileBlueprint(F.Blueprint.Get());
	FTSTicker::GetCoreTicker().Tick(0.0f);
	TestEqual(TEXT("Dialogue compiles"), F.Blueprint->Status, BS_UpToDate);
	TestEqual(TEXT("Compile alone refreshes newly added speakers"), F.Trigger->SpeakerBindings.Num(), 3);
	TestEqual(TEXT("Identity survives Blueprint compile"), F.Definition()->Speakers[0].SpeakerGuid, GuideId);
	TestEqual(TEXT("Scene binding survives Blueprint compile"), F.Trigger->GetBoundSpeakerActor(GuideId), Guide);
	Guide->Destroy();
	TestNull(TEXT("Destroyed actors do not resolve"), F.Trigger->GetBoundSpeakerActor(GuideId));
	SetDialogue(F.Trigger, nullptr);
	TestEqual(TEXT("Clearing Dialogue clears derived rows"), F.Trigger->SpeakerBindings.Num(), 0);
	return true;
}

namespace DialogueTriggerTests
{
	class FTriggerDetailsProbe : public FDialogueTriggerDetails
	{
	public:
		explicit FTriggerDetailsProbe(TSharedPtr<IPropertyHandle>& InHandle) : Handle(InHandle) {}
		virtual void CustomizeDetails(IDetailLayoutBuilder& Builder) override
		{
			FDialogueTriggerDetails::CustomizeDetails(Builder);
			Handle = Builder.GetProperty(GET_MEMBER_NAME_CHECKED(ADialogueTrigger, SpeakerBindings));
		}
	private:
		TSharedPtr<IPropertyHandle>& Handle;
	};

	class FTriggerDetailsCommand : public IAutomationLatentCommand
	{
	public:
		explicit FTriggerDetailsCommand(FAutomationTestBase& InTest) : Test(InTest)
		{
			F.Definition()->Speakers = { Speaker(TEXT("First")) };
			SetDialogue(F.Trigger, F.Blueprint->GeneratedClass);
			FDetailsViewArgs Args;
			Args.bShowSectionSelector = true;
			View = FModuleManager::LoadModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor")).CreateDetailView(Args);
			View->RegisterInstancedCustomPropertyLayout(ADialogueTrigger::StaticClass(), FOnGetDetailCustomizationInstance::CreateLambda([this]()
			{
				return MakeShared<FTriggerDetailsProbe>(BindingsHandle);
			}));
			View->SetObject(F.Trigger);
			View->ShowAllAdvancedProperties();
		}

		virtual bool Update() override
		{
			if (LastFrame == GFrameCounter) { return false; }
			LastFrame = GFrameCounter;
			View->SetRootExpansionStates(true, true);
			View->Tick(FGeometry(), FPlatformTime::Seconds(), 0.01f);
			if (WaitFrames-- > 0) { return false; }
			WaitFrames = 2;
			if (Step++ == 0)
			{
				if (!Test.TestEqual(TEXT("Real Details contains the scene actor picker"), ActorRows(), 1)) { return true; }
				Test.TestTrue(TEXT("Scene bindings expose their missing actor policy"), Visible(TEXT("MissingSceneActor")));
				AActor* Actor = F.World->SpawnActor<AActor>();
				TSharedPtr<IPropertyHandle> ActorHandle = BindingsHandle->AsArray()->GetElement(0)->GetChildHandle(TEXT("Actor"));
				if (!Test.TestTrue(TEXT("Scene actor can be assigned through the real property handle"), ActorHandle->SetValue(Actor) == FPropertyAccess::Success))
				{
					return true;
				}
				Test.TestEqual(TEXT("Details assignment updates the binding"), F.Trigger->GetBoundSpeakerActor(F.Trigger->SpeakerBindings[0].SpeakerGuid), Actor);
				F.Trigger->SpeakerBindings[0].MissingSceneActor = EDialogueSceneMissingPolicy::SpawnIfMissing;
				F.Trigger->SpeakerBindings[0].SpawnCharacterId = FRPGId(TEXT("c9999"));
				F.Definition()->Speakers.Add(Speaker(TEXT("Second")));
				NotifySpeakers(F.Definition());
				return false;
			}
			if (Step == 2)
			{
				Test.TestEqual(TEXT("Source change refreshes the same Details view"), ActorRows(), 2);
				Test.TestEqual(TEXT("Speaker refresh preserves the spawn policy"),
					F.Trigger->SpeakerBindings[0].MissingSceneActor, EDialogueSceneMissingPolicy::SpawnIfMissing);
				Test.TestEqual(TEXT("Speaker refresh preserves the formal character definition"),
					F.Trigger->SpeakerBindings[0].SpawnCharacterId, FRPGId(TEXT("c9999")));
				Test.TestNull(TEXT("New optional participant remains unassigned"), F.Trigger->GetBoundSpeakerActor(F.Trigger->SpeakerBindings[1].SpeakerGuid));
				Test.TestFalse(TEXT("Trigger does not tick"), F.Trigger->PrimaryActorTick.bCanEverTick);
				Test.TestTrue(TEXT("All initially shows ordinary actor settings"), Visible(TEXT("bHidden")));
				const auto Button = FindSectionButton(View.ToSharedRef(), TEXT("Dialogue"));
				if (!Test.TestTrue(TEXT("Native Dialogue section button exists"), Button.IsValid())) { return true; }
				Button->ToggleCheckedState();
				return false;
			}
			if (Step == 3)
			{
				Test.TestTrue(TEXT("Dialogue filter retains source"), Visible(TEXT("DialogueClass")));
				Test.TestTrue(TEXT("Dialogue filter retains speaker bindings"), ActorRows() == 2);
				Test.TestTrue(TEXT("Dialogue filter retains point configuration"), Visible(TEXT("PlayerStartPoint")));
				Test.TestTrue(TEXT("Dialogue filter retains party point configuration"), Visible(TEXT("PartyStartPoints")));
				Test.TestTrue(TEXT("Dialogue filter retains overlap configuration"), Visible(TEXT("bEnableOverlapTrigger")));
				Test.TestTrue(TEXT("Dialogue filter retains camera configuration"), Visible(TEXT("CameraBindings")));
				Test.TestFalse(TEXT("Dialogue filter hides unrelated actor settings"), Visible(TEXT("bHidden")));
				const auto Button = FindSectionButton(View.ToSharedRef(), TEXT("All"));
				if (!Test.TestTrue(TEXT("Native All button remains available"), Button.IsValid())) { return true; }
				Button->ToggleCheckedState();
				return false;
			}
			Test.TestTrue(TEXT("All restores ordinary actor settings"), Visible(TEXT("bHidden")));
			Test.TestTrue(TEXT("All still shows dialogue source"), Visible(TEXT("DialogueClass")));
			return true;
		}

	private:
		bool Visible(const TCHAR* Name) const
		{
			for (const auto& Row : View->GetPropertyRowNumbers())
			{
				if (Row.Value.IsValid() && Row.Value.GetLeafMostProperty().Property.IsValid() &&
					Row.Value.GetLeafMostProperty().Property->GetFName() == FName(Name)) { return true; }
			}
			return false;
		}

		int32 ActorRows() const
		{
			int32 Count = 0;
			for (const auto& Row : View->GetPropertyRowNumbers())
			{
				if (Row.Value.ToString().Contains(TEXT("SpeakerBindings")) && Row.Value.IsValid() &&
					Row.Value.GetLeafMostProperty().Property.IsValid() &&
					Row.Value.GetLeafMostProperty().Property->GetFName() == TEXT("Actor")) { ++Count; }
			}
			return Count;
		}

	private:
		FAutomationTestBase& Test;
		FFixture F;
		TSharedPtr<IPropertyHandle> BindingsHandle;
		TSharedPtr<IDetailsView> View;
		uint64 LastFrame = MAX_uint64;
		int32 WaitFrames = 2;
		int32 Step = 0;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDialogueTriggerDetailsTest, "IronicRPG.Narrative.Editor.TriggerDetailsRefresh",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDialogueTriggerDetailsTest::RunTest(const FString&)
{
	FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShared<FTriggerDetailsCommand>(*this));
	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDialoguePointWidgetTest, "IronicRPG.Narrative.Editor.ScenePointWidgets",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDialoguePointWidgetTest::RunTest(const FString&)
{
	FFixture F;
	F.Trigger->Points.AddDefaulted(2);
	F.Trigger->OnConstruction(F.Trigger->GetActorTransform());
	TestFalse(TEXT("First point receives a usable name"), F.Trigger->Points[0].PointName.IsNone());
	TestNotEqual(TEXT("Points receive independent names"), F.Trigger->Points[0].PointName, F.Trigger->Points[1].PointName);
	struct FPointWidgetHelper : FLegacyEdModeWidgetHelper { using FLegacyEdModeWidgetHelper::GetPropertyWidgetInfos; };
	FPointWidgetHelper Helper;
	TArray<FLegacyEdModeWidgetHelper::FPropertyWidgetInfo> Widgets;
	Helper.GetPropertyWidgetInfos(ADialogueTrigger::StaticClass(), F.Trigger, Widgets);
	TestEqual(TEXT("Native viewport discovers one transform widget per array element"), Widgets.Num(), 2);
	for (const auto& Widget : Widgets)
	{
		TestTrue(TEXT("Point widget supports rotation and position"), Widget.bIsTransform);
		TestTrue(TEXT("Point widget is relative to its Trigger"), Widget.bLocalSpace);
	}
	TestTrue(TEXT("Point binding selector contains authored points"), F.Trigger->GetPointNames().Contains(F.Trigger->Points[0].PointName.ToString()));
	return true;
}

#endif
