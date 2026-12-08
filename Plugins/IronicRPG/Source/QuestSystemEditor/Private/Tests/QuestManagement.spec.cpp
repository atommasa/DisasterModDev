// Copyright Ironic Studio. All Rights Reserved.
#if WITH_DEV_AUTOMATION_TESTS
#include "Tests/QuestManagementTestTypes.h"
#include "Assets/QuestBlueprintFactory.h"
#include "QuestBlueprint.h"
#include "Nodes/QuestGraphNode.h"
#include "RPGGraphEditorUtils.h"
#include "QuestGraphSchema.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/AutomationTest.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Kismet/GameplayStatics.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"
#include "Engine/AssetManager.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "UObject/SavePackage.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/FileHelper.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/ScopeExit.h"
#include "Items/ItemAsset.h"
#include "HAL/FileManager.h"
#include "TimerManager.h"
#include "QuestAcceptAsyncAction.h"
#include "Engine/LocalPlayer.h"
#include "GameFramework/PlayerController.h"
#include "NarrativeSystemComponent.h"
#include "DialogueTrigger.h"
#include "Nodes/NarrativeConditionalStartInfo.h"
#include "Nodes/NarrativeDialogueNodeInfo.h"
#include "Nodes/NarrativeGrantQuestNodeInfo.h"
#include "Objectives/QuestObjectiveDefeatEnemyGroup.h"
#include "Characters/EnemyGroup.h"
#include "Characters/Components/CombatComponent.h"
#include "Tests/EnemyGroupTestSupport.h"
#include "Levels/RPGWorldSettings.h"

namespace QuestManagementTests
{
	struct FFixture
	{
		TStrongObjectPtr<UGameInstance> Game{ NewObject<UGameInstance>(GEngine) };
		TStrongObjectPtr<UQuestGraph> Graph{ NewObject<UQuestGraph>() };
		TStrongObjectPtr<UQuestGraph> Previous{ GetDefault<UQuestManagementTestDefinition>()->TestGraph };
		TStrongObjectPtr<UQuestGraph> OtherPrevious{ GetDefault<UQuestManagementTestOtherDefinition>()->TestGraph };
		FRPGConditionQuery PreviousPrerequisites = GetDefault<UQuestManagementTestDefinition>()->Prerequisites;
		TStrongObjectPtr<UQuestManagementTestObserver> Observer{ NewObject<UQuestManagementTestObserver>() };
		UQuestSubsystem* Service = nullptr;
		UWorld* World = nullptr;
		UObject* SaveSettings = nullptr;
		FStrProperty* PrefixProperty = nullptr;
		FString PreviousPrefix;
		FString TestPrefix;
		FString MetadataSlot;
		bool bShutdown = false;
		FFixture()
		{
			// Isolate automatic metadata writes without introducing a SaveSystem module dependency.
			if (UClass* SettingsClass = FindObject<UClass>(nullptr, TEXT("/Script/RPGCore.SaveSystemSettings")))
			{
				SaveSettings = SettingsClass->GetDefaultObject();
				PrefixProperty = FindFProperty<FStrProperty>(SettingsClass, TEXT("SaveSlotPrefix"));
				PreviousPrefix = PrefixProperty->GetPropertyValue_InContainer(SaveSettings);
				TestPrefix = TEXT("QuestManagementAutomation_") + FGuid::NewGuid().ToString(EGuidFormats::Digits) + TEXT(".");
				PrefixProperty->SetPropertyValue_InContainer(SaveSettings, TestPrefix);
				MetadataSlot = TestPrefix + FindFProperty<FStrProperty>(SettingsClass, TEXT("MetaDataSaveSlotName"))
					->GetPropertyValue_InContainer(SaveSettings);
			}
			Game->InitializeStandalone(FName(*FGuid::NewGuid().ToString()));
			World = Game->GetWorld();
			Service = Game->GetSubsystem<UQuestSubsystem>();
			Observer->Service = Service;
			Service->OnQuestAccepted.AddDynamic(Observer.Get(), &UQuestManagementTestObserver::Accepted);
			Service->OnQuestGroupChanged.AddDynamic(Observer.Get(), &UQuestManagementTestObserver::Group);
			Service->OnQuestObjectiveChanged.AddDynamic(Observer.Get(), &UQuestManagementTestObserver::Progress);
			Service->OnQuestEnded.AddDynamic(Observer.Get(), &UQuestManagementTestObserver::Ended);
			GetMutableDefault<UQuestManagementTestDefinition>()->TestGraph = Graph.Get();
			GetMutableDefault<UQuestManagementTestOtherDefinition>()->TestGraph = Graph.Get();
			Graph->Nodes.SetNum(4);
			for (auto& Node : Graph->Nodes) { Node.NodeGuid = FGuid::NewGuid(); }
			Graph->Nodes[0].NodeType = EQuestNodeType::Start;
			Graph->Nodes[1].NodeType = EQuestNodeType::ObjectiveGroup;
			Graph->Nodes[1].GroupName = FText::FromString(TEXT("Collect supplies"));
			Graph->Nodes[2].NodeType = EQuestNodeType::End;
			Graph->Nodes[3].NodeType = EQuestNodeType::End;
			Graph->Nodes[3].EndResult = EQuestResult::Failed;
			Graph->EntryNodeGuid = Graph->Nodes[0].NodeGuid;
			Route(0, EQuestFlowOutput::Next, 1);
			Route(1, EQuestFlowOutput::Succeeded, 2);
			Route(1, EQuestFlowOutput::Failed, 3);
			AddGoal();
		}
		~FFixture()
		{
			if (!bShutdown) { Game->Shutdown(); }
			World->DestroyWorld(false);
			GEngine->DestroyWorldContext(World);
			GetMutableDefault<UQuestManagementTestDefinition>()->TestGraph = Previous.Get();
			GetMutableDefault<UQuestManagementTestOtherDefinition>()->TestGraph = OtherPrevious.Get();
			GetMutableDefault<UQuestManagementTestDefinition>()->Prerequisites = PreviousPrerequisites;
			if (PrefixProperty)
			{
				UGameplayStatics::DeleteGameInSlot(MetadataSlot, 0);
				PrefixProperty->SetPropertyValue_InContainer(SaveSettings, PreviousPrefix);
			}
		}
		void Route(int32 From, EQuestFlowOutput Port, int32 To)
		{
			FQuestFlowTransition Transition;
			Transition.Output = Port; Transition.TargetNodeGuid = Graph->Nodes[To].NodeGuid;
			Graph->Nodes[From].Transitions.Add(Transition);
			if (Port == EQuestFlowOutput::Next) { Graph->Nodes[From].NextNodeGuid = Transition.TargetNodeGuid; }
		}
		UQuestManagementTestGoal* AddGoal(bool bOptional = false, int32 Node = 1)
		{
			auto* Goal = NewObject<UQuestManagementTestGoal>(Graph.Get());
			Goal->Requirement = bOptional ? EQuestObjectiveRequirement::Optional : EQuestObjectiveRequirement::Required;
			Goal->Settings = NewObject<UQuestObjectiveTestSettings>(Goal);
			Graph->Nodes[Node].Objectives.Add(Goal);
			return Goal;
		}
		UQuestManagementTestGoal* Definition(int32 Index = 0) { return CastChecked<UQuestManagementTestGoal>(Graph->Nodes[1].Objectives[Index]); }
		UQuestManagementTestGoal* Live(int32 Index = 0) { return CastChecked<UQuestManagementTestGoal>(Observer->Goals[Index]); }
		UQuestInstance* Accept() { return FQuestSubsystemTestAccess::Accept(Service, UQuestManagementTestDefinition::StaticClass()); }
	};
}
using namespace QuestManagementTests;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FQuestEnemyGroupObjectiveTest, "IronicRPG.Quest.Runtime.DefeatEnemyGroup",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FQuestEnemyGroupObjectiveTest::RunTest(const FString&)
{
	FFixture F;
	auto* Group = F.World->SpawnActor<AEnemyGroup>();
	Group->bAllowFutureEnemies = true;
	auto* Context = F.World->SpawnActor<AActor>();
	auto* Definition = NewObject<UQuestObjectiveDefeatEnemyGroup>(F.Graph.Get());
	Definition->EnemyGroupReference = Group;
	F.Graph->Nodes[1].Objectives = { Definition };
	auto* Quest = FQuestSubsystemTestAccess::Accept(F.Service, UQuestManagementTestDefinition::StaticClass(), Context);
	if (!TestNotNull(TEXT("Quest accepts a direct objective group reference with an unrelated context"), Quest)) { return false; }
	TestEqual(TEXT("An open empty group cannot complete a quest"), Quest->GetQuestStatus(), EQuestStatus::Active);
	const FGuid Ticket = Group->ReserveEnemy();
	Group->CompleteEnemyRegistration();
	TestEqual(TEXT("Unspawned reserved enemies keep the objective pending"), Quest->GetQuestStatus(), EQuestStatus::Active);
	auto* Enemy = UE::IronicRPG::Tests::CreateCombatActor(*F.World);
	Group->RegisterEnemy(Enemy, Ticket);
	UE::IronicRPG::Tests::DefeatCombatActor(*Enemy);
	TestEqual(TEXT("A future enemy's death completes the actual Quest graph"), Quest->GetQuestStatus(), EQuestStatus::Succeeded);
	TestFalse(TEXT("Terminal objectives unsubscribe from the group"), Group->OnGroupChanged.IsBound());

	TStrongObjectPtr<UQuestObjectiveDefeatEnemyGroup> CountDefinition(NewObject<UQuestObjectiveDefeatEnemyGroup>());
	CountDefinition->Completion = EEnemyGroupDefeatRequirement::RequiredCount;
	CountDefinition->RequiredCount = 1;
	CountDefinition->EnemyGroupReference = Group;
	auto* Count = CastChecked<UQuestObjectiveDefeatEnemyGroup>(CountDefinition->CreateExecutionInstance(Context));
	TStrongObjectPtr<UQuestObjectiveDefeatEnemyGroup> CountAlive(Count);
	Count->ActivateObjective(Context);
	TestEqual(TEXT("Explicit group defeat facts remain available when a later objective activates"), Count->GetObjectiveState(), EQuestObjectiveState::Succeeded);
	auto* CountGroup = F.World->SpawnActor<AEnemyGroup>(); CountGroup->bAllowFutureEnemies = true;
	CountDefinition->EnemyGroupReference = CountGroup;
	CountDefinition->RequiredCount = 2;
	auto* Multiple = CastChecked<UQuestObjectiveDefeatEnemyGroup>(CountDefinition->CreateExecutionInstance(Context));
	TStrongObjectPtr<UQuestObjectiveDefeatEnemyGroup> MultipleAlive(Multiple);
	Multiple->ActivateObjective(Context);
	auto* One = UE::IronicRPG::Tests::CreateCombatActor(*F.World);
	auto* Two = UE::IronicRPG::Tests::CreateCombatActor(*F.World);
	auto* Three = UE::IronicRPG::Tests::CreateCombatActor(*F.World);
	CountGroup->RegisterEnemy(One); CountGroup->RegisterEnemy(Two); CountGroup->RegisterEnemy(Three);
	UE::IronicRPG::Tests::DefeatCombatActor(*One);
	TestEqual(TEXT("One of two required defeats reports half progress"), Multiple->GetProgress(), 0.5f);
	UE::IronicRPG::Tests::DefeatCombatActor(*One);
	TestEqual(TEXT("Duplicate death notifications cannot reach a multi-enemy goal"), Multiple->GetObjectiveState(), EQuestObjectiveState::Active);
	UE::IronicRPG::Tests::DefeatCombatActor(*Two);
	TestEqual(TEXT("Required-count mode can succeed while another roster member remains alive"), Multiple->GetObjectiveState(), EQuestObjectiveState::Succeeded);
	TestEqual(TEXT("The explicit group counted two separate enemies"), CountGroup->GetGroupProgress().DefeatedCount, 2);
	auto* Empty = F.World->SpawnActor<AEnemyGroup>();
	Definition->EnemyGroupReference = Empty;
	auto* Goal = CastChecked<UQuestObjectiveDefeatEnemyGroup>(Definition->CreateExecutionInstance(Context));
	TStrongObjectPtr<UQuestObjectiveDefeatEnemyGroup> GoalAlive(Goal);
	Goal->ActivateObjective(Context);
	TestEqual(TEXT("A sealed empty group fails instead of silently succeeding"), Goal->GetObjectiveState(), EQuestObjectiveState::Failed);
	auto* Open = F.World->SpawnActor<AEnemyGroup>(); Open->bAllowFutureEnemies = true;
	Definition->EnemyGroupReference = Open;
	auto* Cancel = CastChecked<UQuestObjectiveDefeatEnemyGroup>(Definition->CreateExecutionInstance(Context));
	TStrongObjectPtr<UQuestObjectiveDefeatEnemyGroup> CancelAlive(Cancel);
	Cancel->ActivateObjective(Context);
	Cancel->CancelObjective();
	TestFalse(TEXT("Cancellation removes only this objective's subscription"), Open->OnGroupChanged.IsBound());
	auto* Lost = CastChecked<UQuestObjectiveDefeatEnemyGroup>(Definition->CreateExecutionInstance(Context));
	TStrongObjectPtr<UQuestObjectiveDefeatEnemyGroup> LostAlive(Lost);
	Lost->ActivateObjective(Context);
	Open->Destroy();
	TestEqual(TEXT("Losing the group fails an active objective even before BeginPlay"), Lost->GetObjectiveState(), EQuestObjectiveState::Failed);
	Definition->EnemyGroupReference.Reset();
	auto* Missing = CastChecked<UQuestObjectiveDefeatEnemyGroup>(Definition->CreateExecutionInstance(Context));
	TStrongObjectPtr<UQuestObjectiveDefeatEnemyGroup> MissingAlive(Missing);
	Missing->ActivateObjective(Group);
	TestEqual(TEXT("A missing reference fails even if Context itself is a group"), Missing->GetObjectiveState(), EQuestObjectiveState::Failed);
	TestTrue(TEXT("Missing references explain the required field"), Missing->LastDiagnostic.Contains(TEXT("Enemy Group Reference")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FQuestPlayDialogueFlow, "IronicRPG.Quest.Runtime.PlayDialogue",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FQuestPlayDialogueFlow::RunTest(const FString&)
{
	FFixture F;
	auto* Definition = GetMutableDefault<UQuestManagementTestDialogue>();
	TStrongObjectPtr<UNarrativeRuntimeGraph> DialogueGraph(NewObject<UNarrativeRuntimeGraph>());
	TGuardValue<TObjectPtr<UNarrativeRuntimeGraph>> GraphGuard(Definition->TestGraph, TObjectPtr<UNarrativeRuntimeGraph>(DialogueGraph.Get()));
	auto AddNode = [&DialogueGraph]()
	{
		auto* Node = NewObject<UNarrativeRuntimeNode>(DialogueGraph.Get());
		Node->NodeGuid = FGuid::NewGuid();
		auto* Output = NewObject<UNarrativeRuntimePin>(Node);
		Output->Parent = Node;
		Node->OutputPins.Add(Output);
		DialogueGraph->Nodes.Add(Node);
		return Node;
	};
	DialogueGraph->EntryNode = AddNode();
	auto* Named = AddNode();
	auto* StartInfo = NewObject<UNarrativeConditionalStartInfo>(Named);
	StartInfo->NodeGuid = Named->NodeGuid;
	StartInfo->StartName = TEXT("Briefing");
	StartInfo->StartId = FGuid::NewGuid();
	Named->NodeInfo = StartInfo;
	DialogueGraph->ConditionalStarts.Add(Named);
	auto* Line = AddNode();
	auto* LineInfo = NewObject<UNarrativeDialogueNodeInfo>(Line);
	LineInfo->NodeGuid = Line->NodeGuid;
	LineInfo->DialogueLine.DialogueText = FText::FromString(TEXT("Briefing in progress"));
	Line->NodeInfo = LineInfo;
	Line->InputPin = NewObject<UNarrativeRuntimePin>(Line);
	Line->InputPin->Parent = Line;
	Named->OutputPins[0]->Connection = Line->InputPin;

	auto& Node = F.Graph->Nodes[1];
	Node.NodeType = EQuestNodeType::PlayDialogue;
	Node.Objectives.Reset();
	Node.Transitions.Reset();
	Node.DialogueClass = UQuestManagementTestDialogue::StaticClass();
	Node.DialogueStart.Mode = EDialogueStartMode::Specific;
	Node.DialogueStart.StartId = StartInfo->StartId;
	F.Route(1, EQuestFlowOutput::Next, 2);
	F.Route(1, EQuestFlowOutput::Failed, 3);

	auto* Controller = F.World->SpawnActor<APlayerController>();
	if (!TestNotNull(TEXT("Local controller"), Controller)) { return false; }
	TStrongObjectPtr<ULocalPlayer> LocalPlayer(NewObject<ULocalPlayer>(GEngine));
	Controller->Player = LocalPlayer.Get();
	auto* Narrative = NewObject<UNarrativeSystemComponent>(Controller);
	Controller->AddInstanceComponent(Narrative);
	Narrative->RegisterComponent();
	TGuardValue<uint64> Frame(GFrameCounter, GFrameCounter);
	auto Tick = [&F]()
	{
		++GFrameCounter;
		F.World->GetTimerManager().Tick(0.001f);
	};

	TStrongObjectPtr<UQuestInstance> NamedQuest(FQuestSubsystemTestAccess::Accept(
		F.Service, UQuestManagementTestDefinition::StaticClass(), Controller));
	if (!TestNotNull(TEXT("Named entry quest accepted"), NamedQuest.Get())) { return false; }
	TestTrue(TEXT("Specific entry reaches the waiting line"), Narrative->IsDialogueActive());
	TestEqual(TEXT("Quest waits on Play Dialogue"), NamedQuest->GetCurrentNodeId(), Node.NodeGuid);

	TStrongObjectPtr<UQuestInstance> BusyQuest(FQuestSubsystemTestAccess::Accept(
		F.Service, UQuestManagementTestOtherDefinition::StaticClass(), Controller));
	if (!TestNotNull(TEXT("Second quest accepted"), BusyQuest.Get())) { return false; }
	TestEqual(TEXT("Busy request follows Failed"), BusyQuest->GetQuestStatus(), EQuestStatus::Failed);
	TestTrue(TEXT("Other quest leaves active playback alone"), Narrative->IsDialogueActive());

	Narrative->StopDialogue();
	Tick();
	TestEqual(TEXT("Cancelled requested playback follows Failed"), NamedQuest->GetQuestStatus(), EQuestStatus::Failed);

	Node.DialogueStart.Mode = EDialogueStartMode::Auto;
	TStrongObjectPtr<UQuestInstance> AutoQuest(FQuestSubsystemTestAccess::Accept(
		F.Service, UQuestManagementTestDefinition::StaticClass(), Controller));
	if (!TestNotNull(TEXT("Auto quest accepted"), AutoQuest.Get())) { return false; }
	TestFalse(TEXT("Auto falls back to the immediately completing default"), Narrative->IsDialogueActive());
	Tick();
	TestEqual(TEXT("Synchronous completion follows Completed"), AutoQuest->GetQuestStatus(), EQuestStatus::Succeeded);

	Node.DialogueStart.Mode = EDialogueStartMode::Specific;
	TStrongObjectPtr<UQuestInstance> CancelledQuest(FQuestSubsystemTestAccess::Accept(
		F.Service, UQuestManagementTestDefinition::StaticClass(), Controller));
	if (!TestNotNull(TEXT("Quest can play the named entry again"), CancelledQuest.Get())) { return false; }
	TestTrue(TEXT("Requested playback is active before cancellation"), Narrative->IsDialogueActive());
	TestTrue(TEXT("Quest cancellation is accepted"), CancelledQuest->CancelQuest());
	TestFalse(TEXT("Quest cancellation stops its playback"), Narrative->IsDialogueActive());
	Tick();
	TestEqual(TEXT("Late result cannot change cancelled Quest"), CancelledQuest->GetQuestStatus(), EQuestStatus::Cancelled);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FQuestManagementLifecycle, "IronicRPG.Quest.Runtime.AcceptProgressCompleteAndHistory",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FQuestManagementLifecycle::RunTest(const FString&)
{
	FFixture F;
	F.AddGoal(); F.AddGoal(true);
	TestEqual(TEXT("Unaccepted status"), F.Service->GetLatestQuestStatus(GetDefault<UQuestManagementTestDefinition>()->GetId()), EQuestStatus::Inactive);
	TStrongObjectPtr<UQuestInstance> Quest(F.Accept());
	if (!TestNotNull(TEXT("Accepted"), Quest.Get())) { return false; }
	TestTrue(TEXT("Registered before activation"), F.Observer->bRegisteredBeforeActivation);
	TestEqual(TEXT("One active quest"), F.Service->GetActiveQuests().Num(), 1);
	TestEqual(TEXT("Current Group name"), Quest->GetCurrentGroupName().ToString(), FString(TEXT("Collect supplies")));
	TestEqual(TEXT("Execution context defaults to GameInstance"), Quest->GetContextObject(), static_cast<UObject*>(F.Game.Get()));
	TestEqual(TEXT("Execution World"), Quest->GetWorld(), F.World);
	TestNull(TEXT("Duplicate Id rejected"), F.Accept());
	TestFalse(TEXT("Rejection explained"), F.Service->GetLastDiagnostic().IsEmpty());
	TestTrue(TEXT("Live independent goal"), F.Live() != F.Definition() && F.Live()->Settings != F.Definition()->Settings);
	F.Live()->Settings->Value = 99;
	TestEqual(TEXT("Nested definition unchanged"), F.Definition()->Settings->Value, 7);
	TestTrue(TEXT("Progress accepted"), F.Live()->ReportProgress(0.4f));
	TestEqual(TEXT("Progress view"), Quest->GetObjectiveViews()[0].Progress, 0.4f);
	F.Live()->CompleteObjective();
	TestEqual(TEXT("Other Required still pending"), Quest->GetQuestStatus(), EQuestStatus::Active);
	F.Live(1)->CompleteObjective();
	TestEqual(TEXT("Required group succeeds"), Quest->GetQuestStatus(), EQuestStatus::Succeeded);
	TestEqual(TEXT("Unfinished Optional cancelled"), F.Live(2)->GetObjectiveState(), EQuestObjectiveState::Cancelled);
	TestEqual(TEXT("One finish event"), F.Observer->Ends, 1);
	TestTrue(TEXT("History committed before end"), F.Observer->bHistoryReadyAtEnd && F.Observer->bClassReleasedAtEnd);
	TestTrue(TEXT("Live refs released"), Quest->GetCurrentObjectives().IsEmpty() && !Quest->GetWorld() && !Quest->GetContextObject());
	TestFalse(TEXT("Late completion rejected"), F.Live(2)->CompleteObjective());
	TestEqual(TEXT("Success count"), F.Service->GetQuestCompletionCount(Quest->GetQuestId()), int64(1));
	const auto History = F.Service->GetQuestHistory(Quest->GetQuestId());
	TestEqual(TEXT("Compact history includes all goals"), History[0].Objectives.Num(), 3);
	TestEqual(TEXT("Definition remains inactive"), F.Definition()->GetObjectiveState(), EQuestObjectiveState::Inactive);
	UQuestInstance* Next = F.Accept();
	TestTrue(TEXT("Can reaccept terminal class with new id"), Next && Next->GetInstanceId() != Quest->GetInstanceId());
	TestTrue(TEXT("Cancel by Id"), F.Service->CancelQuest(Quest->GetQuestId()));
	TestEqual(TEXT("Cancellation does not increment count"), F.Service->GetQuestCompletionCount(Quest->GetQuestId()), int64(1));
	TWeakObjectPtr<UQuestInstance> Released(Quest.Get());
	Quest.Reset(); F.Observer->Goals.Reset();
	CollectGarbage(RF_NoFlags);
	TestFalse(TEXT("History does not retain live instances or goals"), Released.IsValid());
	TestEqual(TEXT("History survives live instance collection"), F.Service->GetQuestHistory().Num(), 2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FQuestCompletionRewards, "IronicRPG.Quest.Runtime.CompletionRewards",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FQuestCompletionRewards::RunTest(const FString&)
{
	FFixture F;
	const FString PackageName = TEXT("/Temp/QuestRewardAutomation/") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
	TStrongObjectPtr<UItemAsset> Item(NewObject<UItemAsset>(CreatePackage(*PackageName), TEXT("QuestReward")));
	const FRPGId ItemId(FName(TEXT("i9675")));
	*FindFProperty<FStructProperty>(UItemAsset::StaticClass(), TEXT("Id"))->ContainerPtrToValuePtr<FRPGId>(Item.Get()) = ItemId;
	const FPrimaryAssetId AssetId = ItemId.ToPrimaryAssetId();
	UAssetManager::Get().RegisterSpecificPrimaryAsset(AssetId, FAssetData(Item.Get()));
	ON_SCOPE_EXIT
	{
		UAssetManager::Get().UnloadPrimaryAsset(AssetId);
		UAssetManager::Get().RemovePrimaryAssetsForTypeInMountPoint(UItemAsset::GetAssetTypeStatic(), PackageName);
	};

	UQuest* Definition = GetMutableDefault<UQuestManagementTestDefinition>();
	const TGuardValue<FGameplayRewards> RestoreRewards(Definition->CompletionRewards, {});
	auto& Reward = Definition->CompletionRewards.Items.AddDefaulted_GetRef();
	Reward.ItemId = ItemId;
	Reward.Quantity = 2;

	TStrongObjectPtr<UQuestInstance> Failed(F.Accept());
	if (!TestNotNull(TEXT("Quest with a reward is accepted"), Failed.Get())) { return false; }
	TestTrue(TEXT("The first run reaches a failed End"), Failed->GetCurrentObjectives()[0]->FailObjective());
	TestEqual(TEXT("Failure grants nothing"), Failed->GetRewardResult().State, EQuestRewardState::NotGranted);

	TStrongObjectPtr<UQuestInstance> Cancelled(F.Accept());
	if (!TestNotNull(TEXT("Quest can be accepted again"), Cancelled.Get())) { return false; }
	Cancelled->CancelQuest();
	TestEqual(TEXT("Cancellation grants nothing"), Cancelled->GetRewardResult().State, EQuestRewardState::NotGranted);

	TStrongObjectPtr<UQuestInstance> Succeeded(F.Accept());
	if (!TestNotNull(TEXT("Reward is captured for the accepted run"), Succeeded.Get())) { return false; }
	Reward.Quantity = 0;
	UQuestObjective* CompletedGoal = Succeeded->GetCurrentObjectives()[0];
	TestTrue(TEXT("The current run reaches the successful End"), CompletedGoal->CompleteObjective());
	TestEqual(TEXT("Successful End grants the captured reward"), Succeeded->GetRewardResult().State, EQuestRewardState::Granted);
	TestFalse(TEXT("An already completed objective cannot claim again"), CompletedGoal->CompleteObjective());
	const auto History = F.Service->GetQuestHistory(Succeeded->GetQuestId());
	TestTrue(TEXT("One successful reward outcome is recorded"), History.Num() == 3 && History.Last().RewardResult.State == EQuestRewardState::Granted);

	TStrongObjectPtr<UQuestInstance> InvalidReward(F.Accept());
	if (!TestNotNull(TEXT("The next run has an invalid reward"), InvalidReward.Get())) { return false; }
	TestTrue(TEXT("The invalid reward run reaches its authored End"), InvalidReward->GetCurrentObjectives()[0]->CompleteObjective());
	TestEqual(TEXT("Reward validation does not change the Quest End result"), InvalidReward->GetQuestStatus(), EQuestStatus::Succeeded);
	TestEqual(TEXT("Invalid reward failure is visible"), InvalidReward->GetRewardResult().State, EQuestRewardState::Failed);
	TestFalse(TEXT("Reward failure includes a diagnostic"), InvalidReward->GetRewardResult().Diagnostic.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FQuestEncounterCompletion, "IronicRPG.Quest.Runtime.EncounterCompletion",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FQuestEncounterCompletion::RunTest(const FString&)
{
	FFixture F;
	auto* Provider = IEnemyEncounterProvider::Find(F.World);
	if (!TestNotNull(TEXT("The game supplies its encounter save provider"), Provider)) { return false; }
	FEnemyEncounterKey Key;
	Key.ZoneId = FRPGId(TEXT("z.QuestEncounterAutomation"));
	Key.EncounterId = TEXT("TestAmbush");
	auto* Settings = CastChecked<ARPGWorldSettings>(F.World->GetWorldSettings());
	*FindFProperty<FStructProperty>(Settings->GetClass(), TEXT("GameZoneId"))->ContainerPtrToValuePtr<FRPGId>(Settings) = Key.ZoneId;
	auto* Group = F.World->SpawnActor<AEnemyGroup>();
	Group->bAllowFutureEnemies = true;
	Group->bPersistWhenCleared = true;
	Group->bClearOnDefeatAll = false;
	Group->EncounterId = Key.EncounterId;
	AActor* Survivor = UE::IronicRPG::Tests::CreateCombatActor(*F.World);
	AActor* Unrelated = UE::IronicRPG::Tests::CreateCombatActor(*F.World);
	if (!TestTrue(TEXT("Register a living encounter member"), Group->RegisterEnemy(Survivor).IsValid())) { return false; }
	auto* Definition = GetMutableDefault<UQuestManagementTestDefinition>();
	const TGuardValue<TArray<FEnemyEncounterKey>> RestoreGate(Definition->BlockAcceptanceWhenCleared, { Key });
	const TGuardValue<TArray<FEnemyEncounterKey>> RestoreRetirement(Definition->RetireEncountersOnSuccess, { Key });
	if (!TestNotNull(TEXT("The encounter is eligible before success"), F.Accept())) { return false; }
	F.Live()->FailObjective();
	TestFalse(TEXT("A failing End never clears the encounter"), Provider->IsEnemyEncounterCleared(*F.World, Key));
	TestTrue(TEXT("A failing End leaves members in play"), IsValid(Survivor));
	if (!TestNotNull(TEXT("The quest can be retried after failure"), F.Accept())) { return false; }
	F.Live(F.Observer->Goals.Num() - 1)->CompleteObjective();
	TestTrue(TEXT("Successful End clears the encounter through the save provider"), Provider->IsEnemyEncounterCleared(*F.World, Key));
	TestFalse(TEXT("Successful End removes the living encounter member"), IsValid(Survivor));
	TestTrue(TEXT("Other enemies remain in play"), IsValid(Unrelated));
	TestNull(TEXT("The configured acceptance gate rejects the cleared encounter"), F.Accept());
	TStrongObjectPtr<UQuestObjectiveDefeatEnemyGroup> SavedGoal(NewObject<UQuestObjectiveDefeatEnemyGroup>());
	SavedGoal->EnemyGroupReference = TSoftObjectPtr<AEnemyGroup>(FSoftObjectPath(TEXT("/Game/Test/Absent.Absent:PersistentLevel.EnemyGroup")));
	SavedGoal->SavedEncounter = Key;
	AActor* Context = F.World->SpawnActor<AActor>();
	TStrongObjectPtr<UQuestObjective> Goal(SavedGoal->CreateExecutionInstance(Context));
	if (!TestNotNull(TEXT("Create the saved-clear objective execution"), Goal.Get())) { return false; }
	if (!TestTrue(TEXT("Activate the saved-clear objective"), Goal->ActivateObjective(Context))) { return false; }
	TestEqual(TEXT("An objective can acknowledge a saved clear while its group is unloaded"), Goal->GetObjectiveState(), EQuestObjectiveState::Succeeded);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FQuestJournalSnapshot, "IronicRPG.Quest.Runtime.Journal",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FQuestJournalSnapshot::RunTest(const FString&)
{
	FFixture F;
	auto* Definition = GetMutableDefault<UQuestManagementTestDefinition>();
	const TGuardValue<FGameplayTag> RestoreCategory(Definition->QuestCategory.Tag, RPGQuestCategory::Main);
	auto* Field = FindFProperty<FTextProperty>(Definition->GetClass(), TEXT("Description"));
	const TGuardValue<FText> RestoreDescription(*Field->ContainerPtrToValuePtr<FText>(Definition), FText::FromString(TEXT("Journal quest details.")));
	F.Definition()->Description = FText::FromString(TEXT("Find the supplies."));
	int32 Notifications = 0;
	auto& Changed = F.Service->OnQuestJournalChanged();
	const FDelegateHandle Handle = Changed.AddLambda([&Notifications]() { ++Notifications; });
	ON_SCOPE_EXIT { Changed.Remove(Handle); };

	TestTrue(TEXT("An empty journal contains no quests"), F.Service->ReadQuestJournal().IsEmpty());
	const auto* First = F.Accept();
	if (!TestNotNull(TEXT("Main quest accepted"), First)) { return false; }
	UQuestObjective* Goal = First->GetCurrentObjectives()[0];
	Goal->ReportProgress(0.5f);
	TArray<FQuestJournalEntry> Journal = F.Service->ReadQuestJournal();
	if (!TestEqual(TEXT("An accepted quest appears once"), Journal.Num(), 1)) { return false; }
	TestEqual(TEXT("The entry captures the authored category"), Journal[0].Category, FGameplayTag(RPGQuestCategory::Main));
	TestEqual(TEXT("The entry retains the authored description"), Journal[0].Description.ToString(), FString(TEXT("Journal quest details.")));
	TestEqual(TEXT("The current stage comes from the graph"), Journal[0].Stage.ToString(), FString(TEXT("Collect supplies")));
	TestTrue(TEXT("Objectives include their description"), Journal[0].Objectives.ToString().Contains(TEXT("Find the supplies.")));
	TestTrue(TEXT("Progress updates the journal"), Journal[0].Objectives.ToString().Contains(TEXT("50")));
	TestFalse(TEXT("The quest is still active"), Journal[0].bCompleted);

	Goal->CompleteObjective();
	Journal = F.Service->ReadQuestJournal();
	if (!TestEqual(TEXT("Completing preserves a single journal entry"), Journal.Num(), 1)) { return false; }
	TestTrue(TEXT("The quest is now complete"), Journal[0].bCompleted);
	TestEqual(TEXT("The completed entry retains its description"), Journal[0].Description.ToString(), FString(TEXT("Journal quest details.")));
	TestTrue(TEXT("Closed objectives retain their state"), Journal[0].Objectives.ToString().Contains(TEXT("Completed")));

	Definition->QuestCategory.Tag = RPGQuestCategory::Side;
	const auto* Replay = F.Accept();
	if (!TestNotNull(TEXT("Quest can be accepted again"), Replay)) { return false; }
	Journal = F.Service->ReadQuestJournal();
	if (!TestEqual(TEXT("An active replay replaces the historical row"), Journal.Num(), 1)) { return false; }
	TestFalse(TEXT("The replay is in progress"), Journal[0].bCompleted);
	TestEqual(TEXT("The replay uses the latest authored category"), Journal[0].Category, FGameplayTag(RPGQuestCategory::Side));

	const auto* Legacy = FQuestSubsystemTestAccess::Accept(F.Service, UQuestManagementTestOtherDefinition::StaticClass(), F.Game.Get());
	if (!TestNotNull(TEXT("An unclassified legacy quest is still accepted"), Legacy)) { return false; }
	Journal = F.Service->ReadQuestJournal();
	TestTrue(TEXT("Unclassified quests appear in Other"), Journal.ContainsByPredicate([Legacy](const FQuestJournalEntry& Entry)
	{
		return Entry.QuestId == Legacy->GetQuestId() && Entry.Category == RPGQuestCategory::Other;
	}));
	TestTrue(TEXT("Accept, progress and completion notify observers"), Notifications >= 3);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FQuestManagementRoutes, "IronicRPG.Quest.Runtime.RequiredOptionalAndFailureRoutes",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FQuestManagementRoutes::RunTest(const FString&)
{
	FFixture F;
	F.AddGoal(true);
	TStrongObjectPtr<UQuestInstance> First(F.Accept());
	F.Live(1)->FailObjective();
	TestEqual(TEXT("Optional failure nonblocking"), First->GetQuestStatus(), EQuestStatus::Active);
	F.Live()->FailObjective();
	TestEqual(TEXT("Required failure follows Failed route"), First->GetQuestStatus(), EQuestStatus::Failed);
	TestEqual(TEXT("Authored End reason"), First->GetEndReason(), EQuestEndReason::EndNode);
	TestEqual(TEXT("Failure does not increment success count"), F.Service->GetQuestCompletionCount(First->GetQuestId()), int64(0));
	// A Failed route may lead to another Group rather than ending the quest.
	F.Graph->Nodes[3].NodeType = EQuestNodeType::ObjectiveGroup;
	F.AddGoal(false, 3);
	F.Route(3, EQuestFlowOutput::Succeeded, 2);
	F.Route(3, EQuestFlowOutput::Failed, 2);
	TStrongObjectPtr<UQuestInstance> Recovery(F.Accept());
	F.Live(2)->FailObjective();
	TestEqual(TEXT("Recovery group entered once"), F.Observer->Groups, 3);
	TestEqual(TEXT("Alternative input merge waits for current route only"), Recovery->GetQuestStatus(), EQuestStatus::Active);
	F.Live(4)->CompleteObjective();
	TestEqual(TEXT("Recovery reaches success"), Recovery->GetQuestStatus(), EQuestStatus::Succeeded);
	TestEqual(TEXT("Both stages retained"), Recovery->GetObjectiveViews().Num(), 3);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FQuestManagementSynchronous, "IronicRPG.Quest.Runtime.BatchSynchronousActivation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FQuestManagementSynchronous::RunTest(const FString&)
{
	FFixture F;
	F.Definition()->bCompleteOnActivate = true;
	F.AddGoal()->bCompleteOnActivate = true;
	F.AddGoal(true)->bCompleteOnActivate = true;
	UQuestInstance* Quest = F.Accept();
	if (!TestNotNull(TEXT("Synchronous Quest accepted"), Quest)) { return false; }
	TestEqual(TEXT("May complete before Accept returns"), Quest->GetQuestStatus(), EQuestStatus::Succeeded);
	for (int32 Index = 0; Index < 3; ++Index)
	{
		TestEqual(TEXT("Every goal activated despite early completion"), F.Live(Index)->Activations, 1);
		TestEqual(TEXT("Every goal cleaned once"), F.Live(Index)->Deactivations, 1);
		TestEqual(TEXT("Optional synchronous completion retained"), Quest->GetObjectiveViews()[Index].State, EQuestObjectiveState::Succeeded);
	}
	TestEqual(TEXT("No repeated graph completion"), F.Observer->Ends, 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FQuestManagementCancellation, "IronicRPG.Quest.Runtime.CancellationAndSiblingCleanupFence",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FQuestManagementCancellation::RunTest(const FString&)
{
	FFixture F;
	F.Definition()->bCompleteSiblingOnCleanup = true;
	F.AddGoal(true);
	TStrongObjectPtr<UQuestInstance> Quest(F.Accept());
	TestTrue(TEXT("Cancel instance API"), Quest->CancelQuest());
	TestEqual(TEXT("Cancelled status"), Quest->GetQuestStatus(), EQuestStatus::Cancelled);
	TestEqual(TEXT("Caller reason"), Quest->GetEndReason(), EQuestEndReason::CancelledByCaller);
	TestFalse(TEXT("Cleanup cannot manufacture sibling success"), F.Live()->bCompletedSibling);
	TestEqual(TEXT("Sibling cancelled"), F.Live(1)->GetObjectiveState(), EQuestObjectiveState::Cancelled);
	TestFalse(TEXT("Duplicate cancel rejected"), Quest->CancelQuest());
	TestFalse(TEXT("Late progress rejected"), F.Live()->ReportProgress(0.8f));
	TestTrue(TEXT("Goal listener detached"), !F.Live()->OnFinished.IsBound() && !F.Live()->OnProgressChanged.IsBound());
	for (int32 Index = 0; Index < 2; ++Index)
	{
		TestEqual(TEXT("Cleaned once"), F.Live(Index)->Deactivations, 1);
		TestTrue(TEXT("Context available during goal cleanup"), F.Live(Index)->bContextAvailableDuringCleanup);
	}
	TStrongObjectPtr<UQuestInstance> CancelledGoal(F.Accept());
	F.Live(2)->CancelObjective();
	TestEqual(TEXT("Unexpected Required cancellation cancels quest"), CancelledGoal->GetEndReason(), EQuestEndReason::ObjectiveCancelled);
	F.Accept();
	FQuestSubsystemTestAccess::Accept(F.Service, UQuestManagementTestOtherDefinition::StaticClass());
	TestEqual(TEXT("Multiple classes concurrent"), F.Service->GetActiveQuests().Num(), 2);
	TestEqual(TEXT("Cancel all count"), F.Service->CancelAllQuests(), 2);
	TestTrue(TEXT("No active instances"), F.Service->GetActiveQuests().IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FQuestManagementEarlyCancel, "IronicRPG.Quest.Runtime.CancelDuringAcceptanceGroupOrActivation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FQuestManagementEarlyCancel::RunTest(const FString&)
{
	FFixture F;
	F.AddGoal();
	F.Observer->bCancelOnAccepted = true;
	TestEqual(TEXT("Accepted callback may cancel"), F.Accept()->GetQuestStatus(), EQuestStatus::Cancelled);
	TestEqual(TEXT("No goal instantiated"), F.Observer->Goals.Num(), 0);
	F.Observer->bCancelOnAccepted = false;
	F.Observer->bCancelOnGroup = true;
	TestEqual(TEXT("Group callback may cancel"), F.Accept()->GetQuestStatus(), EQuestStatus::Cancelled);
	TestEqual(TEXT("First goal never activated"), F.Live()->Activations, 0);
	TestEqual(TEXT("Second goal never activated"), F.Live(1)->Activations, 0);
	TestFalse(TEXT("Inactive old goal cannot be activated later"), F.Live(1)->ActivateObjective(F.Game.Get()));
	F.Observer->bCancelOnGroup = false;
	F.Definition()->bCancelOnActivate = true;
	TestEqual(TEXT("Activation may cancel"), F.Accept()->GetQuestStatus(), EQuestStatus::Cancelled);
	TestEqual(TEXT("Current goal cleaned"), F.Live(2)->Deactivations, 1);
	TestEqual(TEXT("Later activation suppressed"), F.Live(3)->Activations, 0);
	TestEqual(TEXT("Single notification per cancellation"), F.Observer->Ends, 3);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FQuestManagementReentrancy, "IronicRPG.Quest.Runtime.NotificationReentrancyAndGarbageCollection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FQuestManagementReentrancy::RunTest(const FString&)
{
	FFixture F;
	F.Observer->bCollectOnProgress = true;
	F.Observer->bCollectOnEnd = true;
	F.Observer->bCancelOnProgress = true;
	F.Observer->bReacceptOnEnd = true;
	TStrongObjectPtr<UQuestInstance> Quest(F.Accept());
	TestTrue(TEXT("Progress report survives nested callbacks and GC"), F.Live()->ReportProgress(0.5f));
	TestEqual(TEXT("Progress callback cancellation"), Quest->GetQuestStatus(), EQuestStatus::Cancelled);
	TestTrue(TEXT("End sees committed history and released slot"), F.Observer->bHistoryReadyAtEnd && F.Observer->bClassReleasedAtEnd);
	TestNotNull(TEXT("Reaccept inside end notification"), F.Observer->Replacement.Get());
	TestEqual(TEXT("Replacement active"), F.Service->GetActiveQuest(Quest->GetQuestId()), F.Observer->Replacement.Get());
	TestEqual(TEXT("Only old instance ended"), F.Observer->Ends, 1);
	TestEqual(TEXT("Old cleanup cannot cancel replacement"), F.Observer->Replacement->GetQuestStatus(), EQuestStatus::Active);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FQuestManagementValidation, "IronicRPG.Quest.Runtime.RejectDraftMalformedAndCyclicGraphs",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FQuestManagementValidation::RunTest(const FString&)
{
	FFixture F;
	const auto OriginalNodes = F.Graph->Nodes;
	auto Reject = [&](const TCHAR* Label)
	{
		TestNull(Label, F.Accept());
		TestFalse(TEXT("Validation explains failure"), F.Service->GetLastDiagnostic().IsEmpty());
		TestEqual(TEXT("No accepted notification on validation failure"), F.Observer->Accepts, 0);
		F.Graph->Nodes = OriginalNodes;
	};
	F.Graph->bIsFlowComplete = true;
	F.Graph->Nodes[1].Transitions.Pop(); Reject(TEXT("Completeness hint cannot bypass missing routes"));
	const auto DuplicateRoute = F.Graph->Nodes[1].Transitions[0];
	F.Graph->Nodes[1].Transitions.Add(DuplicateRoute); Reject(TEXT("Duplicate output role"));
	F.Graph->Nodes[1].Transitions[0].TargetNodeGuid = FGuid::NewGuid(); Reject(TEXT("Dangling route"));
	F.Graph->Nodes[1].Transitions[0].TargetNodeGuid = F.Graph->Nodes[1].NodeGuid; Reject(TEXT("Cycle"));
	F.Graph->Nodes[2].NodeGuid = F.Graph->Nodes[3].NodeGuid; Reject(TEXT("Duplicate node id"));
	F.Graph->Nodes[1].Objectives[0] = nullptr; Reject(TEXT("Null Objective"));
	TStrongObjectPtr<UQuestManagementTestGoal> ForeignGoal(NewObject<UQuestManagementTestGoal>());
	F.Graph->Nodes[1].Objectives[0] = ForeignGoal.Get(); Reject(TEXT("Foreign Objective definition"));
	UQuestObjective* DuplicateGoal = F.Graph->Nodes[1].Objectives[0];
	F.Graph->Nodes[1].Objectives.Add(DuplicateGoal); Reject(TEXT("Duplicate Objective"));
	F.Definition()->Requirement = EQuestObjectiveRequirement::Optional; Reject(TEXT("No Required Objective"));
	F.Definition()->Requirement = EQuestObjectiveRequirement::Required;
	F.Graph->Nodes[0].Transitions.Reset();
	F.Graph->bIsFlowComplete = false;
	TestNotNull(TEXT("Valid legacy Start route independent of editor hint"), F.Accept());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FQuestManagementWorldLifetime, "IronicRPG.Quest.Runtime.ContextWorldShutdownAndGameInstanceIsolation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FQuestManagementWorldLifetime::RunTest(const FString&)
{
	FFixture F;
	{
		FFixture Other;
		TestNotNull(TEXT("Other instance accepts same class"), Other.Accept());
		TestNotNull(TEXT("First instance independently accepts"), F.Accept());
		TestNull(TEXT("Foreign context rejected"),
		FQuestSubsystemTestAccess::Accept(F.Service, UQuestManagementTestOtherDefinition::StaticClass(), Other.Game.Get()));
		F.Service->CancelAllQuests();
		TestTrue(TEXT("Other registry unaffected"), Other.Service->HasActiveQuest(GetDefault<UQuestManagementTestDefinition>()->GetId()));
	}
	auto* Context = F.World->SpawnActor<AActor>();
	TStrongObjectPtr<UQuestInstance> Quest(FQuestSubsystemTestAccess::Accept(F.Service, UQuestManagementTestDefinition::StaticClass(), Context));
	Context->Destroy();
	FWorldDelegates::OnWorldTickStart.Broadcast(F.World, LEVELTICK_All, 0.f);
	TestEqual(TEXT("Destroyed context cancels tracking"), Quest->GetEndReason(), EQuestEndReason::ContextLost);
	TStrongObjectPtr<UQuestInstance> WorldQuest(F.Accept());
	FWorldDelegates::OnWorldCleanup.Broadcast(F.World, false, false);
	TestEqual(TEXT("World cleanup cancels tracking"), WorldQuest->GetEndReason(), EQuestEndReason::WorldEnded);
	TStrongObjectPtr<UQuestInstance> ShutdownQuest(F.Accept());
	F.Game->Shutdown(); F.bShutdown = true;
	TestEqual(TEXT("Service shutdown cancels tracking"), ShutdownQuest->GetEndReason(), EQuestEndReason::Shutdown);
	TestNull(TEXT("Shutdown service rejects acceptance"), F.Accept());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FQuestManagementCompiledBlueprint, "IronicRPG.Quest.Runtime.CompiledQuestBlueprintExecution",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FQuestManagementCompiledBlueprint::RunTest(const FString&)
{
	FFixture F;
	TStrongObjectPtr<UQuestBlueprintFactory> Factory(NewObject<UQuestBlueprintFactory>());
	TStrongObjectPtr<UQuestBlueprint> Blueprint(CastChecked<UQuestBlueprint>(Factory->FactoryCreateNew(UQuestBlueprint::StaticClass(),
		GetTransientPackage(), MakeUniqueObjectName(GetTransientPackage(), UQuestBlueprint::StaticClass()),
		RF_Transient, nullptr, GWarn, TEXT("QuestManagementTest"))));
	auto* Graph = FRPGGraphEditorUtils::GetGraphByName(Blueprint.Get(), UQuestBlueprint::QuestGraphName);
	FRPGNewNodeAction GroupAction(FText(), FText(), FText(), UQuestObjectiveGroupGraphNode::StaticClass());
	FRPGNewNodeAction EndAction(FText(), FText(), FText(), UQuestEndGraphNode::StaticClass());
	auto* Group = CastChecked<UQuestObjectiveGroupGraphNode>(GroupAction.PerformAction(Graph, nullptr, FVector2D(200, 0)));
	auto* End = CastChecked<UQuestEndGraphNode>(EndAction.PerformAction(Graph, nullptr, FVector2D(400, 0)));
	auto* Info = Group->GetNodeInfoAs<UQuestObjectiveGroupNodeInfo>();
	auto* Goal = NewObject<UQuestObjectiveLogicTest>(Info);
	Info->Objectives.Add(Goal);
	TestTrue(TEXT("Start to Group"), Graph->GetSchema()->TryCreateConnection(Graph->Nodes[0]->Pins[0], Group->Pins[0]));
	TestTrue(TEXT("Succeeded to End"), Graph->GetSchema()->TryCreateConnection(Group->Pins[1], End->Pins[0]));
	TestTrue(TEXT("Failed to same End input"), Graph->GetSchema()->TryCreateConnection(Group->Pins[2], End->Pins[0]));
	Blueprint->AuthoredId = FRPGId(TEXT("q9897"));
	FKismetEditorUtilities::CompileBlueprint(Blueprint.Get());
	TestEqual(TEXT("Authoring compiler succeeds"), Blueprint->Status, BS_UpToDate);
	TStrongObjectPtr<UQuestInstance> Quest(FQuestSubsystemTestAccess::Accept(F.Service, Blueprint->GeneratedClass.Get()));
	if (!TestNotNull(TEXT("Real compiled Quest accepted"), Quest.Get())) { return false; }
	TestEqual(TEXT("Actual objective executes"), CastChecked<UQuestObjectiveLogicTest>(Quest->GetCurrentObjectives()[0])->Activations, 1);
	Quest->GetCurrentObjectives()[0]->CompleteObjective();
	TestEqual(TEXT("Compiled typed routes reach End"), Quest->GetQuestStatus(), EQuestStatus::Succeeded);
	TestEqual(TEXT("Editor definition unchanged"), Goal->GetObjectiveState(), EQuestObjectiveState::Inactive);
	TestEqual(TEXT("BP Id history query"), F.Service->GetQuestCompletionCount(Blueprint->AuthoredId), int64(1));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FQuestManagementTickTest, "IronicRPG.Quest.Runtime.TickCompletionCancellationAndReaccept",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FQuestManagementTickTest::RunTest(const FString&)
{
	FFixture F;
	auto* Definition = NewObject<UQuestObjectiveTickTest>(F.Graph.Get());
	Definition->bTickEnabled = true;
	F.Graph->Nodes[1].Objectives[0] = Definition;
	auto* Optional = NewObject<UQuestObjectiveTickTest>(F.Graph.Get());
	Optional->bTickEnabled = true; Optional->Requirement = EQuestObjectiveRequirement::Optional; Optional->TargetDistance = 1000.f;
	F.Graph->Nodes[1].Objectives.Add(Optional);
	TStrongObjectPtr<UQuestInstance> Quest(F.Accept());
	if (!TestNotNull(TEXT("Tick Quest accepted"), Quest.Get())) { return false; }
	auto* Live = CastChecked<UQuestObjectiveTickTest>(F.Observer->Goals[0]);
	auto* LiveOptional = CastChecked<UQuestObjectiveTickTest>(F.Observer->Goals[1]);
	FTickableGameObject::TickObjects(F.World, LEVELTICK_All, false, 1.f);
	TestEqual(TEXT("Continuous objective advances graph to success End"), Quest->GetQuestStatus(), EQuestStatus::Succeeded);
	TestFalse(TEXT("Required unregistered"), Live->IsTickable());
	TestEqual(TEXT("Unfinished Optional cancelled"), LiveOptional->GetObjectiveState(), EQuestObjectiveState::Cancelled);
	const int32 OptionalTicks = LiveOptional->Ticks;
	FTickableGameObject::TickObjects(F.World, LEVELTICK_All, false, 0.1f);
	TestEqual(TEXT("Optional receives no ticks after stage exit"), LiveOptional->Ticks, OptionalTicks);
	F.Observer->bCancelOnProgress = true; F.Observer->bCollectOnProgress = true; F.Observer->bReacceptOnEnd = true;
	TStrongObjectPtr<UQuestInstance> Cancelled(F.Accept());
	auto* OldGoal = CastChecked<UQuestObjectiveTickTest>(F.Observer->Goals[2]);
	FTickableGameObject::TickObjects(F.World, LEVELTICK_All, false, 0.25f);
	TestEqual(TEXT("Cancellation during Tick report survives GC"), Cancelled->GetQuestStatus(), EQuestStatus::Cancelled);
	TestEqual(TEXT("Cancelled tick cleans once"), OldGoal->Deactivations, 1);
	TestFalse(TEXT("Cancelled tick unregistered"), OldGoal->IsTickable());
	if (TestNotNull(TEXT("End callback reaccepts during native ticking"), F.Observer->Replacement.Get()))
	{
		auto* NewGoal = CastChecked<UQuestObjectiveTickTest>(F.Observer->Replacement->GetCurrentObjectives()[0]);
		TestEqual(TEXT("Newly accepted goal waits for a future dispatch"), NewGoal->Ticks, 0);
		F.Observer->bCancelOnProgress = false;
		FTickableGameObject::TickObjects(F.World, LEVELTICK_All, false, 1.f);
		TestEqual(TEXT("Replacement independently completes"), F.Observer->Replacement->GetQuestStatus(), EQuestStatus::Succeeded);
	}
	TestEqual(TEXT("Only two successful runs counted"), F.Service->GetQuestCompletionCount(Quest->GetQuestId()), int64(2));
	return true;
}

namespace QuestManagementTests
{
	struct FIdAcceptanceState
	{
	public:
		TUniquePtr<FFixture> Runtime = MakeUnique<FFixture>();
		TStrongObjectPtr<UQuestAcceptRequest> Request;
		TStrongObjectPtr<UQuestAcceptAsyncAction> Action;
		TStrongObjectPtr<AQuestPrerequisiteTestContext> AcceptanceContext;
		TStrongObjectPtr<UNarrativeRuntimeGraph> GrantGraph;
		TStrongObjectPtr<UNarrativeRuntimeGraph> PreviousDialogueGraph;
		TWeakObjectPtr<UNarrativeSystemComponent> Narrative;
		TStrongObjectPtr<ADialogueTrigger> SceneTrigger;
		TWeakObjectPtr<AActor> SceneSpeaker;
		FGuid SceneSpeakerId = FGuid::NewGuid();
		TArray<FSpeakerData> PreviousSpeakers;
		TStrongObjectPtr<AEnemyGroup> SceneGroup;
		TWeakObjectPtr<AActor> SceneEnemy;
		int32 GrantStage = 0;
		bool bVerifyingAction = false;
		int32 PrerequisiteStage = 0;
		FString Directory;
		FString Root;
		FString Filename;
		FString PackageName;
		FRPGId Id;
		double Started = FPlatformTime::Seconds();
	public:
		~FIdAcceptanceState()
		{
			Runtime->Service->CancelAllQuests();
			Runtime.Reset(); Request.Reset();
			if (GrantGraph)
			{
				auto* Definition = GetMutableDefault<UQuestManagementTestDialogue>();
				Definition->TestGraph = PreviousDialogueGraph.Get();
				Definition->Speakers = PreviousSpeakers;
			}
			if (auto* Package = FindPackage(nullptr, *PackageName))
			{
				if (auto* Blueprint = FindObject<UQuestBlueprint>(Package, TEXT("Quest")))
				{
					FAssetRegistryModule::AssetDeleted(Blueprint);
					Blueprint->ClearFlags(RF_Public | RF_Standalone); Blueprint->SetFlags(RF_Transient);
				}
				Package->SetDirtyFlag(false); ResetLoaders(Package);
			}
			if (FParse::Param(FCommandLine::Get(), TEXT("QuestPrimaryAssetCookFixture")))
			{
				const FString Backup = FPaths::ProjectSavedDir() / TEXT("Backups/QuestPrimaryAsset");
				IFileManager::Get().Copy(*(Backup / TEXT("CookFixture.uasset")), *Filename);
				FFileHelper::SaveStringToFile(PackageName, *(Backup / TEXT("CookFixturePackage.txt")));
			}
			IFileManager::Get().Delete(*Filename);
			FPackageName::UnRegisterMountPoint(Root, Directory + TEXT("/"));
		}

		void PrepareDialogueGrant()
		{
			GrantGraph.Reset(NewObject<UNarrativeRuntimeGraph>());
			auto* Definition = GetMutableDefault<UQuestManagementTestDialogue>();
			PreviousDialogueGraph.Reset(Definition->TestGraph);
			PreviousSpeakers = Definition->Speakers;
			Definition->TestGraph = GrantGraph.Get();
			auto AddNode = [this](bool bEntry)
			{
				auto* Node = NewObject<UNarrativeRuntimeNode>(GrantGraph.Get());
				Node->NodeGuid = FGuid::NewGuid();
				if (!bEntry)
				{
					Node->InputPin = NewObject<UNarrativeRuntimePin>(Node);
					Node->InputPin->Parent = Node;
				}
				auto* Output = NewObject<UNarrativeRuntimePin>(Node);
				Output->Parent = Node;
				Node->OutputPins.Add(Output);
				GrantGraph->Nodes.Add(Node);
				return Node;
			};
			GrantGraph->EntryNode = AddNode(true);
			auto* Grant = AddNode(false);
			auto* Info = NewObject<UNarrativeGrantQuestNodeInfo>(Grant);
			Info->NodeGuid = Grant->NodeGuid;
			Info->QuestId = Id;
			Grant->NodeInfo = Info;
			GrantGraph->EntryNode->OutputPins[0]->Connection = Grant->InputPin;
			Grant->OutputPins[0]->PinName = TEXT("Accepted");
			auto* Failed = NewObject<UNarrativeRuntimePin>(Grant);
			Failed->PinName = TEXT("Failed");
			Failed->Parent = Grant;
			Grant->OutputPins.Add(Failed);
			for (UNarrativeRuntimePin* Output : Grant->OutputPins)
			{
				auto* Line = AddNode(false);
				auto* LineInfo = NewObject<UNarrativeDialogueNodeInfo>(Line);
				LineInfo->NodeGuid = Line->NodeGuid;
				LineInfo->DialogueLine.DialogueText = FText::FromName(Output->PinName);
				Line->NodeInfo = LineInfo;
				Output->Connection = Line->InputPin;
			}
			auto* Player = Runtime->World->SpawnActor<APlayerController>();
			Player->SetAsLocalPlayerController();
			Narrative = NewObject<UNarrativeSystemComponent>(Player);
			Player->AddInstanceComponent(Narrative.Get());
			Narrative->RegisterComponent();
		}
	};
}

DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FQuestVerifyIdAcceptance, FAutomationTestBase*, Test,
	TSharedPtr<QuestManagementTests::FIdAcceptanceState>, State);
bool FQuestVerifyIdAcceptance::Update()
{
	State->Runtime->World->GetTimerManager().Tick(0.1f);
	if (State->GrantStage != 0)
	{
		auto* Narrative = State->Narrative.Get();
		if (Narrative->GetPlaybackState() == ENarrativePlaybackState::WaitingForQuestAcceptance &&
			FPlatformTime::Seconds() - State->Started < 20.) { return false; }
		if (State->GrantStage == 4)
		{
			Test->TestEqual(TEXT("Completing the Conditional Start finishes the quest"),
				State->Runtime->Service->GetLatestQuestStatus(State->Id), EQuestStatus::Succeeded);
			Test->TestEqual(TEXT("The scene-bound grant contributes one completion"), State->Runtime->Service->GetQuestCompletionCount(State->Id), int64(4));
			auto* QuestClass = FindObject<UClass>(nullptr, *(State->PackageName + TEXT(".Quest_C")));
			auto* CompiledGraph = const_cast<UQuestGraph*>(QuestClass->GetDefaultObject<UQuest>()->GetRuntimeGraph());
			State->SceneGroup.Reset(State->Runtime->World->SpawnActor<AEnemyGroup>());
			State->SceneEnemy = UE::IronicRPG::Tests::CreateCombatActor(*State->Runtime->World);
			State->SceneGroup->PlacedEnemies.Add(State->SceneEnemy.Get());
			CastChecked<UQuestObjectiveDefeatEnemyGroup>(CompiledGraph->Nodes[1].Objectives[0])->EnemyGroupReference = State->SceneGroup.Get();
			Test->TestTrue(TEXT("A fresh grant can reuse the same Trigger"),
				State->SceneTrigger->TryStartDialogue(CastChecked<APlayerController>(Narrative->GetOwner())));
			State->GrantStage = 5; State->Started = FPlatformTime::Seconds();
			return false;
		}
		if (State->GrantStage == 5)
		{
			auto* Quest = State->Runtime->Service->GetActiveQuest(State->Id);
			if (!Test->TestNotNull(TEXT("The second grant waits for its objective"), Quest)) { return true; }
			Narrative->StopDialogue();
			State->SceneTrigger->Destroy();
			UE::IronicRPG::Tests::DefeatCombatActor(*State->SceneEnemy.Get());
			Test->TestEqual(TEXT("A lost granting Trigger follows the failed dialogue route"), Quest->GetQuestStatus(), EQuestStatus::Failed);
			Test->TestFalse(TEXT("A lost source must not silently start a speakerless dialogue"), Narrative->IsDialogueActive());
			Test->TestTrue(TEXT("The failed route explains the lost source"), Quest->GetLastDiagnostic().Contains(TEXT("granting Dialogue Trigger")));
			Test->TestEqual(TEXT("The failed replay does not count as another completion"),
				State->Runtime->Service->GetQuestCompletionCount(State->Id), int64(4));
			return true;
		}
		if (State->GrantStage == 3)
		{
			auto* Quest = State->Runtime->Service->GetActiveQuest(State->Id);
			if (!Quest)
			{
				const auto Facts = State->SceneGroup->GetGroupProgress();
				const auto& Goals = State->Runtime->Observer->Goals;
				Test->AddInfo(FString::Printf(TEXT("Grant=%s Service=%s Completions=%lld Group=%d/%d/%d Sealed=%d Missing=%d Unavailable=%d LastGoal=%s"),
					*Narrative->LastDiagnostic, *State->Runtime->Service->GetLastDiagnostic(), State->Runtime->Service->GetQuestCompletionCount(State->Id),
					Facts.DefeatedCount, Facts.RegisteredCount, Facts.PlannedCount, Facts.bRegistrationComplete, Facts.bHasMissingMembers,
					Facts.bUnavailable, Goals.IsEmpty() ? TEXT("None") : *Goals.Last()->GetClass()->GetName()));
			}
			if (!Test->TestNotNull(TEXT("A grant with a scene group starts the actual native defeat objective"), Quest)) { return true; }
			Test->TestEqual(TEXT("Grant Quest keeps player context independent of the objective reference"), Quest->GetContextObject(),
				static_cast<UObject*>(Narrative->GetOwner()));
			Narrative->StopDialogue();
			Test->TestEqual(TEXT("Stopping the granting dialogue does not cancel the accepted fight"), Quest->GetQuestStatus(), EQuestStatus::Active);
			State->SceneSpeaker = State->Runtime->World->SpawnActor<AActor>();
			State->SceneTrigger->SpeakerBindings[0].Actor = State->SceneSpeaker.Get();
			UE::IronicRPG::Tests::DefeatCombatActor(*State->SceneEnemy.Get());
			Test->TestTrue(TEXT("Defeating the enemy starts the requested Conditional Start"), Narrative->IsDialogueActive());
			Test->TestEqual(TEXT("The named entry reaches its own line"),
				Narrative->GetCurrentLine().DialogueText.ToString(), FString(TEXT("Return to the original speaker")));
			Test->TestEqual(TEXT("Quest-requested Conditional Start captures the granting Trigger's speaker"),
				Narrative->GetSpeakerActor(State->SceneSpeakerId), State->SceneSpeaker.Get());
			Test->TestEqual(TEXT("Quest still waits for its requested Dialogue"), Quest->GetQuestStatus(), EQuestStatus::Active);
			Narrative->AdvanceDialogue();
			State->GrantStage = 4;
			return false;
		}
		if (State->GrantStage == 1)
		{
			Test->TestEqual(TEXT("Unmet prerequisites follow Failed"), Narrative->GetCurrentLine().DialogueText.ToString(), FString(TEXT("Failed")));
			Test->TestEqual(TEXT("Rejected grant leaves quest history unchanged"), State->Runtime->Service->GetQuestCompletionCount(State->Id), int64(2));
			Narrative->StopDialogue();
			auto* QuestClass = FindObject<UClass>(nullptr, *(State->PackageName + TEXT(".Quest_C")));
			if (!Test->TestNotNull(TEXT("Loaded test Quest definition"), QuestClass)) { return true; }
			QuestClass->GetDefaultObject<UQuest>()->Prerequisites = FRPGConditionQuery();
			Test->TestTrue(TEXT("Retry grant after updating prerequisites"), Narrative->BeginDialogue(UQuestManagementTestDialogue::StaticClass()));
			State->GrantStage = 2;
			State->Started = FPlatformTime::Seconds();
			return false;
		}
		Test->TestEqual(TEXT("Successful grant follows Accepted"), Narrative->GetCurrentLine().DialogueText.ToString(), FString(TEXT("Accepted")));
		Narrative->StopDialogue();
		Test->TestEqual(TEXT("The accepted quest remains recorded after dialogue cancellation"),
			State->Runtime->Service->GetQuestCompletionCount(State->Id), int64(3));
		auto* QuestClass = FindObject<UClass>(nullptr, *(State->PackageName + TEXT(".Quest_C")));
		if (!Test->TestNotNull(TEXT("The loaded Quest is available for the scene-binding case"), QuestClass)) { return true; }
		auto* CompiledGraph = const_cast<UQuestGraph*>(QuestClass->GetDefaultObject<UQuest>()->GetRuntimeGraph());
		// The cold-load fixture originally has Start -> End, so install a real waiting objective flow.
		CompiledGraph->Nodes = State->Runtime->Graph->Nodes;
		CompiledGraph->EntryNodeGuid = State->Runtime->Graph->EntryNodeGuid;
		State->SceneGroup.Reset(State->Runtime->World->SpawnActor<AEnemyGroup>());
		for (auto& Node : CompiledGraph->Nodes)
		{
			if (Node.NodeType == EQuestNodeType::ObjectiveGroup)
			{
				auto* Goal = NewObject<UQuestObjectiveDefeatEnemyGroup>(CompiledGraph);
				Goal->EnemyGroupReference = State->SceneGroup.Get();
				Node.Objectives = { Goal };
			}
		}
		State->SceneEnemy = UE::IronicRPG::Tests::CreateCombatActor(*State->Runtime->World);
		State->SceneGroup->PlacedEnemies.Add(State->SceneEnemy.Get());
		auto* DialogueDefinition = GetMutableDefault<UQuestManagementTestDialogue>();
		auto& Speaker = DialogueDefinition->Speakers.AddDefaulted_GetRef();
		Speaker.SpeakerGuid = State->SceneSpeakerId;
		Speaker.SpeakerSource = ESpeakerSource::LiteralName;
		Speaker.SpeakerName = FText::FromString(TEXT("Quest Giver"));
		auto* Named = NewObject<UNarrativeRuntimeNode>(State->GrantGraph.Get());
		Named->NodeGuid = FGuid::NewGuid();
		auto* StartInfo = NewObject<UNarrativeConditionalStartInfo>(Named);
		StartInfo->NodeGuid = Named->NodeGuid;
		StartInfo->StartId = FGuid::NewGuid();
		StartInfo->StartName = TEXT("AfterBattle");
		Named->NodeInfo = StartInfo;
		auto* Output = NewObject<UNarrativeRuntimePin>(Named); Output->Parent = Named;
		Named->OutputPins.Add(Output);
		auto* Line = NewObject<UNarrativeRuntimeNode>(State->GrantGraph.Get());
		Line->NodeGuid = FGuid::NewGuid();
		auto* LineInfo = NewObject<UNarrativeDialogueNodeInfo>(Line);
		LineInfo->NodeGuid = Line->NodeGuid;
		LineInfo->DialogueLine.DialogueText = FText::FromString(TEXT("Return to the original speaker"));
		Line->NodeInfo = LineInfo;
		Line->InputPin = NewObject<UNarrativeRuntimePin>(Line); Line->InputPin->Parent = Line;
		auto* End = NewObject<UNarrativeRuntimePin>(Line); End->Parent = Line; Line->OutputPins.Add(End);
		Output->Connection = Line->InputPin;
		State->GrantGraph->Nodes.Append({ Named, Line });
		State->GrantGraph->ConditionalStarts.Add(Named);
		auto& Followup = CompiledGraph->Nodes.AddDefaulted_GetRef();
		Followup.NodeGuid = FGuid::NewGuid(); Followup.NodeType = EQuestNodeType::PlayDialogue;
		Followup.DialogueClass = UQuestManagementTestDialogue::StaticClass();
		Followup.DialogueStart.Mode = EDialogueStartMode::Specific;
		Followup.DialogueStart.StartId = StartInfo->StartId;
		FQuestFlowTransition Completed; Completed.Output = EQuestFlowOutput::Next;
		Completed.TargetNodeGuid = CompiledGraph->Nodes[2].NodeGuid;
		Followup.Transitions.Add(Completed);
		FQuestFlowTransition Failed; Failed.Output = EQuestFlowOutput::Failed;
		Failed.TargetNodeGuid = CompiledGraph->Nodes[3].NodeGuid;
		Followup.Transitions.Add(Failed);
		CompiledGraph->Nodes[1].Transitions[0].TargetNodeGuid = Followup.NodeGuid;
		State->SceneSpeaker = State->Runtime->World->SpawnActor<AActor>();
		State->SceneTrigger.Reset(State->Runtime->World->SpawnActor<ADialogueTrigger>());
		State->SceneTrigger->DialogueClass = UQuestManagementTestDialogue::StaticClass();
		State->SceneTrigger->StartMode = EDialogueStartMode::Default;
		State->SceneTrigger->SpeakerBindings.Reset();
		auto& Binding = State->SceneTrigger->SpeakerBindings.AddDefaulted_GetRef();
		Binding.SpeakerGuid = State->SceneSpeakerId; Binding.Actor = State->SceneSpeaker.Get();
		Test->TestTrue(TEXT("The granting dialogue starts through its scene Trigger"),
			State->SceneTrigger->TryStartDialogue(CastChecked<APlayerController>(Narrative->GetOwner())));
		Test->TestEqual(TEXT("The original dialogue captures its speaker"), Narrative->GetSpeakerActor(State->SceneSpeakerId), State->SceneSpeaker.Get());
		State->GrantStage = 3; State->Started = FPlatformTime::Seconds();
		return false;
	}
	if (State->bVerifyingAction)
	{
		const auto* Observer = State->Runtime->Observer.Get();
		if (Observer->AsyncCompletions == 0 && FPlatformTime::Seconds() - State->Started < 20.) { return false; }
		Test->TestEqual(TEXT("Async Blueprint node completes once"), Observer->AsyncCompletions, 1);
		Test->TestEqual(*Observer->AsyncDiagnostic, Observer->AsyncState, EQuestAcceptState::Accepted);
		if (Test->TestNotNull(TEXT("Async output supplies the accepted run"), Observer->AsyncQuest.Get()))
		{ Test->TestEqual(TEXT("Async output is the same stable Id"), Observer->AsyncQuest->GetQuestId(), State->Id); }
		Test->TestEqual(TEXT("Both Id-based runs counted"), State->Runtime->Service->GetQuestCompletionCount(State->Id), int64(2));
		State->PrepareDialogueGrant();
		Test->TestTrue(TEXT("Dialogue starts a registered grant"), State->Narrative->BeginDialogue(UQuestManagementTestDialogue::StaticClass()));
		Test->TestEqual(TEXT("Dialogue waits for QuestSubsystem"), State->Narrative->GetPlaybackState(), ENarrativePlaybackState::WaitingForQuestAcceptance);
		State->Narrative->StopDialogue();
		Test->TestFalse(TEXT("Stopping dialogue cancels its pending quest grant"), State->Runtime->Service->HasPendingQuest(State->Id));
		Test->TestTrue(TEXT("Stopped grant can be retried"), State->Narrative->BeginDialogue(UQuestManagementTestDialogue::StaticClass()));
		State->GrantStage = 1;
		State->Started = FPlatformTime::Seconds();
		return false;
	}
	if (State->Request->GetState() == EQuestAcceptState::Pending)
	{
		if (FPlatformTime::Seconds() - State->Started < 20.) { return false; }
		Test->AddError(TEXT("Quest Id acceptance timed out.")); return true;
	}
	if (State->PrerequisiteStage == 0)
	{
		Test->TestEqual(TEXT("False prerequisite rejects the public request"), State->Request->GetState(), EQuestAcceptState::Failed);
		Test->TestEqual(TEXT("Refused acceptance has no history"), State->Runtime->Service->GetQuestHistory(State->Id).Num(), 0);
		Test->TestEqual(TEXT("No accepted event before prerequisites pass"), State->Runtime->Observer->Accepts, 0);
		State->AcceptanceContext->bAllowed = true; State->AcceptanceContext->bCancelWhileEvaluating = true;
		State->PrerequisiteStage = 1; State->Started = FPlatformTime::Seconds();
		State->Request.Reset(State->Runtime->Service->RequestAcceptQuest(State->Id, State->AcceptanceContext.Get()));
		return false;
	}
	if (State->PrerequisiteStage == 1)
	{
		Test->TestEqual(TEXT("Condition callback can cancel the resolving request"), State->Request->GetState(), EQuestAcceptState::Cancelled);
		Test->TestEqual(TEXT("Cancelled evaluation does not start the Quest"), State->Runtime->Observer->Accepts, 0);
		State->AcceptanceContext->bCancelWhileEvaluating = false; State->AcceptanceContext->bRequestWhileEvaluating = true;
		State->PrerequisiteStage = 2; State->Started = FPlatformTime::Seconds();
		State->Request.Reset(State->Runtime->Service->RequestAcceptQuest(State->Id, State->AcceptanceContext.Get()));
		return false;
	}
	Test->TestEqual(TEXT("Reentrant acceptance of the preparing Id is rejected"), State->AcceptanceContext->NestedState, EQuestAcceptState::Failed);
	Test->TestEqual(TEXT("Each attempt reevaluates loaded prerequisites"), State->AcceptanceContext->Evaluations, 3);
	Test->TestEqual(*State->Request->GetDiagnostic(), State->Request->GetState(), EQuestAcceptState::Accepted);
	if (auto* Quest = State->Request->GetQuest())
	{
		Test->TestEqual(TEXT("Loaded Quest carries stable Id"), Quest->GetQuestId(), State->Id);
		Test->TestEqual(TEXT("Cold graph executes to authored End"), Quest->GetQuestStatus(), EQuestStatus::Succeeded);
		Test->TestEqual(TEXT("History indexed by Id"), State->Runtime->Service->GetQuestHistory(State->Id).Num(), 1);
		Test->TestEqual(TEXT("Completion count indexed by Id"), State->Runtime->Service->GetQuestCompletionCount(State->Id), int64(1));
	}
	else { Test->AddError(TEXT("Accepted request has no QuestInstance.")); }
	State->Action.Reset(UQuestAcceptAsyncAction::AcceptQuest(State->Runtime->Game.Get(), State->Id, State->AcceptanceContext.Get()));
	State->Action->Completed.AddDynamic(State->Runtime->Observer.Get(), &UQuestManagementTestObserver::AsyncFinished);
	State->bVerifyingAction = true; State->Started = FPlatformTime::Seconds();
	State->Action->Activate();
	return false;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FQuestPrimaryIdColdAcceptanceTest, "IronicRPG.Quest.Runtime.PrimaryIdColdLoadCancelAndRetry",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FQuestPrimaryIdColdAcceptanceTest::RunTest(const FString&)
{
	using namespace QuestManagementTests;
	auto State = MakeShared<FIdAcceptanceState>();
	State->AcceptanceContext.Reset(State->Runtime->World->SpawnActor<AQuestPrerequisiteTestContext>());
	State->AcceptanceContext->bAllowed = false;
	const FString Unique = FGuid::NewGuid().ToString(EGuidFormats::Digits);
	State->Directory = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Automation/QuestPrimaryAsset") / Unique);
	State->Root = TEXT("/Game/QuestPrimaryAsset_") + Unique + TEXT("/");
	State->Filename = State->Directory / TEXT("Quest.uasset");
	State->PackageName = State->Root + TEXT("Quest");
	IFileManager::Get().MakeDirectory(*State->Directory, true);
	FPackageName::RegisterMountPoint(State->Root, State->Directory + TEXT("/"));
	for (int32 Number = 9999; Number >= 9900; --Number)
	{
		const FName Candidate(*FString::Printf(TEXT("q%04d"), Number));
		if (UAssetManager::Get().GetPrimaryAssetPath(FPrimaryAssetId(TEXT("Quest"), Candidate)).IsNull())
		{ State->Id = FRPGId(Candidate); break; }
	}
	TestTrue(TEXT("Free Id for isolated test"), State->Id.IsValid());
	{
		TStrongObjectPtr<UQuestBlueprintFactory> Factory(NewObject<UQuestBlueprintFactory>());
		auto* Package = CreatePackage(*State->PackageName);
		TStrongObjectPtr<UQuestBlueprint> Blueprint(CastChecked<UQuestBlueprint>(Factory->FactoryCreateNew(UQuestBlueprint::StaticClass(),
			Package, TEXT("Quest"), RF_Public | RF_Standalone | RF_Transactional, nullptr, GWarn, TEXT("QuestPrimaryIdTest"))));
		auto* Graph = FRPGGraphEditorUtils::GetGraphByName(Blueprint.Get(), UQuestBlueprint::QuestGraphName);
		auto* End = NewObject<UQuestEndGraphNode>(Graph);
		End->CreateNewGuid(); End->AllocateDefaultPins(); Graph->AddNode(End);
		Graph->Nodes[0]->Pins[0]->MakeLinkTo(End->Pins[0]);
		Blueprint->AuthoredId = State->Id;
		FWorldConditionRPGPredicate Predicate;
		Predicate.Condition = NewObject<UQuestPrerequisiteTestCondition>(Blueprint->GeneratedClass->GetDefaultObject());
		Blueprint->GeneratedClass->GetDefaultObject<UQuest>()->Prerequisites.Conditions.AddCondition(
			FWorldConditionEditable(0, EWorldConditionOperator::Copy, FConstStructView::Make(Predicate)));
		FString PrerequisiteDiagnostic;
		TestTrue(TEXT("Authored prerequisite valid before recompile"),
			Blueprint->GeneratedClass->GetDefaultObject<UQuest>()->Prerequisites.Validate(PrerequisiteDiagnostic));
		FKismetEditorUtilities::CompileBlueprint(Blueprint.Get());
		TestTrue(*FString::Printf(TEXT("Prerequisite valid after recompile: %s"), *PrerequisiteDiagnostic),
			Blueprint->GeneratedClass->GetDefaultObject<UQuest>()->Prerequisites.Validate(PrerequisiteDiagnostic));
		TestEqual(TEXT("Identity compiled into CDO"), Blueprint->GeneratedClass->GetDefaultObject<UQuest>()->GetId(), State->Id);
		FAssetRegistryModule::AssetCreated(Blueprint.Get());
		UAssetManager::Get().RefreshAssetData(Blueprint.Get());
		FSavePackageArgs Args; Args.TopLevelFlags = RF_Public | RF_Standalone; Args.SaveFlags = SAVE_BulkDataByReference;
		if (FParse::Param(FCommandLine::Get(), TEXT("QuestPrerequisiteCookFixture")))
		{
			auto& Query = Blueprint->GeneratedClass->GetDefaultObject<UQuest>()->Prerequisites;
			const FRPGConditionQuery Original = Query;
			Query = FRPGConditionQuery();
			UClass* Native = FindObject<UClass>(nullptr, TEXT("/Script/RPGCore.RPGConditionTestPredicate"));
			if (TestNotNull(TEXT("Runtime predicate fixture"), Native))
			{
				FWorldConditionRPGPredicate ExportPredicate;
				ExportPredicate.Condition = NewObject<URPGCondition>(Blueprint->GeneratedClass->GetDefaultObject(), Native);
				Query.Conditions.AddCondition(FWorldConditionEditable(0, EWorldConditionOperator::Copy, FConstStructView::Make(ExportPredicate)));
				const FString Backup = FPaths::ProjectSavedDir() / TEXT("Backups/QuestPrerequisites");
				TestTrue(TEXT("Cook fixture exported"), UPackage::SavePackage(Package, Blueprint.Get(), *(Backup / TEXT("CookFixture.uasset")), Args));
				FFileHelper::SaveStringToFile(State->PackageName, *(Backup / TEXT("CookFixturePackage.txt")));
			}
			Query = Original;
		}
		TestTrue(TEXT("Isolated Blueprint saved"), UPackage::SavePackage(Package, Blueprint.Get(), *State->Filename, Args));
		Blueprint->ClearFlags(RF_Public | RF_Standalone);
		Blueprint->GeneratedClass->ClearFlags(RF_Standalone);
		if (Blueprint->SkeletonGeneratedClass) { Blueprint->SkeletonGeneratedClass->ClearFlags(RF_Standalone); }
		Package->SetDirtyFlag(false);
	}
	FlushAsyncLoading(); CollectGarbage(RF_NoFlags);
	TestNull(TEXT("Quest package genuinely cold before request"), FindObject<UPackage>(nullptr, *State->PackageName));
	auto* Service = State->Runtime->Service;
	TStrongObjectPtr<UQuestAcceptRequest> Cancelled(Service->RequestAcceptQuest(State->Id, State->AcceptanceContext.Get()));
	TestEqual(TEXT("Cold request pending"), Cancelled->GetState(), EQuestAcceptState::Pending);
	TestTrue(TEXT("Pending Id reserved"), Service->HasPendingQuest(State->Id));
	TestTrue(TEXT("Cancel pending request"), Cancelled->Cancel());
	TestEqual(TEXT("Cancellation retained"), Cancelled->GetState(), EQuestAcceptState::Cancelled);
	TStrongObjectPtr<UQuestAcceptRequest> ScopeCancelled(Service->RequestAcceptQuest(State->Id, State->AcceptanceContext.Get()));
	TestEqual(TEXT("Cancel all includes a pending acceptance"), Service->CancelAllQuests(), 1);
	TestEqual(TEXT("Pending acceptance cancelled with scope"), ScopeCancelled->GetState(), EQuestAcceptState::Cancelled);
	State->Action.Reset(UQuestAcceptAsyncAction::AcceptQuest(State->Runtime->Game.Get(), State->Id, State->AcceptanceContext.Get()));
	State->Action->Completed.AddDynamic(State->Runtime->Observer.Get(), &UQuestManagementTestObserver::AsyncFinished);
	State->Action->Activate();
	TestTrue(TEXT("Id cancels the Blueprint async request"), Service->CancelQuest(State->Id));
	TestEqual(TEXT("Cancellation reaches Blueprint output once"), State->Runtime->Observer->AsyncCompletions, 1);
	TestEqual(TEXT("Blueprint receives cancellation state"), State->Runtime->Observer->AsyncState, EQuestAcceptState::Cancelled);
	State->Runtime->Observer->AsyncCompletions = 0;
	State->Request.Reset(Service->RequestAcceptQuest(State->Id, State->AcceptanceContext.Get()));
	TStrongObjectPtr<UQuestAcceptRequest> Duplicate(Service->RequestAcceptQuest(State->Id));
	TestEqual(TEXT("Duplicate pending request rejected"), Duplicate->GetState(), EQuestAcceptState::Failed);
	TStrongObjectPtr<UQuestAcceptRequest> Invalid(Service->RequestAcceptQuest(FRPGId(TEXT("a0000"))));
	TestEqual(TEXT("Wrong type rejected"), Invalid->GetState(), EQuestAcceptState::Failed);
	ADD_LATENT_AUTOMATION_COMMAND(FQuestVerifyIdAcceptance(this, State));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FQuestIdOnlyAPITest, "IronicRPG.Quest.Runtime.IdOnlyManagementAndAsyncRejection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FQuestIdOnlyAPITest::RunTest(const FString&)
{
	FFixture F;
	for (TFieldIterator<UFunction> Function(UQuestSubsystem::StaticClass(), EFieldIterationFlags::None); Function; ++Function)
	{
		if (!Function->HasAnyFunctionFlags(FUNC_BlueprintCallable | FUNC_BlueprintPure)) { continue; }
		for (TFieldIterator<FProperty> Param(*Function); Param; ++Param)
		{
			TestFalse(TEXT("Public management does not accept or return a Quest Class"), Param->IsA<FClassProperty>());
			if (Param->GetFName() == TEXT("QuestId"))
			{
				TestTrue(TEXT("Id parameter uses shared RPGId"), CastField<FStructProperty>(*Param)->Struct == FRPGId::StaticStruct());
				TestEqual(TEXT("Id picker is filtered to Quest"), Param->GetMetaData(TEXT("IdType")), FString(TEXT("Quest")));
			}
		}
	}
	TestNull(TEXT("No reflected class acceptance entry"), UQuestSubsystem::StaticClass()->FindFunctionByName(TEXT("AcceptQuest")));
	TestNull(TEXT("No reflected class cancellation entry"), UQuestSubsystem::StaticClass()->FindFunctionByName(TEXT("CancelQuestByClass")));
	TestNull(TEXT("Instance exposes Id rather than Class"), UQuestInstance::StaticClass()->FindFunctionByName(TEXT("GetQuestClass")));
	TestNull(TEXT("History no longer retains Class"), FindFProperty<FProperty>(FQuestHistoryEntry::StaticStruct(), TEXT("QuestClass")));
	const FRPGId Invalid(TEXT("a0000"));
	TestFalse(TEXT("Invalid Id cannot cancel"), F.Service->CancelQuest(Invalid));
	TestFalse(TEXT("Invalid Id is not active"), F.Service->HasActiveQuest(Invalid));
	TestEqual(TEXT("Invalid Id has no history"), F.Service->GetQuestHistory(Invalid).Num(), 0);
	TStrongObjectPtr<UQuestAcceptAsyncAction> Action(UQuestAcceptAsyncAction::AcceptQuest(F.Game.Get(), Invalid));
	Action->Completed.AddDynamic(F.Observer.Get(), &UQuestManagementTestObserver::AsyncFinished);
	Action->Activate(); Action->Activate();
	TestEqual(TEXT("Immediate rejection is not missed or repeated"), F.Observer->AsyncCompletions, 1);
	TestEqual(TEXT("Rejected output state"), F.Observer->AsyncState, EQuestAcceptState::Failed);
	TestNull(TEXT("Rejected output has no run"), F.Observer->AsyncQuest.Get());
	TestFalse(TEXT("Rejected output explains failure"), F.Observer->AsyncDiagnostic.IsEmpty());
	TStrongObjectPtr<UQuestAcceptAsyncAction> NoWorld(UQuestAcceptAsyncAction::AcceptQuest(nullptr, FRPGId(TEXT("q0000"))));
	NoWorld->Completed.AddDynamic(F.Observer.Get(), &UQuestManagementTestObserver::AsyncFinished);
	NoWorld->Activate();
	TestEqual(TEXT("No world also completes with failure"), F.Observer->AsyncCompletions, 2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FQuestPrerequisitesTest, "IronicRPG.Quest.Runtime.PrerequisitesBeforeAcceptanceAndFreshRetry",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FQuestPrerequisitesTest::RunTest(const FString&)
{
	FFixture F;
	auto* Definition = GetMutableDefault<UQuestManagementTestDefinition>();
	Definition->Prerequisites = FRPGConditionQuery();
	FWorldConditionRPGPredicate Predicate;
	Predicate.Condition = NewObject<UQuestPrerequisiteTestCondition>(Definition);
	Definition->Prerequisites.Conditions.AddCondition(FWorldConditionEditable(0, EWorldConditionOperator::Copy, FConstStructView::Make(Predicate)));
	TStrongObjectPtr<AQuestPrerequisiteTestContext> Context(F.World->SpawnActor<AQuestPrerequisiteTestContext>());
	const FRPGId Id = Definition->GetId();
	TestNull(TEXT("Unmet prerequisite rejects before registration"),
		FQuestSubsystemTestAccess::Accept(F.Service, Definition->GetClass(), Context.Get()));
	TestEqual(TEXT("No accepted event"), F.Observer->Accepts, 0);
	TestEqual(TEXT("No goals activated"), F.Observer->Goals.Num(), 0);
	TestTrue(TEXT("No history for an unsuccessful attempt"), F.Service->GetQuestHistory(Id).IsEmpty());
	TestTrue(TEXT("Unmet condition explained"), F.Service->GetLastDiagnostic().Contains(TEXT("prerequisites")));
	Context->bAllowed = true;
	Context->bRequestWhileEvaluating = true;
	TStrongObjectPtr<UQuestInstance> Quest(FQuestSubsystemTestAccess::Accept(F.Service, Definition->GetClass(), Context.Get()));
	if (!TestNotNull(TEXT("Changed game facts allow retry"), Quest.Get())) { return false; }
	TestEqual(TEXT("Condition cannot recursively request the same Id"), Context->NestedState, EQuestAcceptState::Failed);
	TestEqual(TEXT("One evaluation per attempt"), Context->Evaluations, 2);
	Context->bAllowed = false;
	TestEqual(TEXT("Prerequisites are not an ongoing cancellation rule"), Quest->GetQuestStatus(), EQuestStatus::Active);
	F.Live()->CompleteObjective();
	TestNull(TEXT("Later acceptance reevaluates current facts"), FQuestSubsystemTestAccess::Accept(F.Service, Definition->GetClass(), Context.Get()));
	TestEqual(TEXT("Rejected retries do not affect success count"), F.Service->GetQuestCompletionCount(Id), int64(1));
	return true;
}
#endif
