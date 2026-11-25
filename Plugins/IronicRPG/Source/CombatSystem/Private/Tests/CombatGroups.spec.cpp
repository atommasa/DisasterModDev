// Copyright Ironic Studio. All Rights Reserved.
#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "Tests/CombatGroupTestTypes.h"
#include "CombatSubsystem.h"
#include "Characters/CombatSignalSubsystem.h"
#include "Characters/Components/CombatComponent.h"
#include "Characters/Components/CharacterStandbyComponent.h"
#include "Characters/Components/RPGCharacterMovementComponent.h"
#include "Characters/Attributes/RPGAttributeSet.h"
#include "Controllers/RPGAIController.h"
#include "Controllers/RPGPlayerController.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "UObject/StrongObjectPtr.h"
#include "CharacterSubsystem.h"
#include "UObject/UnrealType.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCombatGroupsTest, "IronicRPG.CombatSystem.Groups.Relationships",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCombatGroupsTest::RunTest(const FString& Parameters)
{
	TStrongObjectPtr<UGameInstance> Game(NewObject<UGameInstance>(GEngine));
	Game->InitializeStandalone(FName(*FGuid::NewGuid().ToString()));
	UWorld* World = Game->GetWorld();
	World->SetGameMode(FURL());
	const auto Spawn = [&](const TCHAR* Tag)
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		auto* Actor = World->SpawnActor<ACombatGroupTestCharacter>(Params);
		Actor->TestDefaultTeamTag = FGameplayTag::RequestGameplayTag(Tag);
		Actor->SetTeamTag(Actor->TestDefaultTeamTag);
		return Actor;
	};
	ACombatGroupTestCharacter* A = Spawn(TEXT("Team.Ally"));
	ACombatGroupTestCharacter* B = Spawn(TEXT("Team.Ally"));
	ACombatGroupTestCharacter* Support = Spawn(TEXT("Team.Ally"));
	ACombatGroupTestCharacter* X = Spawn(TEXT("Team.Enemy"));
	ACombatGroupTestCharacter* Y = Spawn(TEXT("Team.Enemy"));
	ACombatGroupTestCharacter* Unrelated = Spawn(TEXT("Team.Enemy"));
	World->InitializeActorsForPlay(FURL());
	World->BeginPlay();
	UCombatSubsystem* Groups = World->GetSubsystem<UCombatSubsystem>();
	TestNotNull(TEXT("World creates combat subsystem"), Groups);
	UCombatSignalSubsystem* Signals = World->GetSubsystem<UCombatSignalSubsystem>();
	int32 Declarations = 0;
	const FDelegateHandle DeclarationHandle = Signals->OnSignal.AddLambda([&](ECombatSignalKind Kind, AActor* Source, AActor* Target)
	{
		if (Kind == ECombatSignalKind::EngagementStarted)
		{
			++Declarations;
			TestTrue(TEXT("The declaration is published after group data is committed"), Signals->QueryCombatOpponents(Source).Contains(Target));
		}
	});
	TStrongObjectPtr<UCombatGroupTestListener> Listener(NewObject<UCombatGroupTestListener>());
	Groups->OnCombatGroupsChanged.AddDynamic(Listener.Get(), &UCombatGroupTestListener::HandleChanged);
	TestFalse(TEXT("Support cannot invent an encounter"), Groups->JoinCombatWith(Support, A));
	TestFalse(TEXT("Self cannot be an opponent"), Groups->RegisterEngagement(A, A));
	TestFalse(TEXT("Friendly fire does not create an encounter"), Groups->RegisterEngagement(A, B));
	TestFalse(TEXT("Invalid actor rejected"), Groups->RegisterEngagement(nullptr, X));
	TestTrue(TEXT("Explicit hostile registration succeeds"), Groups->RegisterEngagement(A, X));
	TestEqual(TEXT("A new hostile relationship publishes one declaration"), Declarations, 1);
	TestEqual(TEXT("A committed graph change sends one Blueprint notification"), Listener->Notifications, 1);
	const FGuid First = Groups->GetCombatGroupId(A);
	TestTrue(TEXT("Group has an opaque identity"), First.IsValid());
	TestEqual(TEXT("Both opponents share the group"), Groups->GetCombatGroupId(X), First);
	TestTrue(TEXT("Duplicate reversed registration is idempotent"), Groups->RegisterEngagement(X, A));
	TestEqual(TEXT("Duplicate registration does not recursively redeclare combat"), Declarations, 1);
	TestEqual(TEXT("Duplicate facts do not send redundant notifications"), Listener->Notifications, 1);
	TestEqual(TEXT("Duplicate registration does not duplicate members"), Groups->GetGroupParticipants(First).Num(), 2);
	TestFalse(TEXT("Grouping alone does not enter individual combat state"), A->CombatComponent->IsInCombat());
	TestFalse(TEXT("Nearby unrelated enemy is outside the encounter"), Groups->GetCombatGroupId(Unrelated).IsValid());
	TestTrue(TEXT("The same-team query includes self by default"), Groups->GetCombatTeamMembers(A).Contains(A));
	TestTrue(TEXT("Self exclusion leaves no teammates in a solo encounter"), Groups->GetCombatTeamMembers(A, false).IsEmpty());
	TestFalse(TEXT("Opponents are not same-team participants"), Groups->GetCombatTeamMembers(A).Contains(X));
	TestTrue(TEXT("An ungrouped actor has no combat team members"), Groups->GetCombatTeamMembers(B).IsEmpty());
	TestTrue(TEXT("Null input returns an empty snapshot"), Groups->GetCombatTeamMembers(nullptr).IsEmpty());
	TestTrue(TEXT("Friendly supporter can join"), Groups->JoinCombatWith(Support, A));
	TestEqual(TEXT("Friendly support is not a new hostile declaration"), Declarations, 1);
	TestEqual(TEXT("Same-team members include only the two living allied participants"), Groups->GetCombatTeamMembers(A).Num(), 2);
	TestTrue(TEXT("A joined same-team supporter is returned"), Groups->GetCombatTeamMembers(A, false).Contains(Support));
	TestFalse(TEXT("An ungrouped actor of the same team is excluded"), Groups->GetCombatTeamMembers(A).Contains(B));
	TestEqual(TEXT("Support sees the group's engaged opponent"), Groups->GetCombatOpponents(Support).Num(), 1);
	TestTrue(TEXT("Support need not perceive the enemy"), Groups->GetCombatOpponents(Support).Contains(X));
	TestFalse(TEXT("Opponents list excludes unrelated enemy"), Groups->GetCombatOpponents(Support).Contains(Unrelated));
	TestFalse(TEXT("Enemy cannot join as friendly support"), Groups->JoinCombatWith(Y, A));
	TestTrue(TEXT("Second independent encounter can be created"), Groups->RegisterEngagement(B, Y));
	const FGuid Second = Groups->GetCombatGroupId(B);
	TestTrue(TEXT("Independent groups have distinct IDs"), Second.IsValid() && Second != First);
	TestTrue(TEXT("Shared supporter can connect two encounters"), Groups->JoinCombatWith(Support, B));
	TestEqual(TEXT("Shared support merges the encounters"), Groups->GetCombatGroupId(A), Groups->GetCombatGroupId(B));
	Groups->RemoveParticipant(Support);
	TestTrue(TEXT("Removing support splits surviving hostile encounters"), Groups->GetCombatGroupId(A) != Groups->GetCombatGroupId(B));
	TestTrue(TEXT("First split still contains its enemy"), Groups->GetCombatOpponents(A).Contains(X));
	TestTrue(TEXT("Second split still contains its enemy"), Groups->GetCombatOpponents(B).Contains(Y));
	Groups->JoinCombatWith(Support, A);
	TestTrue(TEXT("Shared hostility bridges encounters"), Groups->RegisterEngagement(X, B));
	TestEqual(TEXT("Bridge merges the encounter"), Groups->GetCombatGroupId(A), Groups->GetCombatGroupId(Y));
	TestEqual(TEXT("Merged party supporter sees both engaged enemies"), Groups->GetCombatOpponents(Support).Num(), 2);
	TestTrue(TEXT("Removing a bridge actor succeeds"), Groups->RemoveParticipant(X));
	TestFalse(TEXT("Removed actor has no group"), Groups->GetCombatGroupId(X).IsValid());
	TestFalse(TEXT("Friendly links alone do not keep A in combat"), Groups->GetCombatGroupId(A).IsValid());
	TestFalse(TEXT("Orphan supporter leaves with the finished side"), Groups->GetCombatGroupId(Support).IsValid());
	TestTrue(TEXT("Remaining hostile relationship survives"), Groups->GetCombatGroupId(B).IsValid());
	// Explicit exit clears relationships even when the ST has not entered individual combat yet.
	B->CombatComponent->RequestExitCombat();
	TestFalse(TEXT("Exit clears the last hostile relationship"), Groups->GetCombatGroupId(Y).IsValid());
	Signals->Report(ECombatSignalKind::AttackStarted, A, nullptr);
	TestFalse(TEXT("Untargeted attack supplies no invented opponent"), Groups->GetCombatGroupId(A).IsValid());
	Signals->Report(ECombatSignalKind::AttackStarted, A, X);
	TestTrue(TEXT("Targeted attack facts create an encounter before damage"), Groups->GetCombatGroupId(A).IsValid());
	X->FindComponentByClass<UAbilitySystemComponent>()->AddLooseGameplayTag(FGameplayTag::RequestGameplayTag(TEXT("Character.State.Dying")));
	TestFalse(TEXT("Dying without destruction immediately ends the relationship"), Groups->GetCombatGroupId(A).IsValid());
	TestFalse(TEXT("Dead actors cannot re-register"), Groups->RegisterEngagement(A, X));
	Signals->Report(ECombatSignalKind::Damage, Y, B);
	TestTrue(TEXT("Damage facts create an encounter"), Groups->GetCombatGroupId(B).IsValid());
	Y->Destroy();
	TestFalse(TEXT("Actor destruction closes the encounter"), Groups->GetCombatGroupId(B).IsValid());
	TestTrue(TEXT("Closing the encounter also empties the same-team snapshot"), Groups->GetCombatTeamMembers(B).IsEmpty());
	TestTrue(TEXT("A fresh encounter can be created"), Groups->RegisterEngagement(A, Unrelated));
	TestTrue(TEXT("Unavailable participants cannot query combat teammates"), Groups->GetCombatTeamMembers(X).IsEmpty());
	FAttributeEventContext Death;
	Unrelated->CombatComponent->RequestDeath(Death);
	TestFalse(TEXT("Death request before any death tag clears membership"), Groups->GetCombatGroupId(A).IsValid());
	Signals->OnSignal.Remove(DeclarationHandle);
	Game->Shutdown();
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCombatTargetsTest, "IronicRPG.CombatSystem.Targets.ControlHandoff",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCombatTargetsTest::RunTest(const FString& Parameters)
{
	TStrongObjectPtr<UGameInstance> Game(NewObject<UGameInstance>(GEngine));
	Game->InitializeStandalone(FName(*FGuid::NewGuid().ToString()));
	UWorld* World = Game->GetWorld();
	World->CreateAISystem();
	World->SetGameMode(FURL());
	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	const auto Spawn = [&](const TCHAR* Tag)
	{
		auto* Actor = World->SpawnActor<ACombatGroupTestCharacter>(SpawnParams);
		Actor->TestDefaultTeamTag = FGameplayTag::RequestGameplayTag(Tag);
		Actor->SetTeamTag(Actor->TestDefaultTeamTag);
		Actor->AIControllerClass = ARPGAIController::StaticClass();
		return Actor;
	};
	auto* A = Spawn(TEXT("Team.Ally"));
	auto* B = Spawn(TEXT("Team.Ally"));
	auto* X = Spawn(TEXT("Team.Enemy"));
	auto* Y = Spawn(TEXT("Team.Enemy"));
	auto* PC = World->SpawnActor<ARPGPlayerController>(SpawnParams);
	World->InitializeActorsForPlay(FURL());
	World->BeginPlay();
	A->SetAIControl(true);
	B->SetAIControl(true);
	UCombatSubsystem* Groups = World->GetSubsystem<UCombatSubsystem>();
	UCombatSignalSubsystem* Signals = World->GetSubsystem<UCombatSignalSubsystem>();
	Signals->ReportAICombatTarget(A, X);
	Signals->ReportAICombatTarget(B, Y);
	TestEqual(TEXT("AI selections reach the world registry"), Groups->GetCombatTarget(A), static_cast<AActor*>(X));
	TestEqual(TEXT("Core queries the same authoritative registry"), Signals->QueryCombatTarget(B), static_cast<AActor*>(Y));
	TestFalse(TEXT("Player setters cannot replace an AI-managed target"), Groups->SetPlayerCombatTarget(B, X));
	// Exercise the real AI stop cleanup, which clears the controller's action target during player takeover.
	Cast<ARPGAIController>(A->GetAIController())->CurrentEngagementTarget = X;
	Cast<ARPGAIController>(B->GetAIController())->CurrentEngagementTarget = Y;
	PC->PossessCharacter(A);
	TestEqual(TEXT("AI-to-player keeps that character's target"), Groups->GetCombatTarget(A), static_cast<AActor*>(X));
	TestEqual(TEXT("Incoming character is now player maintained"), Groups->GetCombatTargetMode(A), ECombatTargetMode::Player);
	TestTrue(TEXT("Player can explicitly pin its target"), Groups->SetPlayerCombatTarget(A, X));
	TestTrue(TEXT("Core targeting can distinguish an explicit lock"), Signals->IsCombatTargetPinned(A));
	Signals->Report(ECombatSignalKind::AttackStarted, A, Y);
	TestEqual(TEXT("Inferred attack does not override an explicit lock"), Groups->GetCombatTarget(A), static_cast<AActor*>(X));
	TArray<AActor*> Party = { A, B, A };
	TestEqual(TEXT("Player counts toward responsibility without duplicate party entries"), Groups->CountTargetingActors(X, Party), 1);
	TestEqual(TEXT("AI responsibility counts alongside the player"), Groups->CountTargetingActors(Y, Party), 1);
	PC->PossessCharacter(B);
	TestEqual(TEXT("Outgoing character retains the player's original target"), Groups->GetCombatTarget(A), static_cast<AActor*>(X));
	TestEqual(TEXT("Outgoing character changes to AI maintenance"), Groups->GetCombatTargetMode(A), ECombatTargetMode::AI);
	TestFalse(TEXT("Control handoff removes player pin policy"), Signals->IsCombatTargetPinned(A));
	TestEqual(TEXT("Incoming character retains its own AI target, not the other pawn's target"), Groups->GetCombatTarget(B), static_cast<AActor*>(Y));
	TestEqual(TEXT("Incoming character changes to player maintenance"), Groups->GetCombatTargetMode(B), ECombatTargetMode::Player);
	FEngagementSelectionContext Context;
	Context.Candidates = { Y, X };
	Context.PreferredCombatTarget = Signals->QueryCombatTarget(A);
	TestEqual(TEXT("Default AI resumes its handoff target ahead of another visible candidate"),
		Cast<ARPGAIController>(A->GetAIController())->SelectEngagementTarget_Implementation(Context), static_cast<AActor*>(X));
	Context.Candidates = { Y };
	TestEqual(TEXT("Handoff preference cannot choose an invisible target"),
		Cast<ARPGAIController>(A->GetAIController())->SelectEngagementTarget_Implementation(Context), static_cast<AActor*>(Y));
	Signals->ReportAICombatTarget(B, nullptr);
	TestEqual(TEXT("A delayed AI report cannot clear a player-maintained target"), Groups->GetCombatTarget(B), static_cast<AActor*>(Y));
	Groups->ClearCombatTarget(B);
	Groups->PlayerTargetHoldTime = 0.05f;
	Signals->Report(ECombatSignalKind::Damage, B, X);
	TestEqual(TEXT("Player hit supplies a short-lived unlocked target"), Groups->GetCombatTarget(B), static_cast<AActor*>(X));
	TestFalse(TEXT("Inferred evidence is not a hard lock"), Signals->IsCombatTargetPinned(B));
	TestEqual(TEXT("Multiple party members can be responsible for one target"), Groups->CountTargetingActors(X, Party), 2);
	World->Tick(LEVELTICK_All, 0.1f);
	TestNull(TEXT("Unrefreshed player evidence expires"), Groups->GetCombatTarget(B));
	TestEqual(TEXT("Expired player evidence does not reserve an enemy"), Groups->CountTargetingActors(X, Party), 1);
	Groups->SetPlayerCombatTarget(B, Y);
	World->Tick(LEVELTICK_All, 0.1f);
	TestEqual(TEXT("Explicit player target remains until cleared"), Groups->GetCombatTarget(B), static_cast<AActor*>(Y));
	TestTrue(TEXT("Null explicitly clears even a pinned target"), Groups->SetPlayerCombatTarget(B, nullptr, false));
	TestNull(TEXT("Cleared target is absent"), Groups->GetCombatTarget(B));
	Groups->SetPlayerCombatTarget(B, Y);
	Groups->PlayerTargetHoldTime = 0.0f;
	PC->PossessCharacter(A);
	TestEqual(TEXT("Disabling inferred player targets does not lose a pinned target on player-to-AI handoff"),
		Groups->GetCombatTarget(B), static_cast<AActor*>(Y));
	PC->PossessCharacter(B);
	Groups->SetPlayerCombatTarget(B, X);
	X->FindComponentByClass<UAbilitySystemComponent>()->AddLooseGameplayTag(FGameplayTag::RequestGameplayTag(TEXT("Character.State.Dead")));
	TestTrue(TEXT("Dead target is no longer the AI responsibility"), Groups->GetCombatTarget(A) != X);
	TestNull(TEXT("Dead target immediately clears player responsibility"), Groups->GetCombatTarget(B));
	TestTrue(TEXT("Dead target has no responsible actors"), Groups->GetTargetingActors(X).IsEmpty());
	TestFalse(TEXT("Invalid player target cannot be assigned"), Groups->SetPlayerCombatTarget(B, X));
	Groups->SetPlayerCombatTarget(B, Y);
	B->CombatComponent->RequestExitCombat();
	TestNull(TEXT("Explicit exit clears player responsibility"), Groups->GetCombatTarget(B));
	Signals->ReportAICombatTarget(A, Y);
	TestEqual(TEXT("A new AI target is registered"), Groups->GetCombatTarget(A), static_cast<AActor*>(Y));
	A->CombatComponent->UnregisterComponent();
	TestTrue(TEXT("Unregister removes the actor's responsibility"), Groups->GetTargetingActors(Y).IsEmpty());
	Game->Shutdown();
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlayerCombatQueryTest, "IronicRPG.CombatSystem.Groups.PlayerCombatQuery",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPlayerCombatQueryTest::RunTest(const FString& Parameters)
{
	TStrongObjectPtr<UGameInstance> Game(NewObject<UGameInstance>(GEngine));
	Game->InitializeStandalone(FName(*FGuid::NewGuid().ToString()));
	UWorld* World = Game->GetWorld();
	World->CreateAISystem();
	World->SetGameMode(FURL());
	const TArray<UCharacterSubsystem*> Parties = Game->GetSubsystemArrayCopy<UCharacterSubsystem>();
	if (!TestFalse(TEXT("A real party subsystem exists"), Parties.IsEmpty())) { Game->Shutdown(); return false; }
	UCharacterSubsystem* Party = Parties[0];
	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	const auto Spawn = [&](const TCHAR* Id, const TCHAR* Tag)
	{
		auto* Actor = World->SpawnActor<ACombatGroupTestCharacter>(SpawnParams);
		Actor->SetPartyTestIdentity(FRPGId(FName(Id)));
		Actor->TestDefaultTeamTag = FGameplayTag::RequestGameplayTag(Tag);
		Actor->SetTeamTag(Actor->TestDefaultTeamTag);
		Actor->AIControllerClass = ARPGAIController::StaticClass();
		return Actor;
	};
	auto* A = Spawn(TEXT("QueryPlayer"), TEXT("Team.Ally"));
	auto* B = Spawn(TEXT("QueryMember"), TEXT("Team.Ally"));
	auto* Outsider = Spawn(TEXT("QueryOutsider"), TEXT("Team.Ally"));
	auto* Enemy = Spawn(TEXT("QueryEnemy"), TEXT("Team.Enemy"));
	TestTrue(TEXT("Player registers in the character registry"), Party->RegisterCharacter(A));
	TestTrue(TEXT("Teammate registers in the character registry"), Party->RegisterCharacter(B));
	FArrayProperty* Property = FindFProperty<FArrayProperty>(UCharacterSubsystem::StaticClass(), TEXT("PartyMemberGuids"));
	if (!TestNotNull(TEXT("Party membership property exists"), Property)) { Game->Shutdown(); return false; }
	TArray<FGuid>& Members = *Property->ContainerPtrToValuePtr<TArray<FGuid>>(Party);
	Members = { A->GetInstanceId(), B->GetInstanceId() };
	auto* PC = World->SpawnActor<ARPGPlayerController>(SpawnParams);
	World->InitializeActorsForPlay(FURL());
	World->BeginPlay();
	PC->PossessCharacter(A);
	UCombatSubsystem* Groups = World->GetSubsystem<UCombatSubsystem>();
	TestFalse(TEXT("Null controller is safe"), Groups->IsPlayerInCombat(nullptr));
	TestFalse(TEXT("Idle player is not in combat"), Groups->IsPlayerInCombat(PC, false));
	TestFalse(TEXT("Idle party is not in combat"), Groups->IsPlayerInCombat(PC));
	TestTrue(TEXT("Outsider can fight an enemy"), Groups->RegisterEngagement(Outsider, Enemy));
	TestFalse(TEXT("Same-team NPC outside the actual party does not count"), Groups->IsPlayerInCombat(PC));
	Groups->RemoveParticipant(Outsider);
	TestTrue(TEXT("Only teammate enters an encounter"), Groups->RegisterEngagement(B, Enemy));
	TestFalse(TEXT("Individual mode excludes teammate combat"), Groups->IsPlayerInCombat(PC, false));
	TestTrue(TEXT("Party mode detects teammate combat without a collaboration component"), Groups->IsPlayerInCombat(PC, true));
	Members = { A->GetInstanceId() };
	TestFalse(TEXT("Removed party member immediately stops counting"), Groups->IsPlayerInCombat(PC));
	Members.Add(B->GetInstanceId());
	PC->PossessCharacter(B);
	TestFalse(TEXT("Group membership does not need an individual combat flag"), B->CombatComponent->IsInCombat());
	TestTrue(TEXT("Individual query follows the newly controlled pawn"), Groups->IsPlayerInCombat(PC, false));
	PC->PossessCharacter(A);
	TestFalse(TEXT("Switching back queries A rather than caching B"), Groups->IsPlayerInCombat(PC, false));
	TestTrue(TEXT("Party mode stays true across control handoff"), Groups->IsPlayerInCombat(PC));
	B->CombatComponent->RequestExitCombat();
	TestFalse(TEXT("Explicit exit ends party combat"), Groups->IsPlayerInCombat(PC));
	Groups->RegisterEngagement(B, Enemy);
	Enemy->FindComponentByClass<UAbilitySystemComponent>()->AddLooseGameplayTag(FGameplayTag::RequestGameplayTag(TEXT("Character.State.Dying")));
	TestFalse(TEXT("The last opponent dying immediately ends party combat"), Groups->IsPlayerInCombat(PC));
	PC->UnPossess();
	TestFalse(TEXT("No controlled pawn returns false"), Groups->IsPlayerInCombat(PC));
	Game->Shutdown();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStandbyPlayerCombatTest, "IronicRPG.CombatSystem.Groups.StandbyPlayerParticipation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStandbyPlayerCombatTest::RunTest(const FString& Parameters)
{
	TStrongObjectPtr<UGameInstance> Game(NewObject<UGameInstance>(GEngine));
	Game->InitializeStandalone(FName(*FGuid::NewGuid().ToString()));
	UWorld* World = Game->GetWorld();
	World->CreateAISystem();
	World->SetGameMode(FURL());
	const auto Parties = Game->GetSubsystemArrayCopy<UCharacterSubsystem>();
	if (!TestFalse(TEXT("A real party exists"), Parties.IsEmpty())) { Game->Shutdown(); return false; }
	UCharacterSubsystem* Party = Parties[0];
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	const auto Spawn = [&](const TCHAR* Id, const TCHAR* Team)
	{
		auto* Character = World->SpawnActor<ACombatGroupTestCharacter>(Params);
		Character->SetPartyTestIdentity(FRPGId(FName(Id)));
		Character->TestDefaultTeamTag = FGameplayTag::RequestGameplayTag(Team);
		Character->SetTeamTag(Character->TestDefaultTeamTag);
		Character->AIControllerClass = ARPGAIController::StaticClass();
		return Character;
	};
	auto* Player = Spawn(TEXT("StandbyPlayer"), TEXT("Team.Ally"));
	auto* Member = Spawn(TEXT("StandbyMember"), TEXT("Team.Ally"));
	auto* Enemy = Spawn(TEXT("StandbyEnemy"), TEXT("Team.Enemy"));
	Party->RegisterCharacter(Player);
	Party->RegisterCharacter(Member);
	auto* Membership = FindFProperty<FArrayProperty>(UCharacterSubsystem::StaticClass(), TEXT("PartyMemberGuids"));
	*Membership->ContainerPtrToValuePtr<TArray<FGuid>>(Party) = { Player->GetInstanceId(), Member->GetInstanceId() };
	auto* Standby = NewObject<UCharacterStandbyComponent>(Player);
	Player->AddInstanceComponent(Standby);
	const FGameplayTag IdleTag = FGameplayTag::RequestGameplayTag(TEXT("Anim.Idle.Standby"));
	*FindFProperty<FStructProperty>(Standby->GetClass(), TEXT("StandbyAnimTag"))->ContainerPtrToValuePtr<FGameplayTag>(Standby) = IdleTag;
	Standby->RegisterComponent();
	auto* PC = World->SpawnActor<ARPGPlayerController>(Params);
	World->InitializeActorsForPlay(FURL());
	World->BeginPlay();
	PC->PossessCharacter(Player);
	Player->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
	UCombatSubsystem* Groups = World->GetSubsystem<UCombatSubsystem>();
	TestTrue(TEXT("Idle player is eligible"), Standby->IsStandbyEligible());
	TestTrue(TEXT("AI declaration registers a real engagement before any damage"), Groups->RegisterEngagement(Enemy, Player));
	TestFalse(TEXT("The player's explicit flag can remain false"), Player->CombatComponent->IsInCombat());
	TestTrue(TEXT("The player group query still detects combat"), Groups->IsPlayerInCombat(PC, false));
	TestFalse(TEXT("Group notifications immediately block player standby"), Standby->IsStandbyEligible());
	TestTrue(TEXT("The evaluated context contains actual participation"),
		Standby->GetStandbyContextTags().HasTagExact(FGameplayTag::RequestGameplayTag(TEXT("Standby.Fact.InCombat"))));
	Player->GetCharacterMovement()->SetMovementMode(MOVE_Falling);
	Groups->RemoveParticipant(Player);
	TestFalse(TEXT("Leaving combat while airborne cannot restart the timer"), Standby->IsStandbyEligible());
	Player->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
	TestTrue(TEXT("Landing after leaving combat restores eligibility"), Standby->IsStandbyEligible());
	Groups->RegisterEngagement(Member, Enemy);
	TestTrue(TEXT("Party participation is mapped independently of the player's own combat"),
		Standby->GetStandbyContextTags().HasTagExact(FGameplayTag::RequestGameplayTag(TEXT("Standby.Fact.PartyInCombat"))));
	TestTrue(TEXT("Default rules only block the character's own combat"), Standby->IsStandbyEligible());
	const auto Required = *FindFProperty<FStructProperty>(Standby->GetClass(), TEXT("RequiredTags"))
		->ContainerPtrToValuePtr<FGameplayTagQuery>(Standby);
	FGameplayTagContainer PartyBlocker(FGameplayTag::RequestGameplayTag(TEXT("Standby.Fact.PartyInCombat")));
	Standby->SetStandbyTagQueries(Required, FGameplayTagQuery::MakeQuery_MatchAnyTags(PartyBlocker));
	TestFalse(TEXT("Authors can opt into party blocking using only a query change"), Standby->IsStandbyEligible());
	Party->DespawnCharacter(Member->GetInstanceId());
	TestTrue(TEXT("Removing the combatant refreshes group and roster context"), Standby->IsStandbyEligible());
	FGameplayTagContainer PlayerOnlyRequirements(FGameplayTag::RequestGameplayTag(TEXT("Standby.Fact.PlayerControlled")));
	Standby->SetStandbyTagQueries(FGameplayTagQuery::MakeQuery_MatchAllTags(PlayerOnlyRequirements), FGameplayTagQuery());
	TestTrue(TEXT("Player-controlled fact matches before handoff"), Standby->IsStandbyEligible());
	PC->UnPossess();
	TestFalse(TEXT("Controller handoff refreshes the context without polling"), Standby->IsStandbyEligible());
	PC->PossessCharacter(Player);
	TestTrue(TEXT("Possession restores the player-controlled rule"), Standby->IsStandbyEligible());
	Game->Shutdown();
	return true;
}
#endif
