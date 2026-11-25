// Copyright Ironic Studio. All Rights Reserved.
#include "StateTree/MeleeContactSubsystem.h"
#include "Characters/CombatActorValidation.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/Controller.h"
#include "Characters/CombatSignalSubsystem.h"
#include "GameplayTask.h"

bool FMeleeContactSettings::IsValid() const
{
	return !bEnabled || (FMath::IsFinite(PressureDistance) && PressureDistance > 0.0f
		&& FMath::IsFinite(MaxRetreatDistance) && MaxRetreatDistance >= 0.0f
		&& FMath::IsFinite(ReleaseDelay) && ReleaseDelay >= 0.0f && ReleaseDelay <= 2.0f
		&& FMath::IsFinite(RecoverySpeed) && RecoverySpeed > 0.0f);
}

FVector FMeleeContactConstraint::LimitGoal(const FVector& Start, const FVector& Goal) const
{
	if (!bActive) { return Goal; }
	if (bHolding || !AllowsGoal(Start, Start)) { return Start; }
	FVector Offset = Goal - Origin;
	Offset.Z = 0.0f;
	if (Offset.SizeSquared() <= FMath::Square(Radius)) { return Goal; }
	const FVector Limited = Origin + Offset.GetSafeNormal() * Radius;
	return FVector(Limited.X, Limited.Y, Start.Z);
}

bool FMeleeContactConstraint::AllowsGoal(const FVector& Start, const FVector& Goal) const
{
	if (!bActive) { return true; }
	if (bHolding) { return FVector::DistSquared2D(Start, Goal) <= FMath::Square(0.1f); }
	return FVector::DistSquared2D(Goal, Origin) <= FMath::Square(Radius + 0.1f);
}

void UMeleeContactSubsystem::Prune()
{
	const double Now = GetWorld()->GetTimeSeconds();
	Attacks.RemoveAll([Now](const FAttack& Item)
	{
		return (Item.bPlayerWindow ? Item.ExpiresAt <= Now : Item.ExpiresAt < Now)
			|| !UE::IronicRPG::Combat::IsActorAvailable(Item.Attacker.Get())
			|| !UE::IronicRPG::Combat::IsActorAvailable(Item.Defender.Get()) || !Item.Controller.IsValid()
			|| Item.Controller->GetPawn() != Item.Attacker.Get()
			|| (Item.bPlayerWindow && (!Item.Owner.IsValid() || Item.Owner->GetState() != EGameplayTaskState::Active
				|| Item.Owner->GetAvatarActor() != Item.Attacker.Get()));
	});
	Contacts.RemoveAll([Now](const FContact& Item)
	{
		return !UE::IronicRPG::Combat::IsActorAvailable(Item.Defender.Get()) || Now - Item.LastPressureTime > 4.0;
	});
}

FGuid UMeleeContactSubsystem::Begin(ACharacter* Attacker, AActor* Defender, float AttackRange)
{
	Prune();
	if (!UE::IronicRPG::Combat::IsActorAvailable(Attacker) || !UE::IronicRPG::Combat::IsActorAvailable(Defender)
		|| Attacker == Defender || !Attacker->HasAuthority() || !Attacker->GetController()
		|| !FMath::IsFinite(AttackRange) || AttackRange <= 0.0f) { return FGuid(); }
	FAttack& Item = Attacks.AddDefaulted_GetRef();
	Item.Handle = FGuid::NewGuid();
	Item.Attacker = Attacker;
	Item.Defender = Defender;
	Item.Controller = Attacker->GetController();
	Item.Range = AttackRange;
	Item.ExpiresAt = GetWorld()->GetTimeSeconds() + 0.75;
	return Item.Handle;
}

bool UMeleeContactSubsystem::Refresh(FGuid Handle, bool bExecuting)
{
	Prune();
	FAttack* Item = Attacks.FindByPredicate([Handle](const FAttack& Attack) { return Attack.Handle == Handle; });
	if (!Item) { return false; }
	Item->bExecuting = bExecuting;
	Item->ExpiresAt = GetWorld()->GetTimeSeconds() + 0.75;
	return true;
}

void UMeleeContactSubsystem::End(FGuid Handle)
{
	Attacks.RemoveAll([Handle](const FAttack& Item) { return Item.Handle == Handle; });
}

FMeleeContactConstraint UMeleeContactSubsystem::Query(ACharacter* Defender, const FMeleeContactSettings& Settings)
{
	Prune();
	FMeleeContactConstraint Result;
	if (!Settings.bEnabled || !Settings.IsValid() || !UE::IronicRPG::Combat::IsActorAvailable(Defender)) { return Result; }
	const double Now = GetWorld()->GetTimeSeconds();
	bool bPressure = false;
	Contacts.RemoveAll([Now, Defender, &Settings](const FContact& Item)
	{
		return Item.Defender.Get() == Defender && Now - Item.LastPressureTime > Settings.ReleaseDelay + 2.0;
	});
	bool bHold = false;
	bool bLegacyPressure = false;
	bool bPlayerPressure = false;
	bool bPlayerHold = false;
	float PlayerHoldDuration = 0.5f;
	for (const FAttack& Attack : Attacks)
	{
		if (Attack.Defender.Get() != Defender) { continue; }
		ACharacter* Attacker = Attack.Attacker.Get();
		const float Distance = FVector::Dist2D(Attacker->GetActorLocation(), Defender->GetActorLocation());
		if (Distance > FMath::Max(Settings.PressureDistance, Attack.Range + 10.0f)) { continue; }
		FHitResult Hit;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(MeleeContactLine), false, Attacker);
		if (GetWorld()->LineTraceSingleByChannel(Hit, Attacker->GetActorLocation(), Defender->GetActorLocation(), ECC_Visibility, Params)
			&& Hit.GetActor() != Defender) { continue; }
		bPressure = true;
		if (Attack.bPlayerWindow)
		{
			bPlayerPressure = true;
			const bool bNear = Distance <= Attack.Range + 10.0f;
			bPlayerHold |= bNear;
			if (bNear) { PlayerHoldDuration = FMath::Min(PlayerHoldDuration, Attack.MaxHoldDuration); }
		}
		else
		{
			bLegacyPressure = true;
			bHold |= Attack.bExecuting || Distance <= Attack.Range + 10.0f;
		}
	}
	FContact* Contact = Contacts.FindByPredicate([Defender](const FContact& Item) { return Item.Defender.Get() == Defender; });
	if (bPressure)
	{
		if (!Contact)
		{
			Contact = &Contacts.AddDefaulted_GetRef();
			Contact->Defender = Defender;
			Contact->Origin = Defender->GetActorLocation();
		}
		Contact->LastPressureTime = Now;
		Contact->bHolding |= bHold;
		if (bLegacyPressure) { Contact->LastLegacyPressureTime = Now; }
		if (bPlayerHold && !Contact->bPlayerHoldStarted)
		{
			Contact->bPlayerHoldStarted = true;
			Contact->PlayerHoldUntil = Now + PlayerHoldDuration;
		}
	}
	if (!Contact) { return Result; }
	const double SincePressure = Now - Contact->LastPressureTime;
	Result.bActive = bPressure || SincePressure <= Settings.ReleaseDelay;
	const bool bLegacyGrace = Now - Contact->LastLegacyPressureTime <= Settings.ReleaseDelay;
	Result.bHolding = ((bLegacyPressure || bLegacyGrace) && (Contact->bHolding || !bPressure))
		|| (bPlayerPressure && Contact->bPlayerHoldStarted && Now < Contact->PlayerHoldUntil);
	Result.bRecovering = !Result.bActive && SincePressure <= Settings.ReleaseDelay + 2.0;
	Result.Origin = Contact->Origin;
	Result.Radius = Settings.MaxRetreatDistance;
	// The next encounter gets a fresh budget only after the entire recovery period has elapsed.
	if (!Result.bActive && !Result.bRecovering)
	{
		Contacts.RemoveAll([Defender](const FContact& Item) { return Item.Defender.Get() == Defender; });
	}
	return Result;
}

void UMeleeContactSubsystem::Deinitialize()
{
	if (Signals.IsValid()) { Signals->OnMeleeContactWindow.Remove(PlayerWindowHandle); }
	Signals.Reset();
	Attacks.Reset();
	Contacts.Reset();
	Super::Deinitialize();
}

void UMeleeContactSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Collection.InitializeDependency<UCombatSignalSubsystem>();
	Signals = GetWorld()->GetSubsystem<UCombatSignalSubsystem>();
	if (Signals.IsValid()) { PlayerWindowHandle = Signals->OnMeleeContactWindow.AddUObject(this, &ThisClass::OnPlayerContactWindow); }
}

void UMeleeContactSubsystem::OnPlayerContactWindow(const FMeleeContactWindow& Window)
{
	if (Window.bEnded)
	{
		Attacks.RemoveAll([&](const FAttack& Item) { return Item.Handle == Window.Handle && Item.Owner == Window.Owner; });
		return;
	}
	ACharacter* Attacker = Window.Attacker.Get();
	AActor* Defender = Window.Defender.Get();
	const double Now = GetWorld()->GetTimeSeconds();
	if (!Window.Handle.IsValid() || !Window.Owner.IsValid() || Window.Owner->GetState() != EGameplayTaskState::Active
		|| !UE::IronicRPG::Combat::IsActorAvailable(Attacker) || !UE::IronicRPG::Combat::IsActorAvailable(Defender)
		|| !Attacker->HasAuthority() || !Attacker->GetController() || !Attacker->GetController()->IsPlayerController()
		|| Attacker == Defender || Attacker->GetWorld() != GetWorld() || Defender->GetWorld() != GetWorld()
		|| !FMath::IsFinite(Window.Range) || Window.Range <= 0.0f
		|| !FMath::IsFinite(Window.MaxHoldDuration) || Window.MaxHoldDuration <= 0.0f || Window.MaxHoldDuration > 0.5f
		|| !FMath::IsFinite(Window.EndsAt) || Window.EndsAt <= Now || Window.EndsAt > Now + 1.01) { return; }
	Prune();
	// Repeated begin facts cannot extend a lease's hard deadline.
	if (Attacks.ContainsByPredicate([&](const FAttack& Item) { return Item.Handle == Window.Handle; })) { return; }
	FAttack& Attack = Attacks.AddDefaulted_GetRef();
	Attack.Handle = Window.Handle;
	Attack.Attacker = Attacker;
	Attack.Defender = Defender;
	Attack.Controller = Attacker->GetController();
	Attack.Range = Window.Range;
	Attack.ExpiresAt = Window.EndsAt;
	Attack.bPlayerWindow = true;
	Attack.Owner = Window.Owner;
	Attack.MaxHoldDuration = Window.MaxHoldDuration;
}
