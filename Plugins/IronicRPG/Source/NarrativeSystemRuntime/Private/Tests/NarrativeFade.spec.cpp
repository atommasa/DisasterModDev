// Copyright Ironic Studio. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "Tests/NarrativeRuntimeTestTypes.h"
#include "Nodes/NarrativeFadeNodeInfo.h"
#include "Nodes/NarrativeDialogueNodeInfo.h"
#include "Transitions/ScreenTransitionSubsystem.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopedCVar.h"
#include "Widgets/SOverlay.h"
#include "Widgets/SViewport.h"
#include "Slate/SceneViewport.h"
#include "UObject/StrongObjectPtr.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Materials/MaterialExpressionTextureSampleParameter2D.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/Texture2D.h"
#include "Engine/TextureCube.h"
#include "Serialization/ObjectAndNameAsStringProxyArchive.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "UObject/CoreRedirects.h"

namespace NarrativeFadeTests
{
	struct FFixture
	{
		TUniquePtr<FScopedCVar<int32>> CommonUICheck;
		TStrongObjectPtr<UGameInstance> Game{ NewObject<UGameInstance>(GEngine) };
		TStrongObjectPtr<UGameViewportClient> Viewport{ NewObject<UGameViewportClient>(GEngine) };
		TStrongObjectPtr<ULocalPlayer> Player{ NewObject<ULocalPlayer>(GEngine) };
		TStrongObjectPtr<UNarrativeRuntimeGraph> Graph{ NewObject<UNarrativeRuntimeGraph>() };
		TStrongObjectPtr<UNarrativeRuntimeGraph> Previous{ GetDefault<UNarrativeRuntimeTestDialogue>()->TestGraph };
		TStrongObjectPtr<UNarrativeRuntimeObserver> Observer{ NewObject<UNarrativeRuntimeObserver>() };
		TSharedPtr<SOverlay> Overlay;
		TSharedPtr<SViewport> ViewportWidget;
		TSharedPtr<FSceneViewport> SceneViewport;
		UWorld* World = nullptr;
		APlayerController* Controller = nullptr;
		UNarrativeSystemComponent* Component = nullptr;
		UScreenTransitionSubsystem* Manager = nullptr;

		FFixture()
		{
			if (IConsoleManager::Get().FindConsoleVariable(TEXT("CommonUI.Debug.CheckGameViewportClientValid")))
			{
				CommonUICheck = MakeUnique<FScopedCVar<int32>>(TEXT("CommonUI.Debug.CheckGameViewportClientValid"), 0);
			}
			Game->InitializeStandalone(FName(*FGuid::NewGuid().ToString()));
			World = Game->GetWorld();
			FWorldContext& Context = GEngine->GetWorldContextFromWorldChecked(World);
			Context.GameViewport = Viewport.Get();
			Viewport->Init(Context, Game.Get(), false);
			ViewportWidget = SNew(SViewport);
			Overlay = SNew(SOverlay);
			SceneViewport = FSceneViewport::Create(TStrongPtrVariant<FViewportClient>(Viewport.Get()), ViewportWidget);
			Viewport->SetViewportOverlayWidget(nullptr, Overlay.ToSharedRef());
			Game->AddLocalPlayer(Player.Get(), FPlatformUserId::CreateFromInternalId(0));
			Controller = World->SpawnActor<APlayerController>();
			Controller->Player = Player.Get();
			Player->PlayerController = Controller;
			Component = NewObject<UNarrativeSystemComponent>(Controller);
			Controller->AddInstanceComponent(Component);
			Component->RegisterComponent();
			Observer->Component = Component;
			Component->OnLinePresented.AddDynamic(Observer.Get(), &UNarrativeRuntimeObserver::Line);
			Component->OnDialogueEnded.AddDynamic(Observer.Get(), &UNarrativeRuntimeObserver::Ended);
			GetMutableDefault<UNarrativeRuntimeTestDialogue>()->TestGraph = Graph.Get();
			Graph->EntryNode = Node(nullptr);
			Manager = Game->GetSubsystem<UScreenTransitionSubsystem>();
			World->InitializeActorsForPlay(FURL());
			World->SetBegunPlay(true);
			Controller->DispatchBeginPlay();
		}

		~FFixture()
		{
			Component->StopDialogue();
			GetMutableDefault<UNarrativeRuntimeTestDialogue>()->TestGraph = Previous.Get();
			Controller->Destroy();
			World->SetBegunPlay(false);
			World->DestroyWorld(false);
			Player->PlayerController = nullptr;
			Game->RemoveLocalPlayer(Player.Get());
			SceneViewport->SetViewportClient(nullptr);
			SceneViewport.Reset();
			Game->Shutdown();
			GEngine->DestroyWorldContext(World);
		}

		UNarrativeRuntimeNode* Node(UNarrativeNodeInfo* Info)
		{
			auto* Result = NewObject<UNarrativeRuntimeNode>(Graph.Get());
			Result->NodeGuid = FGuid::NewGuid();
			Result->NodeInfo = Info;
			if (Info)
			{
				Info->Rename(nullptr, Result, REN_NonTransactional);
				Result->InputPin = NewObject<UNarrativeRuntimePin>(Result);
				Result->InputPin->Parent = Result;
			}
			auto* Output = NewObject<UNarrativeRuntimePin>(Result);
			Output->Parent = Result;
			Result->OutputPins.Add(Output);
			Graph->Nodes.Add(Result);
			return Result;
		}

		UNarrativeRuntimeNode* Fade(EScreenTransitionDirection Direction, float Duration, bool bWait = true)
		{
			auto* Info = NewObject<UNarrativeFadeNodeInfo>();
			Info->Direction = Direction;
			Info->Playback.Duration = Duration;
			Info->bWaitForCompletion = bWait;
			return Node(Info);
		}

		UNarrativeRuntimeNode* Line(const TCHAR* Text)
		{
			auto* Info = NewObject<UNarrativeDialogueNodeInfo>();
			Info->DialogueLine.DialogueText = FText::FromString(Text);
			return Node(Info);
		}

		void Link(UNarrativeRuntimeNode* From, UNarrativeRuntimeNode* To) { From->OutputPins[0]->Connection = To->InputPin; }
		bool Begin() { return Component->BeginDialogue(UNarrativeRuntimeTestDialogue::StaticClass()); }
		void Tick(float Delta) { FTSTicker::GetCoreTicker().Tick(Delta); }
	};
}

using namespace NarrativeFadeTests;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeFadeFlowTest, "IronicRPG.Narrative.Fade.WaitHoldReveal",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeFadeFlowTest::RunTest(const FString&)
{
	FFixture F;
	auto* Out = F.Fade(EScreenTransitionDirection::FadeOut, 0.2f);
	auto* Hold = F.Line(TEXT("covered"));
	auto* In = F.Fade(EScreenTransitionDirection::FadeIn, 0.3f);
	auto* Visible = F.Line(TEXT("revealed"));
	F.Link(F.Graph->EntryNode, Out);
	F.Link(Out, Hold);
	F.Link(Hold, In);
	F.Link(In, Visible);
	TestTrue(TEXT("Fade dialogue accepted"), F.Begin());
	TestEqual(TEXT("Waiting before any line is shown"), F.Component->GetPlaybackState(), ENarrativePlaybackState::PlayingTransition);
	TestEqual(TEXT("No early presentation"), F.Observer->LineCount, 0);
	F.Tick(0.1f);
	TestTrue(TEXT("Halfway cover is evaluated"), FMath::IsNearlyEqual(F.Manager->GetTransitionOpacity(), 0.5f));
	F.Tick(0.11f);
	TestTrue(TEXT("Out holds the overlay after completing"), F.Manager->IsCovered());
	TestEqual(TEXT("Continues exactly once"), F.Observer->LineCount, 1);
	TestEqual(TEXT("Overlay is really mounted in the viewport"), F.Overlay->GetChildren()->Num(), 1);
	FString Diagnostic;
	const FScreenTransitionHandle Lease = F.Manager->AcquireTransition(F.Component, F.Controller, Diagnostic);
	TestTrue(TEXT("Repeating Out on a covered overlay is accepted"), F.Manager->PlayTransition(Lease, FGuid::NewGuid(),
		EScreenTransitionDirection::FadeOut, nullptr, FScreenTransitionPlayback(), FMaterialParameterOverrides(), Diagnostic));
	TestTrue(TEXT("Repeating Out preserves full coverage without replaying from clear"), F.Manager->IsCovered() && !F.Manager->IsPlaying());
	TestTrue(TEXT("Advance reaches Fade In"), F.Component->AdvanceDialogue());
	F.Tick(0.31f);
	TestEqual(TEXT("In reveals the next line"), F.Component->GetCurrentLine().DialogueText.ToString(), FString(TEXT("revealed")));
	TestFalse(TEXT("In releases covered state"), F.Manager->IsCovered());
	TestEqual(TEXT("In removes the viewport overlay"), F.Overlay->GetChildren()->Num(), 0);
	F.Component->AdvanceDialogue();
	TestEqual(TEXT("Normal completion"), F.Observer->LastReason, ENarrativeEndReason::Completed);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeFadeImmediateTest, "IronicRPG.Narrative.Fade.ImmediateNonWaitingAndCancellation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeFadeImmediateTest::RunTest(const FString&)
{
	FFixture F;
	auto* Out = F.Fade(EScreenTransitionDirection::FadeOut, 1, false);
	auto* Line = F.Line(TEXT("during fade"));
	F.Link(F.Graph->EntryNode, Out);
	F.Link(Out, Line);
	TestTrue(TEXT("Non-waiting request accepted"), F.Begin());
	TestEqual(TEXT("Non-waiting node immediately reaches the line"), F.Observer->LineCount, 1);
	TestTrue(TEXT("Fade still runs"), F.Manager->IsPlaying());
	F.Tick(0.3f);
	F.Component->StopDialogue();
	TestEqual(TEXT("Cancellation removes only this overlay"), F.Overlay->GetChildren()->Num(), 0);
	F.Tick(2);
	TestEqual(TEXT("Late completion cannot end twice"), F.Observer->EndCount, 1);
	CastChecked<UNarrativeFadeNodeInfo>(Out->NodeInfo)->Playback.Duration = 0;
	CastChecked<UNarrativeFadeNodeInfo>(Out->NodeInfo)->bWaitForCompletion = true;
	auto* In = F.Fade(EScreenTransitionDirection::FadeIn, 0);
	F.Link(Out, In);
	F.Link(In, Line);
	TestTrue(TEXT("Synchronous cover/reveal request accepted"), F.Begin());
	TestEqual(TEXT("Zero-duration callbacks continue once through both nodes"), F.Observer->LineCount, 2);
	TestEqual(TEXT("No overlay after immediate reveal"), F.Overlay->GetChildren()->Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeFadeOwnershipTest, "IronicRPG.Narrative.Fade.OwnershipTransferAndFailures",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeFadeOwnershipTest::RunTest(const FString&)
{
	FFixture F;
	auto* Out = F.Fade(EScreenTransitionDirection::FadeOut, 0);
	F.Link(F.Graph->EntryNode, Out);
	F.Link(Out, F.Line(TEXT("held")));
	TestTrue(TEXT("Initial owner starts"), F.Begin());
	TStrongObjectPtr<UObject> TravelOwner(NewObject<UNarrativeRuntimeObserver>());
	FString Diagnostic;
	TestFalse(TEXT("Other sources cannot replace the held overlay"),
		F.Manager->AcquireTransition(TravelOwner.Get(), F.Controller, Diagnostic).IsValid());
	const FScreenTransitionHandle Handle = F.Component->TransferDialogueTransition(TravelOwner.Get());
	TestTrue(TEXT("Covered ownership can be transferred"), Handle.IsValid());
	F.Component->StopDialogue();
	TestTrue(TEXT("Old dialogue cleanup cannot clear a transferred overlay"), F.Manager->IsTransitionValid(Handle) && F.Manager->IsCovered());
	TestTrue(TEXT("Covered presentation can be rebuilt before revealing"), F.Manager->ReattachCoveredTransition(Handle, F.Controller, Diagnostic));
	TestEqual(TEXT("Reattachment keeps exactly one viewport layer"), F.Overlay->GetChildren()->Num(), 1);
	TestTrue(TEXT("Receiver can release its lease"), F.Manager->ReleaseTransition(Handle));
	TestFalse(TEXT("A stale lease is harmless"), F.Manager->ReleaseTransition(Handle));
	TStrongObjectPtr<UDialogueTransitionStyle> Invalid(NewObject<UDialogueTransitionStyle>());
	Invalid->Appearance.Mode = EScreenTransitionRenderMode::Widget;
	CastChecked<UNarrativeFadeNodeInfo>(Out->NodeInfo)->StyleOverride = Invalid.Get();
	TestTrue(TEXT("Invalid style is evaluated as an accepted dialogue"), F.Begin());
	TestEqual(TEXT("Invalid widget configuration fails explicitly"), F.Observer->LastReason, ENarrativeEndReason::Failed);
	TestEqual(TEXT("Failed initialization leaves no overlay"), F.Overlay->GetChildren()->Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeFadeWidgetTest, "IronicRPG.Narrative.Fade.WidgetAnimationsAndEndpoints",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeFadeWidgetTest::RunTest(const FString&)
{
	FFixture F;
	TStrongObjectPtr<UDialogueTransitionStyle> Style(NewObject<UDialogueTransitionStyle>());
	Style->Appearance.Mode = EScreenTransitionRenderMode::Widget;
	Style->Appearance.WidgetClass = UNarrativeFadeTestWidget::StaticClass();
	F.Component->DefaultTransitionStyle = Style.Get();
	auto* Out = F.Fade(EScreenTransitionDirection::FadeOut, 0);
	auto* Line = F.Line(TEXT("widget covered"));
	auto* In = F.Fade(EScreenTransitionDirection::FadeIn, 0);
	F.Link(F.Graph->EntryNode, Out);
	F.Link(Out, Line);
	F.Link(Line, In);
	F.Link(In, F.Line(TEXT("widget revealed")));
	TestTrue(TEXT("Widget mode accepted"), F.Begin());
	auto* Widget = Cast<UNarrativeFadeTestWidget>(F.Manager->GetTransitionWidget());
	if (!TestNotNull(TEXT("Creates the configured transition widget"), Widget)) { return false; }
	TStrongObjectPtr<UNarrativeFadeTestWidget> Held(Widget);
	TestTrue(TEXT("Widget starts in the evaluated revealed pose"), FMath::IsNearlyZero(Widget->GetRenderOpacity()));
	F.Tick(0.1f);
	TestEqual(TEXT("Material Duration=0 does not skip a widget animation"), F.Observer->LineCount, 0);
	Widget->TickTestAnimation(0.5f);
	TestTrue(TEXT("Actual UMG property track animates opacity"), Widget->GetRenderOpacity() > 0.1f && Widget->GetRenderOpacity() < 0.9f);
	Widget->TickTestAnimation(0.6f);
	F.Tick(0.01f);
	TestTrue(TEXT("Natural animation completion holds the cover"), F.Manager->IsCovered());
	TestTrue(TEXT("Out retains the animation's final state"), FMath::IsNearlyEqual(Widget->GetRenderOpacity(), 1.0f));
	TestEqual(TEXT("Actual completion advances into the covered line"), F.Observer->LineCount, 1);
	F.Component->AdvanceDialogue();
	TestTrue(TEXT("Fade In reuses the same widget"), F.Manager->GetTransitionWidget() == Widget);
	Widget->TickTestAnimation(1.1f);
	F.Tick(0.01f);
	TestEqual(TEXT("Reveal animation completes the flow"), F.Observer->LineCount, 2);
	TestTrue(TEXT("Reveal ends in the authored clear pose"), FMath::IsNearlyZero(Widget->GetRenderOpacity()));
	TestEqual(TEXT("Reveal removes its viewport content"), F.Overlay->GetChildren()->Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeFadeWidgetFailureTest, "IronicRPG.Narrative.Fade.WidgetStopAndMissingAnimations",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeFadeWidgetFailureTest::RunTest(const FString&)
{
	FFixture F;
	TStrongObjectPtr<UDialogueTransitionStyle> Style(NewObject<UDialogueTransitionStyle>());
	Style->Appearance.Mode = EScreenTransitionRenderMode::Widget;
	Style->Appearance.WidgetClass = UNarrativeFadeTestWidget::StaticClass();
	F.Component->DefaultTransitionStyle = Style.Get();
	auto* Out = F.Fade(EScreenTransitionDirection::FadeOut, 1);
	F.Link(F.Graph->EntryNode, Out);
	F.Link(Out, F.Line(TEXT("must not appear")));
	TestTrue(TEXT("Start widget stop scenario"), F.Begin());
	auto* Widget = CastChecked<UNarrativeFadeTestWidget>(F.Manager->GetTransitionWidget());
	Widget->TickTestAnimation(0.2f);
	Widget->StopTestAnimation();
	F.Tick(0.01f);
	TestEqual(TEXT("External stop is not a successful transition"), F.Observer->LastReason, ENarrativeEndReason::Failed);
	TestEqual(TEXT("No early continuation after a stopped animation"), F.Observer->LineCount, 0);
	Style->Appearance.WidgetClass = UNarrativeFadeMissingAnimationsWidget::StaticClass();
	TestTrue(TEXT("Missing animation configuration is evaluated"), F.Begin());
	TestEqual(TEXT("Missing required animations fail"), F.Observer->LastReason, ENarrativeEndReason::Failed);
	TestTrue(TEXT("Missing animation diagnostic is useful"), F.Component->LastDiagnostic.Contains(TEXT("TransitionInAnimation")));
	TestEqual(TEXT("Failure clears viewport presentation"), F.Overlay->GetChildren()->Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeFadeMaterialTest, "IronicRPG.Narrative.Fade.MaterialInstancesAndOverrides",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeFadeMaterialTest::RunTest(const FString&)
{
	FFixture F;
	TStrongObjectPtr<UMaterial> Material(NewObject<UMaterial>());
	Material->MaterialDomain = MD_UI;
	auto* Coverage = NewObject<UMaterialExpressionScalarParameter>(Material.Get());
	Coverage->ParameterName = TEXT("Coverage");
	auto* Edge = NewObject<UMaterialExpressionScalarParameter>(Material.Get());
	Edge->ParameterName = TEXT("Edge");
	Edge->DefaultValue = 0.1f;
	auto* Tint = NewObject<UMaterialExpressionVectorParameter>(Material.Get());
	Tint->ParameterName = TEXT("Tint");
	Tint->DefaultValue = FLinearColor::White;
	auto* Mask = NewObject<UMaterialExpressionTextureSampleParameter2D>(Material.Get());
	Mask->ParameterName = TEXT("Mask");
	TStrongObjectPtr<UTexture2D> OriginalTexture(UTexture2D::CreateTransient(1, 1));
	TStrongObjectPtr<UTexture2D> OverrideTexture(UTexture2D::CreateTransient(1, 1));
	Mask->Texture = OriginalTexture.Get();
	Material->GetExpressionCollection().Expressions = { Coverage, Edge, Tint, Mask };
	Material->UpdateCachedExpressionData();
	TStrongObjectPtr<UMaterialInstanceConstant> Source(NewObject<UMaterialInstanceConstant>());
	Source->SetParentEditorOnly(Material.Get());
	Source->SetScalarParameterValueEditorOnly(FMaterialParameterInfo(TEXT("Edge")), 0.3f);
	TStrongObjectPtr<UDialogueTransitionStyle> Style(NewObject<UDialogueTransitionStyle>());
	Style->Appearance.Material = Source.Get();
	Style->Appearance.Parameters.ScalarParameters.Add({ FMaterialParameterInfo(TEXT("Edge")), 0.4f });
	F.Component->DefaultTransitionStyle = Style.Get();
	auto* Out = F.Fade(EScreenTransitionDirection::FadeOut, 1);
	auto* Info = CastChecked<UNarrativeFadeNodeInfo>(Out->NodeInfo);
	Info->ParameterOverrides.ScalarParameters.Add({ FMaterialParameterInfo(TEXT("Edge")), 0.9f });
	Info->ParameterOverrides.VectorParameters.Add({ FMaterialParameterInfo(TEXT("Tint")), FLinearColor::Red });
	Info->ParameterOverrides.TextureParameters.Add({ FMaterialParameterInfo(TEXT("Mask")), OverrideTexture.Get() });
	F.Link(F.Graph->EntryNode, Out);
	F.Link(Out, F.Line(TEXT("material")));
	TestTrue(TEXT("Material instance source is accepted"), F.Begin());
	UMaterialInstanceDynamic* Dynamic = F.Manager->GetTransitionMaterial();
	if (!TestNotNull(TEXT("Each request creates its own MID"), Dynamic)) { return false; }
	float Scalar = 0;
	Dynamic->GetScalarParameterValue(FMaterialParameterInfo(TEXT("Edge")), Scalar);
	TestEqual(TEXT("Node parameters override style and source parameters"), Scalar, 0.9f);
	Source->GetScalarParameterValue(FMaterialParameterInfo(TEXT("Edge")), Scalar);
	TestEqual(TEXT("Shared source MI remains unchanged"), Scalar, 0.3f);
	FLinearColor Color;
	Dynamic->GetVectorParameterValue(FMaterialParameterInfo(TEXT("Tint")), Color);
	TestEqual(TEXT("Vector override reaches the MID"), Color, FLinearColor::Red);
	UTexture* Texture = nullptr;
	Dynamic->GetTextureParameterValue(FMaterialParameterInfo(TEXT("Mask")), Texture);
	TestTrue(TEXT("Texture override reaches the MID"), Texture == OverrideTexture.Get());
	F.Tick(0.5f);
	TestTrue(TEXT("Fade animates the presentation opacity"), FMath::IsNearlyEqual(F.Manager->GetPresentationTint().A, 0.5f));
	Dynamic->GetScalarParameterValue(FMaterialParameterInfo(TEXT("Coverage")), Scalar);
	TestEqual(TEXT("Runtime no longer drives a material parameter named Coverage"), Scalar, 0.0f);
	F.Component->StopDialogue();
	Info->ParameterOverrides.ScalarParameters.Add({ FMaterialParameterInfo(TEXT("Coverage")), 0.2f });
	TestTrue(TEXT("An ordinary parameter named Coverage is accepted"), F.Begin());
	if (!TestNotNull(TEXT("Coverage does not have reserved-parameter semantics"), F.Manager->GetTransitionMaterial())) { return false; }
	F.Manager->GetTransitionMaterial()->GetScalarParameterValue(FMaterialParameterInfo(TEXT("Coverage")), Scalar);
	TestEqual(TEXT("Authored Coverage value reaches the MID"), Scalar, 0.2f);
	F.Tick(0.25f);
	F.Manager->GetTransitionMaterial()->GetScalarParameterValue(FMaterialParameterInfo(TEXT("Coverage")), Scalar);
	TestEqual(TEXT("Fade never overwrites the authored Coverage value"), Scalar, 0.2f);
	F.Component->StopDialogue();
	Info->ParameterOverrides.ScalarParameters.Pop();
	Info->ParameterOverrides.ScalarParameters.Add({ FMaterialParameterInfo(TEXT("MisspelledParameter")), 1 });
	TestTrue(TEXT("Unknown override is evaluated"), F.Begin());
	TestEqual(TEXT("Unknown parameters fail clearly"), F.Observer->LastReason, ENarrativeEndReason::Failed);
	Info->ParameterOverrides.ScalarParameters.Pop();
	Info->ParameterOverrides.ScalarParameters.Add({ FMaterialParameterInfo(TEXT("Edge")), 0.8f });
	TestTrue(TEXT("Duplicate override is evaluated"), F.Begin());
	TestEqual(TEXT("Duplicate parameter identities fail before merging"), F.Observer->LastReason, ENarrativeEndReason::Failed);
	Info->ParameterOverrides.ScalarParameters.Pop();
	TStrongObjectPtr<UTextureCube> WrongTexture(NewObject<UTextureCube>());
	Info->ParameterOverrides.TextureParameters[0].Value = WrongTexture.Get();
	TestTrue(TEXT("Mistyped texture is evaluated"), F.Begin());
	TestEqual(TEXT("Texture dimensionality is validated"), F.Observer->LastReason, ENarrativeEndReason::Failed);
	Info->ParameterOverrides.TextureParameters[0].Value = OverrideTexture.Get();
	Info->ParameterOverrides.ScalarParameters.Reset();
	TestTrue(TEXT("Missing node override inherits the style"), F.Begin());
	F.Manager->GetTransitionMaterial()->GetScalarParameterValue(FMaterialParameterInfo(TEXT("Edge")), Scalar);
	TestEqual(TEXT("Style value takes precedence over the source MI"), Scalar, 0.4f);
	F.Component->StopDialogue();
	Style->Appearance.Parameters.ScalarParameters.Reset();
	TestTrue(TEXT("Missing style override inherits the source MI"), F.Begin());
	F.Manager->GetTransitionMaterial()->GetScalarParameterValue(FMaterialParameterInfo(TEXT("Edge")), Scalar);
	TestEqual(TEXT("Source MI value remains live when no explicit value is saved"), Scalar, 0.3f);
	F.Component->StopDialogue();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeFadeFreeTest, "IronicRPG.Narrative.Fade.FreeMovementAndDisabledPreview",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeFadeFreeTest::RunTest(const FString&)
{
	FFixture F;
	TGuardValue<EDialogueInteractionMode> Mode(GetMutableDefault<UNarrativeRuntimeTestDialogue>()->DefaultInteractionMode,
		EDialogueInteractionMode::FreeMovement);
	auto* Out = F.Fade(EScreenTransitionDirection::FadeOut, 0.1f);
	F.Link(F.Graph->EntryNode, Out);
	F.Link(Out, F.Line(TEXT("free movement")));
	const bool bCursor = F.Controller->ShouldShowMouseCursor();
	TestTrue(TEXT("FreeMovement accepts a fade without focusing"), F.Begin());
	TestEqual(TEXT("Fade preserves FreeMovement"), F.Component->GetInteractionMode(), EDialogueInteractionMode::FreeMovement);
	TestEqual(TEXT("Passive overlay does not change the cursor"), F.Controller->ShouldShowMouseCursor(), bCursor);
	F.Tick(0.2f);
	TestEqual(TEXT("FreeMovement continues after its fade"), F.Observer->LineCount, 1);
	F.Component->StopDialogue();
	auto* Info = CastChecked<UNarrativeFadeNodeInfo>(Out->NodeInfo);
	Info->bEnabledInEditor = false;
	TStrongObjectPtr<UDialogueTransitionStyle> Invalid(NewObject<UDialogueTransitionStyle>());
	Invalid->Appearance.Mode = EScreenTransitionRenderMode::Widget;
	Info->StyleOverride = Invalid.Get();
	TestTrue(TEXT("Disabled fade skips even invalid transition configuration"), F.Begin());
	TestEqual(TEXT("Disabled preview immediately presents the next line"), F.Observer->LineCount, 2);
	TestEqual(TEXT("Disabled preview creates no overlay"), F.Overlay->GetChildren()->Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeFadeReentrancyTest, "IronicRPG.Narrative.Fade.SynchronousWidgetCancellation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeFadeReentrancyTest::RunTest(const FString&)
{
	FFixture F;
	TStrongObjectPtr<UDialogueTransitionStyle> Style(NewObject<UDialogueTransitionStyle>());
	Style->Appearance.Mode = EScreenTransitionRenderMode::Widget;
	Style->Appearance.WidgetClass = UNarrativeFadeCancellingWidget::StaticClass();
	F.Component->DefaultTransitionStyle = Style.Get();
	auto* Out = F.Fade(EScreenTransitionDirection::FadeOut, 1);
	F.Link(F.Graph->EntryNode, Out);
	F.Link(Out, F.Line(TEXT("must not appear")));
	TestTrue(TEXT("Original dialogue request remains accepted"), F.Begin());
	TestEqual(TEXT("Widget initialization can cancel the dialogue"), F.Observer->LastReason, ENarrativeEndReason::Cancelled);
	TestEqual(TEXT("Cancellation is reported exactly once"), F.Observer->EndCount, 1);
	TestEqual(TEXT("Cancelled creation cannot present the next line"), F.Observer->LineCount, 0);
	TestEqual(TEXT("Cancelled creation cannot mount a ghost overlay"), F.Overlay->GetChildren()->Num(), 0);
	F.Tick(2);
	TestEqual(TEXT("No late terminal callback"), F.Observer->EndCount, 1);
	F.Component->DefaultTransitionStyle = nullptr;
	CastChecked<UNarrativeFadeNodeInfo>(Out->NodeInfo)->Playback.Duration = 0.1f;
	bool bRestartAccepted = true;
	F.Observer->OnNodeEvent = [&F, &bRestartAccepted]()
	{
		F.Component->StopDialogue();
		bRestartAccepted = F.Begin();
	};
	Out->OnNodeFinished.AddDynamic(F.Observer.Get(), &UNarrativeRuntimeObserver::NodeEvent);
	TestTrue(TEXT("Start asynchronous callback guard scenario"), F.Begin());
	F.Tick(0.2f);
	TestFalse(TEXT("Node completion cannot synchronously restart a stopped dialogue"), bRestartAccepted);
	TestFalse(TEXT("Callback cancellation leaves no new request running"), F.Component->IsDialogueActive());
	TestEqual(TEXT("Callback cancellation cannot reach the next line"), F.Observer->LineCount, 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeFadeParameterMigrationTest, "IronicRPG.Narrative.Fade.ParameterIdentityAndLegacyMigration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeFadeParameterMigrationTest::RunTest(const FString&)
{
	FMaterialParameterOverrides Legacy;
	Legacy.Scalars.Add(TEXT("Edge"), 0.35f);
	Legacy.Vectors.Add(TEXT("Tint"), FLinearColor::Blue);
	TStrongObjectPtr<UTexture2D> Texture(UTexture2D::CreateTransient(1, 1));
	Legacy.Textures.Add(TEXT("Mask"), Texture.Get());
	TArray<uint8> Bytes;
	FMemoryWriter Writer(Bytes);
	FObjectAndNameAsStringProxyArchive Save(Writer, false);
	FMaterialParameterOverrides::StaticStruct()->SerializeItem(Save, &Legacy, nullptr);
	FMaterialParameterOverrides Loaded;
	FMemoryReader Reader(Bytes);
	FObjectAndNameAsStringProxyArchive Load(Reader, false);
	FMaterialParameterOverrides::StaticStruct()->SerializeItem(Load, &Loaded, nullptr);
	if (!TestEqual(TEXT("Serialized legacy scalar migrates on load"), Loaded.ScalarParameters.Num(), 1) ||
		!TestEqual(TEXT("Serialized legacy vector migrates on load"), Loaded.VectorParameters.Num(), 1) ||
		!TestEqual(TEXT("Serialized legacy texture migrates on load"), Loaded.TextureParameters.Num(), 1)) { return false; }
	TestEqual(TEXT("Legacy scalar value survives"), Loaded.ScalarParameters[0].Value, 0.35f);
	TestEqual(TEXT("Legacy vector value survives"), Loaded.VectorParameters[0].Value, FLinearColor::Blue);
	TestTrue(TEXT("Legacy texture reference survives"), Loaded.TextureParameters[0].Value.Get() == Texture.Get());
	TestTrue(TEXT("Migrated maps are cleared"), Loaded.Scalars.IsEmpty() && Loaded.Vectors.IsEmpty() && Loaded.Textures.IsEmpty());
	Loaded.Scalars.Add(TEXT("Edge"), 0.1f);
	Loaded.MergeOverrides(FMaterialParameterOverrides());
	TestEqual(TEXT("Explicit modern value wins over legacy data"), Loaded.ScalarParameters[0].Value, 0.35f);
	const FMaterialParameterInfo Layer(TEXT("Edge"), EMaterialParameterAssociation::LayerParameter, 0);
	const FMaterialParameterInfo Blend(TEXT("Edge"), EMaterialParameterAssociation::BlendParameter, 0);
	Loaded.ScalarParameters.Add({ Layer, 0.5f });
	Loaded.ScalarParameters.Add({ Blend, 0.6f });
	FMaterialParameterOverrides Node;
	Node.ScalarParameters.Add({ Layer, 0.9f });
	Loaded.MergeOverrides(Node);
	TestEqual(TEXT("Same-named global, layer and blend values remain distinct"), Loaded.ScalarParameters.Num(), 3);
	TestEqual(TEXT("Global override remains unchanged"), Loaded.ScalarParameters[0].Value, 0.35f);
	TestEqual(TEXT("Only the matching layer identity is replaced"), Loaded.ScalarParameters[1].Value, 0.9f);
	TestEqual(TEXT("Blend identity remains unchanged"), Loaded.ScalarParameters[2].Value, 0.6f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeTransitionStyleRenameTest, "IronicRPG.Narrative.Fade.StyleClassRedirect",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeTransitionStyleRenameTest::RunTest(const FString&)
{
	const FCoreRedirectObjectName OldName(TEXT("/Script/UIFramework.ScreenTransitionStyle"));
	TestEqual(TEXT("Old transition style name resolves to the dialogue style"),
		FCoreRedirects::GetRedirectedName(ECoreRedirectFlags::Type_Class, OldName).ToString(),
		FString(TEXT("/Script/UIFramework.DialogueTransitionStyle")));
	FSoftClassPath LegacyClass(TEXT("/Script/UIFramework.ScreenTransitionStyle"));
	LegacyClass.FixupCoreRedirects();
	TestEqual(TEXT("Old style references load the renamed native class"), LegacyClass.TryLoadClass<UObject>(), UDialogueTransitionStyle::StaticClass());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeFadeOpacityTest, "IronicRPG.Narrative.Fade.MaterialWithoutCoverageUsesOpacity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeFadeOpacityTest::RunTest(const FString&)
{
	FFixture F;
	TStrongObjectPtr<UMaterial> Material(NewObject<UMaterial>());
	Material->MaterialDomain = MD_UI;
	Material->BlendMode = BLEND_Translucent;
	TStrongObjectPtr<UDialogueTransitionStyle> Style(NewObject<UDialogueTransitionStyle>());
	Style->Appearance.Material = Material.Get();
	F.Component->DefaultTransitionStyle = Style.Get();
	auto* Out = F.Fade(EScreenTransitionDirection::FadeOut, 1);
	auto* In = F.Fade(EScreenTransitionDirection::FadeIn, 1);
	F.Link(F.Graph->EntryNode, Out);
	F.Link(Out, F.Line(TEXT("covered")));
	F.Link(F.Graph->Nodes.Last(), In);
	F.Link(In, F.Line(TEXT("revealed")));
	TestTrue(TEXT("A UI material with no parameters is accepted"), F.Begin());
	if (!TestNotNull(TEXT("No Coverage parameter is needed to create the MID"), F.Manager->GetTransitionMaterial())) { return false; }
	TestEqual(TEXT("Material presentation starts transparent"), F.Manager->GetPresentationTint().A, 0.0f);
	F.Tick(0.5f);
	TestTrue(TEXT("Fade Out raises the rendered alpha"), FMath::IsNearlyEqual(F.Manager->GetPresentationTint().A, 0.5f));
	F.Tick(0.6f);
	TestEqual(TEXT("Completed Fade Out holds full opacity"), F.Manager->GetPresentationTint().A, 1.0f);
	TestTrue(TEXT("Held line advances into Fade In"), F.Component->AdvanceDialogue());
	F.Tick(0.5f);
	TestTrue(TEXT("Fade In reduces the rendered alpha"), FMath::IsNearlyEqual(F.Manager->GetPresentationTint().A, 0.5f));
	F.Tick(0.6f);
	TestEqual(TEXT("Reveal removes the presentation"), F.Overlay->GetChildren()->Num(), 0);
	return true;
}

#endif
