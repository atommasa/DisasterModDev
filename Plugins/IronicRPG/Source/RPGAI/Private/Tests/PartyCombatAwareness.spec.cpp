// Copyright Ironic Studio. All Rights Reserved.
#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "Tests/StateTreeAITestTypes.h"
#include "PartyFollow/PartyCollaborationComponent.h"
#include "StateTree/StateTreePartyCombatSignalCondition.h"
#include "CharacterSubsystem.h"
#include "Characters/Components/CombatComponent.h"
#include "Characters/Attributes/RPGAttributeSet.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Perception/AIPerceptionComponent.h"
#include "Perception/AISense_Sight.h"
#include "Misc/AutomationTest.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"
#include "UObject/CoreRedirects.h"
#include "StateTree.h"
#include "StateTreeEditorData.h"
#include "StateTreeCompiler.h"
#include "StateTreeCompilerLog.h"
#include "StateTreeExecutionContext.h"
#include "Components/StateTreeAIComponentSchema.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPartyCombatAwarenessTest, "IronicRPG.RPGAI.StateTree.PartyCombatAwareness",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPartyCombatAwarenessTest::RunTest(const FString& Parameters)
{
	TStrongObjectPtr<UGameInstance> Game(NewObject<UGameInstance>(GEngine));
	Game->InitializeStandalone(FName(*FGuid::NewGuid().ToString()));
	UWorld* World = Game->GetWorld();
	World->CreateAISystem();
	World->SetGameMode(FURL());
	const TArray<UCharacterSubsystem*> Parties = Game->GetSubsystemArrayCopy<UCharacterSubsystem>();
	if (!TestTrue(TEXT("A party subsystem exists"), !Parties.IsEmpty())) { Game->Shutdown(); return false; }
	UCharacterSubsystem* Party = Parties[0];
	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	const auto SpawnCharacter = [&](const TCHAR* Id, const TCHAR* Team)
	{
		AStateTreeAITestCharacter* Actor = World->SpawnActor<AStateTreeAITestCharacter>(Spawn);
		Actor->SetCombatPartyTestIdentity(FRPGId(FName(Id)));
		Actor->TestDefaultTeamTag = FGameplayTag::RequestGameplayTag(FName(Team));
		Actor->SetTeamTag(Actor->TestDefaultTeamTag);
		return Actor;
	};
	AStateTreeAITestCharacter* Observer = SpawnCharacter(TEXT("TestObserver"), TEXT("Team.Ally"));
	AStateTreeAITestCharacter* Member = SpawnCharacter(TEXT("TestMember"), TEXT("Team.Ally"));
	AStateTreeAITestCharacter* Enemy = SpawnCharacter(TEXT("TestEnemy"), TEXT("Team.Enemy"));
	AStateTreeAITestCharacter* Outsider = SpawnCharacter(TEXT("TestOutsider"), TEXT("Team.Ally"));
	for (AStateTreeAITestCharacter* Actor : { Observer, Member }) { TestTrue(TEXT("Party actor registers"), Party->RegisterCharacter(Actor)); }
	FArrayProperty* GuidsProperty = FindFProperty<FArrayProperty>(UCharacterSubsystem::StaticClass(), TEXT("PartyMemberGuids"));
	if (!TestNotNull(TEXT("Party membership property exists"), GuidsProperty)) { Game->Shutdown(); return false; }
	TArray<FGuid>& Members = *GuidsProperty->ContainerPtrToValuePtr<TArray<FGuid>>(Party);
	Members = { Observer->GetInstanceId(), Member->GetInstanceId() };
	UPartyCollaborationComponent* Awareness = NewObject<UPartyCollaborationComponent>(Observer);
	Observer->AddInstanceComponent(Awareness);
	Awareness->RegisterComponent();
	APlayerController* Player = World->SpawnActor<APlayerController>(Spawn);
	AEngagementSelectionProbeController* AI = World->SpawnActor<AEngagementSelectionProbeController>(Spawn);
	AI->bOverrideSelection = true;
	World->InitializeActorsForPlay(FURL());
	World->BeginPlay();
	AI->Possess(Observer);
	Player->Possess(Member);
	TestEqual(TEXT("BeginPlay retains the configured hostile team relation"),
		Observer->GetTeamAttitudeTowards(static_cast<const AActor*>(Enemy)), ETeamAttitude::Hostile);
	UCombatSignalSubsystem* Signals = World->GetSubsystem<UCombatSignalSubsystem>();
	ECombatSignalKind Kind;
	AActor* SignalMember = nullptr;
	AActor* Hostile = nullptr;
	const auto HasClue = [&]() { return Awareness->TryGetCombatSignal(Kind, SignalMember, Hostile); };
	TestFalse(TEXT("Seeing a world enemy alone creates no party combat clue"), HasClue());
	Awareness->DisablePartyFollow();
	TestFalse(TEXT("Disabled follow has no component tick"), Awareness->IsComponentTickEnabled());
	Signals->Report(ECombatSignalKind::Damage, Enemy, Outsider);
	TestFalse(TEXT("A friendly NPC outside the party does not wake the party"), HasClue());
	Signals->Report(ECombatSignalKind::Damage, Member, Observer);
	TestFalse(TEXT("Friendly fire does not create an enemy engagement clue"), HasClue());
	FAttributeEventContext Damage;
	Damage.SourceActor = Enemy;
	Damage.TargetActor = Member;
	Damage.Delta = -10.0f;
	Member->CombatComponent->HandleDamage(Damage);
	TestTrue(TEXT("Disabled follow still receives real teammate damage"), HasClue());
	TestEqual(TEXT("The clue names the attacked party member"), SignalMember, static_cast<AActor*>(Member));
	TestEqual(TEXT("The clue preserves the hostile source"), Hostile, static_cast<AActor*>(Enemy));
	TestFalse(TEXT("A clue does not automatically enter combat"), Observer->CombatComponent->IsInCombat());
	TestTrue(TEXT("Party signals trigger C++ context collection"), AI->LastContext.bHasCombatSignal);
	TestEqual(TEXT("The context identifies the attacked member"), AI->LastContext.SignalPartyMember.Get(), static_cast<AActor*>(Member));
	TestEqual(TEXT("The context carries the hostile clue without requiring Sight"), AI->LastContext.SignalHostile.Get(), static_cast<AActor*>(Enemy));
	TestNull(TEXT("A null override still refuses target selection when a signal arrives"), AI->CurrentEngagementTarget.Get());
	const auto CheckCondition = [&](bool bExpected)
	{
		UStateTree* Tree = NewObject<UStateTree>();
		UStateTreeEditorData* Editor = NewObject<UStateTreeEditorData>(Tree);
		Tree->EditorData = Editor;
		Editor->Schema = NewObject<UStateTreeAIComponentSchema>(Editor);
		UStateTreeState& Root = Editor->AddSubTree(TEXT("Root"));
		UStateTreeState& React = Root.AddChildState(TEXT("React"));
		auto& Condition = React.AddEnterCondition<FStateTreePartyCombatSignalCondition>();
		Root.AddChildState(TEXT("Follow"));
		for (const FStateTreeExternalDataDesc& Desc : Editor->Schema->GetContextDataDescs())
		{
			if (Desc.Name == TEXT("Actor"))
			{
				Editor->AddPropertyBinding(FPropertyBindingPath(Desc.ID), FPropertyBindingPath(Condition.ID, TEXT("Actor")));
			}
		}
		FStateTreeCompilerLog Log;
		FStateTreeCompiler Compiler(Log);
		if (!TestTrue(TEXT("Party condition compiles"), Compiler.Compile(*Tree))) { Log.DumpToLog(LogTemp); return; }
		FStateTreeInstanceData Instance;
		FStateTreeExecutionContext Context(*AI, *Tree, Instance);
		Context.SetContextDataByName(TEXT("AIController"), FStateTreeDataView(AI));
		Context.SetContextDataByName(TEXT("Actor"), FStateTreeDataView(Observer));
		Context.Start();
		TestTrue(TEXT("ST reads the clue without changing it"), Context.GetActiveStateName().EndsWith(bExpected ? TEXT("React") : TEXT("Follow")));
		Context.Stop();
	};
	CheckCondition(true);
	Observer->CombatComponent->RequestEnterCombat();
	Observer->CombatComponent->RequestExitCombat();
	TestFalse(TEXT("Combat exit clears the old trigger"), HasClue());
	TestFalse(TEXT("Clearing the clue refreshes the selection context"), AI->LastContext.bHasCombatSignal);
	Damage.Delta = 0.0f;
	Member->CombatComponent->HandleDamage(Damage);
	TestFalse(TEXT("Zero damage does not supply a clue"), HasClue());
	TestTrue(TEXT("Successful player attack-start report is accepted"), Member->CombatComponent->ReportAttackStarted(Enemy));
	TestTrue(TEXT("Player attack-start supplies a clue before damage"), HasClue());
	TestEqual(TEXT("Player attack kind is preserved"), Kind, ECombatSignalKind::AttackStarted);
	Awareness->SetAsLeader();
	Awareness->SetComponentTickEnabled(false);
	Awareness->ClearCombatSignal();
	Member->CombatComponent->ReportAttackStarted(Enemy);
	TestTrue(TEXT("Leader with tick disabled still receives combat clues"), HasClue());
	UPartyCollaborationComponent* Leader = NewObject<UPartyCollaborationComponent>(Member);
	Member->AddInstanceComponent(Leader);
	Leader->RegisterComponent();
	Leader->SetAsLeader();
	TestTrue(TEXT("Follow can be enabled after receiving combat clues"), Awareness->SetAsFollower(Member, 0));
	TestTrue(TEXT("Changing follow role preserves the combat clue"), HasClue());
	TestFalse(TEXT("Follower combat awareness needs no tick"), Awareness->IsComponentTickEnabled());
	Awareness->ClearCombatSignal();
	Observer->CombatComponent->ReportAttackStarted(Enemy);
	TestFalse(TEXT("AI teammates do not recursively alert each other on attacks"), HasClue());
	Damage.SourceActor = Member;
	Damage.TargetActor = Enemy;
	Damage.Delta = -10.0f;
	Enemy->CombatComponent->HandleDamage(Damage);
	TestTrue(TEXT("A real player hit also supplies a clue"), HasClue());
	Awareness->SignalMaxAge = 0.05f;
	World->Tick(LEVELTICK_All, 0.1f);
	TestFalse(TEXT("The clue expires"), HasClue());
	AI->RefreshEngagementTarget();
	TestFalse(TEXT("Evaluation rebuilds expired signals instead of using stale context"), AI->LastContext.bHasCombatSignal);
	CheckCondition(false);
	Awareness->SignalMaxAge = 5.0f;
	Member->CombatComponent->ReportAttackStarted(Enemy);
	Members.Pop();
	TestFalse(TEXT("A removed party member invalidates its clue"), HasClue());
	Members.Add(Member->GetInstanceId());
	Member->CombatComponent->ReportAttackStarted(Enemy);
	Enemy->Destroy();
	TestFalse(TEXT("A destroyed targeted hostile does not become an untargeted attack clue"), HasClue());
	Awareness->ClearCombatSignal();
	Member->CombatComponent->ReportAttackStarted();
	TestTrue(TEXT("A truly untargeted player attack can alert the party"), HasClue());
	TestNull(TEXT("Untargeted attacks invent no hostile actor"), Hostile);
	Observer->Destroy();
	Leader->DestroyComponent();
	TestFalse(TEXT("Actor end play removes its world subscription"), Signals->OnSignal.IsBoundToObject(Awareness));
	TestFalse(TEXT("Component destruction removes its world subscription"), Signals->OnSignal.IsBoundToObject(Leader));
	Player->UnPossess();
	Game->Shutdown();
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPartyThreatQueryTest, "IronicRPG.RPGAI.StateTree.PartyThreatQuery",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPartyThreatQueryTest::RunTest(const FString& Parameters)
{
	TStrongObjectPtr<UGameInstance> Game(NewObject<UGameInstance>(GEngine));
	Game->InitializeStandalone(FName(*FGuid::NewGuid().ToString()));
	UWorld* World = Game->GetWorld();
	World->CreateAISystem();
	World->SetGameMode(FURL());
	const TArray<UCharacterSubsystem*> Parties = Game->GetSubsystemArrayCopy<UCharacterSubsystem>();
	if (!TestTrue(TEXT("Party subsystem exists"), !Parties.IsEmpty())) { Game->Shutdown(); return false; }
	UCharacterSubsystem* Party = Parties[0];
	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	const auto SpawnCharacter = [&](const TCHAR* Id, const TCHAR* Team)
	{
		AStateTreeAITestCharacter* Actor = World->SpawnActor<AStateTreeAITestCharacter>(Spawn);
		Actor->SetCombatPartyTestIdentity(FRPGId(FName(Id)));
		Actor->TestDefaultTeamTag = FGameplayTag::RequestGameplayTag(FName(Team));
		Actor->SetTeamTag(Actor->TestDefaultTeamTag);
		return Actor;
	};
	AStateTreeAITestCharacter* Observer = SpawnCharacter(TEXT("ThreatObserver"), TEXT("Team.Ally"));
	AStateTreeAITestCharacter* Member = SpawnCharacter(TEXT("ThreatMember"), TEXT("Team.Ally"));
	AStateTreeAITestCharacter* Outsider = SpawnCharacter(TEXT("ThreatOutsider"), TEXT("Team.Ally"));
	AStateTreeAITestCharacter* Enemy = SpawnCharacter(TEXT("ThreatEnemy"), TEXT("Team.Enemy"));
	AStateTreeAITestCharacter* Uncontrolled = SpawnCharacter(TEXT("ThreatUncontrolled"), TEXT("Team.Enemy"));
	for (AStateTreeAITestCharacter* Actor : { Observer, Member }) { TestTrue(TEXT("Member registers"), Party->RegisterCharacter(Actor)); }
	FArrayProperty* Guids = FindFProperty<FArrayProperty>(UCharacterSubsystem::StaticClass(), TEXT("PartyMemberGuids"));
	if (!TestNotNull(TEXT("Membership exists"), Guids)) { Game->Shutdown(); return false; }
	TArray<FGuid>& Members = *Guids->ContainerPtrToValuePtr<TArray<FGuid>>(Party);
	Members = { Observer->GetInstanceId(), Member->GetInstanceId() };
	UPartyCollaborationComponent* Awareness = NewObject<UPartyCollaborationComponent>(Observer);
	Observer->AddInstanceComponent(Awareness);
	Awareness->RegisterComponent();
	AEngagementSelectionProbeController* AllyAI = World->SpawnActor<AEngagementSelectionProbeController>(Spawn);
	AEngagementSelectionProbeController* EnemyAI = World->SpawnActor<AEngagementSelectionProbeController>(Spawn);
	AllyAI->bSelectPartyThreats = true;
	EnemyAI->bOverrideSelection = true;
	World->InitializeActorsForPlay(FURL());
	World->BeginPlay();
	AllyAI->Possess(Observer);
	EnemyAI->Possess(Enemy);
	Awareness->DisablePartyFollow();
	const auto Sense = [](ARPGAIController* AI, AActor* Actor, FAIStimulus::FResult Result)
	{
		AI->GetPerceptionComponent()->RegisterStimulus(Actor,
			FAIStimulus(*GetDefault<UAISense_Sight>(), 1.0f, Actor->GetActorLocation(), AI->GetPawn()->GetActorLocation(), Result));
		AI->GetPerceptionComponent()->ProcessStimuli();
		AI->RefreshEngagementTarget();
	};
	Sense(AllyAI, Enemy, FAIStimulus::SensingSucceeded);
	Sense(EnemyAI, Member, FAIStimulus::SensingSucceeded);
	Sense(EnemyAI, Outsider, FAIStimulus::SensingSucceeded);
	Sense(EnemyAI, Observer, FAIStimulus::SensingSucceeded);
	TestFalse(TEXT("Null is not a threat"), Awareness->IsActorThreateningParty(nullptr));
	TestFalse(TEXT("Owner is not its own enemy"), Awareness->IsActorThreateningParty(Observer));
	TestFalse(TEXT("Friendly outsider is not a threat"), Awareness->IsActorThreateningParty(Outsider));
	TestFalse(TEXT("A hostile without the expected controller is not a threat"), Awareness->IsActorThreateningParty(Uncontrolled));
	TestNull(TEXT("Visible but unengaged enemies are not selected by the party policy"), AllyAI->CurrentEngagementTarget.Get());
	EnemyAI->ForcedSelection = Member;
	EnemyAI->RefreshEngagementTarget();
	TestFalse(TEXT("A target alone does not mean combat"), Awareness->IsActorThreateningParty(Enemy));
	UCombatSignalSubsystem* Signals = World->GetSubsystem<UCombatSignalSubsystem>();
	TestFalse(TEXT("Selection alone does not create a combat group"), Signals->QueryCombatOpponents(Enemy).Contains(Member));
	Enemy->CombatComponent->RequestEnterCombat();
	TestTrue(TEXT("Explicit AI combat entry registers the selected opponent without damage"), Signals->QueryCombatOpponents(Enemy).Contains(Member));
	TestTrue(TEXT("The target has the same encounter even before entering its own combat state"),
		Signals->QueryCombatOpponents(Member).Contains(Enemy));
	ECombatSignalKind EntryKind;
	AActor* EntryMember = nullptr;
	AActor* EntryHostile = nullptr;
	TestTrue(TEXT("Enemy declaration alerts the party before any attack"), Awareness->TryGetCombatSignal(EntryKind, EntryMember, EntryHostile));
	TestEqual(TEXT("Declaration is a distinct combat fact"), EntryKind, ECombatSignalKind::EngagementStarted);
	TestEqual(TEXT("Declaration names the threatened member"), EntryMember, static_cast<AActor*>(Member));
	TestEqual(TEXT("Declaration names the enemy"), EntryHostile, static_cast<AActor*>(Enemy));
	TestFalse(TEXT("Declaring an encounter does not force the teammate's combat state"), Observer->CombatComponent->IsInCombat());
	TestTrue(TEXT("Combat plus an actual party target is a threat"), Awareness->IsActorThreateningParty(Enemy));
	TestEqual(TEXT("Combat entry selects the enemy without a Sight event"), AllyAI->CurrentEngagementTarget.Get(), static_cast<AActor*>(Enemy));
	EnemyAI->ForcedSelection = Outsider;
	EnemyAI->RefreshEngagementTarget();
	TestFalse(TEXT("Team Ally does not substitute for actual party membership"), Awareness->IsActorThreateningParty(Enemy));
	TestNull(TEXT("Enemy switching away from the party clears ally selection immediately"), AllyAI->CurrentEngagementTarget.Get());
	EnemyAI->ForcedSelection = Observer;
	EnemyAI->RefreshEngagementTarget();
	TestTrue(TEXT("The owner is included among threatened party members"), Awareness->IsActorThreateningParty(Enemy));
	TestEqual(TEXT("Switching back reacquires a still-visible enemy"), AllyAI->CurrentEngagementTarget.Get(), static_cast<AActor*>(Enemy));
	Enemy->CombatComponent->RequestExitCombat();
	TestFalse(TEXT("Combat exit ends current threat even with a target"), Awareness->IsActorThreateningParty(Enemy));
	TestNull(TEXT("Enemy combat exit refreshes ally policy"), AllyAI->CurrentEngagementTarget.Get());
	EnemyAI->ForcedSelection = Member;
	EnemyAI->RefreshEngagementTarget();
	Enemy->CombatComponent->RequestEnterCombat();
	Members.Pop();
	TestFalse(TEXT("Removed membership is reflected by a fresh query"), Awareness->IsActorThreateningParty(Enemy));
	Members.Add(Member->GetInstanceId());
	const FGameplayTag Dead = FGameplayTag::RequestGameplayTag(TEXT("Character.State.Dead"));
	Member->FindComponentByClass<UAbilitySystemComponent>()->AddLooseGameplayTag(Dead);
	TestFalse(TEXT("A dead party target is not currently threatened"), Awareness->IsActorThreateningParty(Enemy));
	TestNull(TEXT("Party target death propagates through enemy target selection"), AllyAI->CurrentEngagementTarget.Get());
	Member->FindComponentByClass<UAbilitySystemComponent>()->RemoveLooseGameplayTag(Dead);
	Enemy->FindComponentByClass<UAbilitySystemComponent>()->AddLooseGameplayTag(Dead);
	TestFalse(TEXT("A dead attacker is not a threat"), Awareness->IsActorThreateningParty(Enemy));
	Enemy->FindComponentByClass<UAbilitySystemComponent>()->RemoveLooseGameplayTag(Dead);
	TestTrue(TEXT("Revived visible enemy can threaten the party again"), Awareness->IsActorThreateningParty(Enemy));
	const UFunction* Query = UPartyCollaborationComponent::StaticClass()->FindFunctionByName(TEXT("IsActorThreateningParty"));
	TestTrue(TEXT("Query is Blueprint pure and const"), Query && Query->HasAllFunctionFlags(FUNC_BlueprintPure | FUNC_Const));
	Sense(AllyAI, Enemy, FAIStimulus::SensingFailed);
	const int32 CallsAfterSightLost = AllyAI->SelectionCalls;
	EnemyAI->ForcedSelection = Outsider;
	EnemyAI->RefreshEngagementTarget();
	TestEqual(TEXT("Lost Sight removes subscriptions to candidate target changes"), AllyAI->SelectionCalls, CallsAfterSightLost);
	Sense(AllyAI, Enemy, FAIStimulus::SensingSucceeded);
	AllyAI->UnPossess();
	TestFalse(TEXT("Unpossess removes its candidate engagement subscription"), EnemyAI->OnEngagementTargetChanged.IsBoundToObject(AllyAI));
	TestFalse(TEXT("Unpossess removes its candidate combat subscription"), Enemy->CombatComponent->OnCombatStateChanged.IsBoundToObject(AllyAI));
	AllyAI->Possess(Observer);
	AllyAI->bSelectPartyThreats = false;
	AllyAI->bOverrideSelection = true;
	AllyAI->ForcedSelection = Uncontrolled;
	Signals->Report(ECombatSignalKind::AttackStarted, Member, Uncontrolled);
	AllyAI->RefreshEngagementTarget();
	TestTrue(TEXT("Context includes an unseen party combat opponent"), AllyAI->LastContext.PartyCombatCandidates.Contains(Uncontrolled));
	TestFalse(TEXT("Party combat facts do not invent Sight"), AllyAI->LastContext.Candidates.Contains(Uncontrolled));
	TestEqual(TEXT("The policy may select an unseen party combat opponent"),
		AllyAI->CurrentEngagementTarget.Get(), static_cast<AActor*>(Uncontrolled));
	TestEqual(TEXT("Duplicate party group queries deduplicate candidates"),
		AllyAI->LastContext.PartyCombatCandidates.FilterByPredicate([Uncontrolled](const auto& Actor) { return Actor == Uncontrolled; }).Num(), 1);
	Members.Pop();
	AllyAI->RefreshEngagementTarget();
	TestNull(TEXT("Removing the only engaged member revokes the candidate"), AllyAI->CurrentEngagementTarget.Get());
	Members.Add(Member->GetInstanceId());
	AllyAI->RefreshEngagementTarget();
	Uncontrolled->FindComponentByClass<UAbilitySystemComponent>()->AddLooseGameplayTag(Dead);
	TestNull(TEXT("An unseen group opponent dying clears selection without another evaluation task"), AllyAI->CurrentEngagementTarget.Get());
	AllyAI->UnPossess();
	EnemyAI->UnPossess();
	Game->Shutdown();
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPartyCollaborationRenameTest, "IronicRPG.RPGAI.StateTree.PartyCollaborationRename",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPartyCollaborationRenameTest::RunTest(const FString& Parameters)
{
	const FCoreRedirectObjectName OldName(TEXT("/Script/RPGAI.PartyFollowComponent"));
	const FCoreRedirectObjectName Redirected = FCoreRedirects::GetRedirectedName(ECoreRedirectFlags::Type_Class, OldName);
	TestEqual(TEXT("Old serialized class redirects to the collaboration class"), Redirected.ToString(),
		UPartyCollaborationComponent::StaticClass()->GetPathName());
	TStrongObjectPtr<UGameInstance> Game(NewObject<UGameInstance>(GEngine));
	Game->InitializeStandalone(FName(*FGuid::NewGuid().ToString()));
	UWorld* World = Game->GetWorld();
	UClass* CharacterClass = LoadClass<ABaseCharacter>(nullptr, TEXT("/Game/Characters/BP_PlayableCharacter.BP_PlayableCharacter_C"));
	if (TestNotNull(TEXT("Existing character Blueprint loads through the redirect"), CharacterClass))
	{
		FActorSpawnParameters Spawn;
		Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		ABaseCharacter* Actor = World->SpawnActor<ABaseCharacter>(CharacterClass, Spawn);
		if (TestNotNull(TEXT("Existing Blueprint can instantiate its components"), Actor))
		{
			TArray<UPartyCollaborationComponent*> Components;
			Actor->GetComponents<UPartyCollaborationComponent>(Components);
			TestEqual(TEXT("Exactly one collaboration component survives legacy serialization"), Components.Num(), 1);
			if (!Components.IsEmpty())
			{
				TestNotNull(TEXT("The migrated component retains its party threat query"),
					Components[0]->FindFunction(TEXT("IsActorThreateningParty")));
			}
			Actor->Destroy();
		}
	}
	Game->Shutdown();
	return true;
}
#endif
