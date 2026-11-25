// Copyright Ironic Studio. All Rights Reserved.
#include "Characters/Components/CombatComponent.h"
#include "Abilities/GameplayAbility.h"
#include "AbilitySystemComponent.h"
#include "GameFramework/Actor.h"

struct FCombatTokenState
{
	struct FIncoming
	{
		TWeakObjectPtr<UCombatComponent> Attacker;
		int32 Cost = 0;
	};
	struct FOwned
	{
		FAttackTokenHandle Handle;
		TWeakObjectPtr<UAbilitySystemComponent> ASC;
		FGameplayAbilitySpecHandle Spec;
		TWeakObjectPtr<UGameplayAbility> Ability;
		FDelegateHandle Activated;
		FDelegateHandle Ended;
	};
	TMap<FGuid, FIncoming> Incoming;
	TMap<FGuid, FOwned> Owned;
	int32 LegacyReserved = 0;
};

bool UCombatComponent::RequestExitCombat()
{
	AActor* Owner = GetOwner();
	if (!Owner || !Owner->HasAuthority()) { return false; }
	if (!bInCombat) { OnCombatExitRequested.Broadcast(); return false; }
	bInCombat = false;
	if (TokenState)
	{
		TArray<FAttackTokenHandle> Prepared;
		for (const auto& Pair : TokenState->Owned) { Prepared.Add(Pair.Value.Handle); }
		for (FAttackTokenHandle& Handle : Prepared) { ReleaseAttackTokens(Handle); }
	}
	// Target-side capacity and active GAS reservations survive combat-state changes.
	OnCombatExitRequested.Broadcast();
	OnCombatStateChanged.Broadcast(false);
	return true;
}

void UCombatComponent::OnRegister()
{
	Super::OnRegister();
	if (AActor* Owner = GetOwner()) { Owner->OnDestroyed.AddUniqueDynamic(this, &UCombatComponent::HandleTokenOwnerDestroyed); }
	RefreshCombatTokens();
}

void UCombatComponent::OnUnregister()
{
	OnCombatExitRequested.Broadcast();
	ClearAttackTokens();
	if (AActor* Owner = GetOwner()) { Owner->OnDestroyed.RemoveDynamic(this, &UCombatComponent::HandleTokenOwnerDestroyed); }
	Super::OnUnregister();
}

void UCombatComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	ClearAttackTokens();
	Super::EndPlay(EndPlayReason);
}

void UCombatComponent::HandleTokenOwnerDestroyed(AActor* DestroyedActor) { ClearAttackTokens(); }

int32 UCombatComponent::GetAvailableCombatTokens() const
{
	int64 Used = TokenState ? TokenState->LegacyReserved : 0;
	if (TokenState)
	{
		for (const auto& Pair : TokenState->Incoming)
		{
			if (Pair.Value.Attacker.IsValid()) { Used += Pair.Value.Cost; }
		}
	}
	return static_cast<int32>(FMath::Max<int64>(0, static_cast<int64>(MaxCombatTokensAmount) - Used));
}

void UCombatComponent::RefreshCombatTokens() { CombatTokensAmount = GetAvailableCombatTokens(); }

bool UCombatComponent::CanAcquireAttackTokens(AActor* Target, int32 Cost) const
{
	const AActor* Owner = GetOwner();
	const UCombatComponent* Pool = IsValid(Target) ? Target->FindComponentByClass<UCombatComponent>() : nullptr;
	return IsRegistered() && Owner && Owner->HasAuthority() && !Owner->IsActorBeingDestroyed() && !bDeathRequested && !IsCharacterDead()
		&& Target != Owner && Pool && Pool->IsRegistered() && Target->HasAuthority() && !Target->IsActorBeingDestroyed()
		&& Owner->GetWorld() == Target->GetWorld()
		&& !Pool->bDeathRequested && !Pool->IsCharacterDead() && Cost > 0 && Cost <= Pool->GetAvailableCombatTokens()
		&& (!TokenState || TokenState->Owned.IsEmpty());
}

bool UCombatComponent::TryAcquireAttackTokens(AActor* Target, int32 Cost, FAttackTokenHandle& OutHandle)
{
	// Keep live capabilities intact, but allow copies of automatically released
	// reservations to be reused as the output of the next request.
	if (UCombatComponent* ExistingPool = OutHandle.Pool.Get())
	{
		if (ExistingPool->TokenState && ExistingPool->TokenState->Incoming.Contains(OutHandle.Id)) { return false; }
	}
	if (!CanAcquireAttackTokens(Target, Cost)) { return false; }
	UCombatComponent* Pool = Target->FindComponentByClass<UCombatComponent>();
	if (!TokenState) { TokenState = MakeShared<FCombatTokenState>(); }
	if (!Pool->TokenState) { Pool->TokenState = MakeShared<FCombatTokenState>(); }
	OutHandle.Pool = Pool;
	OutHandle.Id = FGuid::NewGuid();
	Pool->TokenState->Incoming.Add(OutHandle.Id, { this, Cost });
	FCombatTokenState::FOwned Owned;
	Owned.Handle = OutHandle;
	TokenState->Owned.Add(OutHandle.Id, MoveTemp(Owned));
	Pool->RefreshCombatTokens();
	return true;
}

bool UCombatComponent::ReleaseAttackTokens(FAttackTokenHandle& Handle)
{
	if (!ReleaseOwnedAttackToken(Handle, false)) { return false; }
	Handle = {};
	return true;
}

bool UCombatComponent::ReleaseOwnedAttackToken(const FAttackTokenHandle& Handle, bool bForce)
{
	if (!GetOwner() || !GetOwner()->HasAuthority() || !TokenState) { return false; }
	const FCombatTokenState::FOwned* Existing = TokenState->Owned.Find(Handle.Id);
	if (!Existing || Existing->Handle.Pool != Handle.Pool) { return false; }
	const FGameplayAbilitySpec* Spec = Existing->ASC.IsValid() ? Existing->ASC->FindAbilitySpecFromHandle(Existing->Spec) : nullptr;
	if (!bForce && ((Existing->Ability.IsValid() && Existing->Ability->IsActive()) || (Spec && Spec->IsActive()))) { return false; }
	const FCombatTokenState::FOwned Owned = *Existing;
	TokenState->Owned.Remove(Handle.Id);
	if (UAbilitySystemComponent* ASC = Owned.ASC.Get())
	{
		ASC->AbilityActivatedCallbacks.Remove(Owned.Activated);
		ASC->OnAbilityEnded.Remove(Owned.Ended);
	}
	if (UCombatComponent* Pool = Handle.Pool.Get())
	{
		if (Pool->TokenState)
		{
			const FCombatTokenState::FIncoming* Incoming = Pool->TokenState->Incoming.Find(Handle.Id);
			if (Incoming && Incoming->Attacker.Get() == this) { Pool->TokenState->Incoming.Remove(Handle.Id); }
		}
		Pool->RefreshCombatTokens();
	}
	return true;
}

bool UCombatComponent::BindAttackTokenToAbility(const FAttackTokenHandle& Handle, UAbilitySystemComponent& ASC,
	FGameplayAbilitySpecHandle SpecHandle)
{
	FCombatTokenState::FOwned* Owned = TokenState ? TokenState->Owned.Find(Handle.Id) : nullptr;
	const FGameplayAbilitySpec* Spec = ASC.FindAbilitySpecFromHandle(SpecHandle);
	if (!GetOwner() || !GetOwner()->HasAuthority() || !Owned || Owned->Handle.Pool != Handle.Pool || Owned->ASC.IsValid()
		|| !ASC.IsRegistered() || ASC.GetAvatarActor() != GetOwner() || !Spec || Spec->IsActive()) { return false; }
	Owned->ASC = &ASC;
	Owned->Spec = SpecHandle;
	const TWeakObjectPtr<UCombatComponent> WeakThis(this);
	const FGuid Id = Handle.Id;
	Owned->Activated = ASC.AbilityActivatedCallbacks.AddLambda([WeakThis, Id](UGameplayAbility* Ability)
	{
		UCombatComponent* Self = WeakThis.Get();
		FCombatTokenState::FOwned* State = Self && Self->TokenState ? Self->TokenState->Owned.Find(Id) : nullptr;
		if (State && Ability && Ability->GetCurrentAbilitySpecHandle() == State->Spec && !State->Ability.IsValid())
		{
			State->Ability = Ability;
		}
	});
	Owned->Ended = ASC.OnAbilityEnded.AddLambda([WeakThis, Id](const FAbilityEndedData& End)
	{
		UCombatComponent* Self = WeakThis.Get();
		const FCombatTokenState::FOwned* State = Self && Self->TokenState ? Self->TokenState->Owned.Find(Id) : nullptr;
		if (State && State->Spec == End.AbilitySpecHandle && State->Ability.Get() == End.AbilityThatEnded)
		{
			const FAttackTokenHandle Reservation = State->Handle;
			Self->ReleaseOwnedAttackToken(Reservation, true);
		}
	});
	return true;
}

void UCombatComponent::ClearAttackTokens()
{
	if (!TokenState) { return; }
	TArray<FAttackTokenHandle> Handles;
	for (const auto& Pair : TokenState->Owned) { Handles.Add(Pair.Value.Handle); }
	for (const FAttackTokenHandle& Handle : Handles) { ReleaseOwnedAttackToken(Handle, true); }
	const auto Incoming = TokenState->Incoming;
	TokenState->Incoming.Reset();
	for (const auto& Pair : Incoming)
	{
		if (UCombatComponent* Attacker = Pair.Value.Attacker.Get())
		{
			FAttackTokenHandle Handle;
			Handle.Pool = this;
			Handle.Id = Pair.Key;
			Attacker->ReleaseOwnedAttackToken(Handle, true);
		}
	}
	TokenState->LegacyReserved = 0;
	RefreshCombatTokens();
}

bool UCombatComponent::ReserveCombatTokens(int32 Amount)
{
	if (!GetOwner() || !GetOwner()->HasAuthority() || bDeathRequested || IsCharacterDead()
		|| Amount <= 0 || Amount > GetAvailableCombatTokens()) { return false; }
	if (!TokenState) { TokenState = MakeShared<FCombatTokenState>(); }
	TokenState->LegacyReserved += Amount;
	RefreshCombatTokens();
	return true;
}

bool UCombatComponent::RetrunCombatTokens(int32 Amount)
{
	if (!GetOwner() || !GetOwner()->HasAuthority() || !TokenState || Amount <= 0 || Amount > TokenState->LegacyReserved) { return false; }
	TokenState->LegacyReserved -= Amount;
	RefreshCombatTokens();
	return true;
}
