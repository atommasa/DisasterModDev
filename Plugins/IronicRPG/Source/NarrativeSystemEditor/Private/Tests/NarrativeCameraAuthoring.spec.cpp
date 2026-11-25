// Copyright Ironic Studio. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Nodes/NarrativeDialogueNodeInfo.h"
#include "Nodes/NarrativeSetCameraNodeInfo.h"
#include "NarrativeAsset.h"
#include "Blueprints/DialogueBlueprintGeneratedClass.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Widgets/Text/STextBlock.h"
#include "Framework/Application/SlateApplication.h"
#include "Widgets/SWindow.h"
#include "HAL/IConsoleManager.h"
#include "DetailLayoutBuilder.h"
#include "IDetailCustomization.h"
#include "IDetailsView.h"
#include "PropertyEditorModule.h"
#include "PropertyHandle.h"
#include "PropertyPath.h"
#include "Misc/AutomationTest.h"
#include "UObject/StrongObjectPtr.h"

namespace NarrativeCameraAuthoringTests
{
	class FCameraDetailsProbe : public IDetailCustomization
	{
	public:
		explicit FCameraDetailsProbe(TSharedPtr<IPropertyHandle>& InHandle) : Handle(InHandle) {}
		virtual void CustomizeDetails(IDetailLayoutBuilder& Builder) override
		{
			Handle = Builder.GetProperty(TEXT("CameraShot"));
		}
	private:
		TSharedPtr<IPropertyHandle>& Handle;
	};

	class FBlendVisibilityCommand : public IAutomationLatentCommand
	{
	public:
		explicit FBlendVisibilityCommand(FAutomationTestBase& InTest) : Test(InTest)
		{
			Info->CameraShot.Mode = EDialogueCameraMode::Actor;
			View = FModuleManager::LoadModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor")).CreateDetailView(FDetailsViewArgs());
			View->RegisterInstancedCustomPropertyLayout(UNarrativeDialogueNodeInfo::StaticClass(), FOnGetDetailCustomizationInstance::CreateLambda([this]()
			{
				return MakeShared<FCameraDetailsProbe>(CameraHandle);
			}));
			View->SetObject(Info.Get());
		}

		virtual bool Update() override
		{
			if (LastFrame == GFrameCounter) { return false; }
			LastFrame = GFrameCounter;
			View->SetRootExpansionStates(true, true);
			View->Tick(FGeometry(), FPlatformTime::Seconds(), 0.01f);
			if (WaitFrames-- > 0) { return false; }
			WaitFrames = 2;
			if (!Test.TestTrue(TEXT("Camera property handle is available"), CameraHandle.IsValid())) { return true; }
			if (Step == 0)
			{
				Test.TestFalse(TEXT("Use Blend defaults off"), Info->CameraShot.bUseBlend);
				Test.TestTrue(TEXT("Real Details exposes Use Blend"), Visible(TEXT("bUseBlend")));
				Test.TestFalse(TEXT("Disabled blend hides override row"), Visible(TEXT("bOverrideBlendTime")));
				Test.TestFalse(TEXT("Disabled blend hides duration row"), Visible(TEXT("BlendTime")));
				Set(TEXT("bUseBlend"), true);
			}
			else if (Step == 1)
			{
				Test.TestTrue(TEXT("Enabling blend reveals override row in the same view"), Visible(TEXT("bOverrideBlendTime")));
				Test.TestFalse(TEXT("Profile timing does not expose local duration"), Visible(TEXT("BlendTime")));
				Set(TEXT("bOverrideBlendTime"), true);
			}
			else if (Step == 2)
			{
				Test.TestTrue(TEXT("Enabling override reveals duration"), Visible(TEXT("BlendTime")));
				Set(TEXT("bUseBlend"), false);
			}
			else
			{
				Test.TestFalse(TEXT("Turning blend off hides override again"), Visible(TEXT("bOverrideBlendTime")));
				Test.TestFalse(TEXT("Turning blend off hides duration even with stored override"), Visible(TEXT("BlendTime")));
				Test.TestTrue(TEXT("Hiding settings preserves their stored value"), Info->CameraShot.bOverrideBlendTime);
				return true;
			}
			++Step;
			return false;
		}

	private:
		bool Visible(const TCHAR* Name) const
		{
			for (const auto& Row : View->GetPropertyRowNumbers())
			{
				if (Row.Value.IsValid() && Row.Value.GetLeafMostProperty().Property.IsValid() &&
					Row.Value.GetLeafMostProperty().Property->GetFName() == FName(Name) && Row.Value.ToString().Contains(TEXT("CameraShot")))
				{
					return true;
				}
			}
			return false;
		}
		void Set(const TCHAR* Name, bool Value)
		{
			TSharedPtr<IPropertyHandle> Child = CameraHandle->GetChildHandle(Name);
			Test.TestTrue(TEXT("Real property edit succeeds"), Child.IsValid() && Child->SetValue(Value) == FPropertyAccess::Success);
		}

	private:
		FAutomationTestBase& Test;
		TStrongObjectPtr<UNarrativeDialogueNodeInfo> Info{ NewObject<UNarrativeDialogueNodeInfo>() };
		TSharedPtr<IPropertyHandle> CameraHandle;
		TSharedPtr<IDetailsView> View;
		uint64 LastFrame = MAX_uint64;
		int32 WaitFrames = 2;
		int32 Step = 0;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeBlendAuthoringTest, "IronicRPG.Narrative.Editor.CameraBlendVisibility",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeBlendAuthoringTest::RunTest(const FString&)
{
	FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShared<NarrativeCameraAuthoringTests::FBlendVisibilityCommand>(*this));
	return true;
}

namespace NarrativeCameraAuthoringTests
{
	FString ReadText(const TSharedRef<SWidget>& Widget)
	{
		if (!Widget->GetVisibility().IsVisible()) { return FString(); }
		FString Text;
		if (Widget->GetType() == FName(TEXT("STextBlock"))) { Text = StaticCastSharedRef<STextBlock>(Widget)->GetText().ToString(); }
		FChildren* Children = Widget->GetChildren();
		for (int32 Index = 0; Index < Children->Num(); ++Index) { Text += ReadText(Children->GetChildAt(Index)); }
		return Text;
	}

	class FSetCameraDetailsCommand : public IAutomationLatentCommand
	{
	public:
		explicit FSetCameraDetailsCommand(FAutomationTestBase& InTest) : Test(InTest)
		{
			const FName Name = MakeUniqueObjectName(GetTransientPackage(), UDialogueBlueprint::StaticClass(), TEXT("SetCameraDetails"));
			Blueprint.Reset(CastChecked<UDialogueBlueprint>(FKismetEditorUtilities::CreateBlueprint(
				UDialogue::StaticClass(), GetTransientPackage(), Name, BPTYPE_Normal, UDialogueBlueprint::StaticClass(),
				UDialogueBlueprintGeneratedClass::StaticClass(), TEXT("SetCameraDetails"))));
			FSpeakerData Role;
			Role.SpeakerSource = ESpeakerSource::LiteralName;
			Role.SpeakerName = FText::FromString(TEXT("Stage Role"));
			Role.SpeakerGuid = FGuid::NewGuid();
			SpeakerId = Role.SpeakerGuid;
			Blueprint->GeneratedClass->GetDefaultObject<UDialogue>()->Speakers.Add(Role);
			Info.Reset(NewObject<UNarrativeSetCameraNodeInfo>(Blueprint.Get()));
			auto& Module = FModuleManager::LoadModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor"));
			View = Module.CreateDetailView(FDetailsViewArgs());
			OtherView = Module.CreateDetailView(FDetailsViewArgs());
			View->RegisterInstancedCustomPropertyLayout(UNarrativeSetCameraNodeInfo::StaticClass(),
				FOnGetDetailCustomizationInstance::CreateLambda([this]() { return MakeShared<FCameraDetailsProbe>(Handle); }));
			OtherView->RegisterInstancedCustomPropertyLayout(UNarrativeDialogueNodeInfo::StaticClass(),
				FOnGetDetailCustomizationInstance::CreateLambda([this]() { return MakeShared<FCameraDetailsProbe>(OtherHandle); }));
			View->SetObject(Info.Get());
			OtherView->SetObject(OtherInfo.Get());
			// Materialize the virtualized Details rows during NullRHI automation.
			SkipDrawing = IConsoleManager::Get().FindConsoleVariable(TEXT("Slate.SkipWidgetDrawingInHeadlessMode"));
			PreviousSkipDrawing = SkipDrawing->GetInt();
			SkipDrawing->SetWithCurrentPriority(0);
			Window = SNew(SWindow).Title(FText::FromString(TEXT("Set Camera Details Test"))).ClientSize(FVector2D(1000, 900))
			[
				View.ToSharedRef()
			];
			FSlateApplication::Get().AddWindow(Window.ToSharedRef());
		}

		~FSetCameraDetailsCommand()
		{
			View->UnregisterInstancedCustomPropertyLayout(UNarrativeSetCameraNodeInfo::StaticClass());
			OtherView->UnregisterInstancedCustomPropertyLayout(UNarrativeDialogueNodeInfo::StaticClass());
			View->SetObject(nullptr);
			OtherView->SetObject(nullptr);
			Window->RequestDestroyWindow();
			SkipDrawing->SetWithCurrentPriority(PreviousSkipDrawing);
		}

		virtual bool Update() override
		{
			if (Frame == GFrameCounter) { return false; }
			Frame = GFrameCounter;
			for (const auto& Details : { View, OtherView })
			{
				Details->SetRootExpansionStates(true, true);
				Details->Tick(FGeometry(), FPlatformTime::Seconds(), 0.01f);
			}
			if (Wait-- > 0) { return false; }
			Wait = 2;
			FSlateApplication::Get().Tick(ESlateTickType::Widgets);
			if (!Test.TestTrue(TEXT("Both camera Details layouts have handles"), Handle.IsValid() && OtherHandle.IsValid())) { return true; }
			auto Mode = Handle->GetChildHandle(TEXT("Mode"));
			auto Target = Handle->GetChildHandle(TEXT("Target"));
			if (Step == 0)
			{
				Test.TestTrue(TEXT("Standalone camera hides Default and KeepCurrent"), Mode->IsHidden(TEXT("Default")) && Mode->IsHidden(TEXT("KeepCurrent")));
				Test.TestTrue(TEXT("Standalone camera hides implicit CurrentSpeaker"), Target->IsHidden(TEXT("CurrentSpeaker")));
				Test.TestFalse(TEXT("Restrictions do not affect ordinary dialogue shots"),
					OtherHandle->GetChildHandle(TEXT("Mode"))->IsHidden(TEXT("Default")));
				Test.TestFalse(TEXT("Dialogue shots still support current speaker"),
					OtherHandle->GetChildHandle(TEXT("Target"))->IsHidden(TEXT("CurrentSpeaker")));
				Test.TestFalse(TEXT("Standalone camera defaults to cuts"), Info->CameraShot.bUseBlend);
				Test.TestTrue(TEXT("Edit camera mode in real Details"),
					Mode->SetValue(static_cast<uint8>(EDialogueCameraMode::Actor)) == FPropertyAccess::Success);
			}
			else if (Step == 1)
			{
				Test.TestTrue(TEXT("Edit explicit speaker target in real Details"),
					Target->SetValue(static_cast<uint8>(EDialogueCameraTarget::Speaker)) == FPropertyAccess::Success);
			}
			else if (Step == 2)
			{
				Test.TestTrue(TEXT("Choose an explicit speaker through the shared camera property"),
					Handle->GetChildHandle(TEXT("SpeakerGuid"))->SetValueFromFormattedString(SpeakerId.ToString()) == FPropertyAccess::Success);
			}
			else
			{
				Test.TestEqual(TEXT("Details stores the speaker identity"), Info->CameraShot.SpeakerGuid, SpeakerId);
				Test.TestTrue(TEXT("Shared speaker picker displays the selected dialogue role"), ReadText(View.ToSharedRef()).Contains(TEXT("Stage Role")));
				return true;
			}
			++Step;
			return false;
		}

	private:
		FAutomationTestBase& Test;
		TStrongObjectPtr<UDialogueBlueprint> Blueprint;
		TStrongObjectPtr<UNarrativeSetCameraNodeInfo> Info;
		TStrongObjectPtr<UNarrativeDialogueNodeInfo> OtherInfo{ NewObject<UNarrativeDialogueNodeInfo>() };
		TSharedPtr<IDetailsView> View;
		TSharedPtr<IDetailsView> OtherView;
		TSharedPtr<IPropertyHandle> Handle;
		TSharedPtr<IPropertyHandle> OtherHandle;
		TSharedPtr<SWindow> Window;
		IConsoleVariable* SkipDrawing = nullptr;
		int32 PreviousSkipDrawing = 1;
		FGuid SpeakerId;
		uint64 Frame = MAX_uint64;
		int32 Wait = 2;
		int32 Step = 0;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeSetCameraAuthoringTest, "IronicRPG.Narrative.Editor.SetCameraDetails",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeSetCameraAuthoringTest::RunTest(const FString&)
{
	FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShared<NarrativeCameraAuthoringTests::FSetCameraDetailsCommand>(*this));
	return true;
}

#endif
