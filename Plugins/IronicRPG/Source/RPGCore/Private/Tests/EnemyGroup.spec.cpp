// Copyright Ironic Studio. All Rights Reserved.
#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "Characters/EnemyGroup.h"
#include "Characters/Components/CombatComponent.h"
#include "Characters/Attributes/RPGAttributeSet.h"
#include "AbilitySystemComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "UObject/UnrealType.h"
#include "Tests/EnemyGroupTestSupport.h"
#include "UObject/Package.h"

namespace UE::IronicRPG::Tests
{
	void ConfigureCombatActor(AActor& Actor)
	{
		auto* ASC = Actor.FindComponentByClass<UAbilitySystemComponent>();
		if (!ASC)
		{
			ASC = NewObject<UAbilitySystemComponent>(&Actor);
			Actor.AddInstanceComponent(ASC); ASC->RegisterComponent();
		}
		ASC->InitAbilityActorInfo(&Actor, &Actor);
		auto* Combat = Actor.FindComponentByClass<UCombatComponent>();
		if (!Combat) { Combat = NewObject<UCombatComponent>(&Actor); Actor.AddInstanceComponent(Combat); Combat->RegisterComponent(); }
		for (const auto& Pair : { TPair<FName, FName>(TEXT("DyingTag"), TEXT("Character.State.Dying")),
			{ TEXT("DeadTag"), TEXT("Character.State.Dead") }, { TEXT("DeathEventTag"), TEXT("Event.Combat.Death") } })
		{
			*FindFProperty<FStructProperty>(UCombatComponent::StaticClass(), Pair.Key)->ContainerPtrToValuePtr<FGameplayTag>(Combat)
				= FGameplayTag::RequestGameplayTag(Pair.Value);
		}
	}

	AActor* CreateCombatActor(UWorld& World)
	{
		auto* Actor = World.SpawnActor<AActor>();
		ConfigureCombatActor(*Actor);
		Actor->DispatchBeginPlay();
		return Actor;
	}

	void DefeatCombatActor(AActor& Actor)
	{
		Actor.FindComponentByClass<UAbilitySystemComponent>()->AddLooseGameplayTag(FGameplayTag::RequestGameplayTag(TEXT("Character.State.Dying")));
	}
}

namespace EnemyGroupTests
{
	struct FWorld
	{
		UWorld* World;
		FWorld(EWorldType::Type Type = EWorldType::Game, FName Name = NAME_None, UPackage* Package = nullptr)
		{
			World = UWorld::CreateWorld(Type, false, Name, Package);
			GEngine->CreateNewWorldContext(Type).SetCurrentWorld(World);
		}
		~FWorld() { World->DestroyWorld(false); GEngine->DestroyWorldContext(World); }
		AActor* Enemy()
		{
			auto* Actor = World->SpawnActor<AActor>();
			auto* ASC = NewObject<UAbilitySystemComponent>(Actor);
			Actor->AddInstanceComponent(ASC); ASC->RegisterComponent(); ASC->InitAbilityActorInfo(Actor, Actor);
			auto* Combat = NewObject<UCombatComponent>(Actor);
			Actor->AddInstanceComponent(Combat);
			for (const auto& Pair : { TPair<FName, FName>(TEXT("DyingTag"), TEXT("Character.State.Dying")),
				{ TEXT("DeadTag"), TEXT("Character.State.Dead") }, { TEXT("DeathEventTag"), TEXT("Event.Combat.Death") } })
			{
				*FindFProperty<FStructProperty>(UCombatComponent::StaticClass(), Pair.Key)->ContainerPtrToValuePtr<FGameplayTag>(Combat)
					= FGameplayTag::RequestGameplayTag(Pair.Value);
			}
			Combat->RegisterComponent();
			Actor->DispatchBeginPlay();
			return Actor;
		}
	};
	void Defeat(AActor* Actor)
	{
		Actor->FindComponentByClass<UAbilitySystemComponent>()->AddLooseGameplayTag(FGameplayTag::RequestGameplayTag(TEXT("Character.State.Dying")));
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEnemyGroupPlacedTest, "IronicRPG.RPGCore.EnemyGroup.PlacedAndDeathFacts",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FEnemyGroupPlacedTest::RunTest(const FString&)
{
	EnemyGroupTests::FWorld F;
	auto* First = F.Enemy();
	auto* Second = F.Enemy();
	auto* Group = F.World->SpawnActor<AEnemyGroup>();
	Group->PlacedEnemies = { First, First, Second };
	Group->DispatchBeginPlay();
	TestEqual(TEXT("Duplicate scene references are one member"), Group->GetGroupProgress().PlannedCount, 2);
	TestTrue(TEXT("Placed-only rosters start sealed"), Group->GetGroupProgress().bRegistrationComplete);
	const auto Existing = Group->RegisterEnemy(First);
	TestTrue(TEXT("Registering an existing member is idempotent even after sealing"), Existing.IsValid());
	TestFalse(TEXT("A sealed roster cannot reserve more enemies"), Group->ReserveEnemy().IsValid());
	First->FindComponentByClass<UCombatComponent>()->RequestDeath(FAttributeEventContext());
	TestEqual(TEXT("A request without an established death state is not a defeat"), Group->GetGroupProgress().DefeatedCount, 0);
	EnemyGroupTests::Defeat(First);
	TestEqual(TEXT("Entering the actual dying state records a defeat"), Group->GetGroupProgress().DefeatedCount, 1);
	EnemyGroupTests::Defeat(First);
	First->FindComponentByClass<UAbilitySystemComponent>()->AddLooseGameplayTag(FGameplayTag::RequestGameplayTag(TEXT("Character.State.Dead")));
	TestEqual(TEXT("Repeated tags and death phases never double-count an instance"), Group->GetGroupProgress().DefeatedCount, 1);
	First->Destroy();
	TestFalse(TEXT("A recorded defeat survives actor destruction"), Group->GetGroupProgress().bHasMissingMembers);
	Second->Destroy();
	TestTrue(TEXT("Destroy without death is a missing member"), Group->GetGroupProgress().bHasMissingMembers);
	TestEqual(TEXT("Destroy without death is never counted"), Group->GetGroupProgress().DefeatedCount, 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEnemyGroupFutureTest, "IronicRPG.RPGCore.EnemyGroup.FutureReservationsAndReferences",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FEnemyGroupFutureTest::RunTest(const FString&)
{
	EnemyGroupTests::FWorld F;
	EnemyGroupTests::FWorld Other;
	auto* Group = F.World->SpawnActor<AEnemyGroup>();
	Group->bAllowFutureEnemies = true;
	const FGuid First = Group->ReserveEnemy(), Second = Group->ReserveEnemy();
	TestTrue(TEXT("Future slots can be reserved before actors exist"), First.IsValid() && Second.IsValid() && First != Second);
	Group->CompleteEnemyRegistration();
	TestEqual(TEXT("Unborn members remain planned"), Group->GetGroupProgress().PlannedCount, 2);
	TestEqual(TEXT("Sealing never pretends that future actors exist"), Group->GetGroupProgress().RegisteredCount, 0);
	auto* Enemy = F.Enemy();
	TestEqual(TEXT("An existing ticket may be fulfilled after sealing"), Group->RegisterEnemy(Enemy, First), First);
	TestFalse(TEXT("One actor cannot fill two tickets"), Group->RegisterEnemy(Enemy, Second).IsValid());
	TestFalse(TEXT("Cross-world actors are rejected"), Group->RegisterEnemy(Other.Enemy(), Second).IsValid());
	TestTrue(TEXT("A failed spawn is an explicit failed reservation"), Group->FailEnemyReservation(Second));
	TestTrue(TEXT("Failed spawns remain visible in group facts"), Group->GetGroupProgress().bHasMissingMembers);
	TestEqual(TEXT("An explicit reference resolves the exact group"), AEnemyGroup::ResolveReference(Group, F.World), Group);
	TestNull(TEXT("A reference never resolves into another world"), AEnemyGroup::ResolveReference(Group, Other.World));
	TestNull(TEXT("An empty reference never searches the world"), AEnemyGroup::ResolveReference({}, F.World));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEnemyGroupPIEReferenceTest, "IronicRPG.RPGCore.EnemyGroup.PIEReference",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FEnemyGroupPIEReferenceTest::RunTest(const FString&)
{
	const FString Name = TEXT("EnemyGroupReference_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
	EnemyGroupTests::FWorld Source(EWorldType::Game, FName(*Name), CreatePackage(*(TEXT("/Temp/") + Name)));
	EnemyGroupTests::FWorld PIE(EWorldType::PIE, FName(*Name), CreatePackage(*(TEXT("/Temp/UEDPIE_3_") + Name)));
	PIE.World->GetOutermost()->SetPIEInstanceID(3);
	PIE.World->GetOutermost()->SetPackageFlags(PKG_PlayInEditor);
	FActorSpawnParameters Parameters;
	Parameters.Name = TEXT("Encounter");
	auto* Original = Source.World->SpawnActor<AEnemyGroup>(Parameters);
	auto* Copy = PIE.World->SpawnActor<AEnemyGroup>(Parameters);
	const TSoftObjectPtr<AEnemyGroup> Reference(Original);
	const FSoftObjectPath OriginalPath = Reference.ToSoftObjectPath();
	TestEqual(TEXT("An asset's scene reference resolves the current PIE actor"), AEnemyGroup::ResolveReference(Reference, PIE.World), Copy);
	TestEqual(TEXT("PIE resolution never changes the authored reference"), Reference.ToSoftObjectPath(), OriginalPath);
	TestEqual(TEXT("The authored world still resolves its original actor"), AEnemyGroup::ResolveReference(Reference, Source.World), Original);
	Copy->Destroy();
	TestNull(TEXT("A missing PIE actor never falls back to the editor actor"), AEnemyGroup::ResolveReference(Reference, PIE.World));
	return true;
}
#endif
