// Copyright Ironic Studio. All Rights Reserved.
#include "Abilities/RPGAbilitySystemComponent.h"
#include "Abilities/RPGGameplayAbility.h"
#include "UObject/StrongObjectPtr.h"

FDelegateHandle URPGAbilitySystemComponent::RegisterInputTagListener(UObject* Owner, FInputTagListener Listener, int32 Priority)
{
	if (!IsValid(Owner) || !Listener.IsBound()) { return {}; }
	FInputTagListenerEntry Entry;
	Entry.Handle = FDelegateHandle(FDelegateHandle::GenerateNewHandle);
	Entry.Owner = Owner;
	Entry.Priority = Priority;
	Entry.Listener = MoveTemp(Listener);
	const auto Handle = Entry.Handle;
	InputTagListeners.Add(MoveTemp(Entry));
	InputTagListeners.StableSort([](const auto& A, const auto& B) { return A.Priority > B.Priority; });
	return Handle;
}

FDelegateHandle URPGAbilitySystemComponent::RegisterInputEventListener(UObject* Owner, FTaggedInputEventListener Listener, int32 Priority)
{
	if (!IsValid(Owner) || !Listener.IsBound()) { return {}; }
	FInputTagListenerEntry Entry;
	Entry.Handle = FDelegateHandle(FDelegateHandle::GenerateNewHandle);
	Entry.Owner = Owner;
	Entry.Priority = Priority;
	Entry.EventListener = MoveTemp(Listener);
	const auto Handle = Entry.Handle;
	InputTagListeners.Add(MoveTemp(Entry));
	InputTagListeners.StableSort([](const auto& A, const auto& B) { return A.Priority > B.Priority; });
	return Handle;
}

void URPGAbilitySystemComponent::UnregisterInputTagListener(FDelegateHandle Handle)
{
	const auto* Found = InputTagListeners.FindByPredicate([Handle](const auto& Entry) { return Entry.Handle == Handle; });
	if (!Found) { return; }
	TStrongObjectPtr<URPGAbilitySystemComponent> Self(this);
	const auto Entry = *Found;
	InputTagListeners.RemoveAll([Handle](const auto& Item) { return Item.Handle == Handle; });
	TArray<FTaggedInputEvent> Cancelled;
	for (auto& Pair : ActiveInputEvents)
	{
		if (Pair.Value.Recipients.Remove(Handle))
		{
			auto Event = Pair.Value.Press;
			Event.Phase = ETaggedInputPhase::Cancelled;
			Cancelled.Add(Event);
		}
	}
	// Remove ownership before callbacks so reentrant registration cannot inherit an old press.
	for (const auto& Event : Cancelled)
	{
		if (Entry.Owner.IsValid() && Entry.EventListener.IsBound()) { Entry.EventListener.Execute(Event); }
	}
}

EInputRouteResult URPGAbilitySystemComponent::RouteInputTag(const FGameplayTag& InputTag)
{
	FTaggedInputEvent Event;
	Event.InputTag = InputTag;
	Event.SourceID = FGuid::NewGuid();
	Event.PressID = FGuid::NewGuid();
	const auto Result = RouteInputEvent(Event);
	Event.Phase = ETaggedInputPhase::Cancelled;
	RouteInputEvent(Event);
	return Result;
}

EInputRouteResult URPGAbilitySystemComponent::RouteInputEvent(const FTaggedInputEvent& Event)
{
	TStrongObjectPtr<URPGAbilitySystemComponent> Self(this);
	if (!Event.InputTag.IsValid() || !Event.SourceID.IsValid() || !Event.PressID.IsValid()) { return EInputRouteResult::Blocked; }
	if (Event.Phase != ETaggedInputPhase::Pressed)
	{
		if (Event.Phase != ETaggedInputPhase::Released && Event.Phase != ETaggedInputPhase::Cancelled) { return EInputRouteResult::Blocked; }
		const auto* Found = ActiveInputEvents.Find(Event.PressID);
		if (!Found || Found->Press.SourceID != Event.SourceID || Found->Press.InputTag != Event.InputTag) { return EInputRouteResult::Blocked; }
		const auto Input = *Found;
		ActiveInputEvents.Remove(Event.PressID);
		if (GameplayInputPresses.FindRef(Event.InputTag) == Event.PressID) { GameplayInputPresses.Remove(Event.InputTag); }
		ReleaseGameplayInput(Input);
		// Terminal events go only to listeners which actually observed this press, regardless of current priority.
		for (const auto Handle : Input.Recipients)
		{
			const auto* Current = InputTagListeners.FindByPredicate([Handle](const auto& Entry) { return Entry.Handle == Handle; });
			if (!Current || !Current->Owner.IsValid() || !Current->EventListener.IsBound()) { continue; }
			const auto Listener = Current->EventListener;
			Listener.Execute(Event);
		}
		return Input.Result;
	}
	if (bCancellingInputEvents || CancellingInputSources.Contains(Event.SourceID)) { return EInputRouteResult::Blocked; }
	if (const auto* Existing = ActiveInputEvents.Find(Event.PressID))
	{
		return Existing->Press.SourceID == Event.SourceID && Existing->Press.InputTag == Event.InputTag
			? Existing->Result : EInputRouteResult::Blocked;
	}
	FActiveTaggedInput Input;
	Input.Press = Event;
	ActiveInputEvents.Add(Event.PressID, Input);
	InputTagListeners.RemoveAll([](const auto& Entry) { return !Entry.Owner.IsValid(); });
	const auto Snapshot = InputTagListeners;
	EInputRouteResult Result = EInputRouteResult::PassThrough;
	for (const auto& Entry : Snapshot)
	{
		if (!Entry.Owner.IsValid() || !InputTagListeners.ContainsByPredicate(
			[&Entry](const auto& Current) { return Current.Handle == Entry.Handle; })) { continue; }
		auto* Active = ActiveInputEvents.Find(Event.PressID);
		if (!Active) { return EInputRouteResult::Blocked; }
		if (Entry.EventListener.IsBound())
		{
			Active->Recipients.Add(Entry.Handle);
			Result = Entry.EventListener.Execute(Event);
		}
		else if (Entry.Listener.IsBound()) { Result = Entry.Listener.Execute(Event.InputTag); }
		if (!ActiveInputEvents.Contains(Event.PressID)) { return EInputRouteResult::Blocked; }
		if (Result != EInputRouteResult::PassThrough) { break; }
	}
	if (auto* Active = ActiveInputEvents.Find(Event.PressID)) { Active->Result = Result; }
	return Result;
}

void URPGAbilitySystemComponent::CancelInputEvents(FGuid SourceID)
{
	if (!SourceID.IsValid() || CancellingInputSources.Contains(SourceID)) { return; }
	TStrongObjectPtr<URPGAbilitySystemComponent> Self(this);
	CancellingInputSources.Add(SourceID);
	TArray<FTaggedInputEvent> Cancelled;
	for (const auto& Pair : ActiveInputEvents)
	{
		if (Pair.Value.Press.SourceID == SourceID)
		{
			auto Event = Pair.Value.Press;
			Event.Phase = ETaggedInputPhase::Cancelled;
			Cancelled.Add(Event);
		}
	}
	for (const auto& Event : Cancelled) { RouteInputEvent(Event); }
	CancellingInputSources.Remove(SourceID);
}

void URPGAbilitySystemComponent::CancelAllInputEvents()
{
	if (bCancellingInputEvents) { return; }
	TStrongObjectPtr<URPGAbilitySystemComponent> Self(this);
	TGuardValue<bool> Guard(bCancellingInputEvents, true);
	TArray<FTaggedInputEvent> Cancelled;
	for (const auto& Pair : ActiveInputEvents)
	{
		auto Event = Pair.Value.Press;
		Event.Phase = ETaggedInputPhase::Cancelled;
		Cancelled.Add(Event);
	}
	for (const auto& Event : Cancelled) { RouteInputEvent(Event); }
	GameplayInputPresses.Reset();
}

void URPGAbilitySystemComponent::AbilityInputTagPressed(const FGameplayTag& Tag)
{
	if (!Tag.IsValid() || GameplayInputPresses.Contains(Tag) || bCancellingInputEvents || CancellingInputSources.Contains(GameplayInputSource))
	{ return; }
	FTaggedInputEvent Event;
	Event.InputTag = Tag;
	Event.SourceID = GameplayInputSource;
	Event.PressID = FGuid::NewGuid();
	GameplayInputPresses.Add(Tag, Event.PressID);
	if (RouteInputEvent(Event) == EInputRouteResult::PassThrough) { ApplyGameplayInput(Event.PressID); }
}

void URPGAbilitySystemComponent::AbilityInputTagReleased(const FGameplayTag& Tag) { EndGameplayInput(Tag, ETaggedInputPhase::Released); }
void URPGAbilitySystemComponent::AbilityInputTagCancelled(const FGameplayTag& Tag) { EndGameplayInput(Tag, ETaggedInputPhase::Cancelled); }
void URPGAbilitySystemComponent::CancelGameplayInput() { CancelInputEvents(GameplayInputSource); }

void URPGAbilitySystemComponent::EndGameplayInput(const FGameplayTag& Tag, ETaggedInputPhase Phase)
{
	const auto* Input = ActiveInputEvents.Find(GameplayInputPresses.FindRef(Tag));
	if (!Input) { return; }
	auto Event = Input->Press;
	Event.Phase = Phase;
	RouteInputEvent(Event);
}

void URPGAbilitySystemComponent::ApplyGameplayInput(FGuid PressID)
{
	auto* Input = ActiveInputEvents.Find(PressID);
	if (!Input) { return; }
	const FGameplayTag Tag = Input->Press.InputTag;
	const FRPGId* Id = EquippedAbilities.Find(Tag);
	const FAbilityData* Data = Id ? LearnedAbilities.Find(*Id) : nullptr;
	if (!Data) { return; }
	ABILITYLIST_SCOPE_LOCK();
	FGameplayAbilitySpec* Spec = FindAbilitySpecFromHandle(Data->AbilitySpecHandle);
	if (!Spec || !Spec->Ability) { return; }
	Input->GameplaySpec = Spec->Handle;
	Spec->InputPressed = true;
	if (Spec->IsActive())
	{
		const auto Instances = Spec->GetAbilityInstances();
		Input->GameplayAbility = Instances.IsEmpty() ? Spec->Ability.Get() : Instances.Last();
		AbilitySpecInputPressed(*Spec);
		return;
	}
	TGuardValue<FGuid> PressGuard(ApplyingGameplayPressID, PressID);
	const FInputActivationContext Context { Spec->Handle, Tag };
	TGuardValue<FInputActivationContext> OriginGuard(PendingInputActivation, Context);
	TryActivateAbility(Spec->Handle);
}

void URPGAbilitySystemComponent::NotifyAbilityActivated(FGameplayAbilitySpecHandle Handle, UGameplayAbility* Ability)
{
	if (auto* Input = ActiveInputEvents.Find(ApplyingGameplayPressID); Input && Input->GameplaySpec == Handle && !Input->GameplayAbility.IsValid())
	{ Input->GameplayAbility = Ability; }
	Super::NotifyAbilityActivated(Handle, Ability);
}

void URPGAbilitySystemComponent::NotifyAbilityEnded(FGameplayAbilitySpecHandle Handle, UGameplayAbility* Ability, bool bWasCancelled)
{
	bool bStillHeld = false;
	for (auto& Pair : ActiveInputEvents)
	{
		if (Pair.Value.GameplaySpec != Handle) { continue; }
		if (Pair.Value.GameplayAbility.Get() == Ability)
		{
			Pair.Value.GameplaySpec = {};
			Pair.Value.GameplayAbility.Reset();
		}
		else { bStillHeld = true; }
	}
	if (!bStillHeld)
	{
		if (auto* Spec = FindAbilitySpecFromHandle(Handle)) { Spec->InputPressed = false; }
	}
	Super::NotifyAbilityEnded(Handle, Ability, bWasCancelled);
}

void URPGAbilitySystemComponent::ReleaseGameplayInput(const FActiveTaggedInput& Input)
{
	if (!Input.GameplaySpec.IsValid()) { return; }
	for (const auto& Pair : ActiveInputEvents)
	{ if (Pair.Value.GameplaySpec == Input.GameplaySpec) { return; } }
	ABILITYLIST_SCOPE_LOCK();
	auto* Spec = FindAbilitySpecFromHandle(Input.GameplaySpec);
	if (!Spec) { return; }
	Spec->InputPressed = false;
	if (!Spec->IsActive() || !Input.GameplayAbility.IsValid()) { return; }
	if (Spec->Ability->bReplicateInputDirectly && !IsOwnerActorAuthoritative()) { ServerSetInputReleased(Spec->Handle); }
	const auto Instances = Spec->GetAbilityInstances();
	const auto ActivationInfo = Instances.IsEmpty() ? Spec->ActivationInfo : Input.GameplayAbility->GetCurrentActivationInfoRef();
	const auto Handle = Spec->Handle;
	AbilitySpecInputReleased(*Spec);
	InvokeReplicatedEvent(EAbilityGenericReplicatedEvent::InputReleased, Handle, ActivationInfo.GetActivationPredictionKey());
}

void URPGAbilitySystemComponent::EndPlay(EEndPlayReason::Type Reason)
{
	++AbilityLearnGeneration;
	CancelAllInputEvents();
	bCancellingInputEvents = true;
	InputTagListeners.Reset();
	Super::EndPlay(Reason);
}
