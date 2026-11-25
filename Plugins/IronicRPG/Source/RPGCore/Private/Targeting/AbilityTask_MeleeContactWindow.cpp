// Copyright Ironic Studio. All Rights Reserved.
#include "Targeting/AbilityTask_MeleeContactWindow.h"
#include "Targeting/CombatTargetingLibrary.h"
#include "Targeting/CombatTargetingProfile.h"
#include "Characters/CombatActorValidation.h"
#include "Abilities/GameplayAbility.h"
#include "AbilitySystemComponent.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/Controller.h"

UAbilityTask_MeleeContactWindow::UAbilityTask_MeleeContactWindow(const FObjectInitializer& Initializer) : Super(Initializer)
{
	bTickingTask = true;
}

UAbilityTask_MeleeContactWindow* UAbilityTask_MeleeContactWindow::Create(UGameplayAbility* Owner, AActor* Target,
	const UCombatTargetingProfile* InProfile, const FAbilityApproachAssistSettings& InSettings)
{
	auto* Task = NewAbilityTask<UAbilityTask_MeleeContactWindow>(Owner);
	Task->Window.Defender = Target;
	Task->Profile = InProfile;
	Task->Settings = InSettings;
	return Task;
}

bool UAbilityTask_MeleeContactWindow::IsContactValid() const
{
	ACharacter* Attacker = Window.Attacker.Get();
	if (!Ability || !Ability->IsActive() || !Attacker || Ability->GetAvatarActorFromActorInfo() != Attacker
		|| Attacker->GetController() != Controller.Get() || !Controller.IsValid() || !Controller->IsPlayerController()
		|| !Attacker->HasAuthority() || !UE::IronicRPG::Combat::IsActorAvailable(Attacker)) { return false; }
	FCombatTargetingContext Context;
	Context.SourceActor = Attacker;
	Context.QueryOrigin = Attacker->GetActorLocation();
	Context.ExplicitCandidates = { Window.Defender.Get() };
	return UCombatTargetingLibrary::ValidateTargetEligibility(Profile, Context, Window.Defender.Get());
}

void UAbilityTask_MeleeContactWindow::Activate()
{
	Super::Activate();
	ACharacter* Attacker = Ability ? Cast<ACharacter>(Ability->GetAvatarActorFromActorInfo()) : nullptr;
	Window.Attacker = Attacker;
	Controller = Attacker ? Attacker->GetController() : nullptr;
	const ACharacter* Defender = Cast<ACharacter>(Window.Defender.Get());
	if (!Settings.bEnabled || !Settings.bCoordinateMeleeContact || !Settings.IsConfigurationValid() || !Defender
		|| !FMath::IsFinite(Settings.ContactWindowDuration) || Settings.ContactWindowDuration <= 0.0f || Settings.ContactWindowDuration > 1.0f
		|| !FMath::IsFinite(Settings.ContactHoldDuration) || Settings.ContactHoldDuration <= 0.0f || Settings.ContactHoldDuration > 0.5f
		|| !IsContactValid()) { EndTask(); return; }
	Signals = Attacker->GetWorld()->GetSubsystem<UCombatSignalSubsystem>();
	if (!Signals.IsValid()) { EndTask(); return; }
	Window.Handle = FGuid::NewGuid();
	Window.Owner = this;
	Window.Range = Attacker->GetCapsuleComponent()->GetScaledCapsuleRadius() + Defender->GetCapsuleComponent()->GetScaledCapsuleRadius()
		+ Settings.DesiredSurfaceGap + Settings.ArrivalTolerance;
	Window.Range = FMath::Min(Window.Range, Profile->AcquisitionRange);
	Window.MaxHoldDuration = Settings.ContactHoldDuration;
	Window.EndsAt = GetWorld()->GetTimeSeconds() + Settings.ContactWindowDuration;
	if (Settings.StopEventTag.IsValid() && AbilitySystemComponent.IsValid())
	{
		StopEventHandle = AbilitySystemComponent->GenericGameplayEventCallbacks.FindOrAdd(Settings.StopEventTag)
			.AddUObject(this, &ThisClass::OnStopEvent);
	}
	bPublished = true;
	Signals->OnMeleeContactWindow.Broadcast(Window);
}

void UAbilityTask_MeleeContactWindow::TickTask(float DeltaTime)
{
	Super::TickTask(DeltaTime);
	if (!FMath::IsFinite(DeltaTime) || DeltaTime < 0.0f) { EndTask(); return; }
	Elapsed += DeltaTime;
	if (!IsContactValid() || Elapsed >= Settings.ContactWindowDuration || GetWorld()->GetTimeSeconds() >= Window.EndsAt) { EndTask(); }
}

void UAbilityTask_MeleeContactWindow::OnStopEvent(const FGameplayEventData* Payload) { EndTask(); }

void UAbilityTask_MeleeContactWindow::OnDestroy(bool bAbilityEnded)
{
	if (AbilitySystemComponent.IsValid() && Settings.StopEventTag.IsValid())
	{
		if (auto* Event = AbilitySystemComponent->GenericGameplayEventCallbacks.Find(Settings.StopEventTag)) { Event->Remove(StopEventHandle); }
	}
	if (bPublished && Signals.IsValid())
	{
		bPublished = false;
		Window.bEnded = true;
		Signals->OnMeleeContactWindow.Broadcast(Window);
	}
	Super::OnDestroy(bAbilityEnded);
}

void UAbilityTask_MeleeContactWindow::ObserveHitWindow(UObject* Notify)
{
	HitWindowNotify = Notify;
}

void UAbilityTask_MeleeContactWindow::EndHitWindow(UObject* Notify)
{
	// A retiring montage may emit an old end after the next phase has already started.
	if (Notify && HitWindowNotify.Get() == Notify) { EndTask(); }
}
