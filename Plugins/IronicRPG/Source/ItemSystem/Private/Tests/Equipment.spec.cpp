// Copyright Ironic Studio. All Rights Reserved.
#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "Tests/EquipmentTestTypes.h"
#include "Equipment/EquipmentComponent.h"
#include "Conditions/HasMatchingItemInstanceCondition.h"
#include "Conditions/RPGConditionQuery.h"
#include "Equipment/EquipmentAsyncAction.h"
#include "Tests/InventoryTestTypes.h"
#include "CharacterSubsystem.h"
#include "CharacterSaveModule.h"
#include "Characters/CharacterAsset.h"
#include "Characters/Attributes/CombatAttributeSet.h"
#include "Characters/Attributes/LevelAttributeSet.h"
#include "Abilities/RPGAbilitySystemComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Engine/AssetManager.h"
#include "Engine/StaticMesh.h"
#include "AssetRegistry/AssetData.h"
#include "NativeGameplayTags.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "UObject/UnrealType.h"
#include "UObject/StrongObjectPtr.h"
#include "SaveGame/RPGSaveGame.h"
#include "SaveGameSubsystem.h"
#include "Settings/EquipmentSettings.h"
#include "Kismet/GameplayStatics.h"
#include "Engine/CurveTable.h"
#include "TimerManager.h"
#include "Abilities/AbilityAsset.h"
#include "Abilities/Executions/RPGExecution_AbilityFormula.h"

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_EquipmentTestKeyParent, "Test.IronicRPG.Equipment.Key");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_EquipmentTestKeyWest, "Test.IronicRPG.Equipment.Key.West");

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_EquipmentTestHand, "Test.IronicRPG.Equipment.Hand");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_EquipmentTestBody, "Test.IronicRPG.Equipment.Body");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_EquipmentTestEnchanted, "Test.IronicRPG.Equipment.Enchanted");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_EquipmentTestOneHandedSword, "Test.IronicRPG.Equipment.Weapon.Sword.OneHanded");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_EquipmentTestBow, "Test.IronicRPG.Equipment.Weapon.Bow");

namespace EquipmentTests
{
	struct FFixture
	{
		UGameInstance* GI = NewObject<UGameInstance>(GEngine);
		UWorld* World = nullptr;
		UInventorySubsystem* Inventory = nullptr;
		UCharacterSubsystem* Characters = nullptr;
		FString Root = TEXT("/Temp/EquipmentAutomation/") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
		UCharacterAsset* First = nullptr;
		UCharacterAsset* Second = nullptr;
		UItemAsset* Sword = nullptr;
		UItemAsset* Armor = nullptr;
		TArray<FPrimaryAssetId> Registered;
		TArray<TSharedPtr<FStreamableHandle>> Handles;
		TMap<FGameplayTag, FText> PreviousSlots = GetDefault<UEquipmentSettings>()->SlotTypes;

		FFixture()
		{
			GetMutableDefault<UEquipmentSettings>()->SlotTypes.Add(TAG_EquipmentTestHand, FText::FromString(TEXT("Hand")));
			GetMutableDefault<UEquipmentSettings>()->SlotTypes.Add(TAG_EquipmentTestBody, FText::FromString(TEXT("Body")));
			GI->AddToRoot();
			GI->InitializeStandalone(FName(*FGuid::NewGuid().ToString()));
			World = GI->GetWorld();
			World->InitializeActorsForPlay(FURL());
			Inventory = GI->GetSubsystem<UInventorySubsystem>();
			Characters = GI->GetSubsystem<UCharacterSubsystem>();
			check(Inventory && Characters);
			Characters->CharacterDataMap.Reset();
			First = MakeAsset<UCharacterAsset>(TEXT("First"), TEXT("c9780"));
			Second = MakeAsset<UCharacterAsset>(TEXT("Second"), TEXT("c9781"));
			Sword = MakeAsset<UItemAsset>(TEXT("Sword"), TEXT("i9780"));
			Armor = MakeAsset<UItemAsset>(TEXT("Armor"), TEXT("i9781"));
			for (UCharacterAsset* Definition : { First, Second })
			{
				FEquipmentSlotDefinition Slot;
				Slot.Slot = TAG_EquipmentTestHand;
				auto* Property = FindFProperty<FArrayProperty>(UCharacterAsset::StaticClass(), TEXT("EquipmentSlots"));
				Property->ContainerPtrToValuePtr<TArray<FEquipmentSlotDefinition>>(Definition)->Add(Slot);
			}
			auto* Equippable = NewObject<UItemFragment_Equippable>(Sword);
			Equippable->AllowedSlots.AddTag(TAG_EquipmentTestHand);
			Sword->Fragments.Add(Equippable);
			auto* Other = NewObject<UItemFragment_Equippable>(Armor);
			Other->AllowedSlots.AddTag(TAG_EquipmentTestBody);
			Armor->Fragments.Add(Other);
		}

		template<typename T>
		T* MakeAsset(const TCHAR* Name, const TCHAR* Id)
		{
			T* Asset = NewObject<T>(CreatePackage(*(Root / Name)), Name);
			*FindFProperty<FStructProperty>(T::StaticClass(), TEXT("Id"))->template ContainerPtrToValuePtr<FRPGId>(Asset) = FRPGId(FName(Id));
			UAssetManager::Get().RegisterSpecificPrimaryAsset(Asset->GetPrimaryAssetId(), FAssetData(Asset));
			Registered.Add(Asset->GetPrimaryAssetId());
			auto Handle = UAssetManager::Get().LoadPrimaryAsset(Asset->GetPrimaryAssetId());
			if (Handle) { Handle->WaitUntilComplete(); Handles.Add(Handle); }
			return Asset;
		}

		void AddCharacters(bool bDefaults)
		{
			if (bDefaults)
			{
				auto* Property = FindFProperty<FMapProperty>(UCharacterAsset::StaticClass(), TEXT("DefaultEquipment"));
				for (UCharacterAsset* Definition : { First, Second })
				{
					Property->ContainerPtrToValuePtr<TMap<FGameplayTag, FRPGId>>(Definition)->Add(TAG_EquipmentTestHand, Sword->GetId());
				}
			}
			Characters->CharacterDataMap.Add(First->GetId(), First->GetDefaultData());
			Characters->CharacterDataMap.Add(Second->GetId(), Second->GetDefaultData());
			Inventory->PrepareEquipment();
		}

		FEquipmentSlotDefinition& HandSlot(UCharacterAsset* Definition)
		{
			const auto* Property = FindFProperty<FArrayProperty>(UCharacterAsset::StaticClass(), TEXT("EquipmentSlots"));
			return (*Property->ContainerPtrToValuePtr<TArray<FEquipmentSlotDefinition>>(Definition))[0];
		}

		void SetAttributeDefaults(float Health = 70.f)
		{
			for (auto* Definition : { First, Second })
			{
				auto* Property = FindFProperty<FStructProperty>(UCharacterAsset::StaticClass(), TEXT("DefaultData"));
				auto& Data = *Property->ContainerPtrToValuePtr<FCharacterSaveData>(Definition);
				Data.Attributes.Add(UCombatAttributeSet::GetAttackAttribute(), 100.f);
				Data.Attributes.Add(UCombatAttributeSet::GetDefenseAttribute(), 20.f);
				Data.Attributes.Add(UCombatAttributeSet::GetMaxHealthAttribute(), 100.f);
				Data.Attributes.Add(UCombatAttributeSet::GetHealthAttribute(), Health);
				Data.Attributes.Add(UCombatAttributeSet::GetMaxSpiritEnergyAttribute(), 80.f);
				Data.Attributes.Add(UCombatAttributeSet::GetSpiritEnergyAttribute(), 60.f);
			}
		}

		UItemFragment_Attributes* Attributes(UItemAsset* Item, bool bLimits = false)
		{
			auto* Fragment = NewObject<UItemFragment_Attributes>(Item);
			FAbilityModifierFormula Attack;
			Attack.ModifiedAttribute = UCombatAttributeSet::GetAttackAttribute();
			Attack.Formula.BaseBonus = 20.f;
			Fragment->ModifierFormulas.Add(Attack);
			if (bLimits)
			{
				FAbilityModifierFormula Limit;
				Limit.ModifiedAttribute = UCombatAttributeSet::GetMaxHealthAttribute();
				Limit.Formula.BaseBonus = 50.f;
				Fragment->ModifierFormulas.Add(Limit);
				Limit.ModifiedAttribute = UCombatAttributeSet::GetMaxSpiritEnergyAttribute();
				Limit.Formula.BaseBonus = 40.f;
				Fragment->ModifierFormulas.Add(Limit);
			}
			Item->Fragments.Add(Fragment);
			return Fragment;
		}

		AEquipmentTestCharacter* Spawn(bool bManaged, bool bComponent, UEquipmentComponent*& Component)
		{
			FActorSpawnParameters Params;
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			auto* Character = World->SpawnActor<AEquipmentTestCharacter>(Params);
			Character->PrepareForSubsystemSpawn(bManaged);
			Component = nullptr;
			if (bComponent)
			{
				Component = NewObject<UEquipmentComponent>(Character);
				Character->AddInstanceComponent(Component);
				Component->RegisterComponent();
			}
			Character->DispatchBeginPlay();
			const FCharacterSaveData Data = bManaged ? Characters->CharacterDataMap.FindChecked(First->GetId()) : FCharacterSaveData();
			Character->InitializeCharacterAsync(First, Data);
			return Character;
		}

		~FFixture()
		{
			GI->Shutdown();
			World->DestroyWorld(false);
			GEngine->DestroyWorldContext(World);
			for (const FPrimaryAssetId& Id : Registered) { UAssetManager::Get().UnloadPrimaryAsset(Id); }
			UAssetManager::Get().RemovePrimaryAssetsForTypeInMountPoint(TEXT("Item"), Root);
			UAssetManager::Get().RemovePrimaryAssetsForTypeInMountPoint(TEXT("Character"), Root);
			GI->RemoveFromRoot();
			GetMutableDefault<UEquipmentSettings>()->SlotTypes = PreviousSlots;
		}
	};

	FActiveGameplayEffectHandle Apply(UAbilitySystemComponent* ASC, FGameplayAttribute Attribute, float Value,
		EGameplayEffectDurationType Duration = EGameplayEffectDurationType::Infinite)
	{
		auto* Effect = NewObject<UGameplayEffect>();
		Effect->DurationPolicy = Duration;
		auto& Modifier = Effect->Modifiers.AddDefaulted_GetRef();
		Modifier.Attribute = Attribute;
		Modifier.ModifierOp = EGameplayModOp::Additive;
		Modifier.ModifierMagnitude = FScalableFloat(Value);
		return ASC->ApplyGameplayEffectSpecToSelf(FGameplayEffectSpec(Effect, ASC->MakeEffectContext(), 1.f));
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FInventoryRewardBundleTest, "IronicRPG.Inventory.Rewards.ItemsAndExperience",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FInventoryRewardBundleTest::RunTest(const FString&)
{
	EquipmentTests::FFixture F;
	F.AddCharacters(false);
	const FGameplayAttribute Attribute = ULevelAttributeSet::GetCurrentExpAttribute();
	const FRPGId CharacterId = F.First->GetId();
	F.Characters->CharacterDataMap.FindChecked(CharacterId).Attributes.Add(Attribute, 20.f);
	F.Armor->StorageMode = EItemStorageMode::Instanced;
	F.Armor->Fragments.Reset();

	FGameplayRewards Rewards;
	auto& SwordReward = Rewards.Items.AddDefaulted_GetRef();
	SwordReward.ItemId = F.Sword->GetId();
	SwordReward.Quantity = 3;
	Rewards.Items.AddDefaulted_GetRef().ItemId = F.Armor->GetId();
	auto& Experience = Rewards.CharacterExperience.AddDefaulted_GetRef();
	Experience.CharacterId = CharacterId;
	Experience.Experience = 1000;

	FString Diagnostic;
	TestTrue(TEXT("Counted loot, instanced loot and offline experience can be granted together"), F.Inventory->GrantRewards(Rewards, Diagnostic));
	TestEqual(TEXT("Counted reward increases stock by the authored quantity"), F.Inventory->GetItemCount(F.Sword->GetId()), 3);
	TestEqual(TEXT("Instanced reward creates an independent item"), F.Inventory->GetItemInstances().Num(), 1);
	TestEqual(TEXT("The entire experience grant is retained"), F.Characters->CharacterDataMap.FindChecked(CharacterId).Attributes.FindRef(Attribute), 1020.f);
	TestFalse(TEXT("First-spawn growth remains enabled for the reserve character"), F.Characters->CharacterDataMap.FindChecked(CharacterId).bIsSaveData);

	Rewards.CharacterExperience.AddDefaulted_GetRef().CharacterId = FRPGId(FName(TEXT("c9675")));
	TestFalse(TEXT("An unknown character rejects the reward bundle"), F.Inventory->GrantRewards(Rewards, Diagnostic));
	TestEqual(TEXT("Rejected bundle restores counted stock"), F.Inventory->GetItemCount(F.Sword->GetId()), 3);
	TestEqual(TEXT("Rejected bundle restores the instance inventory"), F.Inventory->GetItemInstances().Num(), 1);
	TestEqual(TEXT("No character receives part of the failed grant"),
		F.Characters->CharacterDataMap.FindChecked(CharacterId).Attributes.FindRef(Attribute), 1020.f);

	FInstancedStruct CharacterModule;
	F.Characters->SaveDataTo(CharacterModule);
	TestEqual(TEXT("The reserve reward is included in the regular save provider"),
		CharacterModule.Get<FCharacterSaveModule>().CharacterData.FindChecked(CharacterId).Attributes.FindRef(Attribute), 1020.f);
	UEquipmentComponent* UnusedComponent = nullptr;
	const auto* Spawned = F.Spawn(true, false, UnusedComponent);
	TestEqual(TEXT("The rewarded experience reaches the first spawned ASC"), Spawned->AbilitySystemComponent->GetNumericAttributeBase(Attribute), 1020.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FItemInstanceConditionTest, "IronicRPG.Inventory.Instances.SharedCondition",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FItemInstanceConditionTest::RunTest(const FString&)
{
	EquipmentTests::FFixture F;
	F.Sword->StorageMode = EItemStorageMode::Instanced;
	F.Armor->StorageMode = EItemStorageMode::Instanced;
	AActor* Interactor = F.World->SpawnActor<AActor>();
	auto* Condition = NewObject<UHasMatchingItemInstanceCondition>(Interactor);
	const FRPGId SwordId = F.Sword->GetId();
	Condition->Requirement.ItemId = SwordId;
	Condition->Requirement.InteractionTag = TAG_EquipmentTestKeyWest;
	FWorldConditionRPGPredicate Row;
	Row.Condition = Condition;
	FRPGConditionQuery Query;
	Query.Conditions.AddCondition(FWorldConditionEditable(0, EWorldConditionOperator::Copy, FConstStructView::Make(Row)));
	FString Diagnostic;
	TestFalse(TEXT("No item in the inventory fails"), Query.Evaluate(Interactor, Interactor, Diagnostic));

	FLootData Loot;
	Loot.ItemId = SwordId;
	Loot.InteractionTag = TAG_EquipmentTestKeyParent;
	FItemInstanceData Instance;
	TestTrue(TEXT("Grant requested item with wrong tag"), F.Inventory->GrantLoot(Loot, Instance).IsSuccess());
	Loot.ItemId = F.Armor->GetId();
	Loot.InteractionTag = TAG_EquipmentTestKeyWest;
	TestTrue(TEXT("Grant requested tag on wrong item"), F.Inventory->GrantLoot(Loot, Instance).IsSuccess());
	TestFalse(TEXT("ID and tag on separate items do not satisfy requirement"), Query.Evaluate(Interactor, Interactor, Diagnostic));

	Loot.ItemId = SwordId;
	TestTrue(TEXT("Grant exact matching instance"), F.Inventory->GrantLoot(Loot, Instance).IsSuccess());
	TestTrue(TEXT("Evaluate from the actor's world"), Query.Evaluate(Interactor, Interactor, Diagnostic));
	TestTrue(TEXT("Evaluate from an equivalent GameInstance context"), Query.Evaluate(Interactor, F.GI, Diagnostic));
	TestFalse(TEXT("Missing evaluation context does not use the source's world"), Query.Evaluate(Interactor, nullptr, Diagnostic));
	TestTrue(TEXT("Checking possession does not consume the item"), F.Inventory->RemoveItemInstance(Instance.InstanceId).IsSuccess());
	TestFalse(TEXT("Removed instance no longer satisfies requirement"), Query.Evaluate(Interactor, Interactor, Diagnostic));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEquipmentFormulaArithmeticTest, "IronicRPG.Equipment.Formulas.SharedArithmetic",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FEquipmentFormulaArithmeticTest::RunTest(const FString&)
{
	FAbilityFormula Formula;
	FAbilityFormulaTerm Term;
	Term.Attribute = UCombatAttributeSet::GetAttackAttribute();
	Term.Coefficient = .5f;
	Term.FlatBonus = 2.f;
	Formula.Terms.Add(Term);
	Term.Provider = EAttributeProvider::Target;
	Term.Coefficient = 2.f;
	Term.FlatBonus = -1.f;
	Formula.Terms.Add(Term);
	TStrongObjectPtr<UCurveTable> Curve(NewObject<UCurveTable>());
	auto& Row = Curve->AddRichCurve(TEXT("Scale"));
	Row.AddKey(1.f, 3.f);
	Row.AddKey(2.f, 5.f);
	Formula.BaseCoefficient.Curve.CurveTable = Curve.Get();
	Formula.BaseCoefficient.Curve.RowName = TEXT("Scale");
	Formula.BaseBonus = 4.f;
	auto Resolve = [](EAttributeProvider Provider, const FGameplayAttribute&, float& Value)
	{
		Value = Provider == EAttributeProvider::Source ? 10.f : 20.f;
		return true;
	};
	TestEqual(TEXT("Provider terms, curve and bonuses combine"), RPGFormula::Evaluate(Formula, 1.f, Resolve), 142.f);
	TestEqual(TEXT("Caller controls curve level"), RPGFormula::Evaluate(Formula, 2.f, Resolve), 234.f);
	TestEqual(TEXT("Unresolved terms preserve ability skip semantics"),
		RPGFormula::Evaluate(Formula, 1.f, [](EAttributeProvider, const FGameplayAttribute&, float&) { return false; }), 4.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEquipmentFormulaTest, "IronicRPG.Equipment.Formulas.BaseInputsAndGrowth",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FEquipmentFormulaTest::RunTest(const FString&)
{
	EquipmentTests::FFixture F;
	F.SetAttributeDefaults();
	auto* Fragment = F.Attributes(F.Sword);
	auto& Formula = Fragment->ModifierFormulas[0].Formula;
	Formula.BaseBonus = 5.f;
	FAbilityFormulaTerm Term;
	Term.Provider = EAttributeProvider::Target;
	Term.Attribute = UCombatAttributeSet::GetAttackAttribute();
	Term.Coefficient = .1f;
	Formula.Terms.Add(Term);
	F.AddCharacters(true);
	UEquipmentComponent* Component = nullptr;
	auto* Character = F.Spawn(true, true, Component);
	auto* ASC = Character->AbilitySystemComponent.Get();
	const auto Attack = UCombatAttributeSet::GetAttackAttribute();
	TestEqual(TEXT("Self-referencing attack uses intrinsic base"), ASC->GetNumericAttribute(Attack), 115.f);
	EquipmentTests::Apply(ASC, Attack, 100.f);
	Component->RefreshEquipment();
	Component->RefreshEquipment();
	TestEqual(TEXT("Buff and refresh do not feed back into formula"), ASC->GetNumericAttribute(Attack), 215.f);
	TStrongObjectPtr<UGameplayEffect> Override(NewObject<UGameplayEffect>());
	Override->DurationPolicy = EGameplayEffectDurationType::Infinite;
	auto& OverrideEntry = Override->Modifiers.AddDefaulted_GetRef();
	OverrideEntry.Attribute = Attack;
	OverrideEntry.ModifierOp = EGameplayModOp::Override;
	OverrideEntry.ModifierMagnitude = FScalableFloat(777.f);
	const auto OverrideHandle = ASC->ApplyGameplayEffectSpecToSelf(FGameplayEffectSpec(Override.Get(), ASC->MakeEffectContext(), 1.f));
	ASC->SetNumericAttributeBase(Attack, 200.f);
	F.World->GetTimerManager().Tick(.1f);
	ASC->RemoveActiveGameplayEffect(OverrideHandle);
	TestEqual(TEXT("Base growth hidden by override automatically updates gear next tick"), ASC->GetNumericAttribute(Attack), 325.f);
	TestEqual(TEXT("Snapshot excludes recomputed gear and buff"), Character->GetCharacterData().Attributes.FindRef(Attack), 200.f);
	Component->UnequipItem(TAG_EquipmentTestHand);
	TestEqual(TEXT("Formula contribution is removable"), ASC->GetNumericAttribute(Attack), 300.f);
	ASC->SetNumericAttributeBase(Attack, 100.f);
	Component->EquipItem(TAG_EquipmentTestHand, F.Sword->GetId());
	TestEqual(TEXT("Reequip evaluates the new base"), ASC->GetNumericAttribute(Attack), 215.f);
	Component->DestroyComponent();
	ASC->SetNumericAttributeBase(Attack, 150.f);
	F.World->GetTimerManager().Tick(.1f);
	TestEqual(TEXT("Retired component does not reapply formulas"), ASC->GetNumericAttribute(Attack), 250.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEquipmentFormulaValidationTest, "IronicRPG.Equipment.Formulas.ValidationAndLegacy",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FEquipmentFormulaValidationTest::RunTest(const FString&)
{
	EquipmentTests::FFixture F;
	F.SetAttributeDefaults();
	auto* Fragment = NewObject<UItemFragment_Attributes>(F.Sword);
	FItemAttributeModifier Legacy;
	Legacy.Attribute = UCombatAttributeSet::GetAttackAttribute();
	Legacy.Magnitude = 20.f;
	Fragment->Modifiers.Add(Legacy);
	Fragment->PostLoad();
	TestTrue(TEXT("Legacy flat values promoted without doubling"), Fragment->Modifiers.IsEmpty() && Fragment->ModifierFormulas.Num() == 1);
	Fragment->PostLoad();
	TestEqual(TEXT("Repeated load cannot duplicate migration"), Fragment->ModifierFormulas.Num(), 1);
	F.Sword->Fragments.Add(Fragment);
	FString Error;
	TestTrue(TEXT("Promoted definition validates"), F.Sword->ValidateDefinition(Error));
	auto& Modifier = Fragment->ModifierFormulas[0];
	TestEqual(TEXT("Flat magnitude becomes BaseBonus"), Modifier.Formula.BaseBonus, 20.f);
	Modifier.ModifierOp = EGameplayModOp::Override;
	TestFalse(TEXT("Override is not enabled for equipment"), F.Sword->ValidateDefinition(Error));
	Modifier.ModifierOp = EGameplayModOp::Additive;
	FAbilityFormulaTerm Term;
	Term.Attribute = UCombatAttributeSet::GetHealthAttribute();
	Modifier.Formula.Terms.Add(Term);
	TestFalse(TEXT("Volatile resources cannot form equipment feedback"), F.Sword->ValidateDefinition(Error));
	Modifier.Formula.Terms[0].Attribute = ULevelAttributeSet::GetLevelAttribute();
	TestTrue(TEXT("Intrinsic level is a valid definition input"), F.Sword->ValidateDefinition(Error));
	// Definitions are valid offline, but an actor must provide every input set.
	F.AddCharacters(true);
	UEquipmentComponent* Component = nullptr;
	F.Spawn(true, true, Component);
	TestFalse(TEXT("Missing input set prevents readiness"), Component->IsEquipmentReady());
	Modifier.Formula.Terms[0].Attribute = UCombatAttributeSet::GetAttackAttribute();
	Modifier.Formula.Terms[0].Coefficient = TNumericLimits<float>::Max();
	Component->RefreshEquipment();
	TestFalse(TEXT("Overflowing formula cannot produce a live effect"), Component->IsEquipmentReady());
	TestTrue(TEXT("Overflow has a diagnostic"), Component->GetEquipmentDiagnostic().Contains(TEXT("finite")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEquipmentAbilityFormulaTest, "IronicRPG.Equipment.Formulas.AbilityExecutionCompatibility",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FEquipmentAbilityFormulaTest::RunTest(const FString&)
{
	EquipmentTests::FFixture F;
	F.SetAttributeDefaults();
	F.Attributes(F.Sword);
	F.AddCharacters(true);
	UEquipmentComponent* Component = nullptr;
	auto* Character = F.Spawn(true, true, Component);
	auto* ASC = Character->AbilitySystemComponent.Get();
	EquipmentTests::Apply(ASC, UCombatAttributeSet::GetAttackAttribute(), 10.f);
	TStrongObjectPtr<UAbilityAsset> Ability(NewObject<UAbilityAsset>());
	auto& Specs = *FindFProperty<FArrayProperty>(UAbilityAsset::StaticClass(), TEXT("EffectSpecs"))
		->ContainerPtrToValuePtr<TArray<FAbilityEffectSpec>>(Ability.Get());
	auto& Modifier = Specs.AddDefaulted_GetRef().ModifierFormulas.AddDefaulted_GetRef();
	Modifier.ModifiedAttribute = UCombatAttributeSet::GetDefenseAttribute();
	FAbilityFormulaTerm Term;
	Term.Attribute = UCombatAttributeSet::GetAttackAttribute();
	Term.Coefficient = .5f;
	Modifier.Formula.Terms.Add(Term);
	TStrongObjectPtr<UGameplayEffect> Effect(NewObject<UGameplayEffect>());
	Effect->DurationPolicy = EGameplayEffectDurationType::Instant;
	Effect->Executions.AddDefaulted_GetRef().CalculationClass = URPGExecution_AbilityFormula::StaticClass();
	auto Context = ASC->MakeEffectContext();
	Context.AddSourceObject(Ability.Get());
	FGameplayEffectSpec Spec(Effect.Get(), Context, 1.f);
	Spec.SetSetByCallerMagnitude(FGameplayTag::RequestGameplayTag(TEXT("Ability.Data.EffectSpecIndex")), 0.f);
	ASC->ApplyGameplayEffectSpecToSelf(Spec);
	TestEqual(TEXT("Skill execution still reads current attack including gear and buff"),
		ASC->GetNumericAttributeBase(UCombatAttributeSet::GetDefenseAttribute()), 85.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEquipmentInitialRatioTest, "IronicRPG.Equipment.Attributes.InitialResourceRatios",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FEquipmentInitialRatioTest::RunTest(const FString&)
{
	for (bool bManaged : { true, false })
	{
		for (float Health : { 50.f, 100.f })
		{
			EquipmentTests::FFixture F;
			F.SetAttributeDefaults(Health);
			F.Attributes(F.Sword, true);
			F.AddCharacters(true);
			UEquipmentComponent* Component = nullptr;
			auto* Character = F.Spawn(bManaged, true, Component);
			auto* ASC = Character->AbilitySystemComponent.Get();
			const auto HP = UCombatAttributeSet::GetHealthAttribute();
			TestTrue(TEXT("Initial equipment ready"), Component->IsEquipmentReady());
			TestEqual(TEXT("Initial equipment applies the final health limit"),
				ASC->GetNumericAttribute(UCombatAttributeSet::GetMaxHealthAttribute()), 150.f);
			TestEqual(TEXT("New character preserves initial health ratio"), ASC->GetNumericAttribute(HP), Health * 1.5f);
			TestEqual(TEXT("New character preserves initial energy ratio"),
				ASC->GetNumericAttribute(UCombatAttributeSet::GetSpiritEnergyAttribute()), 90.f);
			Component->RefreshEquipment();
			TestEqual(TEXT("Refresh does not scale initial resources twice"), ASC->GetNumericAttribute(HP), Health * 1.5f);
			const FCharacterSaveData Snapshot = Character->GetCharacterData();
			Character->SetCharacterData(Snapshot);
			TestEqual(TEXT("Reload keeps saved absolute health"), ASC->GetNumericAttribute(HP), Health * 1.5f);
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEquipmentAttributesTest, "IronicRPG.Equipment.Attributes.ContributionsAndOwnedHandles",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FEquipmentAttributesTest::RunTest(const FString&)
{
	EquipmentTests::FFixture F;
	F.SetAttributeDefaults();
	F.Attributes(F.Sword, true);
	F.AddCharacters(true);
	UEquipmentComponent* Component = nullptr;
	auto* Character = F.Spawn(true, true, Component);
	auto* ASC = Character->AbilitySystemComponent.Get();
	const auto* Stats = ASC->GetSet<UCombatAttributeSet>();
	if (!TestTrue(TEXT("Attribute equipment is ready"), Component->IsEquipmentReady())) { return false; }
	TestEqual(TEXT("Gear modifies effective attack"), Stats->GetAttack(), 120.f);
	TestEqual(TEXT("Base attack is unchanged"), ASC->GetNumericAttributeBase(UCombatAttributeSet::GetAttackAttribute()), 100.f);
	TestEqual(TEXT("Equipment maximum health"), Stats->GetMaxHealth(), 150.f);
	TestEqual(TEXT("Initial preparation preserves authored health ratio"), Stats->GetHealth(), 105.f);
	const auto Buff = EquipmentTests::Apply(ASC, UCombatAttributeSet::GetAttackAttribute(), 10.f);
	TestEqual(TEXT("Base, gear and unrelated buff combine"), Stats->GetAttack(), 130.f);
	TestEqual(TEXT("Snapshot excludes equipment and buff"),
		Character->GetCharacterData().Attributes.FindRef(UCombatAttributeSet::GetAttackAttribute()), 100.f);
	Component->RefreshEquipment();
	Component->RefreshEquipment();
	TestEqual(TEXT("Refresh does not stack contributions"), Stats->GetAttack(), 130.f);
	TestEqual(TEXT("Only one gear effect and one buff exist"), ASC->GetActiveEffects(FGameplayEffectQuery()).Num(), 2);
	EquipmentTests::Apply(ASC, UCombatAttributeSet::GetAttackAttribute(), 5.f, EGameplayEffectDurationType::Instant);
	TestEqual(TEXT("Permanent growth remains intrinsic"),
		Character->GetCharacterData().Attributes.FindRef(UCombatAttributeSet::GetAttackAttribute()), 105.f);
	TestTrue(TEXT("Unequip removes its own handle"), Component->UnequipItem(TAG_EquipmentTestHand).IsSuccess());
	TestEqual(TEXT("Other buff remains"), Stats->GetAttack(), 115.f);
	TestTrue(TEXT("Other exact effect handle survives"), ASC->GetActiveGameplayEffect(Buff) != nullptr);
	TestTrue(TEXT("Normal unequip adjusts resources using final limit"), FMath::IsNearlyEqual(Stats->GetHealth(), 70.f));
	TestTrue(TEXT("Reequip"), Component->EquipItem(TAG_EquipmentTestHand, F.Sword->GetId()).IsSuccess());
	TestTrue(TEXT("Normal equip preserves resource ratio once"), FMath::IsNearlyEqual(Stats->GetHealth(), 105.f));
	FEquipmentSlotDefinition Body;
	Body.Slot = TAG_EquipmentTestBody;
	FindFProperty<FArrayProperty>(UCharacterAsset::StaticClass(), TEXT("EquipmentSlots"))
		->ContainerPtrToValuePtr<TArray<FEquipmentSlotDefinition>>(F.First)->Add(Body);
	auto* SwordEquipment = CastChecked<UItemFragment_Equippable>(F.Sword->FindFragmentByClass(UItemFragment_Equippable::StaticClass()));
	SwordEquipment->AllowedSlots.AddTag(TAG_EquipmentTestBody);
	F.Inventory->AddItem(F.Sword->GetId(), 1);
	TestTrue(TEXT("Another slot can hold the same ordinary item"), Component->EquipItem(TAG_EquipmentTestBody, F.Sword->GetId()).IsSuccess());
	TestEqual(TEXT("Each slot contributes separately"), Stats->GetAttack(), 155.f);
	Component->UnequipItem(TAG_EquipmentTestHand);
	TestEqual(TEXT("Removing one slot retains the other copy"), Stats->GetAttack(), 135.f);
	const FEquipmentSaveData SavedEquipment = F.Inventory->GetCharacterEquipment(F.First->GetId());
	bool bCleanupReentered = false;
	const auto CleanupCallback = ASC->GetGameplayAttributeValueChangeDelegate(UCombatAttributeSet::GetAttackAttribute())
		.AddLambda([&F, &bCleanupReentered](const FOnAttributeChangeData& Data)
		{
			if (!bCleanupReentered && Data.NewValue == 115.f)
			{
				bCleanupReentered = true;
				F.Inventory->OnEquipmentInvalidated.Broadcast();
			}
		});
	Component->DestroyComponent();
	ASC->GetGameplayAttributeValueChangeDelegate(UCombatAttributeSet::GetAttackAttribute()).Remove(CleanupCallback);
	TestTrue(TEXT("GAS removal notification can reenter cleanup safely"), bCleanupReentered);
	TestEqual(TEXT("Component removal clears only its remaining effects"), Stats->GetAttack(), 115.f);
	TestTrue(TEXT("Component removal retains persistent loadout"), F.Inventory->GetCharacterEquipment(F.First->GetId()) == SavedEquipment);
	Character->Destroy();
	TestEqual(TEXT("EndPlay map snapshot preserves permanent base"),
		F.Characters->CharacterDataMap.FindChecked(F.First->GetId()).Attributes.FindRef(UCombatAttributeSet::GetAttackAttribute()), 105.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEquipmentAttributeRestoreTest, "IronicRPG.Equipment.Attributes.SaveReloadAndResourceLimits",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FEquipmentAttributeRestoreTest::RunTest(const FString&)
{
	EquipmentTests::FFixture F;
	F.SetAttributeDefaults(130.f);
	auto& Defaults = *FindFProperty<FStructProperty>(UCharacterAsset::StaticClass(), TEXT("DefaultData"))
		->ContainerPtrToValuePtr<FCharacterSaveData>(F.First);
	Defaults.Attributes.Add(ULevelAttributeSet::GetLevelAttribute(), 1.f);
	Defaults.Attributes.Add(ULevelAttributeSet::GetCurrentExpAttribute(), 250.f);
	Defaults.Attributes.Add(ULevelAttributeSet::GetExpToNextLevelAttribute(), 100.f);
	F.Attributes(F.Sword, true);
	F.AddCharacters(true);
	F.Characters->CharacterDataMap.FindChecked(F.First->GetId()).bIsSaveData = true;
	UEquipmentComponent* Component = nullptr;
	auto* Character = F.Spawn(true, true, Component);
	auto* ASC = Character->AbilitySystemComponent.Get();
	TestTrue(TEXT("Equipment with saved resources is ready"), Component->IsEquipmentReady());
	TestEqual(TEXT("Saved HP is not clamped before gear limits exist"), ASC->GetNumericAttribute(UCombatAttributeSet::GetHealthAttribute()), 130.f);
	EquipmentTests::Apply(ASC, UCombatAttributeSet::GetAttackAttribute(), 10.f);
	const FCharacterSaveData Snapshot = Character->GetCharacterData();
	TestEqual(TEXT("Save includes intrinsic max only"), Snapshot.Attributes.FindRef(UCombatAttributeSet::GetMaxHealthAttribute()), 100.f);
	F.Characters->SaveCharacterDataToMap(Character);
	TStrongObjectPtr<URPGSaveGame> Save(NewObject<URPGSaveGame>());
	FInstancedStruct Characters, Inventory;
	F.Characters->SaveDataTo(Characters);
	F.Inventory->SaveDataTo(Inventory);
	Save->SaveModules.Add(F.Characters->GetSaveModuleType(), Characters);
	Save->SaveModules.Add(F.Inventory->GetSaveModuleType(), Inventory);
	TArray<uint8> Bytes;
	TestTrue(TEXT("Serialize equipment and intrinsic attributes"), UGameplayStatics::SaveGameToMemory(Save.Get(), Bytes));
	TStrongObjectPtr<URPGSaveGame> Loaded(Cast<URPGSaveGame>(UGameplayStatics::LoadGameFromMemory(Bytes)));
	if (!TestNotNull(TEXT("Save envelope restored"), Loaded.Get())) { return false; }
	Character->Destroy();
	for (bool bInventoryFirst : { true, false })
	{
		if (bInventoryFirst)
		{
			F.Inventory->LoadDataFrom(Loaded->SaveModules.FindChecked(F.Inventory->GetSaveModuleType()));
			F.Characters->LoadDataFrom(Loaded->SaveModules.FindChecked(F.Characters->GetSaveModuleType()));
		}
		else
		{
			F.Characters->LoadDataFrom(Loaded->SaveModules.FindChecked(F.Characters->GetSaveModuleType()));
			F.Inventory->LoadDataFrom(Loaded->SaveModules.FindChecked(F.Inventory->GetSaveModuleType()));
		}
		F.Inventory->PrepareEquipment();
		Character = F.Spawn(true, true, Component);
		ASC = Character->AbilitySystemComponent.Get();
		TestTrue(TEXT("Restored equipment is ready"), Component->IsEquipmentReady());
		TestEqual(TEXT("Persistent gear reconstructed exactly once"), ASC->GetNumericAttribute(UCombatAttributeSet::GetAttackAttribute()), 120.f);
		TestEqual(TEXT("Saved 130 HP remains 130 with final max 150"), ASC->GetNumericAttribute(UCombatAttributeSet::GetHealthAttribute()), 130.f);
		TestEqual(TEXT("Saved energy is not refilled"), ASC->GetNumericAttribute(UCombatAttributeSet::GetSpiritEnergyAttribute()), 60.f);
		Character->SetCharacterData(Snapshot);
		TestTrue(TEXT("Reinitialization reapplies equipment"), Component->IsEquipmentReady());
		TestEqual(TEXT("Repeated initialization does not alter HP"), ASC->GetNumericAttribute(UCombatAttributeSet::GetHealthAttribute()), 130.f);
		TestEqual(TEXT("Repeated initialization does not stack GE"), ASC->GetActiveEffects(FGameplayEffectQuery()).Num(), 1);
		Character->Destroy();
	}
	Character = F.Spawn(true, false, Component);
	ASC = Character->AbilitySystemComponent.Get();
	TestEqual(TEXT("No component means no equipment stat bonus"), ASC->GetNumericAttribute(UCombatAttributeSet::GetMaxHealthAttribute()), 100.f);
	TestEqual(TEXT("No component finalizes resources against its own limits"),
		ASC->GetNumericAttribute(UCombatAttributeSet::GetHealthAttribute()), 100.f);
	TestEqual(TEXT("Resource finalization does not consume pending experience"),
		ASC->GetNumericAttribute(ULevelAttributeSet::GetCurrentExpAttribute()), 250.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEquipmentAttributeValidationTest, "IronicRPG.Equipment.Attributes.ValidationAndFailedReplacement",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FEquipmentAttributeValidationTest::RunTest(const FString&)
{
	EquipmentTests::FFixture F;
	F.SetAttributeDefaults();
	auto* Stats = F.Attributes(F.Sword);
	FString Error;
	TestTrue(TEXT("Explicit attribute definition validates"), F.Sword->ValidateDefinition(Error));
	const FAbilityModifierFormula Duplicate = Stats->ModifierFormulas[0];
	Stats->ModifierFormulas.Add(Duplicate);
	TestFalse(TEXT("Duplicate attribute is rejected"), F.Sword->ValidateDefinition(Error));
	Stats->ModifierFormulas.Pop();
	Stats->ModifierFormulas[0].ModifiedAttribute = UCombatAttributeSet::GetHealthAttribute();
	TestFalse(TEXT("Current resources are not equipment bonuses"), F.Sword->ValidateDefinition(Error));
	Stats->ModifierFormulas[0].ModifiedAttribute = UCombatAttributeSet::GetAttackAttribute();
	F.AddCharacters(true);
	UEquipmentComponent* Component = nullptr;
	auto* Character = F.Spawn(true, true, Component);
	auto* Other = F.Attributes(F.Armor);
	Other->ModifierFormulas[0].ModifiedAttribute = ULevelAttributeSet::GetLevelAttribute();
	auto* ArmorEquipment = CastChecked<UItemFragment_Equippable>(F.Armor->FindFragmentByClass(UItemFragment_Equippable::StaticClass()));
	ArmorEquipment->AllowedSlots.AddTag(TAG_EquipmentTestHand);
	F.Inventory->AddItem(F.Armor->GetId(), 1);
	TestFalse(TEXT("Missing target attribute set rejects replacement"), Component->EquipItem(TAG_EquipmentTestHand, F.Armor->GetId()).IsSuccess());
	TestEqual(TEXT("Failure preserves the original item"), Component->GetEquippedItem(TAG_EquipmentTestHand), F.Sword->GetId());
	TestEqual(TEXT("Failure preserves original contribution"),
		Character->AbilitySystemComponent->GetNumericAttribute(UCombatAttributeSet::GetAttackAttribute()), 120.f);
	TestEqual(TEXT("Failed new item remains available"), F.Inventory->GetAvailableItemCount(F.Armor->GetId()), 1);
	Other->ModifierFormulas[0].ModifiedAttribute = UCombatAttributeSet::GetAttackAttribute();
	Other->ModifierFormulas[0].Formula.BaseBonus = 40.f;
	auto* ASC = Character->AbilitySystemComponent.Get();
	bool bInterrupted = false;
	const auto Callback = ASC->GetGameplayAttributeValueChangeDelegate(UCombatAttributeSet::GetAttackAttribute())
		.AddLambda([Component, &bInterrupted](const FOnAttributeChangeData& Data)
		{
			if (!bInterrupted && Data.NewValue > 120.f) { bInterrupted = true; Component->DestroyComponent(); }
		});
	TestFalse(TEXT("Component destruction during a GAS notification rejects the equipment commit"),
		F.Inventory->EquipItem(F.First->GetId(), TAG_EquipmentTestHand, F.Armor->GetId()).IsSuccess());
	ASC->GetGameplayAttributeValueChangeDelegate(UCombatAttributeSet::GetAttackAttribute()).Remove(Callback);
	TestTrue(TEXT("The GAS notification interrupted application"), bInterrupted);
	TestEqual(TEXT("Interrupted application leaves no orphaned gear effect"), ASC->GetActiveEffects(FGameplayEffectQuery()).Num(), 0);
	TestEqual(TEXT("Interrupted commit restores the persistent reference"),
		F.Inventory->GetCharacterEquipment(F.First->GetId()).Slots.FindRef(TAG_EquipmentTestHand), F.Sword->GetId());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEquipmentSlotTagRulesTest, "IronicRPG.Equipment.Compatibility.TagRules",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FEquipmentSlotTagRulesTest::RunTest(const FString&)
{
	TStrongObjectPtr<UItemAsset> Item(NewObject<UItemAsset>());
	FEquipmentSlotDefinition Slot;
	Slot.Slot = TAG_EquipmentTestHand;
	TestEqual(TEXT("New slots default to All"), Slot.TagMatchMode, EEquipmentTagMatchMode::All);
	TestFalse(TEXT("An item without the equippable fragment cannot match"), Item->MatchesEquipmentSlot(Slot));
	auto* Equippable = NewObject<UItemFragment_Equippable>(Item.Get());
	Equippable->AllowedSlots.AddTag(TAG_EquipmentTestHand);
	Item->Fragments.Add(Equippable);
	TestTrue(TEXT("Legacy item and slot match with no tags"), Item->MatchesEquipmentSlot(Slot));
	Slot.TagMatchMode = EEquipmentTagMatchMode::Any;
	TestTrue(TEXT("Empty Any requirements also allow legacy equipment"), Item->MatchesEquipmentSlot(Slot));

	const FGameplayTag OneHanded = TAG_EquipmentTestOneHandedSword;
	const FGameplayTag Sword = OneHanded.RequestDirectParent();
	Slot.RequiredItemTags.AddTag(Sword);
	Slot.RequiredItemTags.AddTag(TAG_EquipmentTestEnchanted);
	TestFalse(TEXT("Untagged items fail a nonempty requirement"), Item->MatchesEquipmentSlot(Slot));
	Equippable->EquipmentTags.AddTag(OneHanded);
	TestTrue(TEXT("Any matches a single parent requirement through the item's child tag"), Item->MatchesEquipmentSlot(Slot));
	Slot.TagMatchMode = EEquipmentTagMatchMode::All;
	TestFalse(TEXT("All rejects when one requirement is absent"), Item->MatchesEquipmentSlot(Slot));
	Equippable->EquipmentTags.AddTag(TAG_EquipmentTestEnchanted);
	Equippable->EquipmentTags.AddTag(TAG_EquipmentTestKeyWest);
	TestTrue(TEXT("All accepts when every required tag matches with an extra item tag"), Item->MatchesEquipmentSlot(Slot));
	Slot.Slot = FGameplayTag::RequestGameplayTag(TEXT("Test.IronicRPG.Equipment"));
	TestFalse(TEXT("Slot identity still requires an exact match"), Item->MatchesEquipmentSlot(Slot));
	Slot.Slot = TAG_EquipmentTestHand;
	Slot.RequiredItemTags = FGameplayTagContainer(OneHanded);
	Equippable->EquipmentTags = FGameplayTagContainer(Sword);
	TestFalse(TEXT("A parent item tag cannot satisfy a narrower requirement"), Item->MatchesEquipmentSlot(Slot));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEquipmentTagCommitTest, "IronicRPG.Equipment.Compatibility.CharacterAndNPCCommit",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FEquipmentTagCommitTest::RunTest(const FString&)
{
	EquipmentTests::FFixture F;
	const FGameplayTag Slot = TAG_EquipmentTestHand;
	const FGameplayTag OneHanded = TAG_EquipmentTestOneHandedSword;
	const FGameplayTag Bow = TAG_EquipmentTestBow;
	F.HandSlot(F.First).RequiredItemTags.AddTag(OneHanded);
	F.HandSlot(F.Second).RequiredItemTags.AddTag(Bow);
	CastChecked<UItemFragment_Equippable>(F.Sword->FindFragmentByClass(UItemFragment_Equippable::StaticClass()))->EquipmentTags.AddTag(OneHanded);
	UItemAsset* BowItem = F.MakeAsset<UItemAsset>(TEXT("Bow"), TEXT("i9782"));
	auto* BowFragment = NewObject<UItemFragment_Equippable>(BowItem);
	BowFragment->AllowedSlots.AddTag(Slot);
	BowFragment->EquipmentTags.AddTag(Bow);
	BowItem->Fragments.Add(BowFragment);
	F.AddCharacters(false);
	const FRPGId SwordId = F.Sword->GetId();
	const FRPGId BowId = BowItem->GetId();
	TestTrue(TEXT("Grant two swords"), F.Inventory->AddItem(SwordId, 2).IsSuccess());
	TestTrue(TEXT("Grant two bows"), F.Inventory->AddItem(BowId, 2).IsSuccess());
	TestTrue(TEXT("Sword role can equip its sword"), F.Inventory->EquipItem(F.First->GetId(), Slot, SwordId).IsSuccess());
	TestFalse(TEXT("Bow role cannot directly equip the available sword"), F.Inventory->EquipItem(F.Second->GetId(), Slot, SwordId).IsSuccess());

	TStrongObjectPtr<UInventoryTestObserver> Observer(NewObject<UInventoryTestObserver>());
	for (UCharacterAsset* Definition : { F.First, F.Second })
	{
		auto* Request = UEquipmentAsyncAction::RequestEquipItem(F.Inventory, Definition->GetId(), Slot, BowId);
		Request->Completed.AddDynamic(Observer.Get(), &UInventoryTestObserver::Completed);
		Request->Activate();
		TestEqual(TEXT("Async commit uses the requested character's slot rules"), Observer->Result.IsSuccess(), Definition == F.Second);
	}
	TestEqual(TEXT("Each async request settles once"), Observer->Completions, 2);
	TestEqual(TEXT("Failed replacement preserves the sword"), F.Inventory->GetCharacterEquipment(F.First->GetId()).Slots.FindRef(Slot), SwordId);
	TestEqual(TEXT("Bow role commits its bow in the same slot"), F.Inventory->GetCharacterEquipment(F.Second->GetId()).Slots.FindRef(Slot), BowId);
	TestEqual(TEXT("Only a compatible bow reserves a copy"), F.Inventory->GetAvailableItemCount(BowId), 1);

	UEquipmentComponent* Component = nullptr;
	AEquipmentTestCharacter* NPC = F.Spawn(false, true, Component);
	TestTrue(TEXT("NPC can equip its matching sword"), Component->EquipItem(Slot, SwordId).IsSuccess());
	TestFalse(TEXT("NPC local equip rejects an incompatible bow"), Component->EquipItem(Slot, BowId).IsSuccess());
	TestEqual(TEXT("NPC keeps its sword after rejection"), NPC->GetEquipmentData().Slots.FindRef(Slot), SwordId);
	TestEqual(TEXT("NPC does not claim player inventory"), F.Inventory->GetAvailableItemCount(SwordId), 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEquipmentTagRestoreTest, "IronicRPG.Equipment.Compatibility.RestoreAndRepair",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FEquipmentTagRestoreTest::RunTest(const FString&)
{
	EquipmentTests::FFixture F;
	F.AddCharacters(true);
	const FGameplayTag Slot = TAG_EquipmentTestHand;
	const FRPGId SwordId = F.Sword->GetId();
	const FRPGId SecondId = F.Second->GetId();
	TestTrue(TEXT("Legacy definitions are ready with matching slots and empty requirements"), F.Inventory->IsEquipmentReady());
	URPGSaveGame* Save = NewObject<URPGSaveGame>();
	F.Characters->SaveDataTo(Save->SaveModules.Add(F.Characters->GetSaveModuleType()));
	F.Inventory->SaveDataTo(Save->SaveModules.Add(F.Inventory->GetSaveModuleType()));
	TArray<uint8> Bytes;
	TestTrue(TEXT("Serialize the equipped legacy loadout"), UGameplayStatics::SaveGameToMemory(Save, Bytes));
	const auto* Loaded = Cast<URPGSaveGame>(UGameplayStatics::LoadGameFromMemory(Bytes));
	if (!TestNotNull(TEXT("Read saved loadout"), Loaded)) { return false; }

	F.HandSlot(F.Second).RequiredItemTags.AddTag(TAG_EquipmentTestBow);
	TStrongObjectPtr<UInventoryTestObserver> Observer(NewObject<UInventoryTestObserver>());
	F.Inventory->OnEquipmentPrepared.AddDynamic(Observer.Get(), &UInventoryTestObserver::Completed);
	F.Inventory->LoadDataFrom(Loaded->SaveModules.FindChecked(F.Inventory->GetSaveModuleType()));
	F.Characters->LoadDataFrom(Loaded->SaveModules.FindChecked(F.Characters->GetSaveModuleType()));
	F.Inventory->PrepareEquipment();
	TestFalse(TEXT("Restore rejects the now-incompatible saved loadout"), F.Inventory->IsEquipmentReady());
	const FString& Diagnostic = Observer->Result.Diagnostic;
	TestTrue(TEXT("Diagnostic identifies character, slot and item"), Diagnostic.Contains(SecondId.ToString()) &&
		Diagnostic.Contains(Slot.ToString()) && Diagnostic.Contains(SwordId.ToString()));
	TestEqual(TEXT("Incompatible save retains its original reference"), F.Inventory->GetCharacterEquipment(SecondId).Slots.FindRef(Slot), SwordId);
	TestEqual(TEXT("The saved copy remains reserved until explicitly removed"), F.Inventory->GetAvailableItemCount(SwordId), 0);
	TestTrue(TEXT("Unequip can repair an incompatible saved slot"), F.Inventory->UnequipItem(SecondId, Slot).IsSuccess());
	TestTrue(TEXT("Preparation succeeds after repair"), F.Inventory->IsEquipmentReady());
	TestEqual(TEXT("Repair releases exactly one copy"), F.Inventory->GetAvailableItemCount(SwordId), 1);

	F.Characters->CharacterDataMap.Reset();
	F.Inventory->LoadDataFrom(FInstancedStruct());
	F.AddCharacters(true);
	TestFalse(TEXT("Incompatible authored default prevents the initial grant"), F.Inventory->IsEquipmentReady());
	TestTrue(TEXT("The grant remains pending for an invalid default"), F.Inventory->GetCharacterEquipment(SecondId).bPendingInitialGrant);
	TestEqual(TEXT("Incompatible default does not partially grant equipment"), F.Inventory->GetItemCount(SwordId), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEquipmentOwnershipTest, "IronicRPG.Equipment.OwnershipAndReplacement",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FEquipmentOwnershipTest::RunTest(const FString&)
{
	EquipmentTests::FFixture F;
	F.AddCharacters(false);
	TestTrue(TEXT("Grant two ordinary swords"), F.Inventory->AddItem(F.Sword->GetId(), 2).IsSuccess());
	TestTrue(TEXT("First offline character equips"), F.Inventory->EquipItem(F.First->GetId(), TAG_EquipmentTestHand, F.Sword->GetId()).IsSuccess());
	TestTrue(TEXT("Second offline character equips"), F.Inventory->EquipItem(F.Second->GetId(), TAG_EquipmentTestHand, F.Sword->GetId()).IsSuccess());
	TestEqual(TEXT("Equipped items remain owned"), F.Inventory->GetItemCount(F.Sword->GetId()), 2);
	TestEqual(TEXT("Both copies reserved across the roster"), F.Inventory->GetAvailableItemCount(F.Sword->GetId()), 0);
	const FEquipmentInventoryEntry Occupied = F.Inventory->GetEquipmentInventorySnapshot().FindRef(F.Sword->GetId());
	TestEqual(TEXT("Both roster assignments are visible"), Occupied.Assignments.Num(), 2);
	TestEqual(TEXT("The view exposes zero free copies"), Occupied.AvailableQuantity, 0);
	TestFalse(TEXT("Occupied items cannot be destroyed"), F.Inventory->RemoveItem(F.Sword->GetId(), 1).IsSuccess());
	TestFalse(TEXT("Occupied items cannot be used"), F.Inventory->UseItem(F.Sword->GetId(), {}).IsSuccess());
	F.Inventory->AddItem(F.Armor->GetId(), 1);
	TestFalse(TEXT("Wrong-slot replacement fails"), F.Inventory->EquipItem(F.First->GetId(), TAG_EquipmentTestHand, F.Armor->GetId()).IsSuccess());
	TestEqual(TEXT("Failed replacement keeps original"), F.Inventory->GetCharacterEquipment(F.First->GetId()).Slots.FindRef(TAG_EquipmentTestHand),
		F.Sword->GetId());
	CastChecked<UItemFragment_Equippable>(F.Armor->FindFragmentByClass(UItemFragment_Equippable::StaticClass()))->AllowedSlots.AddTag(TAG_EquipmentTestHand);
	TestTrue(TEXT("Valid replacement commits"), F.Inventory->EquipItem(F.First->GetId(), TAG_EquipmentTestHand, F.Armor->GetId()).IsSuccess());
	TestEqual(TEXT("Replacement reserves new copy"), F.Inventory->GetAvailableItemCount(F.Armor->GetId()), 0);
	TestEqual(TEXT("Replacement releases old copy"), F.Inventory->GetAvailableItemCount(F.Sword->GetId()), 1);
	TestTrue(TEXT("Replace back"), F.Inventory->EquipItem(F.First->GetId(), TAG_EquipmentTestHand, F.Sword->GetId()).IsSuccess());
	TestTrue(TEXT("Unequip releases one copy"), F.Inventory->UnequipItem(F.First->GetId(), TAG_EquipmentTestHand).IsSuccess());
	TestEqual(TEXT("Available copy"), F.Inventory->GetAvailableItemCount(F.Sword->GetId()), 1);
	const FEquipmentInventoryEntry Released = F.Inventory->GetEquipmentInventorySnapshot().FindRef(F.Sword->GetId());
	TestEqual(TEXT("The released copy becomes available in the view"), Released.AvailableQuantity, 1);
	if (TestEqual(TEXT("Only one assignment remains"), Released.Assignments.Num(), 1))
	{
		TestEqual(TEXT("Unequip only clears the selected owner's assignment"), Released.Assignments[0].CharacterId, F.Second->GetId());
		TestTrue(TEXT("The view exposes the occupied slot"), Released.Assignments[0].Slot == TAG_EquipmentTestHand);
	}
	TestTrue(TEXT("Explicitly destroy released copy"), F.Inventory->RemoveItem(F.Sword->GetId(), 1).IsSuccess());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEquipmentRestoreGuardTest, "IronicRPG.Equipment.RestoreBarrierAndOwnershipFailure",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FEquipmentRestoreGuardTest::RunTest(const FString&)
{
	EquipmentTests::FFixture F;
	auto* Save = F.GI->GetSubsystem<USaveGameSubsystem>();
	Save->PendingSubsystems.Add(F.Characters);
	F.AddCharacters(true);
	TestFalse(TEXT("Pending provider prevents readiness"), F.Inventory->IsEquipmentReady());
	TestEqual(TEXT("Defaults are not granted before barrier"), F.Inventory->GetItemCount(F.Sword->GetId()), 0);
	FInstancedStruct CharacterData, InventoryData;
	F.Characters->SaveDataTo(CharacterData);
	F.Inventory->SaveDataTo(InventoryData);
	Save->PendingSubsystems.Reset();
	F.Inventory->LoadDataFrom(InventoryData);
	F.Characters->LoadDataFrom(CharacterData);
	F.Inventory->PrepareEquipment();
	TestEqual(TEXT("Pending grant survives saving before preparation"), F.Inventory->GetItemCount(F.Sword->GetId()), 2);
	F.Inventory->PrepareEquipment();
	TestEqual(TEXT("Pending grant commits only once"), F.Inventory->GetItemCount(F.Sword->GetId()), 2);

	// A corrupt ownership snapshot must not manufacture items or silently delete loadout references.
	F.Inventory->LoadDataFrom(FInstancedStruct());
	F.Inventory->PrepareEquipment();
	TestFalse(TEXT("Insufficient ownership blocks equipment"), F.Inventory->IsEquipmentReady());
	TestEqual(TEXT("Restore never manufactures missing saved copies"), F.Inventory->GetItemCount(F.Sword->GetId()), 0);
	TestEqual(TEXT("Saved reference is retained for repair"), F.Inventory->GetCharacterEquipment(F.First->GetId()).Slots.Num(), 1);
	TestTrue(TEXT("Invalid ownership can be repaired by unequipping first"), F.Inventory->UnequipItem(F.First->GetId(), TAG_EquipmentTestHand).IsSuccess());
	TestTrue(TEXT("Invalid ownership can be repaired by unequipping second"), F.Inventory->UnequipItem(F.Second->GetId(), TAG_EquipmentTestHand).IsSuccess());
	TestTrue(TEXT("Readiness recovers after repair"), F.Inventory->IsEquipmentReady());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEquipmentDefaultSaveTest, "IronicRPG.Equipment.DefaultsAndSaveRoundTrip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FEquipmentDefaultSaveTest::RunTest(const FString&)
{
	EquipmentTests::FFixture F;
	F.AddCharacters(true);
	TestTrue(TEXT("Initial preparation is ready"), F.Inventory->IsEquipmentReady());
	TestEqual(TEXT("One default copy granted per character"), F.Inventory->GetItemCount(F.Sword->GetId()), 2);
	F.Inventory->PrepareEquipment();
	TestEqual(TEXT("Preparation never grants twice"), F.Inventory->GetItemCount(F.Sword->GetId()), 2);
	F.Inventory->UnequipItem(F.First->GetId(), TAG_EquipmentTestHand);
	URPGSaveGame* Save = NewObject<URPGSaveGame>();
	FInstancedStruct InventoryData, CharacterData;
	F.Inventory->SaveDataTo(InventoryData);
	F.Characters->SaveDataTo(CharacterData);
	Save->SaveModules.Add(F.Inventory->GetSaveModuleType(), InventoryData);
	Save->SaveModules.Add(F.Characters->GetSaveModuleType(), CharacterData);
	TArray<uint8> Bytes;
	TestTrue(TEXT("Real save bytes"), UGameplayStatics::SaveGameToMemory(Save, Bytes));
	auto* Loaded = Cast<URPGSaveGame>(UGameplayStatics::LoadGameFromMemory(Bytes));
	if (!TestNotNull(TEXT("Load save envelope"), Loaded)) { return false; }
	for (bool bInventoryFirst : { true, false })
	{
		if (bInventoryFirst)
		{
			F.Inventory->LoadDataFrom(Loaded->SaveModules.FindChecked(F.Inventory->GetSaveModuleType()));
			F.Characters->LoadDataFrom(Loaded->SaveModules.FindChecked(F.Characters->GetSaveModuleType()));
		}
		else
		{
			F.Characters->LoadDataFrom(Loaded->SaveModules.FindChecked(F.Characters->GetSaveModuleType()));
			F.Inventory->LoadDataFrom(Loaded->SaveModules.FindChecked(F.Inventory->GetSaveModuleType()));
		}
		F.Inventory->PrepareEquipment();
		TestTrue(TEXT("An intentionally empty slot stays empty"), F.Inventory->GetCharacterEquipment(F.First->GetId()).Slots.IsEmpty());
		TestEqual(TEXT("Load does not duplicate initial gear"), F.Inventory->GetItemCount(F.Sword->GetId()), 2);
		TestEqual(TEXT("Off-party saved character still reserves its sword"), F.Inventory->GetAvailableItemCount(F.Sword->GetId()), 1);
	}
	FCharacterSaveModule Legacy;
	Legacy.CharacterData.Add(F.First->GetId(), FCharacterSaveData());
	FInstancedStruct LegacyData;
	LegacyData.InitializeAs<FCharacterSaveModule>(Legacy);
	F.Inventory->LoadDataFrom(FInstancedStruct());
	F.Characters->LoadDataFrom(LegacyData);
	F.Inventory->PrepareEquipment();
	TestTrue(TEXT("Old save with no equipment stays empty"), F.Inventory->GetCharacterEquipment(F.First->GetId()).Slots.IsEmpty());
	TestEqual(TEXT("Old save does not receive new authored defaults"), F.Inventory->GetItemCount(F.Sword->GetId()), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEquipmentComponentTest, "IronicRPG.Equipment.OptionalComponentAndPresentation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FEquipmentComponentTest::RunTest(const FString&)
{
	EquipmentTests::FFixture F;
	auto* Visual = NewObject<UItemFragment_WorldVisual>(F.Sword);
	Visual->Mesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	F.Sword->Fragments.Add(Visual);
	F.AddCharacters(true);
	UEquipmentComponent* Component = nullptr;
	AEquipmentTestCharacter* Without = F.Spawn(true, false, Component);
	TestTrue(TEXT("Character does not require equipment component"), Without->IsCharacterDataInitialized());
	TestNull(TEXT("No component is created automatically"), Without->FindComponentByClass<UEquipmentComponent>());
	TestEqual(TEXT("Character carries its saved equipment without a component"),
		Without->GetEquipmentData().Slots.FindRef(TAG_EquipmentTestHand), F.Sword->GetId());
	Without->Destroy();
	AEquipmentTestCharacter* With = F.Spawn(true, true, Component);
	TestTrue(TEXT("Opt-in character initialized"), With->IsCharacterDataInitialized());
	TestTrue(TEXT("Equipment is ready"), Component->IsEquipmentReady());
	UStaticMeshComponent* Mesh = Component->GetEquipmentVisual(TAG_EquipmentTestHand);
	const FCharacterSaveData Before = With->GetCharacterData();
	TestNotNull(TEXT("Equipment model was created"), Mesh);
	TestTrue(TEXT("Unequip works through component"), Component->UnequipItem(TAG_EquipmentTestHand).IsSuccess());
	TestNull(TEXT("Only its own equipment model is removed"), Component->GetEquipmentVisual(TAG_EquipmentTestHand));
	if (Mesh) { TestFalse(TEXT("Old model is unregistered"), Mesh->IsRegistered()); }
	TestTrue(TEXT("Equip again"), Component->EquipItem(TAG_EquipmentTestHand, F.Sword->GetId()).IsSuccess());
	TestNotNull(TEXT("Presentation rebuilt"), Component->GetEquipmentVisual(TAG_EquipmentTestHand));
	TestTrue(TEXT("Equipment presentation never changes attribute bases"), Before.Attributes.OrderIndependentCompareEqual(With->GetCharacterData().Attributes));
	With->Destroy();
	TestFalse(TEXT("EndPlay releases presentation"), Component->IsEquipmentReady());
	TestEqual(TEXT("Pawn destruction keeps persistent loadout"),
		F.Inventory->GetCharacterEquipment(F.First->GetId()).Slots.FindRef(TAG_EquipmentTestHand), F.Sword->GetId());
	const int32 Owned = F.Inventory->GetItemCount(F.Sword->GetId());
	AEquipmentTestCharacter* NPC = F.Spawn(false, true, Component);
	TestTrue(TEXT("Scene NPC can use authored defaults"), NPC->IsCharacterDataInitialized() && Component->IsEquipmentReady());
	TestEqual(TEXT("NPC defaults do not enter player inventory"), F.Inventory->GetItemCount(F.Sword->GetId()), Owned);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEquipmentRequestTest, "IronicRPG.Equipment.RequestCancellationAndStateReplacement",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FEquipmentRequestTest::RunTest(const FString&)
{
	EquipmentTests::FFixture F;
	F.AddCharacters(false);
	F.Inventory->AddItem(F.Sword->GetId(), 1);
	TStrongObjectPtr<UInventoryTestObserver> Observer(NewObject<UInventoryTestObserver>());
	auto MakeRequest = [&]()
	{
		auto* Request = UEquipmentAsyncAction::RequestEquipItem(F.Inventory, F.First->GetId(), TAG_EquipmentTestHand, F.Sword->GetId());
		Request->Completed.AddDynamic(Observer.Get(), &UInventoryTestObserver::Completed);
		return Request;
	};
	auto* Cancelled = MakeRequest();
	Cancelled->Cancel();
	Cancelled->Activate();
	TestEqual(TEXT("Explicit cancellation"), Observer->Result.Code, EInventoryResult::Cancelled);
	TestTrue(TEXT("Cancellation leaves slot empty"), F.Inventory->GetCharacterEquipment(F.First->GetId()).Slots.IsEmpty());
	auto* Stale = MakeRequest();
	F.Inventory->LoadDataFrom(FInstancedStruct());
	Stale->Activate();
	TestEqual(TEXT("Previous save context rejected"), Observer->Result.Code, EInventoryResult::Cancelled);
	F.Inventory->AddItem(F.Sword->GetId(), 1);
	auto* Good = MakeRequest();
	Good->Activate();
	Good->Activate();
	Good->Cancel();
	TestEqual(TEXT("Successful request"), Observer->Result.Code, EInventoryResult::Success);
	TestEqual(TEXT("Three requests each settle once"), Observer->Completions, 3);
	TestEqual(TEXT("Accepted request equips exact item"), F.Inventory->GetCharacterEquipment(F.First->GetId()).Slots.FindRef(TAG_EquipmentTestHand),
		F.Sword->GetId());
	return true;
}
#endif
