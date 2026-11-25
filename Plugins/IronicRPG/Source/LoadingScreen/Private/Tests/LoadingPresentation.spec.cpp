// Copyright Ironic Studio. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "Tests/LoadingPresentationTestTypes.h"
#include "Components/UIControlComponent.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "TimerManager.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Misc/ScopedCVar.h"
#include "Settings/SaveSystemSettings.h"
#include "Slate/SceneViewport.h"
#include "Widgets/SOverlay.h"
#include "Widgets/SViewport.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLoadingPresentationHandoffTest, "IronicRPG.LoadingScreen.PresentationHandoff",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FLoadingPresentationHandoffTest::RunTest(const FString&)
{
	auto* Settings = GetMutableDefault<USaveSystemSettings>();
	TGuardValue<FString> Prefix(Settings->SaveSlotPrefix, TEXT("LoadingHandoff_") + FGuid::NewGuid().ToString() + TEXT("."));
	TUniquePtr<FScopedCVar<int32>> CommonUICheck;
	if (IConsoleManager::Get().FindConsoleVariable(TEXT("CommonUI.Debug.CheckGameViewportClientValid")))
	{
		CommonUICheck = MakeUnique<FScopedCVar<int32>>(TEXT("CommonUI.Debug.CheckGameViewportClientValid"), 0);
	}
	TStrongObjectPtr<UGameInstance> Game(NewObject<UGameInstance>(GEngine));
	Game->InitializeStandalone(FName(*FGuid::NewGuid().ToString()));
	UWorld* World = Game->GetWorld();
	TStrongObjectPtr<UGameViewportClient> Viewport(NewObject<UGameViewportClient>(GEngine));
	auto& Context = GEngine->GetWorldContextFromWorldChecked(World);
	Context.GameViewport = Viewport.Get();
	Viewport->Init(Context, Game.Get(), false);
	const auto ViewportWidget = SNew(SViewport);
	const auto Overlay = SNew(SOverlay);
	auto SceneViewport = FSceneViewport::Create(TStrongPtrVariant<FViewportClient>(Viewport.Get()), ViewportWidget);
	Viewport->SetViewportOverlayWidget(nullptr, Overlay);
	TStrongObjectPtr<ULocalPlayer> LocalPlayer(NewObject<ULocalPlayer>(GEngine));
	Game->AddLocalPlayer(LocalPlayer.Get(), FPlatformUserId::CreateFromInternalId(0));
	auto* Controller = World->SpawnActor<ARPGPlayerController>();
	Controller->Player = LocalPlayer.Get();
	LocalPlayer->PlayerController = Controller;
	Controller->SetControlMode(ERPGControlMode::Gameplay);
	auto* UI = NewObject<UUIControlComponent>(Controller);
	Controller->AddInstanceComponent(UI);
	UI->RegisterComponent();
	FindFProperty<FBoolProperty>(UI->GetClass(), TEXT("bAutoInitializeRootLayout"))->SetPropertyValue_InContainer(UI, false);
	World->InitializeActorsForPlay(FURL());
	ON_SCOPE_EXIT
	{
		Controller->Destroy();
		LocalPlayer->PlayerController = nullptr;
		Game->RemoveLocalPlayer(LocalPlayer.Get());
		Game->Shutdown();
		SceneViewport->SetViewportClient(nullptr);
		World->DestroyWorld(false);
		GEngine->DestroyWorldContext(World);
		UGameplayStatics::DeleteGameInSlot(Settings->SaveSlotPrefix + Settings->MetaDataSaveSlotName, 0);
	};
	auto* Loading = Game->GetSubsystem<ULoadingScreenSubsystem>();
	if (!TestNotNull(TEXT("LoadingScreen service"), Loading)) { return false; }
	Loading->LoadingScreenWidgetClass = ULoadingPresentationTestWidget::StaticClass();
	Loading->MinimumLoadingScreenDisplayTime = 0.0f;
	TStrongObjectPtr<ULoadingPresentationTestObserver> Observer(NewObject<ULoadingPresentationTestObserver>());
	Observer->Loading = Loading;
	Loading->OnLoadingScreenStop.AddDynamic(Observer.Get(), &ULoadingPresentationTestObserver::Stopped);
	Loading->StartLoadingScreen();
	TestTrue(TEXT("Loading cover is initially attached"), Loading->LoadingScreenWidget.IsValid());
	Loading->StopLoadingScreen();
	TestEqual(TEXT("The loading work completes once"), Observer->StoppedCount, 1);
	TestTrue(TEXT("The cover stays attached while completion callbacks prepare the next presentation"), Observer->bCoveredAtStop);
	TestFalse(TEXT("No retained request leaves an overlay after callbacks finish"), Loading->LoadingScreenWidget.IsValid());

	TStrongObjectPtr<AActor> Owner(World->SpawnActor<AActor>());
	FSimpleDelegate Prepared;
	bool bDialoguePrepared = false;
	Observer->OnStopped = [&]
	{
		Prepared = ILoadingPresentationProvider::RetainFor(Owner.Get());
		World->GetTimerManager().SetTimerForNextTick(FTimerDelegate::CreateLambda([&]
		{
			bDialoguePrepared = true;
			Prepared.ExecuteIfBound();
		}));
	};
	Loading->StartLoadingScreen();
	Loading->StopLoadingScreen();
	TestTrue(TEXT("Asynchronous dialogue preparation keeps the existing loading cover"), Loading->IsPresentationVisible());
	TestFalse(TEXT("World loading has finished while presentation preparation continues"), Loading->IsLoading());
	TestEqual(TEXT("The retained cover blocks gameplay input through UIControl"), Controller->GetControlMode(), ERPGControlMode::UI);
	TestFalse(TEXT("No uncovered frame is allowed before the dialogue is prepared"), bDialoguePrepared);
	{
		TGuardValue<uint64> Frame(GFrameCounter, GFrameCounter + 1);
		World->GetTimerManager().Tick(0.016f);
	}
	TestTrue(TEXT("Dialogue preparation completes on the next world tick"), bDialoguePrepared);
	TestFalse(TEXT("The same callback exposes the prepared dialogue"), Loading->IsPresentationVisible());
	TestEqual(TEXT("Releasing the last cover restores gameplay input"), Controller->GetControlMode(), ERPGControlMode::Gameplay);
	Observer->OnStopped = nullptr;

	Loading->StartLoadingScreen();
	FSimpleDelegate First = Loading->RetainLoadingPresentation(Owner.Get());
	FSimpleDelegate Second = Loading->RetainLoadingPresentation(Owner.Get());
	Loading->StopLoadingScreen();
	TestTrue(TEXT("Focused dialogue can share UI control with the loading cover"), UI->RequestUIControl(Owner.Get()));
	First.ExecuteIfBound();
	TestTrue(TEXT("Each outstanding preparation retains the cover independently"), Loading->IsPresentationVisible());
	Second.ExecuteIfBound();
	TestFalse(TEXT("The last preparation removes the cover"), Loading->IsPresentationVisible());
	TestEqual(TEXT("Removing the cover preserves the focused dialogue input mode"), Controller->GetControlMode(), ERPGControlMode::UI);
	UI->ReleaseUIControl(Owner.Get());
	TestEqual(TEXT("Closing focused dialogue restores the original gameplay mode"), Controller->GetControlMode(), ERPGControlMode::Gameplay);

	Loading->StartLoadingScreen();
	FSimpleDelegate Expired = Loading->RetainLoadingPresentation(Owner.Get());
	Loading->StopLoadingScreen();
	Loading->StartLoadingScreen();
	FSimpleDelegate Current = Loading->RetainLoadingPresentation(Owner.Get());
	Loading->StopLoadingScreen();
	Expired.ExecuteIfBound();
	TestTrue(TEXT("An old release cannot uncover a new loading operation"), Loading->IsPresentationVisible());
	Current.ExecuteIfBound();
	TestFalse(TEXT("The current operation releases its own cover"), Loading->IsPresentationVisible());

	Loading->StartLoadingScreen();
	FSimpleDelegate DestroyedOwner = Loading->RetainLoadingPresentation(Owner.Get());
	Loading->StopLoadingScreen();
	Owner->Destroy();
	FTSTicker::GetCoreTicker().Tick(0.016f);
	TestFalse(TEXT("Destroying the preparing actor releases the cover"), Loading->IsPresentationVisible());
	DestroyedOwner.ExecuteIfBound();

	Observer->OnStopped = [Loading] { Loading->StartLoadingScreen(); };
	Loading->StartLoadingScreen();
	Loading->StopLoadingScreen();
	TestTrue(TEXT("Reentrant loading keeps its own presentation"), Loading->IsLoading() && Loading->IsPresentationVisible());
	Observer->OnStopped = nullptr;
	Loading->StopLoadingScreen();
	TestFalse(TEXT("The replacement loading operation can finish normally"), Loading->IsPresentationVisible());
	return true;
}

#endif
