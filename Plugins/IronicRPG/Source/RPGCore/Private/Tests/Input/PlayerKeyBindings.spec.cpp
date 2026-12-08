// Copyright Ironic Studio. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "Characters/CharacterControlComponent.h"
#include "Components/GlobalControlComponent.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputDeveloperSettings.h"
#include "EnhancedInputSubsystems.h"
#include "EnhancedPlayerInput.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "Input/PlayerKeyBindingSubsystem.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "InputModifiers.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopedCVar.h"
#include "PlayerMappableKeySettings.h"
#include "Settings/PlayerKeyBindingSettings.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"
#include "UserSettings/EnhancedInputUserSettings.h"

namespace PlayerKeyBindingTests
{
	const FName InteractName(TEXT("Test.Interact"));
	const FName JumpName(TEXT("Test.Jump"));
	const FName ForwardName(TEXT("Test.Move.Forward"));
	const FName BackName(TEXT("Test.Move.Back"));

	struct FSaveSlot
	{
		FString Name = TEXT("PlayerKeyBindingTest_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
		TGuardValue<FString> ScopedSlot{ GetMutableDefault<UEnhancedInputDeveloperSettings>()->InputSettingsSaveSlotName, Name };

		~FSaveSlot() { UGameplayStatics::DeleteGameInSlot(Name, 0); }
	};

	FEnhancedActionKeyMapping& Map(UInputMappingContext& Context, UInputAction& Action, FKey Key, FName Name = NAME_None)
	{
		FEnhancedActionKeyMapping& Mapping = Context.MapKey(&Action, Key);
		UScriptStruct* MappingType = FEnhancedActionKeyMapping::StaticStruct();
		FEnumProperty* Behavior = FindFProperty<FEnumProperty>(MappingType, TEXT("SettingBehavior"));
		const auto Setting = Name.IsNone() ? EPlayerMappableKeySettingBehaviors::IgnoreSettings : EPlayerMappableKeySettingBehaviors::OverrideSettings;
		Behavior->GetUnderlyingProperty()->SetIntPropertyValue(Behavior->ContainerPtrToValuePtr<void>(&Mapping), static_cast<uint64>(Setting));
		if (!Name.IsNone())
		{
			auto* Settings = NewObject<UPlayerMappableKeySettings>(&Context);
			Settings->Name = Name;
			Settings->DisplayName = FText::FromName(Name);
			FindFProperty<FObjectProperty>(MappingType, TEXT("PlayerMappableKeySettings"))->SetObjectPropertyValue_InContainer(&Mapping, Settings);
		}
		return Mapping;
	}

	struct FFixture
	{
		TUniquePtr<FScopedCVar<int32>> CommonUICheck;
		TStrongObjectPtr<UGameInstance> Game{ NewObject<UGameInstance>(GEngine) };
		TStrongObjectPtr<UGameViewportClient> Viewport{ NewObject<UGameViewportClient>(GEngine) };
		TStrongObjectPtr<ULocalPlayer> Player{ NewObject<ULocalPlayer>(GEngine) };
		UWorld* World = nullptr;
		ARPGPlayerController* Controller = nullptr;
		UEnhancedInputLocalPlayerSubsystem* Input = nullptr;
		UPlayerKeyBindingSubsystem* Bindings = nullptr;
		UInputMappingContext* Gameplay = nullptr;
		UInputMappingContext* UI = nullptr;
		UInputMappingContext* Global = nullptr;
		UInputAction* Interact = nullptr;
		UInputAction* Move = nullptr;

		explicit FFixture(FKey InteractDefault = EKeys::F, bool bSharedMoveName = false)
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
			Game->AddLocalPlayer(Player.Get(), FPlatformUserId::CreateFromInternalId(0));

			Controller = World->SpawnActor<ARPGPlayerController>();
			Controller->Player = Player.Get();
			Controller->PlayerInput = NewObject<UEnhancedPlayerInput>(Controller);
			Controller->InputComponent = NewObject<UEnhancedInputComponent>(Controller);
			Controller->InputComponent->RegisterComponent();
			Input = Player->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>();
			Bindings = Player->GetSubsystem<UPlayerKeyBindingSubsystem>();

			Gameplay = NewObject<UInputMappingContext>(Controller, TEXT("TestGameplay"));
			UI = NewObject<UInputMappingContext>(Controller, TEXT("TestUI"));
			Global = NewObject<UInputMappingContext>(Controller, TEXT("TestGlobal"));
			Interact = NewObject<UInputAction>(Gameplay, TEXT("Interact"));
			Move = NewObject<UInputAction>(Gameplay, TEXT("Move"));
			Move->ValueType = EInputActionValueType::Axis2D;

			Map(*Gameplay, *Interact, InteractDefault, InteractName);
			Map(*Gameplay, *NewObject<UInputAction>(Gameplay, TEXT("Jump")), EKeys::SpaceBar, JumpName);
			Map(*Gameplay, *Move, EKeys::W, ForwardName).Modifiers.Add(NewObject<UInputModifierSwizzleAxis>(Gameplay));
			Map(*Gameplay, *Move, EKeys::S, bSharedMoveName ? ForwardName : BackName).Modifiers.Add(NewObject<UInputModifierNegate>(Gameplay));
			Map(*UI, *NewObject<UInputAction>(UI, TEXT("Confirm")), EKeys::F);
			Map(*UI, *NewObject<UInputAction>(UI, TEXT("Page")), EKeys::E);
			Map(*Global, *NewObject<UInputAction>(Global, TEXT("Pause")), EKeys::Tab);

			AddControl<UCharacterControlComponent>(Gameplay, ERPGControlMode::Gameplay);
			AddControl<UCharacterControlComponent>(UI, ERPGControlMode::UI);
			AddControl<UGlobalControlComponent>(Global, ERPGControlMode::None);

			Controller->SetControlMode(ERPGControlMode::UI);
			World->InitializeActorsForPlay(FURL());
			// Enhanced Input looks up the controller in the world's initialized controller list.
			Player->SwitchController(Controller);
			World->SetBegunPlay(true);
			Controller->DispatchBeginPlay();
			Rebuild();
		}

		template<typename T>
		void AddControl(UInputMappingContext* MappingContext, ERPGControlMode Mode)
		{
			T* Control = NewObject<T>(Controller);
			FindFProperty<FObjectProperty>(T::StaticClass(), TEXT("InputMappingContext"))->SetObjectPropertyValue_InContainer(Control, MappingContext);
			FEnumProperty* ModeProperty = FindFProperty<FEnumProperty>(T::StaticClass(), TEXT("AllowedControlMode"));
			ModeProperty->GetUnderlyingProperty()->SetIntPropertyValue(ModeProperty->ContainerPtrToValuePtr<void>(Control), static_cast<uint64>(Mode));
			Controller->AddInstanceComponent(Control);
			Control->RegisterComponent();
		}

		void Rebuild() const
		{
			FModifyContextOptions Options;
			Options.bForceImmediately = true;
			Input->RequestRebuildControlMappings(Options);
		}

		FPlayerKeyBinding GetBinding(FName Name) const
		{
			const TArray<FPlayerKeyBinding> Rows = Bindings->GetKeyBindings();
			const FPlayerKeyBinding* Row = Rows.FindByPredicate([Name](const FPlayerKeyBinding& Item) { return Item.MappingName == Name; });
			return Row ? *Row : FPlayerKeyBinding{};
		}

		~FFixture()
		{
			Controller->Destroy();
			World->SetBegunPlay(false);
			World->DestroyWorld(false);
			Player->PlayerController = nullptr;
			Game->RemoveLocalPlayer(Player.Get());
			Game->Shutdown();
			GEngine->DestroyWorldContext(World);
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlayerKeyBindingRoundTrip, "IronicRPG.RPGCore.KeyBindings.InactiveContextAndRoundTrip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPlayerKeyBindingRoundTrip::RunTest(const FString&)
{
	using namespace PlayerKeyBindingTests;
	const FSaveSlot Slot;
	{
		FFixture Fixture;
		if (!TestTrue(TEXT("The normal Controller startup prepares key bindings"), Fixture.Bindings->AreKeyBindingsReady())) { return false; }
		TestTrue(TEXT("Inactive gameplay context is registered with the profile"),
			Fixture.Input->GetUserSettings()->IsMappingContextRegistered(Fixture.Gameplay));
		TestFalse(TEXT("Preparing bindings does not activate the gameplay context"), Fixture.Input->HasMappingContext(Fixture.Gameplay));
		TestEqual(TEXT("Inactive context exposes its default key"), Fixture.GetBinding(InteractName).CurrentKey, EKeys::F);
		TestEqual(TEXT("Commit while gameplay context is inactive"),
			Fixture.Bindings->TryRebindKey(InteractName, EKeys::G).Status, EPlayerKeyBindingStatus::Success);
		TestEqual(TEXT("Change one direction of a shared Input Action"),
			Fixture.Bindings->TryRebindKey(ForwardName, EKeys::I).Status, EPlayerKeyBindingStatus::Success);
		TestEqual(TEXT("Other direction retains its key"), Fixture.GetBinding(BackName).CurrentKey, EKeys::S);
		TestTrue(TEXT("The local player's native settings slot was saved"), UGameplayStatics::DoesSaveGameExist(Slot.Name, 0));
	}
	{
		FFixture Fixture;
		TestEqual(TEXT("Fresh local player loads the saved key"), Fixture.GetBinding(InteractName).CurrentKey, EKeys::G);
		Fixture.Controller->SetControlMode(ERPGControlMode::Gameplay);
		Fixture.Rebuild();
		TestTrue(TEXT("Enhanced Input uses the replacement"), Fixture.Input->QueryKeysMappedToAction(Fixture.Interact).Contains(EKeys::G));
		TestFalse(TEXT("Enhanced Input has removed the original key"), Fixture.Input->QueryKeysMappedToAction(Fixture.Interact).Contains(EKeys::F));
		const auto EffectiveMappings = Fixture.Input->GetPlayerInput()->GetEnhancedActionMappingsView();
		const FEnhancedActionKeyMapping* Forward = EffectiveMappings.FindByPredicate([&Fixture](const FEnhancedActionKeyMapping& Mapping)
		{
			return Mapping.Action == Fixture.Move && Mapping.Key == EKeys::I;
		});
		if (TestNotNull(TEXT("The moved direction resolves on the original action"), Forward))
		{
			TestTrue(TEXT("The direction retains its authored modifier"),
				Forward->Modifiers.Num() == 1 && Forward->Modifiers[0]->IsA<UInputModifierSwizzleAxis>());
		}
		TestEqual(TEXT("Reset restores the authored interaction key"),
			Fixture.Bindings->ResetKeyBinding(InteractName).Status, EPlayerKeyBindingStatus::Success);
	}
	{
		FFixture Fixture(EKeys::H);
		TestEqual(TEXT("A reset can follow a later authored default"), Fixture.GetBinding(InteractName).CurrentKey, EKeys::H);
		TestEqual(TEXT("Other overrides survived the single reset"), Fixture.GetBinding(ForwardName).CurrentKey, EKeys::I);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlayerKeyBindingRules, "IronicRPG.RPGCore.KeyBindings.LocksConflictsAndBatchReset",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPlayerKeyBindingRules::RunTest(const FString&)
{
	using namespace PlayerKeyBindingTests;
	const FSaveSlot Slot;
	FFixture Fixture;
	auto* Rules = GetMutableDefault<UPlayerKeyBindingSettings>();
	TGuardValue<TArray<FKey>> ReservedKeys(Rules->AdditionalReservedKeys, { EKeys::K });
	TGuardValue<bool> MixedMode(Rules->bCheckMixedControlMode, false);

	TestEqual(TEXT("A fixed row rejects editing"), Fixture.Bindings->TryRebindKey(NAME_None, EKeys::G).Status, EPlayerKeyBindingStatus::Locked);
	TestEqual(TEXT("Unknown name rejects editing"),
		Fixture.Bindings->TryRebindKey(TEXT("Missing"), EKeys::G).Status, EPlayerKeyBindingStatus::UnknownBinding);
	TestEqual(TEXT("Escape is reserved"), Fixture.Bindings->TryRebindKey(InteractName, EKeys::Escape).Status, EPlayerKeyBindingStatus::ReservedKey);
	TestEqual(TEXT("Project can reserve an additional key"),
		Fixture.Bindings->TryRebindKey(InteractName, EKeys::K).Status, EPlayerKeyBindingStatus::ReservedKey);
	TestEqual(TEXT("Gamepad keys are outside this catalog"),
		Fixture.Bindings->TryRebindKey(InteractName, EKeys::Gamepad_FaceButton_Bottom).Status, EPlayerKeyBindingStatus::InvalidKey);
	const FPlayerKeyBindingResult PauseConflict = Fixture.Bindings->TryRebindKey(InteractName, EKeys::Tab);
	TestEqual(TEXT("Global pause conflicts even while gameplay is inactive"), PauseConflict.Status, EPlayerKeyBindingStatus::Conflict);
	TestEqual(TEXT("Conflict exposes the fixed operation"), PauseConflict.ConflictingDisplayName.ToString(), FString(TEXT("Pause")));
	TestFalse(TEXT("The fixed pause binding cannot be swapped"), PauseConflict.bCanSwap);
	TestEqual(TEXT("Separate Gameplay and UI modes can share a key"),
		Fixture.Bindings->TryRebindKey(InteractName, EKeys::E).Status, EPlayerKeyBindingStatus::Success);
	TestEqual(TEXT("Available default can be taken by another action"),
		Fixture.Bindings->TryRebindKey(JumpName, EKeys::F).Status, EPlayerKeyBindingStatus::Success);
	TestEqual(TEXT("Single reset checks the occupied default"),
		Fixture.Bindings->ResetKeyBinding(InteractName).Status, EPlayerKeyBindingStatus::Conflict);
	TestEqual(TEXT("Batch reset checks the complete proposed state"), Fixture.Bindings->ResetAllKeyBindings().Status, EPlayerKeyBindingStatus::Success);
	TestEqual(TEXT("Interaction returned to default"), Fixture.GetBinding(InteractName).CurrentKey, EKeys::F);
	TestEqual(TEXT("Jump returned to default"), Fixture.GetBinding(JumpName).CurrentKey, EKeys::SpaceBar);
	Rules->bCheckMixedControlMode = true;
	TestEqual(TEXT("Mixed projects check cross-mode collisions"),
		Fixture.Bindings->TryRebindKey(InteractName, EKeys::E).Status, EPlayerKeyBindingStatus::Conflict);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlayerKeyBindingSwap, "IronicRPG.RPGCore.KeyBindings.AtomicSwap",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPlayerKeyBindingSwap::RunTest(const FString&)
{
	using namespace PlayerKeyBindingTests;
	const FSaveSlot Slot;
	{
		FFixture Fixture;
		const FPlayerKeyBindingResult Preview = Fixture.Bindings->TryRebindKey(InteractName, EKeys::SpaceBar);
		TestEqual(TEXT("Occupied key identifies the editable binding"), Preview.ConflictingMappingName, JumpName);
		TestEqual(TEXT("Occupied key reports a conflict"), Preview.Status, EPlayerKeyBindingStatus::Conflict);
		TestTrue(TEXT("Both editable bindings allow a swap"), Preview.bCanSwap);
		TestEqual(TEXT("Preview leaves the current key in place"), Fixture.GetBinding(InteractName).CurrentKey, EKeys::F);
		TestEqual(TEXT("Preview leaves the occupied key in place"), Fixture.GetBinding(JumpName).CurrentKey, EKeys::SpaceBar);
		TestEqual(TEXT("The player can confirm the whole swap"),
			Fixture.Bindings->TrySwapKeyBindings(InteractName, EKeys::F, JumpName, EKeys::SpaceBar).Status, EPlayerKeyBindingStatus::Success);
		TestEqual(TEXT("A stale confirmation cannot swap newer bindings"),
			Fixture.Bindings->TrySwapKeyBindings(InteractName, EKeys::F, JumpName, EKeys::SpaceBar).Status, EPlayerKeyBindingStatus::BindingsChanged);

		TGuardValue<FString> InvalidSlot(GetMutableDefault<UEnhancedInputDeveloperSettings>()->InputSettingsSaveSlotName, FString());
		TestEqual(TEXT("A failed reverse swap reports the save failure"),
			Fixture.Bindings->TrySwapKeyBindings(InteractName, EKeys::SpaceBar, JumpName, EKeys::F).Status, EPlayerKeyBindingStatus::SaveFailed);
		TestEqual(TEXT("Failure leaves Interaction unchanged"), Fixture.GetBinding(InteractName).CurrentKey, EKeys::SpaceBar);
		TestEqual(TEXT("Failure leaves Jump unchanged"), Fixture.GetBinding(JumpName).CurrentKey, EKeys::F);
	}
	{
		FFixture Fixture;
		TestEqual(TEXT("New local player loads swapped Interaction"), Fixture.GetBinding(InteractName).CurrentKey, EKeys::SpaceBar);
		TestEqual(TEXT("New local player loads swapped Jump"), Fixture.GetBinding(JumpName).CurrentKey, EKeys::F);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlayerKeyBindingSaveFailure, "IronicRPG.RPGCore.KeyBindings.SaveFailureRollsBack",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPlayerKeyBindingSaveFailure::RunTest(const FString&)
{
	using namespace PlayerKeyBindingTests;
	const FSaveSlot Slot;
	{
		FFixture Fixture;
		TestEqual(TEXT("Initial override succeeds"), Fixture.Bindings->TryRebindKey(InteractName, EKeys::G).Status, EPlayerKeyBindingStatus::Success);
		TestEqual(TEXT("Second override succeeds"), Fixture.Bindings->TryRebindKey(JumpName, EKeys::J).Status, EPlayerKeyBindingStatus::Success);
		TGuardValue<FString> InvalidSlot(GetMutableDefault<UEnhancedInputDeveloperSettings>()->InputSettingsSaveSlotName, FString());
		TestEqual(TEXT("Native save failure is returned"), Fixture.Bindings->ResetAllKeyBindings().Status, EPlayerKeyBindingStatus::SaveFailed);
		TestEqual(TEXT("First key rolls back"), Fixture.GetBinding(InteractName).CurrentKey, EKeys::G);
		TestEqual(TEXT("Second key rolls back"), Fixture.GetBinding(JumpName).CurrentKey, EKeys::J);
		Fixture.Controller->SetControlMode(ERPGControlMode::Gameplay);
		Fixture.Rebuild();
		TestTrue(TEXT("Live mappings use the previous committed key"), Fixture.Input->QueryKeysMappedToAction(Fixture.Interact).Contains(EKeys::G));
	}
	{
		FFixture Fixture;
		TestEqual(TEXT("Last successful save survives"), Fixture.GetBinding(InteractName).CurrentKey, EKeys::G);
		TestEqual(TEXT("The reset can be retried"), Fixture.Bindings->ResetAllKeyBindings().Status, EPlayerKeyBindingStatus::Success);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlayerKeyBindingOutdatedProfile, "IronicRPG.RPGCore.KeyBindings.OutdatedProfileAndSharedNames",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPlayerKeyBindingOutdatedProfile::RunTest(const FString&)
{
	using namespace PlayerKeyBindingTests;
	const FSaveSlot Slot;
	{
		FFixture Fixture;
		auto* Settings = Fixture.Input->GetUserSettings();
		if (!TestNotNull(TEXT("Native settings are initialized"), Settings)) { return false; }
		const FPlayerKeyMapping* Mapping = Settings->FindCurrentMappingForSlot(InteractName, EPlayerMappableKeySlot::First);
		if (!TestNotNull(TEXT("The authored slot exists"), Mapping)) { return false; }

		FMapPlayerKeyArgs Args;
		Args.MappingName = InteractName;
		Args.Slot = Mapping->GetSlot();
		Args.HardwareDeviceId = Mapping->GetHardwareDeviceId().HardwareDeviceIdentifier;
		Args.NewKey = EKeys::Escape;
		FGameplayTagContainer Failures;
		Settings->MapPlayerKey(Args, Failures);
		TestTrue(TEXT("Seed an older profile with the reserved binding"), Failures.IsEmpty());
		TestEqual(TEXT("Save an earlier directional override"),
			Fixture.Bindings->TryRebindKey(ForwardName, EKeys::I).Status, EPlayerKeyBindingStatus::Success);
		Args.Slot = EPlayerMappableKeySlot::Second;
		Args.NewKey = EKeys::G;
		Args.bCreateMatchingSlotIfNeeded = true;
		Settings->MapPlayerKey(Args, Failures);
		TestTrue(TEXT("Seed an outdated additional slot"), Failures.IsEmpty());
		TestTrue(TEXT("Seeded profile written"), UGameplayStatics::SaveGameToSlot(Settings, Slot.Name, 0));
	}
	{
		FFixture Fixture(EKeys::F, true);
		TestEqual(TEXT("A saved reserved key falls back"), Fixture.GetBinding(InteractName).CurrentKey, EKeys::F);
		TestEqual(TEXT("Rebinding an ambiguous direction is refused"),
			Fixture.Bindings->TryRebindKey(ForwardName, EKeys::L).Status, EPlayerKeyBindingStatus::Locked);
		Fixture.Controller->SetControlMode(ERPGControlMode::Gameplay);
		Fixture.Rebuild();
		TestEqual(TEXT("Outdated additional key is pruned"), Fixture.Input->QueryKeysMappedToAction(Fixture.Interact).Num(), 1);
		const TArray<FKey> MoveKeys = Fixture.Input->QueryKeysMappedToAction(Fixture.Move);
		TestTrue(TEXT("Shared names fall back to both authored directions"), MoveKeys.Contains(EKeys::W) && MoveKeys.Contains(EKeys::S));
		TestFalse(TEXT("An ambiguous override is no longer applied"), MoveKeys.Contains(EKeys::I));
	}
	return true;
}

#endif
