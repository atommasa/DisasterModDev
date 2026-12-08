// Copyright Ironic Studio. All Rights Reserved.

#include "Input/PlayerKeyBindingSubsystem.h"

#include "Components/GlobalControlComponent.h"
#include "Controllers/RPGPlayerController.h"
#include "Engine/LocalPlayer.h"
#include "EnhancedInputSubsystems.h"
#include "EnhancedPlayerInput.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "Kismet/GameplayStatics.h"
#include "PlayerMappableKeySettings.h"
#include "Settings/PlayerKeyBindingSettings.h"
#include "Templates/UnrealTemplate.h"
#include "UserSettings/EnhancedInputUserSettings.h"

#define LOCTEXT_NAMESPACE "PlayerKeyBindings"

namespace PlayerKeyBindings
{
	struct FBinding
	{
		FPlayerKeyBinding View;
		const FEnhancedActionKeyMapping* SourceMapping = nullptr;
		const FPlayerKeyMapping* PlayerMapping = nullptr;
		uint8 ControlModes = 0;
	};

	struct FEdit
	{
		const FBinding* Binding = nullptr;
		FKey NewKey;
		FKeyMappingRow* Row = nullptr;
		TSet<FPlayerKeyMapping> PreviousMappings;
	};

	bool IsKeyboardOrMouseKey(const FKey& Key)
	{
		return Key.IsValid() && !Key.IsGamepadKey() && !Key.IsTouch() && !Key.IsGesture();
	}

	bool IsSupportedKey(const FKey& Key)
	{
		return IsKeyboardOrMouseKey(Key) && Key.IsDigital() && Key.IsBindableToActions() && !Key.IsVirtual()
			&& Key != EKeys::AnyKey && Key != EKeys::MouseScrollUp && Key != EKeys::MouseScrollDown;
	}

	bool IsReservedKey(const FKey& Key, const UPlayerKeyBindingSettings& Rules)
	{
		return Key == EKeys::Escape || Rules.AdditionalReservedKeys.Contains(Key);
	}

	TArray<FBinding> CollectBindings(const TMap<TObjectPtr<const UInputMappingContext>, uint8>& ContextModes, const UEnhancedPlayerMappableKeyProfile& Profile)
	{
		TArray<const UInputMappingContext*> Contexts;
		for (const auto& Pair : ContextModes) { Contexts.Add(Pair.Key.Get()); }
		Contexts.Sort([](const UInputMappingContext& A, const UInputMappingContext& B) { return A.GetPathName() < B.GetPathName(); });

		const FString& ProfileId = Profile.GetProfileIdString();
		TMap<FName, int32> MappingCounts;
		TArray<FBinding> Bindings;
		for (const UInputMappingContext* Context : Contexts)
		{
			for (const FEnhancedActionKeyMapping& Mapping : Context->GetMappingsForProfile(ProfileId))
			{
				const UPlayerMappableKeySettings* KeySettings = Mapping.GetPlayerMappableKeySettings();
				if (!Mapping.Action || (KeySettings && !KeySettings->SupportedKeyProfileIds.IsEmpty() && !KeySettings->SupportedKeyProfileIds.Contains(ProfileId)))
				{
					continue;
				}

				const FName MappingName = Mapping.GetMappingName();
				if (!MappingName.IsNone()) { ++MappingCounts.FindOrAdd(MappingName); }
				if (!IsKeyboardOrMouseKey(Mapping.Key)) { continue; }

				FBinding& Binding = Bindings.AddDefaulted_GetRef();
				Binding.SourceMapping = &Mapping;
				Binding.ControlModes = ContextModes.FindChecked(Context);
				Binding.View.MappingName = MappingName;
				Binding.View.DisplayName = Mapping.GetDisplayName();
				if (Binding.View.DisplayName.IsEmpty()) { Binding.View.DisplayName = FText::AsCultureInvariant(Mapping.Action->GetName()); }
				Binding.View.DisplayCategory = Mapping.GetDisplayCategory();
				Binding.View.DefaultKey = Mapping.Key;
				Binding.View.CurrentKey = Mapping.Key;
			}
		}

		for (FBinding& Binding : Bindings)
		{
			FPlayerKeyBinding& View = Binding.View;
			if (View.MappingName.IsNone())
			{
				View.LockReason = LOCTEXT("FixedMapping", "This key is fixed by the game.");
				continue;
			}
			if (MappingCounts.FindChecked(View.MappingName) != 1)
			{
				View.LockReason = LOCTEXT("SharedMappingName", "This binding needs a unique Mapping Name.");
				continue;
			}
			if (!IsSupportedKey(View.DefaultKey))
			{
				View.LockReason = LOCTEXT("UnsupportedDefaultKey", "This type of input is fixed.");
				continue;
			}

			if (const FKeyMappingRow* Row = Profile.FindKeyMappingRow(View.MappingName))
			{
				for (const FPlayerKeyMapping& Mapping : Row->Mappings)
				{
					if (Mapping.GetDefaultKey() != View.DefaultKey) { continue; }
					if (Binding.PlayerMapping)
					{
						Binding.PlayerMapping = nullptr;
						break;
					}
					Binding.PlayerMapping = &Mapping;
				}
			}

			View.bCanRebind = Binding.PlayerMapping != nullptr;
			if (Binding.PlayerMapping) { View.CurrentKey = Binding.PlayerMapping->GetCurrentKey(); }
			else { View.LockReason = LOCTEXT("MissingSlot", "The player profile has no unique slot for this binding."); }
		}
		return Bindings;
	}

	int32 FindConflict(TConstArrayView<FBinding> Bindings, TConstArrayView<FKey> Keys, int32 Index, bool bCheckMixedMode)
	{
		for (int32 OtherIndex = 0; OtherIndex < Bindings.Num(); ++OtherIndex)
		{
			if (OtherIndex == Index || Keys[OtherIndex] != Keys[Index]) { continue; }

			const FBinding& Binding = Bindings[Index];
			const FBinding& Other = Bindings[OtherIndex];
			const bool bSharedDefault = Keys[Index] == Binding.View.DefaultKey && Keys[OtherIndex] == Other.View.DefaultKey;
			const bool bCommonMode = (Binding.ControlModes & Other.ControlModes) != 0;
			const bool bBothInMixedMode = bCheckMixedMode && Binding.ControlModes != 0 && Other.ControlModes != 0;
			if (!bSharedDefault && (bCommonMode || bBothInMixedMode)) { return OtherIndex; }
		}
		return INDEX_NONE;
	}

	void SetProfileKey(FKeyMappingRow& Row, const FBinding& Binding, const FKey& Key)
	{
		FPlayerKeyMapping Updated(*Binding.PlayerMapping);
		Updated.SetCurrentKey(Key);
		// Reconcile the dirty flag so a reset tracks future changes to the authored default.
		Updated.UpdateDefaultKeyFromActionKeyMapping(*Binding.SourceMapping);

		// The mapping's hash includes the key. Replace the set entry after editing its copy.
		for (auto It = Row.Mappings.CreateIterator(); It; ++It)
		{
			if (&*It == Binding.PlayerMapping)
			{
				It.RemoveCurrent();
				break;
			}
		}
		Row.Mappings.Add(Updated);
	}

	void ReconcileProfile(UEnhancedPlayerMappableKeyProfile& Profile, TConstArrayView<FBinding> Bindings,
		const UPlayerKeyBindingSettings& Rules, bool bCheckMixedMode)
	{
		TArray<FKey> Keys;
		Keys.Reserve(Bindings.Num());
		for (const FBinding& Binding : Bindings)
		{
			const FPlayerKeyBinding& View = Binding.View;
			const bool bUseDefault = !IsSupportedKey(View.CurrentKey) || IsReservedKey(View.CurrentKey, Rules);
			Keys.Add(bUseDefault ? View.DefaultKey : View.CurrentKey);
		}

		// Restoring a default can displace another override. Every pass only removes overrides.
		bool bRemovedConflict;
		do
		{
			bRemovedConflict = false;
			for (int32 Index = 0; Index < Bindings.Num(); ++Index)
			{
				if (Keys[Index] != Bindings[Index].View.DefaultKey && FindConflict(Bindings, Keys, Index, bCheckMixedMode) != INDEX_NONE)
				{
					Keys[Index] = Bindings[Index].View.DefaultKey;
					bRemovedConflict = true;
				}
			}
		} while (bRemovedConflict);

		for (int32 Index = 0; Index < Bindings.Num(); ++Index)
		{
			const FBinding& Binding = Bindings[Index];
			if (Binding.View.MappingName.IsNone()) { continue; }
			FKeyMappingRow* Row = Profile.FindKeyMappingRowMutable(Binding.View.MappingName);
			if (!Row) { continue; }

			// Unexpected keyboard/mouse slots can fan out to every authored row with this name.
			for (auto It = Row->Mappings.CreateIterator(); It; ++It)
			{
				const FKey& DefaultKey = It->GetDefaultKey();
				const FKey& CurrentKey = It->GetCurrentKey();
				if (&*It != Binding.PlayerMapping && (IsKeyboardOrMouseKey(DefaultKey) || IsKeyboardOrMouseKey(CurrentKey) || !CurrentKey.IsValid()))
				{
					It.RemoveCurrent();
				}
			}
			if (Binding.PlayerMapping && Keys[Index] != Binding.View.CurrentKey)
			{
				SetProfileKey(*Row, Binding, Keys[Index]);
			}
		}
	}
}

void UPlayerKeyBindingSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Input = Collection.InitializeDependency<UEnhancedInputLocalPlayerSubsystem>();
	if (Input) { Input->OnPostUserSettingsInitialized.AddDynamic(this, &UPlayerKeyBindingSubsystem::HandleSettingsInitialized); }
}

void UPlayerKeyBindingSubsystem::Deinitialize()
{
	if (Input)
	{
		Input->OnPostUserSettingsInitialized.RemoveDynamic(this, &UPlayerKeyBindingSubsystem::HandleSettingsInitialized);
		if (UEnhancedInputUserSettings* Settings = Input->GetUserSettings())
		{
			Settings->OnKeyProfileChanged.RemoveDynamic(this, &UPlayerKeyBindingSubsystem::HandleKeyProfileChanged);
		}
	}
	bReady = false;
	ContextModes.Reset();
	MappingController.Reset();
	Input = nullptr;
	Super::Deinitialize();
}

void UPlayerKeyBindingSubsystem::PlayerControllerChanged(APlayerController* NewPlayerController)
{
	Super::PlayerControllerChanged(NewPlayerController);
	if (MappingController.Get() == NewPlayerController) { return; }

	bReady = false;
	ContextModes.Reset();
	MappingController.Reset();
	if (auto* Controller = Cast<ARPGPlayerController>(NewPlayerController); Controller && Controller->HasActorBegunPlay())
	{
		RegisterControllerMappings(*Controller);
	}
}

void UPlayerKeyBindingSubsystem::RegisterControllerMappings(ARPGPlayerController& Controller)
{
	if (Controller.GetLocalPlayer() != GetLocalPlayer()) { return; }

	bReady = false;
	ContextModes.Reset();
	MappingController = &Controller;
	TInlineComponentArray<UBaseControlComponent*> Components;
	Controller.GetComponents(Components);
	for (const UBaseControlComponent* Component : Components)
	{
		if (const UInputMappingContext* Context = Component->GetConfiguredMappingContext())
		{
			const ERPGControlMode Modes = Component->IsA<UGlobalControlComponent>() ? ERPGControlMode::Mixed : Component->GetAllowedControlMode();
			ContextModes.FindOrAdd(Context) |= static_cast<uint8>(Modes);
		}
	}
	PrepareBindings();
}

void UPlayerKeyBindingSubsystem::HandleSettingsInitialized(const UEnhancedInputUserSettings*)
{
	PrepareBindings();
}

void UPlayerKeyBindingSubsystem::HandleKeyProfileChanged(const UEnhancedPlayerMappableKeyProfile*)
{
	PrepareBindings();
}

void UPlayerKeyBindingSubsystem::PrepareBindings()
{
	bReady = false;
	UEnhancedInputUserSettings* Settings = Input ? Input->GetUserSettings() : nullptr;
	ARPGPlayerController* Controller = MappingController.Get();
	if (!Settings || !Controller || ContextModes.IsEmpty()) { return; }

	Settings->OnKeyProfileChanged.AddUniqueDynamic(this, &UPlayerKeyBindingSubsystem::HandleKeyProfileChanged);
	for (const auto& Pair : ContextModes)
	{
		if (!Settings->IsMappingContextRegistered(Pair.Key)) { Settings->RegisterInputMappingContext(Pair.Key); }
	}
	UEnhancedPlayerMappableKeyProfile* Profile = Settings->GetActiveKeyProfile();
	if (!Profile) { return; }

	const UPlayerKeyBindingSettings& Rules = *GetDefault<UPlayerKeyBindingSettings>();
	const bool bCheckMixedMode = Rules.bCheckMixedControlMode || Controller->GetControlMode() == ERPGControlMode::Mixed;
	const TArray<PlayerKeyBindings::FBinding> Bindings = PlayerKeyBindings::CollectBindings(ContextModes, *Profile);
	PlayerKeyBindings::ReconcileProfile(*Profile, Bindings, Rules, bCheckMixedMode);
	Input->RequestRebuildControlMappings();
	bReady = true;
	OnKeyBindingsChanged.Broadcast();
}

bool UPlayerKeyBindingSubsystem::AreKeyBindingsReady() const
{
	const UEnhancedInputUserSettings* Settings = Input ? Input->GetUserSettings() : nullptr;
	return bReady && MappingController.IsValid() && Settings && Settings->GetActiveKeyProfile();
}

TArray<FPlayerKeyBinding> UPlayerKeyBindingSubsystem::GetKeyBindings() const
{
	TArray<FPlayerKeyBinding> Rows;
	if (!AreKeyBindingsReady()) { return Rows; }

	for (const auto& Binding : PlayerKeyBindings::CollectBindings(ContextModes, *Input->GetUserSettings()->GetActiveKeyProfile()))
	{
		Rows.Add(Binding.View);
	}
	return Rows;
}

FPlayerKeyBindingResult UPlayerKeyBindingSubsystem::TryRebindKey(FName MappingName, FKey NewKey)
{
	return EditKeyBindings(EEdit::Rebind, MappingName, NewKey);
}

FPlayerKeyBindingResult UPlayerKeyBindingSubsystem::TrySwapKeyBindings(FName MappingName, FKey ExpectedCurrentKey, FName OtherMappingName, FKey ExpectedOtherKey)
{
	return EditKeyBindings(EEdit::Swap, MappingName, ExpectedOtherKey, OtherMappingName, ExpectedCurrentKey);
}

FPlayerKeyBindingResult UPlayerKeyBindingSubsystem::ResetKeyBinding(FName MappingName)
{
	return EditKeyBindings(EEdit::ResetOne, MappingName, EKeys::Invalid);
}

FPlayerKeyBindingResult UPlayerKeyBindingSubsystem::ResetAllKeyBindings()
{
	return EditKeyBindings(EEdit::ResetAll, NAME_None, EKeys::Invalid);
}

FPlayerKeyBindingResult UPlayerKeyBindingSubsystem::EditKeyBindings(EEdit Edit, FName MappingName, FKey NewKey,
	FName OtherMappingName, FKey ExpectedCurrentKey)
{
	using namespace PlayerKeyBindings;

	if (bEditing || !AreKeyBindingsReady()) { return { EPlayerKeyBindingStatus::NotReady }; }

	ARPGPlayerController* Controller = MappingController.Get();
	UEnhancedInputUserSettings* Settings = Input->GetUserSettings();
	UEnhancedPlayerMappableKeyProfile& Profile = *Settings->GetActiveKeyProfile();
	const UPlayerKeyBindingSettings& Rules = *GetDefault<UPlayerKeyBindingSettings>();
	const TArray<FBinding> Bindings = CollectBindings(ContextModes, Profile);
	const bool bResetAll = Edit == EEdit::ResetAll;
	const bool bSwap = Edit == EEdit::Swap;
	int32 BindingIndex = INDEX_NONE;
	int32 OtherIndex = INDEX_NONE;
	if (!bResetAll)
	{
		if (MappingName.IsNone()) { return { EPlayerKeyBindingStatus::Locked }; }
		BindingIndex = Bindings.IndexOfByPredicate([MappingName](const FBinding& Binding) { return Binding.View.MappingName == MappingName; });
		if (BindingIndex == INDEX_NONE) { return { EPlayerKeyBindingStatus::UnknownBinding }; }
		if (!Bindings[BindingIndex].View.bCanRebind) { return { EPlayerKeyBindingStatus::Locked }; }
	}
	if (bSwap)
	{
		if (OtherMappingName.IsNone()) { return { EPlayerKeyBindingStatus::Locked }; }
		OtherIndex = Bindings.IndexOfByPredicate([OtherMappingName](const FBinding& Binding) { return Binding.View.MappingName == OtherMappingName; });
		if (OtherIndex == INDEX_NONE || OtherIndex == BindingIndex) { return { EPlayerKeyBindingStatus::UnknownBinding }; }
		if (!Bindings[OtherIndex].View.bCanRebind) { return { EPlayerKeyBindingStatus::Locked }; }
		if (Bindings[BindingIndex].View.CurrentKey != ExpectedCurrentKey || Bindings[OtherIndex].View.CurrentKey != NewKey)
		{
			return { EPlayerKeyBindingStatus::BindingsChanged };
		}
		if (!IsSupportedKey(ExpectedCurrentKey)) { return { EPlayerKeyBindingStatus::InvalidKey }; }
		if (IsReservedKey(ExpectedCurrentKey, Rules)) { return { EPlayerKeyBindingStatus::ReservedKey }; }
	}
	if (Edit == EEdit::Rebind || bSwap)
	{
		if (!IsSupportedKey(NewKey)) { return { EPlayerKeyBindingStatus::InvalidKey }; }
		if (IsReservedKey(NewKey, Rules)) { return { EPlayerKeyBindingStatus::ReservedKey }; }
	}

	TArray<FKey> Keys;
	Keys.Reserve(Bindings.Num());
	for (int32 Index = 0; Index < Bindings.Num(); ++Index)
	{
		const FPlayerKeyBinding& View = Bindings[Index].View;
		if (Index == OtherIndex) { Keys.Add(ExpectedCurrentKey); }
		else if (Index == BindingIndex && (Edit == EEdit::Rebind || bSwap)) { Keys.Add(NewKey); }
		else
		{
			const bool bRestoreDefault = View.bCanRebind && (bResetAll || Index == BindingIndex);
			Keys.Add(bRestoreDefault ? View.DefaultKey : View.CurrentKey);
		}
	}

	TArray<FEdit> Changes;
	TArray<FKey> ChangedKeys;
	const bool bCheckMixedMode = Rules.bCheckMixedControlMode || Controller->GetControlMode() == ERPGControlMode::Mixed;
	for (int32 Index = 0; Index < Bindings.Num(); ++Index)
	{
		const FBinding& Binding = Bindings[Index];
		if (Keys[Index] == Binding.View.CurrentKey) { continue; }
		const int32 Conflict = FindConflict(Bindings, Keys, Index, bCheckMixedMode);
		if (Conflict != INDEX_NONE)
		{
			const FPlayerKeyBinding& Conflicting = Bindings[Conflict].View;
			FPlayerKeyBindingResult Result{ EPlayerKeyBindingStatus::Conflict, Conflicting.MappingName, Conflicting.DisplayName };
			const FKey& ReleasedKey = Binding.View.CurrentKey;
			if (Edit == EEdit::Rebind && Conflicting.bCanRebind && IsSupportedKey(ReleasedKey) && !IsReservedKey(ReleasedKey, Rules))
			{
				TGuardValue<FKey> SwapPreview(Keys[Conflict], ReleasedKey);
				Result.bCanSwap = FindConflict(Bindings, Keys, Index, bCheckMixedMode) == INDEX_NONE
					&& FindConflict(Bindings, Keys, Conflict, bCheckMixedMode) == INDEX_NONE;
			}
			return Result;
		}
		if (Controller->IsInputKeyDown(Keys[Index]) || Controller->IsInputKeyDown(Binding.View.CurrentKey))
		{
			return { EPlayerKeyBindingStatus::KeyStillPressed };
		}
		FKeyMappingRow* Row = Profile.FindKeyMappingRowMutable(Binding.View.MappingName);
		if (!Row) { return { EPlayerKeyBindingStatus::NotReady }; }
		Changes.Add({ &Binding, Keys[Index], Row, Row->Mappings });
		ChangedKeys.AddUnique(Binding.View.CurrentKey);
		ChangedKeys.AddUnique(Keys[Index]);
	}
	if (Changes.IsEmpty()) { return {}; }

	const UEnhancedPlayerInput* PlayerInput = Input->GetPlayerInput();
	if (!PlayerInput) { return { EPlayerKeyBindingStatus::NotReady }; }
	const FString SaveSlot = PlayerInput->GetUserSettingsSaveFileName();
	const int32 UserIndex = GetLocalPlayer()->GetLocalPlayerIndex();

	TGuardValue<bool> EditingGuard(bEditing, true);
	for (const FEdit& Change : Changes) { SetProfileKey(*Change.Row, *Change.Binding, Change.NewKey); }
	if (!UGameplayStatics::SaveGameToSlot(Settings, SaveSlot, UserIndex))
	{
		for (FEdit& Change : Changes) { Change.Row->Mappings = MoveTemp(Change.PreviousMappings); }
		return { EPlayerKeyBindingStatus::SaveFailed };
	}

	Controller->DiscardHeldMovementKeys(ChangedKeys);
	Settings->OnSettingsChanged.Broadcast(Settings);
	OnKeyBindingsChanged.Broadcast();
	return {};
}

#undef LOCTEXT_NAMESPACE
