// Copyright Ironic Studio. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "AbilitySystemBlueprintLibrary.h"
#include "CharacterSubsystem.h"
#include "Characters/Attributes/CombatAttributeSet.h"
#include "Characters/Components/CombatComponent.h"
#include "Editor.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "GameplayEffect.h"
#include "HAL/IConsoleManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/StringOutputDevice.h"
#include "Settings/LevelEditorPlaySettings.h"
#include "Tests/AutomationEditorCommon.h"
#include "Tests/CharacterCheatTestTypes.h"
#include "UObject/StrongObjectPtr.h"

namespace
{
	const FRPGId FirstId(TEXT("c0000"));
	const FRPGId SecondId(TEXT("c0002"));
	const FRPGId BenchId(TEXT("c9997"));

	FString ExecuteCommand(FAutomationTestBase& Test, UWorld* World, const TCHAR* Command)
	{
		FStringOutputDevice Output;
		Test.TestTrue(Command, IConsoleManager::Get().ProcessUserConsoleInput(Command, Output, World));
		return Output;
	}

	FActiveGameplayEffectHandle ApplyTestBonus(UAbilitySystemComponent& ASC, FGameplayAttribute Attribute, float Magnitude, EGameplayModOp::Type Operation)
	{
		UGameplayEffect* Buff = NewObject<UGameplayEffect>();
		Buff->DurationPolicy = EGameplayEffectDurationType::Infinite;
		FGameplayModifierInfo& Modifier = Buff->Modifiers.AddDefaulted_GetRef();
		Modifier.Attribute = Attribute;
		Modifier.ModifierMagnitude = FScalableFloat(Magnitude);
		Modifier.ModifierOp = Operation;
		return ASC.ApplyGameplayEffectSpecToSelf(FGameplayEffectSpec(Buff, ASC.MakeEffectContext(), 1.f));
	}

	class FExerciseCharacterCheats : public IAutomationLatentCommand
	{
	public:
		FExerciseCharacterCheats(FAutomationTestBase& InTest, UClass* Viewport)
			: Test(InTest)
			, PlaySettings(NewObject<ULevelEditorPlaySettings>())
			, ViewportClass(GEngine->GameViewportClientClass, Viewport)
		{
			PlaySettings->SetPlayNetMode(PIE_Standalone);
			PlaySettings->SetPlayNumberOfClients(1);
			PlaySettings->SetRunUnderOneProcess(true);

			FRequestPlaySessionParams Params;
			Params.EditorPlaySettings = PlaySettings.Get();
			Params.GameModeOverride = ACharacterCheatTestGameMode::StaticClass();
			Params.StartLocation = FVector(0, 0, 500);
			Params.StartRotation = FRotator::ZeroRotator;
			Params.bAllowOnlineSubsystem = false;
			GEditor->RequestPlaySession(Params);
		}

		virtual bool Update() override
		{
			if (FPlatformTime::Seconds() - StartedAt > 30.0)
			{
				Test.AddError(FString::Printf(TEXT("PIE cheat test timed out at step %d."), Step));
				return true;
			}
			UWorld* World = GEditor->PlayWorld;
			if (!World || !World->HasBegunPlay()) { return false; }
			UCharacterSubsystem* Characters = World->GetGameInstance()->GetSubsystem<UCharacterSubsystem>();
			APlayerController* Controller = World->GetFirstPlayerController();
			if (!Characters || !Controller || !Controller->GetPawn()) { return false; }

			switch (Step)
			{
			case 0:
				if (!Test.TestNotNull(TEXT("PIE uses the RPG controller fixture"), Cast<ACharacterCheatTestController>(Controller))) { return true; }
				RunRosterCommands(*World, *Characters);
				ExecuteCommand(Test, World, TEXT("rpg.party.set c0000 c0002"));
				++Step;
				return false;
			case 1:
				if (Characters->GetPartyMembers() != TArray<FRPGId>{ FirstId, SecondId } ||
					Controller->GetPawn() != Characters->GetPartyMemberInstanceById(FirstId)) { return false; }
				Test.TestTrue(TEXT("Successful replacement discards the stale draft"), Characters->GetPartyEditMembers() == Characters->GetPartyMembers());
				if (!StartCombatCheats(*World, *Characters)) { return true; }
				++Step;
				return false;
			case 2:
				if (!SecondCharacter.IsValid() || !SecondCharacter->CombatComponent->IsCharacterStateDead() ||
					SecondCharacter->CombatComponent->IsDeathRequested()) { return false; }
				if (!ReachedStateAt.IsSet()) { ReachedStateAt = World->GetTimeSeconds(); }
				if (World->GetTimeSeconds() - ReachedStateAt.GetValue() < 0.15) { return false; }
				Test.TestTrue(TEXT("Down reaches the terminal life state at zero health"),
					ExecuteCommand(Test, World, TEXT("rpg.char.attr.get c0002")).Contains(TEXT("state=Down")) &&
					ExecuteCommand(Test, World, TEXT("rpg.char.attr.get c0002 health")).Contains(TEXT("current=0")));
				Test.TestTrue(TEXT("Resource set cannot bypass revival"),
					ExecuteCommand(Test, World, TEXT("rpg.char.resource.set c0002 health 50%")).Contains(TEXT("living character")));
				Test.TestTrue(TEXT("Revive rejects a percentage above the health maximum"),
					ExecuteCommand(Test, World, TEXT("rpg.char.revive c0002 101%")).Contains(TEXT("effective maximum")));
				{
					const FString Revive = ExecuteCommand(Test, World, TEXT("rpg.char.revive c0002"));
					if (!Test.TestTrue(*FString::Printf(TEXT("Revive uses the granted production ability (%s)"), *Revive),
						Revive.Contains(TEXT("operation pending")) || Revive.Contains(TEXT("state=Alive")))) { return true; }
				}
				ReachedStateAt.Reset();
				++Step;
				return false;
			case 3:
				if (!SecondCharacter.IsValid() || SecondCharacter->CombatComponent->IsCharacterDead() ||
					SecondCharacter->CombatComponent->IsCharacterReviving()) { return false; }
				if (!ReachedStateAt.IsSet()) { ReachedStateAt = World->GetTimeSeconds(); }
				if (World->GetTimeSeconds() - ReachedStateAt.GetValue() < 0.15) { return false; }
				VerifyRevive(*World);
				Test.TestTrue(TEXT("Control uses the camera transition"),
					ExecuteCommand(Test, World, TEXT("rpg.party.control c0002")).Contains(TEXT("Requested control of c0002")));
				++Step;
				return false;
			case 4:
				if (Controller->GetPawn() != Characters->GetPartyMemberInstanceById(SecondId)) { return false; }
				Test.TestTrue(TEXT("Party shows the actual controlled pawn"),
					ExecuteCommand(Test, World, TEXT("rpg.party.show")).Contains(TEXT("Controlled: c0002")));
				ExecuteCommand(Test, World, TEXT("rpg.char.away c0002"));
				++Step;
				return false;
			default:
				if (!Characters->GetCharacterRosterState(SecondId).bTemporarilyAway ||
					Controller->GetPawn() != Characters->GetPartyMemberInstanceById(FirstId)) { return false; }
				Test.TestTrue(TEXT("Temporary leave commits the smaller party"), Characters->GetPartyMembers() == TArray<FRPGId>{ FirstId });
				ExecuteCommand(Test, World, TEXT("rpg.char.return c0002"));
				Test.TestTrue(TEXT("Returning restores eligibility and leaves the character on the bench"),
					Characters->CanJoinParty(SecondId) && !Characters->IsPartyMember(SecondId));
				return true;
			}
		}

	private:
		bool StartCombatCheats(UWorld& World, UCharacterSubsystem& Characters)
		{
			Test.TestTrue(TEXT("Self resolves the current pawn"),
				ExecuteCommand(Test, &World, TEXT("rpg.char.attr.get self")).Contains(TEXT("c0000 state=Alive")));
			Test.TestTrue(TEXT("A bench role has no live target"),
				ExecuteCommand(Test, &World, TEXT("rpg.char.attr.get c9997")).Contains(TEXT("initialized member")));
			SecondCharacter = Characters.GetPartyMemberInstanceById(SecondId);
			if (!Test.TestTrue(TEXT("Second party member has its production combat component"),
				SecondCharacter.IsValid() && IsValid(SecondCharacter->CombatComponent.Get()))) { return false; }
			UAbilitySystemComponent* ASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(SecondCharacter.Get());
			if (!Test.TestNotNull(TEXT("Second party member has an ASC"), ASC)) { return false; }
			const FGameplayAttribute Attack = UCombatAttributeSet::GetAttackAttribute();
			const FActiveGameplayEffectHandle AttackBonus = ApplyTestBonus(*ASC, Attack, 20.f, EGameplayModOp::Additive);
			ExecuteCommand(Test, &World, TEXT("rpg.char.attr.set c0002 attack 120"));
			ExecuteCommand(Test, &World, TEXT("rpg.char.attr.add c0002 attack +5"));
			Test.TestTrue(TEXT("Set and add update attack base and readback distinguishes current"),
				ExecuteCommand(Test, &World, TEXT("rpg.char.attr.get c0002 attack")).Contains(TEXT("base=125 current=")));
			Test.TestTrue(TEXT("Editing attack base retains the active modifier"),
				ASC->GetActiveGameplayEffect(AttackBonus) && ASC->GetNumericAttribute(Attack) >= 145.f);
			ASC->RemoveActiveGameplayEffect(AttackBonus);
			Test.TestTrue(TEXT("Raw health cannot use the base commands"),
				ExecuteCommand(Test, &World, TEXT("rpg.char.attr.set c0002 health 0")).Contains(TEXT("resource.set")));
			Test.TestTrue(TEXT("Resource set rejects zero health"),
				ExecuteCommand(Test, &World, TEXT("rpg.char.resource.set c0002 health 0")).Contains(TEXT("positive")));
			Test.TestTrue(TEXT("Invalid numeric input is diagnosed"),
				ExecuteCommand(Test, &World, TEXT("rpg.char.attr.set c0002 attack 1garbage")).Contains(TEXT("finite number")));
			Test.TestEqual(TEXT("Invalid input preserves the attack base"), ASC->GetNumericAttributeBase(Attack), 125.f);
			Test.TestTrue(TEXT("The health cap is updated through the base attribute command"),
				ExecuteCommand(Test, &World, TEXT("rpg.char.attr.set c0002 maxhealth 100")).Contains(TEXT("base=100 current=100")));
			Test.TestTrue(TEXT("Resource percentage uses the effective maximum"),
				ExecuteCommand(Test, &World, TEXT("rpg.char.resource.set c0002 health 50%")).Contains(TEXT("current=50")));
			TestResourceModifiers(World, *ASC);
			Test.TestTrue(TEXT("Energy accepts zero"),
				ExecuteCommand(Test, &World, TEXT("rpg.char.resource.set c0002 energy 0")).Contains(TEXT("current=0")));
			Test.TestTrue(TEXT("A living character refuses revive"),
				ExecuteCommand(Test, &World, TEXT("rpg.char.revive c0002")).Contains(TEXT("fully downed target")));
			const FString Down = ExecuteCommand(Test, &World, TEXT("rpg.char.down c0002"));
			if (!Test.TestTrue(*FString::Printf(TEXT("Down starts the granted production ability (%s)"), *Down),
				Down.Contains(TEXT("operation pending")) || Down.Contains(TEXT("state=Down")))) { return false; }
			if (SecondCharacter->CombatComponent->IsDeathRequested())
			{
				Test.TestTrue(TEXT("Revive waits for the death transition"),
					ExecuteCommand(Test, &World, TEXT("rpg.char.revive c0002")).Contains(TEXT("state=Dying")));
			}
			return true;
		}

		void TestResourceModifiers(UWorld& World, UAbilitySystemComponent& ASC)
		{
			const FGameplayAttribute Energy = UCombatAttributeSet::GetSpiritEnergyAttribute();
			const float MaxEnergy = ASC.GetNumericAttribute(UCombatAttributeSet::GetMaxSpiritEnergyAttribute());
			const auto Multiplier = ApplyTestBonus(ASC, Energy, 2.f, EGameplayModOp::Multiplicitive);
			ExecuteCommand(Test, &World, TEXT("rpg.char.resource.set c0002 energy 50%"));
			Test.TestEqual(TEXT("Resource percentage accounts for multiplication"), ASC.GetNumericAttribute(Energy), MaxEnergy * 0.5f);
			Test.TestEqual(TEXT("The multiplier stays outside the saved base"), ASC.GetNumericAttributeBase(Energy), MaxEnergy * 0.25f);
			Test.TestTrue(TEXT("Changing the resource retains the multiplier"), ASC.RemoveActiveGameplayEffect(Multiplier));

			const auto Override = ApplyTestBonus(ASC, Energy, MaxEnergy, EGameplayModOp::Override);
			const float BeforeOverride = ASC.GetNumericAttributeBase(Energy);
			Test.TestTrue(TEXT("An overriding effect can make an effective value unreachable"),
				ExecuteCommand(Test, &World, TEXT("rpg.char.resource.set c0002 energy 0")).Contains(TEXT("Cannot reach")));
			Test.TestEqual(TEXT("An unreachable value preserves resource base"), ASC.GetNumericAttributeBase(Energy), BeforeOverride);
			Test.TestTrue(TEXT("The overriding effect remains active"), ASC.RemoveActiveGameplayEffect(Override));
		}

		void VerifyRevive(UWorld& World)
		{
			Test.TestTrue(TEXT("Revive defaults to 30% of effective max health"),
				ExecuteCommand(Test, &World, TEXT("rpg.char.attr.get c0002 health")).Contains(TEXT("current=30")));
			Test.TestTrue(TEXT("Revive clears the dead and reviving states"),
				ExecuteCommand(Test, &World, TEXT("rpg.char.attr.get c0002")).Contains(TEXT("state=Alive")));
		}

		void RunRosterCommands(UWorld& World, UCharacterSubsystem& Characters)
		{
			FCharacterSaveModule Save;
			Save.PartyMembers = { FirstId };
			Save.Roster.FindOrAdd(FirstId).bUnlocked = true;
			Save.Roster.FindOrAdd(SecondId);
			Save.Roster.FindOrAdd(BenchId);
			Save.CharacterData.Add(BenchId);
			Characters.LoadDataFrom(FInstancedStruct::Make(Save));

			Test.TestTrue(TEXT("List shows the locked recruit"),
				ExecuteCommand(Test, &World, TEXT("rpg.char.list")).Contains(TEXT("c9997  unlocked=0")));
			Test.TestTrue(TEXT("Unknown IDs are diagnosed"),
				ExecuteCommand(Test, &World, TEXT("rpg.char.unlock nonexistent")).Contains(TEXT("not in the current roster")));
			ExecuteCommand(Test, &World, TEXT("rpg.char.unlock c9997"));
			Test.TestTrue(TEXT("Unlock leaves the character on the bench"), Characters.CanJoinParty(BenchId) && !Characters.IsPartyMember(BenchId));
			ExecuteCommand(Test, &World, TEXT("rpg.char.away c9997"));
			ExecuteCommand(Test, &World, TEXT("rpg.char.lock c9997"));
			Test.TestTrue(TEXT("Lock preserves temporary leave and character data"),
				!Characters.GetCharacterRosterState(BenchId).bUnlocked && Characters.GetCharacterRosterState(BenchId).bTemporarilyAway &&
				Characters.CharacterDataMap.Contains(BenchId));
			ExecuteCommand(Test, &World, TEXT("rpg.char.unlock c9997"));
			ExecuteCommand(Test, &World, TEXT("rpg.char.return c9997"));
			ExecuteCommand(Test, &World, TEXT("rpg.char.unlock c0002"));
			Characters.AddPartyMember(SecondId);
			const FString Party = ExecuteCommand(Test, &World, TEXT("rpg.party.show"));
			Test.TestTrue(TEXT("Show distinguishes draft from committed members"),
				Party.Contains(FString::Printf(TEXT("Committed (%d max): c0000"), Characters.GetMaxPartyMembers())) &&
				Party.Contains(TEXT("Draft: c0000, c0002")));
			Test.TestTrue(TEXT("Lock refuses committed members"),
				ExecuteCommand(Test, &World, TEXT("rpg.char.lock c0000")).Contains(TEXT("Party.CharacterInParty")));
			ExecuteCommand(Test, &World, TEXT("rpg.party.require c0000 on"));
			Test.TestTrue(TEXT("A committed member can be made required"), Characters.IsPartyMemberRequired(FirstId));
			Test.TestTrue(TEXT("Set preserves required members"),
				ExecuteCommand(Test, &World, TEXT("rpg.party.set c0002")).Contains(TEXT("RequiredPartyMember")));
			Test.TestTrue(TEXT("Set rejects duplicated IDs"),
				ExecuteCommand(Test, &World, TEXT("rpg.party.set c0000 c0000")).Contains(TEXT("AlreadyInParty")));
			Test.TestTrue(TEXT("A failed set preserves both committed members and draft"),
				Characters.GetPartyMembers() == TArray<FRPGId>{ FirstId } &&
				Characters.GetPartyEditMembers() == TArray<FRPGId>{ FirstId, SecondId });
			ExecuteCommand(Test, &World, TEXT("rpg.party.require c0000 off"));
			Test.TestFalse(TEXT("The requirement can be released"), Characters.IsPartyMemberRequired(FirstId));
			Characters.RemovePartyMember(SecondId);
		}

	private:
		FAutomationTestBase& Test;
		TStrongObjectPtr<ULevelEditorPlaySettings> PlaySettings;
		TGuardValue<TSubclassOf<UGameViewportClient>> ViewportClass;
		TWeakObjectPtr<ABaseCharacter> SecondCharacter;
		TOptional<double> ReachedStateAt;
		double StartedAt = FPlatformTime::Seconds();
		int32 Step = 0;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCharacterCheatCommandsPIETest, "IronicRPG.CheatEditor.Character.PIE",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCharacterCheatCommandsPIETest::RunTest(const FString&)
{
	if (!TestFalse(TEXT("The test starts with no active PIE session"), GEditor->PlayWorld != nullptr)) { return false; }
	UWorld* EditorWorld = FAutomationEditorCommonUtils::CreateNewMap();
	if (!TestNotNull(TEXT("The test has a temporary editor map"), EditorWorld)) { return false; }
	TestTrue(TEXT("Registered commands refuse the editor world"),
		ExecuteCommand(*this, EditorWorld, TEXT("rpg.char.unlock c0000")).Contains(TEXT("requires an active Play In Editor game")));
	UClass* CommonViewport = LoadClass<UGameViewportClient>(nullptr, TEXT("/Script/CommonUI.CommonGameViewportClient"));
	if (!TestNotNull(TEXT("CommonUI viewport is available for the PIE fixture"), CommonViewport)) { return false; }
	ADD_LATENT_AUTOMATION_COMMAND(FExerciseCharacterCheats(*this, CommonViewport));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

#endif
