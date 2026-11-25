// Copyright Ironic Studio. All Rights Reserved.
#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "Characters/Attributes/CombatAttributeSet.h"
#include "Characters/Attributes/LevelAttributeSet.h"
#include "Characters/BaseCharacter.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "Serialization/ObjectAndNameAsStringProxyArchive.h"

namespace AttributePersistenceTests
{
	struct FFixture
	{
		UWorld* World;
		AActor* Owner;
		UAbilitySystemComponent* ASC;
		UCombatAttributeSet* Stats;

		FFixture()
		{
			const auto Values = UWorld::InitializationValues().AllowAudioPlayback(false).CreatePhysicsScene(false)
				.CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false).CreateFXSystem(false);
			World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &Values);
			GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
			Owner = World->SpawnActor<AActor>();
			ASC = NewObject<UAbilitySystemComponent>(Owner);
			Owner->AddInstanceComponent(ASC);
			ASC->RegisterComponent();
			ASC->InitAbilityActorInfo(Owner, Owner);
			Stats = NewObject<UCombatAttributeSet>(Owner);
			ASC->AddSpawnedAttribute(Stats);
			Stats->InitAttack(100.f);
			Stats->InitMaxHealth(100.f);
			Stats->InitHealth(100.f);
			Stats->InitMaxSpiritEnergy(80.f);
			Stats->InitSpiritEnergy(80.f);
		}

		FActiveGameplayEffectHandle Apply(FGameplayAttribute Attribute, float Magnitude, EGameplayEffectDurationType Duration,
			EGameplayModOp::Type Operation = EGameplayModOp::Additive)
		{
			UGameplayEffect* Effect = NewObject<UGameplayEffect>();
			Effect->DurationPolicy = Duration;
			Effect->DurationMagnitude = FScalableFloat(60.f);
			FGameplayModifierInfo& Modifier = Effect->Modifiers.AddDefaulted_GetRef();
			Modifier.Attribute = Attribute;
			Modifier.ModifierOp = Operation;
			Modifier.ModifierMagnitude = FScalableFloat(Magnitude);
			return ASC->ApplyGameplayEffectSpecToSelf(FGameplayEffectSpec(Effect, ASC->MakeEffectContext(), 1.f));
		}

		~FFixture()
		{
			World->DestroyWorld(false);
			GEngine->DestroyWorldContext(World);
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAttributeBaseSnapshotTest, "IronicRPG.RPGCore.AttributePersistence.ActiveBuffSnapshot",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAttributeBaseSnapshotTest::RunTest(const FString&)
{
	AttributePersistenceTests::FFixture F;
	const auto Buff = F.Apply(UCombatAttributeSet::GetAttackAttribute(), 20.f, EGameplayEffectDurationType::Infinite);
	TestTrue(TEXT("Real GAS buff is active"), Buff.IsValid());
	TestEqual(TEXT("Effective attack includes buff"), F.Stats->GetAttack(), 120.f);
	FCharacterSaveData Snapshot;
	F.Stats->SaveAttributesTo(Snapshot);
	TestEqual(TEXT("Save keeps intrinsic attack"), Snapshot.Attributes.FindRef(UCombatAttributeSet::GetAttackAttribute()), 100.f);
	TestEqual(TEXT("Saving does not remove the buff"), F.Stats->GetAttack(), 120.f);
	TestTrue(TEXT("The exact active effect is retained"), F.ASC->GetActiveGameplayEffect(Buff) != nullptr);

	F.Apply(UCombatAttributeSet::GetAttackAttribute(), 2.f, EGameplayEffectDurationType::HasDuration, EGameplayModOp::Multiplicitive);
	TestEqual(TEXT("Multiplicative effect is evaluated"), F.Stats->GetAttack(), 240.f);
	F.Stats->SaveAttributesTo(Snapshot);
	TestEqual(TEXT("Save never reverse-calculates modifiers"), Snapshot.Attributes.FindRef(UCombatAttributeSet::GetAttackAttribute()), 100.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAttributeGrowthAndConsumptionTest, "IronicRPG.RPGCore.AttributePersistence.GrowthAndConsumption",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAttributeGrowthAndConsumptionTest::RunTest(const FString&)
{
	AttributePersistenceTests::FFixture F;
	const auto Buff = F.Apply(UCombatAttributeSet::GetAttackAttribute(), 20.f, EGameplayEffectDurationType::Infinite);
	F.Apply(UCombatAttributeSet::GetAttackAttribute(), 5.f, EGameplayEffectDurationType::Instant);
	TestEqual(TEXT("Permanent growth remains base even under a buff"), F.ASC->GetNumericAttributeBase(UCombatAttributeSet::GetAttackAttribute()), 105.f);
	TestEqual(TEXT("Growth and buff combine once"), F.Stats->GetAttack(), 125.f);
	F.Apply(UCombatAttributeSet::GetHealthAttribute(), -30.f, EGameplayEffectDurationType::Instant);
	F.Apply(UCombatAttributeSet::GetSpiritEnergyAttribute(), -15.f, EGameplayEffectDurationType::Instant);
	FCharacterSaveData Snapshot;
	F.Stats->SaveAttributesTo(Snapshot);
	TestEqual(TEXT("Save includes permanent growth"), Snapshot.Attributes.FindRef(UCombatAttributeSet::GetAttackAttribute()), 105.f);
	TestEqual(TEXT("Damage is persistent resource state"), Snapshot.Attributes.FindRef(UCombatAttributeSet::GetHealthAttribute()), 70.f);
	TestEqual(TEXT("Energy consumption persists"), Snapshot.Attributes.FindRef(UCombatAttributeSet::GetSpiritEnergyAttribute()), 65.f);
	TestFalse(TEXT("Non-saveable shield excluded"), Snapshot.Attributes.Contains(UCombatAttributeSet::GetShieldAttribute()));
	F.Apply(UCombatAttributeSet::GetHealthAttribute(), 25.f, EGameplayEffectDurationType::Infinite);
	F.Apply(UCombatAttributeSet::GetHealthAttribute(), -10.f, EGameplayEffectDurationType::Instant);
	TestEqual(TEXT("Resource modifier is not baked by damage clamping"), F.Stats->GetHealth(), 85.f);
	F.Stats->SaveAttributesTo(Snapshot);
	TestEqual(TEXT("Save excludes a direct resource modifier"), Snapshot.Attributes.FindRef(UCombatAttributeSet::GetHealthAttribute()), 60.f);
	F.ASC->RemoveActiveGameplayEffect(Buff);
	TestEqual(TEXT("Removing buff exposes only permanent growth"), F.Stats->GetAttack(), 105.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAttributeLoadAggregationTest, "IronicRPG.RPGCore.AttributePersistence.LoadAndRoundTrip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAttributeLoadAggregationTest::RunTest(const FString&)
{
	AttributePersistenceTests::FFixture F;
	const auto Buff = F.Apply(UCombatAttributeSet::GetAttackAttribute(), 20.f, EGameplayEffectDurationType::Infinite);
	FCharacterSaveData Saved;
	Saved.Attributes.Add(UCombatAttributeSet::GetAttackAttribute(), 105.f);
	Saved.Attributes.Add(UCombatAttributeSet::GetMaxHealthAttribute(), 150.f);
	Saved.Attributes.Add(UCombatAttributeSet::GetHealthAttribute(), 70.f);
	Saved.Attributes.Add(UCombatAttributeSet::GetSpiritEnergyAttribute(), 65.f);
	TArray<uint8> Bytes;
	FMemoryWriter Writer(Bytes);
	FObjectAndNameAsStringProxyArchive SaveArchive(Writer, false);
	FCharacterSaveData::StaticStruct()->SerializeItem(SaveArchive, &Saved, nullptr);
	FCharacterSaveData Loaded;
	FMemoryReader Reader(Bytes);
	Reader.SetCustomVersions(Writer.GetCustomVersions());
	FObjectAndNameAsStringProxyArchive LoadArchive(Reader, true);
	FCharacterSaveData::StaticStruct()->SerializeItem(LoadArchive, &Loaded, nullptr);
	F.Stats->LoadAttributesFrom(Loaded);
	TestEqual(TEXT("Load updates GAS aggregate base"), F.ASC->GetNumericAttributeBase(UCombatAttributeSet::GetAttackAttribute()), 105.f);
	TestEqual(TEXT("An existing buff remains applied exactly once"), F.Stats->GetAttack(), 125.f);
	TestEqual(TEXT("Load does not proportionally rescale saved health"), F.Stats->GetHealth(), 70.f);
	F.Stats->LoadAttributesFrom(Loaded);
	TestEqual(TEXT("Repeated load is idempotent"), F.Stats->GetAttack(), 125.f);
	F.ASC->RemoveActiveGameplayEffect(Buff);
	TestEqual(TEXT("Buff removal uses restored base"), F.Stats->GetAttack(), 105.f);

	UCombatAttributeSet* Detached = NewObject<UCombatAttributeSet>();
	Detached->LoadAttributesFrom(Loaded);
	FCharacterSaveData DetachedSnapshot;
	Detached->SaveAttributesTo(DetachedSnapshot);
	TestEqual(TEXT("Detached sets still round-trip"), DetachedSnapshot.Attributes.FindRef(UCombatAttributeSet::GetHealthAttribute()), 70.f);
	return true;
}
#endif
