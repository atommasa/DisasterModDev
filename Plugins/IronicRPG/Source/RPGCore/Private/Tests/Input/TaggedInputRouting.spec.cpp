// Copyright Ironic Studio. All Rights Reserved.
#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "Characters/Components/CharacterAbilitySystemComponent.h"
#include "Tests/Abilities/AbilityQueryTestTypes.h"
#include "Controllers/RPGPlayerController.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "UObject/UnrealType.h"

namespace TaggedInputTests
{
	UE_DEFINE_GAMEPLAY_TAG_STATIC(InputTag, "Input.Test.Events.First");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(SecondTag, "Input.Test.Events.Second");
	struct FFixture
	{
		UWorld* World;
		AActor* Owner;
		ABaseCharacter* Avatar;
		URPGAbilitySystemComponent* ASC;
	public:
		FFixture()
		{
			const auto Values = UWorld::InitializationValues().AllowAudioPlayback(false).CreatePhysicsScene(true)
				.CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false).CreateFXSystem(false);
			World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &Values);
			GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
			Owner = World->SpawnActor<AActor>();
			Avatar = World->SpawnActor<ABaseCharacter>();
			ASC = NewObject<URPGAbilitySystemComponent>(Owner);
			Owner->AddInstanceComponent(ASC);
			ASC->RegisterComponent();
			ASC->InitAbilityActorInfo(Owner, Avatar);
		}
		~FFixture()
		{
			ASC->CancelAllInputEvents();
			ASC->CancelAllAbilities();
			World->DestroyWorld(false);
			GEngine->DestroyWorldContext(World);
		}
		FGameplayAbilitySpecHandle Grant(int32 Index, FGameplayTag Tag = InputTag)
		{
			const FRPGId Id(FName(*FString::Printf(TEXT("a9850%02d"), Index)));
			auto* Asset = NewObject<UAbilityAsset>(ASC);
			const auto Handle = ASC->GiveAbility(FGameplayAbilitySpec(UAbilityQueryActorAbility::StaticClass(), 1, INDEX_NONE, Asset));
			FAbilityData Data(Id, 1, false);
			Data.AbilityAsset = Asset;
			Data.AbilitySpecHandle = Handle;
			FindFProperty<FMapProperty>(ASC->GetClass(), TEXT("LearnedAbilities"))
				->ContainerPtrToValuePtr<TMap<FRPGId, FAbilityData>>(ASC)->Add(Id, Data);
			ASC->EquipAbilityById(Id, Tag);
			return Handle;
		}
	};
	FTaggedInputEvent Press(FGuid Source = FGuid::NewGuid())
	{
		FTaggedInputEvent Event;
		Event.InputTag = InputTag;
		Event.SourceID = Source;
		Event.PressID = FGuid::NewGuid();
		return Event;
	}
	FTaggedInputEvent Terminal(FTaggedInputEvent Event, ETaggedInputPhase Phase = ETaggedInputPhase::Released)
	{ Event.Phase = Phase; return Event; }
}
using namespace TaggedInputTests;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTaggedInputPairingTest, "IronicRPG.RPGCore.InputEvents.PairingPriorityAndIdentity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FTaggedInputPairingTest::RunTest(const FString&)
{
	FFixture F;
	TArray<ETaggedInputPhase> First, Second;
	int32 Hidden = 0, NewCalls = 0;
	F.ASC->RegisterInputEventListener(F.Owner, FTaggedInputEventListener::CreateLambda([&](const auto& Event)
	{ First.Add(Event.Phase); return EInputRouteResult::PassThrough; }), 30);
	F.ASC->RegisterInputEventListener(F.Owner, FTaggedInputEventListener::CreateLambda([&](const auto& Event)
	{ Second.Add(Event.Phase); return EInputRouteResult::Consumed; }), 20);
	F.ASC->RegisterInputTagListener(F.Owner, FInputTagListener::CreateLambda([&](const auto&)
	{ ++Hidden; return EInputRouteResult::PassThrough; }), 10);
	const auto Event = Press();
	TestEqual(TEXT("Priority consumer accepts press"), F.ASC->RouteInputEvent(Event), EInputRouteResult::Consumed);
	F.ASC->RouteInputEvent(Event);
	TestEqual(TEXT("Duplicate press cannot repeat"), First.Num(), 1);
	auto Wrong = Terminal(Event);
	Wrong.SourceID = FGuid::NewGuid();
	F.ASC->RouteInputEvent(Wrong);
	Wrong = Terminal(Event);
	Wrong.InputTag = SecondTag;
	F.ASC->RouteInputEvent(Wrong);
	TestEqual(TEXT("Wrong source or tag cannot close another press"), Second.Num(), 1);
	F.ASC->RegisterInputEventListener(F.Owner, FTaggedInputEventListener::CreateLambda([&](const auto&)
	{ ++NewCalls; return EInputRouteResult::Blocked; }), 1000);
	F.ASC->RouteInputEvent(Terminal(Event));
	TestEqual(TEXT("New owner never receives an unpaired release"), NewCalls, 0);
	TestEqual(TEXT("Observed release is delivered exactly once"), Second.Num(), 2);
	TestEqual(TEXT("Actual release phase"), Second.Last(), ETaggedInputPhase::Released);
	TestEqual(TEXT("Legacy lower priority input never leaked"), Hidden, 0);
	F.ASC->RouteInputEvent(Terminal(Event));
	TestEqual(TEXT("Terminal is idempotent"), First.Num(), 2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTaggedInputScopeTest, "IronicRPG.RPGCore.InputEvents.ScopeCancellationAndMutation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FTaggedInputScopeTest::RunTest(const FString&)
{
	FFixture F;
	TArray<FTaggedInputEvent> Seen;
	const auto Source = FGuid::NewGuid();
	EInputRouteResult Reentrant = EInputRouteResult::PassThrough;
	const auto Handle = F.ASC->RegisterInputEventListener(F.Owner, FTaggedInputEventListener::CreateLambda([&](const auto& Event)
	{
		Seen.Add(Event);
		if (Event.Phase == ETaggedInputPhase::Cancelled) { Reentrant = F.ASC->RouteInputEvent(Press(Event.SourceID)); }
		return EInputRouteResult::Consumed;
	}));
	const auto First = Press(Source), Other = Press();
	F.ASC->RouteInputEvent(First);
	F.ASC->RouteInputEvent(Other);
	F.ASC->CancelInputEvents(Source);
	TestEqual(TEXT("Source cancel leaves another source open"), Seen.Num(), 3);
	TestTrue(TEXT("Cancellation retains press identity"), Seen.Last().PressID == First.PressID);
	TestEqual(TEXT("Cancelling source cannot restart itself"), Reentrant, EInputRouteResult::Blocked);
	F.ASC->UnregisterInputEventListener(Handle);
	TestEqual(TEXT("Unregister pairs the remaining observed press"), Seen.Num(), 4);
	F.ASC->RouteInputEvent(Terminal(Other));
	TestEqual(TEXT("Removed listener cannot receive another terminal"), Seen.Num(), 4);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTaggedInputGameplayTest, "IronicRPG.RPGCore.InputEvents.GameplayFallbackAndLegacy",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FTaggedInputGameplayTest::RunTest(const FString&)
{
	FFixture F;
	const auto Spec = F.Grant(1);
	int32 Legacy = 0;
	const auto Handle = F.ASC->RegisterInputTagListener(F.Owner, FInputTagListener::CreateLambda([&](const auto&)
	{ ++Legacy; return EInputRouteResult::Consumed; }), 100);
	F.ASC->AbilityInputTagPressed(InputTag);
	F.ASC->AbilityInputTagPressed(InputTag);
	TestEqual(TEXT("Repeated down is not another press"), Legacy, 1);
	TestFalse(TEXT("Consumed press never activates GAS"), F.ASC->FindAbilitySpecFromHandle(Spec)->IsActive());
	F.ASC->AbilityInputTagReleased(InputTag);
	TestEqual(TEXT("Legacy Combo listener never sees release"), Legacy, 1);
	F.ASC->UnregisterInputTagListener(Handle);
	const auto External = Press();
	F.ASC->RouteInputEvent(External);
	TestFalse(TEXT("External capture routing has no gameplay fallback"), F.ASC->FindAbilitySpecFromHandle(Spec)->IsActive());
	F.ASC->RouteInputEvent(Terminal(External));
	F.ASC->AbilityInputTagPressed(InputTag);
	TestTrue(TEXT("Unconsumed gameplay press activates GAS"), F.ASC->FindAbilitySpecFromHandle(Spec)->IsActive());
	TestTrue(TEXT("GAS is held"), F.ASC->FindAbilitySpecFromHandle(Spec)->InputPressed);
	F.ASC->AbilityInputTagReleased(InputTag);
	TestFalse(TEXT("Matching release clears hold"), F.ASC->FindAbilitySpecFromHandle(Spec)->InputPressed);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTaggedInputEquipmentTest, "IronicRPG.RPGCore.InputEvents.ReleaseUsesOriginalSpec",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FTaggedInputEquipmentTest::RunTest(const FString&)
{
	FFixture F;
	const auto Original = F.Grant(2);
	TArray<ETaggedInputPhase> Phases;
	F.ASC->RegisterInputEventListener(F.Owner, FTaggedInputEventListener::CreateLambda([&](const auto& Event)
	{ Phases.Add(Event.Phase); return EInputRouteResult::PassThrough; }));
	F.ASC->AbilityInputTagPressed(InputTag);
	F.ASC->UnequipAbilityByInputId(InputTag);
	const auto Replacement = F.Grant(3);
	int32 NewCalls = 0;
	F.ASC->RegisterInputEventListener(F.Owner, FTaggedInputEventListener::CreateLambda([&](const auto&)
	{ ++NewCalls; return EInputRouteResult::Blocked; }), 1000);
	F.ASC->AbilityInputTagReleased(InputTag);
	TestFalse(TEXT("Rebinding cannot strand original skill"), F.ASC->FindAbilitySpecFromHandle(Original)->InputPressed);
	TestFalse(TEXT("Rebinding cannot activate replacement skill"), F.ASC->FindAbilitySpecFromHandle(Replacement)->IsActive());
	TestEqual(TEXT("New QTE-style listener cannot steal release"), NewCalls, 0);
	TestEqual(TEXT("Original listener gets release"), Phases.Last(), ETaggedInputPhase::Released);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTaggedInputMultiHoldTest, "IronicRPG.RPGCore.InputEvents.MultipleInputsAndActivationReuse",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FTaggedInputMultiHoldTest::RunTest(const FString&)
{
	FFixture F;
	const auto Handle = F.Grant(4);
	F.ASC->EquipAbilityById(FRPGId(FName(TEXT("a985004"))), SecondTag);
	F.ASC->AbilityInputTagPressed(InputTag);
	F.ASC->AbilityInputTagPressed(SecondTag);
	F.ASC->AbilityInputTagReleased(InputTag);
	TestTrue(TEXT("Remaining source keeps skill held"), F.ASC->FindAbilitySpecFromHandle(Handle)->InputPressed);
	F.ASC->AbilityInputTagReleased(SecondTag);
	TestFalse(TEXT("Last matching release clears skill"), F.ASC->FindAbilitySpecFromHandle(Handle)->InputPressed);
	F.ASC->AbilityInputTagPressed(InputTag);
	F.ASC->CancelAllAbilities();
	F.ASC->TryActivateAbility(Handle);
	const auto* Spec = F.ASC->FindAbilitySpecFromHandle(Handle);
	int32 Released = 0;
	const auto Key = Spec->GetPrimaryInstance()->GetCurrentActivationInfoRef().GetActivationPredictionKey();
	F.ASC->AbilityReplicatedEventDelegate(EAbilityGenericReplicatedEvent::InputReleased, Handle, Key).AddLambda([&] { ++Released; });
	F.ASC->AbilityInputTagReleased(InputTag);
	TestEqual(TEXT("Old held key cannot release a later activation"), Released, 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTaggedInputLifetimeTest, "IronicRPG.RPGCore.InputEvents.AvatarReplacementAndFlush",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FTaggedInputLifetimeTest::RunTest(const FString&)
{
	FFixture F;
	int32 Cancelled = 0;
	const auto Listener = FTaggedInputEventListener::CreateLambda([&](const auto& Event)
	{ if (Event.Phase == ETaggedInputPhase::Cancelled) { ++Cancelled; } return EInputRouteResult::PassThrough; });
	F.ASC->RegisterInputEventListener(F.Owner, Listener);
	F.ASC->AbilityInputTagPressed(InputTag);
	F.ASC->InitAbilityActorInfo(F.Owner, F.Avatar);
	TestEqual(TEXT("Reinitialization cancels old input"), Cancelled, 1);
	F.ASC->AbilityInputTagPressed(InputTag);
	F.ASC->ClearActorInfo();
	TestEqual(TEXT("Clear actor info cancels input"), Cancelled, 2);
	auto* PC = F.World->SpawnActor<ARPGPlayerController>();
	auto* Pawn = F.World->SpawnActor<APawn>();
	PC->Possess(Pawn);
	auto* ASC = NewObject<URPGAbilitySystemComponent>(Pawn);
	Pawn->AddInstanceComponent(ASC);
	ASC->RegisterComponent();
	ASC->InitAbilityActorInfo(Pawn, Pawn);
	ASC->RegisterInputEventListener(PC, Listener);
	ASC->AbilityInputTagPressed(InputTag);
	PC->SetControlMode(ERPGControlMode::UI);
	TestEqual(TEXT("Mode flush cancels the press"), Cancelled, 3);
	ASC->AbilityInputTagPressed(InputTag);
	PC->UnPossess();
	TestEqual(TEXT("Unpossess cancels old pawn input"), Cancelled, 4);
	return true;
}
#endif
