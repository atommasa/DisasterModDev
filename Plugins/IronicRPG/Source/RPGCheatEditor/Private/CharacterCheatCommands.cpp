// Copyright Ironic Studio. All Rights Reserved.

#include "CharacterCheatCommands.h"

#include "AbilitySystemBlueprintLibrary.h"
#include "Camera/RPGPlayerCameraManager.h"
#include "CharacterSubsystem.h"
#include "Characters/Attributes/CombatAttributeSet.h"
#include "Characters/Components/CombatComponent.h"
#include "Controllers/RPGPlayerController.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameplayEffect.h"
#include "GameplayEffectAggregator.h"
#include "HAL/IConsoleManager.h"
#include "Misc/OutputDevice.h"
#include "TimerManager.h"

DEFINE_LOG_CATEGORY_STATIC(LogRPGCheat, Log, All);

namespace
{
	using FCharacterCommand = void (*)(UCharacterSubsystem&, UWorld&, const TArray<FString>&, FOutputDevice&);

	FRPGId ReadRosterId(const UCharacterSubsystem& Characters, const FString& Argument, FOutputDevice& Output)
	{
		const FRPGId Id(FName(*Argument, FNAME_Find));
		if (Id.IsValid() && Characters.GetCharacterRosterForTesting().Contains(Id)) { return Id; }

		Output.Logf(TEXT("Character '%s' is not in the current roster. Use rpg.char.list."), *Argument);
		return {};
	}

	FString DescribeParty(const TArray<FRPGId>& Ids)
	{
		return Ids.IsEmpty() ? TEXT("(empty)") : FString::JoinBy(Ids, TEXT(", "), [](const FRPGId& Id)
		{
			return Id.IsValid() ? Id.ToString() : FString(TEXT("(empty slot)"));
		});
	}

	FRPGId GetControlledId(UWorld& World, const UCharacterSubsystem& Characters)
	{
		const APlayerController* Controller = World.GetFirstPlayerController();
		const ABaseCharacter* Pawn = Controller ? Cast<ABaseCharacter>(Controller->GetPawn()) : nullptr;
		return Pawn && Characters.GetPartyMemberInstanceById(Pawn->GetId()) == Pawn ? Pawn->GetId() : FRPGId();
	}

	FString FormatResult(const TRPGAsyncResult<>& Result, const FString& SuccessMessage)
	{
		if (Result.IsSuccess()) { return SuccessMessage; }
		return FString::Printf(TEXT("Failed [%s] %s"), *Result.ErrorCode.ToString(), *Result.ErrorMessage);
	}

	TRPGCoroutine<> LogWhenFinished(TRPGCoroutine<TRPGAsyncResult<>> Operation, FString SuccessMessage, TWeakObjectPtr<UWorld> World)
	{
		const TRPGAsyncResult<> Result = co_await Operation;
		const UWorld* PIEWorld = World.Get();
		if (!PIEWorld || PIEWorld->bIsTearingDown) { co_return; }

		const FString Message = FormatResult(Result, SuccessMessage);
		if (Result.IsSuccess())
		{
			UE_LOG(LogRPGCheat, Display, TEXT("%s"), *Message);
		}
		else
		{
			UE_LOG(LogRPGCheat, Warning, TEXT("%s"), *Message);
		}
	}

	void ReportOperation(TRPGCoroutine<TRPGAsyncResult<>> Operation, FString SuccessMessage, UWorld& World, FOutputDevice& Output)
	{
		if (Operation.IsDone())
		{
			Output.Log(FormatResult(Operation.GetResult(), SuccessMessage));
			return;
		}

		Output.Log(TEXT("Party operation pending. The result will appear in Output Log (LogRPGCheat)."));
		LogWhenFinished(MoveTemp(Operation), MoveTemp(SuccessMessage), &World);
	}

	void ListCharacters(UCharacterSubsystem& Characters, UWorld& World, const TArray<FString>&, FOutputDevice& Output)
	{
		const auto& Roster = Characters.GetCharacterRosterForTesting();
		if (Roster.IsEmpty())
		{
			Output.Log(TEXT("The character roster is empty. Start or load a game in PIE and try again."));
			return;
		}

		TArray<FRPGId> Ids;
		Roster.GenerateKeyArray(Ids);
		Ids.Sort([](const FRPGId& Left, const FRPGId& Right) { return Left.Id.LexicalLess(Right.Id); });
		const TArray<FRPGId> Members = Characters.GetPartyMembers();
		const FRPGId ControlledId = GetControlledId(World, Characters);

		for (const FRPGId& Id : Ids)
		{
			const FCharacterRosterState& State = Roster.FindChecked(Id);
			const int32 Slot = Members.IndexOfByKey(Id);
			const FString SlotLabel = Slot == INDEX_NONE ? TEXT("-") : FString::FromInt(Slot + 1);
			Output.Logf(TEXT("%s  unlocked=%d  away=%d  required=%d  slot=%s  controlled=%d"), *Id.ToString(),
				State.bUnlocked, State.bTemporarilyAway, Characters.IsPartyMemberRequired(Id), *SlotLabel, Id == ControlledId);
		}
	}

	void UnlockCharacter(UCharacterSubsystem& Characters, UWorld&, const TArray<FString>& Args, FOutputDevice& Output)
	{
		const FRPGId Id = ReadRosterId(Characters, Args[0], Output);
		if (!Id.IsValid()) { return; }

		if (Characters.UnlockCharacter(Id)) { Output.Logf(TEXT("Unlocked %s."), *Id.ToString()); }
		else { Output.Log(TEXT("Could not unlock the character. Wait for the current party change to finish.")); }
	}

	void LockCharacter(UCharacterSubsystem& Characters, UWorld&, const TArray<FString>& Args, FOutputDevice& Output)
	{
		const FRPGId Id = ReadRosterId(Characters, Args[0], Output);
		if (!Id.IsValid()) { return; }

		Output.Log(FormatResult(Characters.LockCharacterForTesting(Id), FString::Printf(TEXT("Locked %s."), *Id.ToString())));
	}

	void BeginTemporaryLeave(UCharacterSubsystem& Characters, UWorld& World, const TArray<FString>& Args, FOutputDevice& Output)
	{
		const FRPGId Id = ReadRosterId(Characters, Args[0], Output);
		if (!Id.IsValid()) { return; }

		ReportOperation(Characters.BeginCharacterTemporaryLeaveAsync(Id), FString::Printf(TEXT("%s is temporarily away."), *Id.ToString()), World, Output);
	}

	void EndTemporaryLeave(UCharacterSubsystem& Characters, UWorld&, const TArray<FString>& Args, FOutputDevice& Output)
	{
		const FRPGId Id = ReadRosterId(Characters, Args[0], Output);
		if (!Id.IsValid()) { return; }
		if (!Characters.GetCharacterRosterState(Id).bUnlocked)
		{
			Output.Logf(TEXT("%s is locked. Unlock the character before ending temporary leave."), *Id.ToString());
			return;
		}

		if (Characters.EndCharacterTemporaryLeave(Id)) { Output.Logf(TEXT("Ended temporary leave for %s."), *Id.ToString()); }
		else { Output.Log(TEXT("Could not end temporary leave. Wait for the current party change to finish.")); }
	}

	void ShowParty(UCharacterSubsystem& Characters, UWorld& World, const TArray<FString>&, FOutputDevice& Output)
	{
		const FRPGId ControlledId = GetControlledId(World, Characters);
		Output.Logf(TEXT("Committed (%d max): %s"), Characters.GetMaxPartyMembers(), *DescribeParty(Characters.GetPartyMembers()));
		Output.Logf(TEXT("Draft: %s"), *DescribeParty(Characters.GetPartyEditMembers()));
		Output.Logf(TEXT("Controlled: %s"), ControlledId.IsValid() ? *ControlledId.ToString() : TEXT("(none)"));
	}

	void SetParty(UCharacterSubsystem& Characters, UWorld& World, const TArray<FString>& Args, FOutputDevice& Output)
	{
		TArray<FRPGId> Members;
		Members.Reserve(Args.Num());
		for (const FString& Argument : Args)
		{
			const FRPGId Id = ReadRosterId(Characters, Argument, Output);
			if (!Id.IsValid()) { return; }
			Members.Add(Id);
		}

		const APlayerController* Controller = World.GetFirstPlayerController();
		const APawn* Anchor = Controller ? Controller->GetPawn() : nullptr;
		if (!Anchor)
		{
			Output.Log(TEXT("No player pawn to anchor the party. Enter gameplay in PIE and try again."));
			return;
		}

		FString Success = FString::Printf(TEXT("Committed party: %s"), *DescribeParty(Members));
		ReportOperation(Characters.SpawnNewPartyMembersCoreAsync(MoveTemp(Members), Anchor->GetActorLocation(), Anchor->GetActorRotation(),
			ESpawnPartyMode::KeepControlSameCharacter, {}, false), MoveTemp(Success), World, Output);
	}

	void ControlPartyMember(UCharacterSubsystem& Characters, UWorld& World, const TArray<FString>& Args, FOutputDevice& Output)
	{
		const FRPGId Id = ReadRosterId(Characters, Args[0], Output);
		if (!Id.IsValid()) { return; }
		const ABaseCharacter* Target = Characters.GetPartyMemberInstanceById(Id);
		if (!Target || !Characters.CanJoinParty(Id))
		{
			Output.Logf(TEXT("%s must be an available, spawned member of the committed party."), *Id.ToString());
			return;
		}

		const ARPGPlayerController* Controller = Cast<ARPGPlayerController>(World.GetFirstPlayerController());
		if (!Controller || !Controller->GetPawn() || !Cast<ARPGPlayerCameraManager>(Controller->PlayerCameraManager))
		{
			Output.Log(TEXT("Wait for the RPG player controller, pawn, and camera to be ready."));
			return;
		}
		if (Controller->GetPawn() == Target)
		{
			Output.Logf(TEXT("Already controlling %s."), *Id.ToString());
			return;
		}

		Characters.SwitchPlayerCharacterById(Id);
		Output.Logf(TEXT("Requested control of %s. Use rpg.party.show after the camera transition."), *Id.ToString());
	}

	void RequirePartyMember(UCharacterSubsystem& Characters, UWorld&, const TArray<FString>& Args, FOutputDevice& Output)
	{
		const bool bRequired = Args[1].Equals(TEXT("on"), ESearchCase::IgnoreCase);
		if (!bRequired && !Args[1].Equals(TEXT("off"), ESearchCase::IgnoreCase))
		{
			Output.Log(TEXT("Usage: rpg.party.require <ID> <on|off>"));
			return;
		}

		const FRPGId Id = ReadRosterId(Characters, Args[0], Output);
		if (!Id.IsValid()) { return; }
		if (bRequired && !Characters.IsPartyMember(Id))
		{
			Output.Logf(TEXT("%s must be in the committed party before it can be required."), *Id.ToString());
			return;
		}
		if (Characters.SetPartyMemberRequired(Id, bRequired))
		{
			Output.Logf(TEXT("%s required=%d."), *Id.ToString(), bRequired);
		}
		else
		{
			Output.Log(TEXT("Could not change the requirement. The character must be available and the party must be idle."));
		}
	}

	ABaseCharacter* ResolveCheatTarget(UCharacterSubsystem& Characters, UWorld& World, const FString& Argument, FOutputDevice& Output)
	{
		const bool bSelf = Argument.Equals(TEXT("self"), ESearchCase::IgnoreCase);
		const APlayerController* Controller = bSelf ? World.GetFirstPlayerController() : nullptr;
		const FRPGId Id = bSelf ? FRPGId() : FRPGId(FName(*Argument, FNAME_Find));
		ABaseCharacter* Character = bSelf
			? Cast<ABaseCharacter>(Controller ? Controller->GetPawn() : nullptr)
			: (Id.IsValid() ? Characters.GetPartyMemberInstanceById(Id) : nullptr);
		if (IsValid(Character) && Character->GetWorld() == &World && Character->IsCharacterDataInitialized() &&
			!Character->IsActorBeingDestroyed() && (bSelf || Character->GetId() == Id))
		{
			return Character;
		}
		Output.Logf(TEXT("Target '%s' must be self or an initialized member of the committed party."), *Argument);
		return nullptr;
	}

	struct FCheatAttribute
	{
		const TCHAR* Name;
		FGameplayAttribute Attribute;
	};

	const TArray<FCheatAttribute>& GetCheatAttributes()
	{
		static const TArray<FCheatAttribute> Attributes{
			{ TEXT("health"), UCombatAttributeSet::GetHealthAttribute() },
			{ TEXT("maxhealth"), UCombatAttributeSet::GetMaxHealthAttribute() },
			{ TEXT("energy"), UCombatAttributeSet::GetSpiritEnergyAttribute() },
			{ TEXT("maxenergy"), UCombatAttributeSet::GetMaxSpiritEnergyAttribute() },
			{ TEXT("attack"), UCombatAttributeSet::GetAttackAttribute() },
			{ TEXT("defense"), UCombatAttributeSet::GetDefenseAttribute() },
			{ TEXT("shield"), UCombatAttributeSet::GetShieldAttribute() },
			{ TEXT("criticalrate"), UCombatAttributeSet::GetCriticalRateAttribute() },
			{ TEXT("criticaldamage"), UCombatAttributeSet::GetCriticalDamageAttribute() },
			{ TEXT("criticalresistance"), UCombatAttributeSet::GetCriticalResistanceAttribute() },
		};
		return Attributes;
	}

	UAbilitySystemComponent* GetCheatASC(ABaseCharacter& Character, FOutputDevice& Output)
	{
		UAbilitySystemComponent* ASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(&Character);
		if (ASC && ASC->HasAttributeSetForAttribute(UCombatAttributeSet::GetHealthAttribute())) { return ASC; }
		Output.Logf(TEXT("%s has no initialized combat attributes."), *Character.GetId().ToString());
		return nullptr;
	}

	enum class ECheatLifeState { Alive, Dying, Down, Reviving, ZeroHealth };
	enum class ECheatLifeAction { Down, Revive };

	ECheatLifeState GetLifeState(const UCombatComponent& Combat, float Health)
	{
		if (Combat.IsCharacterReviving()) { return ECheatLifeState::Reviving; }
		if (Combat.IsDeathRequested()) { return ECheatLifeState::Dying; }
		if (Combat.IsCharacterStateDead()) { return ECheatLifeState::Down; }
		if (Combat.IsCharacterDead()) { return ECheatLifeState::Dying; }
		return Health > 0.f ? ECheatLifeState::Alive : ECheatLifeState::ZeroHealth;
	}

	const TCHAR* DescribeLifeState(ECheatLifeState State)
	{
		switch (State)
		{
		case ECheatLifeState::Alive: return TEXT("Alive");
		case ECheatLifeState::Dying: return TEXT("Dying");
		case ECheatLifeState::Down: return TEXT("Down");
		case ECheatLifeState::Reviving: return TEXT("Reviving");
		default: return TEXT("ZeroHealthWithoutDeath");
		}
	}

	const FCheatAttribute* FindCheatAttribute(const FString& Name, FOutputDevice& Output)
	{
		const FCheatAttribute* Entry = GetCheatAttributes().FindByPredicate([&Name](const FCheatAttribute& Candidate)
		{
			return Name.Equals(Candidate.Name, ESearchCase::IgnoreCase) || Name.Equals(Candidate.Attribute.GetName(), ESearchCase::IgnoreCase);
		});
		if (!Entry) { Output.Logf(TEXT("Unknown attribute '%s'. Use rpg.char.attr.get <target> to list attributes."), *Name); }
		return Entry;
	}

	bool IsCheatResource(const FGameplayAttribute& Attribute)
	{
		return Attribute == UCombatAttributeSet::GetHealthAttribute() || Attribute == UCombatAttributeSet::GetSpiritEnergyAttribute();
	}

	void PrintAttribute(const UAbilitySystemComponent& ASC, const FCheatAttribute& Entry, FOutputDevice& Output)
	{
		Output.Logf(TEXT("%s base=%g current=%g"), Entry.Name, ASC.GetNumericAttributeBase(Entry.Attribute), ASC.GetNumericAttribute(Entry.Attribute));
	}

	void GetAttributes(ABaseCharacter& Target, TConstArrayView<FString> Args, FOutputDevice& Output)
	{
		const UAbilitySystemComponent* ASC = GetCheatASC(Target, Output);
		if (!ASC) { return; }

		if (Args.Num() == 1)
		{
			if (const FCheatAttribute* Entry = FindCheatAttribute(Args[0], Output)) { PrintAttribute(*ASC, *Entry, Output); }
			return;
		}

		const UCombatComponent* Combat = Target.CombatComponent;
		const float Health = ASC->GetNumericAttribute(UCombatAttributeSet::GetHealthAttribute());
		const TCHAR* State = IsValid(Combat) && Combat->IsRegistered() ? DescribeLifeState(GetLifeState(*Combat, Health)) : TEXT("Unavailable");
		Output.Logf(TEXT("%s state=%s"), *Target.GetId().ToString(), State);
		for (const FCheatAttribute& Entry : GetCheatAttributes()) { PrintAttribute(*ASC, Entry, Output); }
	}

	bool TryParseFiniteNumber(const FString& Argument, float& Value)
	{
		if (!Argument.IsNumeric()) { return false; }
		for (const TCHAR Character : Argument)
		{
			if (Character < TEXT('0') || Character > TEXT('9')) { continue; }
			Value = FCString::Atof(*Argument);
			return FMath::IsFinite(Value);
		}
		return false;
	}

	void ChangeAttributeBase(ABaseCharacter& Target, TConstArrayView<FString> Args, FOutputDevice& Output, bool bAdd)
	{
		const FCheatAttribute* Entry = FindCheatAttribute(Args[0], Output);
		if (!Entry) { return; }
		if (IsCheatResource(Entry->Attribute))
		{
			Output.Log(TEXT("Use rpg.char.resource.set to edit health or energy."));
			return;
		}
		float Number;
		if (!TryParseFiniteNumber(Args[1], Number))
		{
			Output.Log(TEXT("Expected a finite number."));
			return;
		}

		UAbilitySystemComponent* ASC = GetCheatASC(Target, Output);
		if (!ASC) { return; }

		const float Base = bAdd ? ASC->GetNumericAttributeBase(Entry->Attribute) + Number : Number;
		if (!FMath::IsFinite(Base) || Base < 0.f || (Entry->Attribute == UCombatAttributeSet::GetMaxHealthAttribute() && Base <= 0.f))
		{
			Output.Log(TEXT("The resulting base must be finite and nonnegative (maxhealth must be positive)."));
			return;
		}
		ASC->SetNumericAttributeBase(Entry->Attribute, Base);
		PrintAttribute(*ASC, *Entry, Output);
	}

	bool ReadResourceValue(const FString& Argument, float Maximum, bool bMustBePositive, float& Value, FOutputDevice& Output)
	{
		const bool bPercent = Argument.EndsWith(TEXT("%"));
		const FString Number = bPercent ? Argument.LeftChop(1) : Argument;
		if (TryParseFiniteNumber(Number, Value) && Value >= 0.f && FMath::IsFinite(Maximum) && Maximum >= 0.f && (!bPercent || Value <= 100.f))
		{
			if (bPercent) { Value = (Value / 100.f) * Maximum; }
			if (Value >= 0.f && Value <= Maximum && (!bMustBePositive || Value > 0.f)) { return true; }
		}
		Output.Logf(TEXT("Expected %s value up to the effective maximum (%g), or the equivalent percentage."),
			bMustBePositive ? TEXT("a positive") : TEXT("a nonnegative"), Maximum);
		return false;
	}

	bool ResolveResourceBase(UAbilitySystemComponent& ASC, FGameplayAttribute Attribute, float Desired, float Maximum, float& Base, FOutputDevice& Output)
	{
		FGameplayEffectAttributeCaptureSpec Capture({ Attribute, EGameplayEffectAttributeCaptureSource::Target, true });
		ASC.CaptureAttributeForGameplayEffect(Capture);
		FAggregator Snapshot;
		if (Capture.AttemptGetAttributeAggregatorSnapshot(Snapshot))
		{
			const FAggregatorEvaluateParameters Parameters;
			Base = FMath::Clamp(Snapshot.ReverseEvaluate(Desired, Parameters), 0.f, Maximum);
			const float Predicted = Snapshot.EvaluateWithBase(Base, Parameters);
			const float Tolerance = FMath::Max(0.0001f, FMath::Abs(Desired) * 0.000001f);
			if (FMath::IsFinite(Base) && FMath::IsNearlyEqual(Predicted, Desired, Tolerance) &&
				(Desired == 0.f ? Predicted == 0.f : Predicted > 0.f)) { return true; }
		}
		Output.Logf(TEXT("Cannot reach %s=%g with the active modifiers and resource limits."), *Attribute.GetName(), Desired);
		return false;
	}

	void SetResource(ABaseCharacter& Target, TConstArrayView<FString> Args, FOutputDevice& Output)
	{
		const FCheatAttribute* Entry = FindCheatAttribute(Args[0], Output);
		if (!Entry) { return; }
		if (!IsCheatResource(Entry->Attribute))
		{
			Output.Log(TEXT("Resources are health and energy."));
			return;
		}
		UAbilitySystemComponent* ASC = GetCheatASC(Target, Output);
		if (!ASC) { return; }

		const bool bHealth = Entry->Attribute == UCombatAttributeSet::GetHealthAttribute();
		const UCombatComponent* Combat = Target.CombatComponent;
		if (bHealth && (!IsValid(Combat) || !Combat->IsRegistered() || GetLifeState(*Combat, ASC->GetNumericAttribute(Entry->Attribute)) != ECheatLifeState::Alive))
		{
			Output.Log(TEXT("Health can only be set on a living character. Use rpg.char.revive on a downed character."));
			return;
		}

		const float Maximum = ASC->GetNumericAttribute(bHealth ? UCombatAttributeSet::GetMaxHealthAttribute() : UCombatAttributeSet::GetMaxSpiritEnergyAttribute());
		float Desired;
		if (!ReadResourceValue(Args[1], Maximum, bHealth, Desired, Output)) { return; }
		if (ASC->GetNumericAttribute(Entry->Attribute) != Desired)
		{
			float Base;
			if (!ResolveResourceBase(*ASC, Entry->Attribute, Desired, Maximum, Base, Output)) { return; }
			ASC->SetNumericAttributeBase(Entry->Attribute, Base);
		}
		PrintAttribute(*ASC, *Entry, Output);
	}

	void ReportLifeCompletion(UWorld& World, ABaseCharacter& Target, ECheatLifeState Expected, FOutputDevice& Output)
	{
		const FString Id = Target.GetId().ToString();
		const TWeakObjectPtr<ABaseCharacter> WeakTarget(&Target);
		const TWeakObjectPtr<UWorld> WeakWorld(&World);
		const TSharedRef<FTimerHandle> Timer = MakeShared<FTimerHandle>();
		const double ExpiresAt = World.GetTimeSeconds() + 15.0;
		World.GetTimerManager().SetTimer(*Timer, [WeakTarget, WeakWorld, Timer, Expected, ExpiresAt, Id]()
		{
			UWorld* PIEWorld = WeakWorld.Get();
			if (!PIEWorld || PIEWorld->bIsTearingDown) { return; }
			const ABaseCharacter* Character = WeakTarget.Get();
			const UCombatComponent* Combat = Character ? Character->CombatComponent.Get() : nullptr;
			const UAbilitySystemComponent* ASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(WeakTarget.Get());
			if (!IsValid(Combat) || !Combat->IsRegistered() || !IsValid(ASC))
			{
				UE_LOG(LogRPGCheat, Warning, TEXT("%s was removed before the life-state operation completed."), *Id);
			}
			else
			{
				const float Health = ASC->GetNumericAttribute(UCombatAttributeSet::GetHealthAttribute());
				const ECheatLifeState State = GetLifeState(*Combat, Health);
				if (State == Expected && (Expected != ECheatLifeState::Down || Health == 0.f))
				{
					UE_LOG(LogRPGCheat, Display, TEXT("%s state=%s health=%g."), *Id, DescribeLifeState(State), Health);
				}
				else
				{
					if (PIEWorld->GetTimeSeconds() < ExpiresAt) { return; }
					UE_LOG(LogRPGCheat, Warning, TEXT("%s did not reach %s in time (state=%s health=%g)."),
						*Id, DescribeLifeState(Expected), DescribeLifeState(State), Health);
				}
			}
			PIEWorld->GetTimerManager().ClearTimer(*Timer);
		}, 0.1f, true);
		Output.Log(TEXT("Life-state operation pending. Check Output Log (LogRPGCheat) for completion."));
	}

	void ChangeLifeState(ABaseCharacter& Target, TConstArrayView<FString> Args, FOutputDevice& Output, ECheatLifeAction Action)
	{
		UAbilitySystemComponent* ASC = GetCheatASC(Target, Output);
		if (!ASC) { return; }
		UCombatComponent* Combat = Target.CombatComponent;
		if (!IsValid(Combat) || !Combat->IsRegistered())
		{
			Output.Log(TEXT("The target has no initialized combat component."));
			return;
		}

		const bool bRevive = Action == ECheatLifeAction::Revive;
		const FGameplayAttribute HealthAttribute = UCombatAttributeSet::GetHealthAttribute();
		const float Health = ASC->GetNumericAttribute(HealthAttribute);
		const ECheatLifeState State = GetLifeState(*Combat, Health);
		const ECheatLifeState Expected = bRevive ? ECheatLifeState::Alive : ECheatLifeState::Down;
		if (State != (bRevive ? ECheatLifeState::Down : ECheatLifeState::Alive) || (bRevive && Health != 0.f))
		{
			Output.Logf(TEXT("%s requires %s (state=%s health=%g)."), bRevive ? TEXT("Revive") : TEXT("Down"),
				bRevive ? TEXT("a fully downed target at zero health") : TEXT("a living target"), DescribeLifeState(State), Health);
			return;
		}
		const FGameplayTag EventTag = FGameplayTag::RequestGameplayTag(bRevive ? TEXT("Event.Combat.Revive") : TEXT("Event.Combat.Death"), false);
		if (!EventTag.IsValid() || !ASC->HasActivatableTriggeredAbility(EventTag))
		{
			Output.Logf(TEXT("The target has no currently activatable ability for %s."), *EventTag.ToString());
			return;
		}

		const float Maximum = ASC->GetNumericAttribute(UCombatAttributeSet::GetMaxHealthAttribute());
		float Desired = 0.f;
		if (bRevive && !ReadResourceValue(Args.Num() == 1 ? Args[0] : FString(TEXT("30%")), Maximum, true, Desired, Output)) { return; }
		const float OldBase = ASC->GetNumericAttributeBase(HealthAttribute);
		float Base;
		if (!FMath::IsFinite(Maximum) || Maximum <= 0.f)
		{
			Output.Log(TEXT("The effective health maximum must be positive and finite."));
			return;
		}
		if (!ResolveResourceBase(*ASC, HealthAttribute, Desired, Maximum, Base, Output)) { return; }
		const float Delta = Base - OldBase;
		// The production revive event reconstructs prior health as post-effect health minus the additive modifier.
		if (bRevive && Delta < Desired)
		{
			Output.Log(TEXT("The active health modifiers prevent the normal zero-to-positive revive event."));
			return;
		}

		UGameplayEffect* Effect = NewObject<UGameplayEffect>(GetTransientPackage());
		Effect->DurationPolicy = EGameplayEffectDurationType::Instant;
		FGameplayModifierInfo& Modifier = Effect->Modifiers.AddDefaulted_GetRef();
		Modifier.Attribute = HealthAttribute;
		Modifier.ModifierOp = EGameplayModOp::Additive;
		Modifier.ModifierMagnitude = FScalableFloat(Delta);
		ASC->ApplyGameplayEffectSpecToSelf(FGameplayEffectSpec(Effect, ASC->MakeEffectContext(), 1.f));

		if (!IsValid(&Target) || Target.IsActorBeingDestroyed() || !IsValid(Combat) || !IsValid(ASC))
		{
			Output.Log(TEXT("The target was removed during the life-state operation."));
			return;
		}
		const float ResultHealth = ASC->GetNumericAttribute(HealthAttribute);
		const ECheatLifeState Result = GetLifeState(*Combat, ResultHealth);
		if (Result == Expected && (Expected != ECheatLifeState::Down || ResultHealth == 0.f))
		{
			Output.Logf(TEXT("%s state=%s health=%g."), *Target.GetId().ToString(), DescribeLifeState(Result), ResultHealth);
		}
		else if (bRevive ? Combat->IsCharacterReviving() : Combat->IsCharacterDead())
		{
			ReportLifeCompletion(*Target.GetWorld(), Target, Expected, Output);
		}
		else
		{
			ASC->SetNumericAttributeBase(HealthAttribute, OldBase);
			if (bRevive) { Combat->FinishRevive(); }
			else if (Combat->IsDeathRequested()) { Combat->FinishDeath(); }
			Output.Log(TEXT("The life-state ability did not start. The original health base was restored."));
		}
	}

	enum class ECharacterCombatCheat : uint8
	{
		Down,
		Revive,
		GetAttribute,
		SetAttributeBase,
		AddAttributeBase,
		SetResource,
	};

	template <ECharacterCombatCheat Cheat>
	void RunCombatCheat(UCharacterSubsystem& Characters, UWorld& World, const TArray<FString>& Args, FOutputDevice& Output)
	{
		ABaseCharacter* Target = ResolveCheatTarget(Characters, World, Args[0], Output);
		if (!Target) { return; }

		const TConstArrayView<FString> OperationArgs = MakeArrayView(Args).RightChop(1);
		switch (Cheat)
		{
		case ECharacterCombatCheat::Down: ChangeLifeState(*Target, OperationArgs, Output, ECheatLifeAction::Down); break;
		case ECharacterCombatCheat::Revive: ChangeLifeState(*Target, OperationArgs, Output, ECheatLifeAction::Revive); break;
		case ECharacterCombatCheat::GetAttribute: GetAttributes(*Target, OperationArgs, Output); break;
		case ECharacterCombatCheat::SetAttributeBase: ChangeAttributeBase(*Target, OperationArgs, Output, false); break;
		case ECharacterCombatCheat::AddAttributeBase: ChangeAttributeBase(*Target, OperationArgs, Output, true); break;
		case ECharacterCombatCheat::SetResource: SetResource(*Target, OperationArgs, Output); break;
		}
	}

}

void RegisterCharacterCheatCommands(TArray<IConsoleCommand*>& Commands)
{
	const auto Register = [&Commands](const TCHAR* Name, const TCHAR* Usage, int32 MinArgs, int32 MaxArgs, bool bMutates, FCharacterCommand Handler)
	{
		Commands.Add(IConsoleManager::Get().RegisterConsoleCommand(Name, Usage,
			FConsoleCommandWithWorldArgsAndOutputDeviceDelegate::CreateLambda(
				[Usage, MinArgs, MaxArgs, bMutates, Handler](const TArray<FString>& Args, UWorld* World, FOutputDevice& Output)
				{
					if (!IsValid(World) || World->WorldType != EWorldType::PIE || World->bIsTearingDown || !World->HasBegunPlay())
					{
						Output.Log(TEXT("This command requires an active Play In Editor game. Use the PIE viewport console."));
						return;
					}
					if (bMutates && World->GetNetMode() == NM_Client)
					{
						Output.Log(TEXT("Run this command in the authoritative PIE instance."));
						return;
					}
					if (Args.Num() < MinArgs || Args.Num() > MaxArgs)
					{
						Output.Logf(TEXT("Usage: %s"), Usage);
						return;
					}

					UCharacterSubsystem* Characters = UGameInstance::GetSubsystem<UCharacterSubsystem>(World->GetGameInstance());
					if (Characters) { Handler(*Characters, *World, Args, Output); }
					else { Output.Log(TEXT("The character subsystem is unavailable in this PIE instance.")); }
				})));
	};

	Register(TEXT("rpg.char.list"), TEXT("rpg.char.list"), 0, 0, false, &ListCharacters);
	Register(TEXT("rpg.char.unlock"), TEXT("rpg.char.unlock <ID>"), 1, 1, true, &UnlockCharacter);
	Register(TEXT("rpg.char.lock"), TEXT("rpg.char.lock <ID>"), 1, 1, true, &LockCharacter);
	Register(TEXT("rpg.char.away"), TEXT("rpg.char.away <ID>"), 1, 1, true, &BeginTemporaryLeave);
	Register(TEXT("rpg.char.return"), TEXT("rpg.char.return <ID>"), 1, 1, true, &EndTemporaryLeave);
	Register(TEXT("rpg.char.down"), TEXT("rpg.char.down <target>"), 1, 1, true, &RunCombatCheat<ECharacterCombatCheat::Down>);
	Register(TEXT("rpg.char.revive"), TEXT("rpg.char.revive <target> [<health|percent>]"), 1, 2, true, &RunCombatCheat<ECharacterCombatCheat::Revive>);
	Register(TEXT("rpg.char.attr.get"), TEXT("rpg.char.attr.get <target> [<attribute>]"), 1, 2, false, &RunCombatCheat<ECharacterCombatCheat::GetAttribute>);
	Register(TEXT("rpg.char.attr.set"), TEXT("rpg.char.attr.set <target> <attribute> <value>"), 3, 3, true, &RunCombatCheat<ECharacterCombatCheat::SetAttributeBase>);
	Register(TEXT("rpg.char.attr.add"), TEXT("rpg.char.attr.add <target> <attribute> <delta>"), 3, 3, true, &RunCombatCheat<ECharacterCombatCheat::AddAttributeBase>);
	Register(TEXT("rpg.char.resource.set"), TEXT("rpg.char.resource.set <target> <health|energy> <value|percent>"), 3, 3, true, &RunCombatCheat<ECharacterCombatCheat::SetResource>);
	Register(TEXT("rpg.party.show"), TEXT("rpg.party.show"), 0, 0, false, &ShowParty);
	Register(TEXT("rpg.party.set"), TEXT("rpg.party.set <ID1> [<ID2> ...]"), 1, MAX_int32, true, &SetParty);
	Register(TEXT("rpg.party.control"), TEXT("rpg.party.control <ID>"), 1, 1, true, &ControlPartyMember);
	Register(TEXT("rpg.party.require"), TEXT("rpg.party.require <ID> <on|off>"), 2, 2, true, &RequirePartyMember);
}
