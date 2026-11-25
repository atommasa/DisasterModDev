// Copyright Ironic Studio. All Rights Reserved.
#pragma once

#include "Characters/BaseCharacter.h"
#include "Characters/Components/CombatComponent.h"
#include "AIController.h"
#include "Controllers/RPGAIController.h"
#include "AbilitySystemComponent.h"
#include "PartyFollow/PartyCollaborationComponent.h"
#include "StateTree.h"
#include "Tasks/StateTreeAITask.h"
#include "StateTreeAITestTypes.generated.h"

UCLASS()
class AStateTreeAIMoveProbeController : public AAIController
{
	GENERATED_BODY()
public:
	virtual FPathFollowingRequestResult MoveTo(const FAIMoveRequest& MoveRequest, FNavPathSharedPtr* OutPath = nullptr) override;

	FPartyFollowTarget DesiredTarget;
	int32 MoveRequestCount = 0;
	bool bUsePathFollowing = false;
	bool bRejectMove = false;
};

/** Exercises the same native-event dispatch used by Blueprint overrides, without editing production assets. */
UCLASS()
class AEngagementSelectionProbeController : public ARPGAIController
{
	GENERATED_BODY()
public:
	virtual AActor* SelectEngagementTarget_Implementation(const FEngagementSelectionContext& Context) const override
	{
		++SelectionCalls;
		LastContext = Context;
		if (bSelectPartyThreats)
		{
			const UPartyCollaborationComponent* Party = GetPawn() ? GetPawn()->FindComponentByClass<UPartyCollaborationComponent>() : nullptr;
			for (AActor* Candidate : Context.Candidates)
			{
				if (Party && Party->IsActorThreateningParty(Candidate)) { return Candidate; }
			}
			return nullptr;
		}
		if (bRefreshDuringSelection) { const_cast<AEngagementSelectionProbeController*>(this)->RefreshEngagementTarget(); }
		if (!bOverrideSelection) { return Super::SelectEngagementTarget_Implementation(Context); }
		AActor* Result = ForcedSelection.Get();
		if (bKillReturnedTarget && Result)
		{
			if (UAbilitySystemComponent* ASC = Result->FindComponentByClass<UAbilitySystemComponent>())
			{
				ASC->AddLooseGameplayTag(FGameplayTag::RequestGameplayTag(TEXT("Character.State.Dead")));
			}
		}
		return Result;
	}
public:
	bool bOverrideSelection = false;
	bool bSelectPartyThreats = false;
	bool bRefreshDuringSelection = false;
	bool bKillReturnedTarget = false;
	TWeakObjectPtr<AActor> ForcedSelection;
	mutable int32 SelectionCalls = 0;
	mutable FEngagementSelectionContext LastContext;
};

USTRUCT()
struct FStateTreeAITestTargetSourceData
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = Context)
	TObjectPtr<AAIController> AIController = nullptr;

	UPROPERTY(EditAnywhere, Category = Output)
	FPartyFollowTarget Target;
};

USTRUCT()
struct FStateTreeAITestTargetSourceTask : public FStateTreeAITaskBase
{
	GENERATED_BODY()

	using FInstanceDataType = FStateTreeAITestTargetSourceData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, float DeltaTime) const override;
};

UCLASS()
class AStateTreeAITestCharacter : public ABaseCharacter
{
	GENERATED_BODY()
public:
	AStateTreeAITestCharacter(const FObjectInitializer& ObjectInitializer) : Super(ObjectInitializer)
	{
		CombatComponent = CreateDefaultSubobject<UCombatComponent>(TEXT("TestCombatComp"));
	}

	virtual const FGameplayTag& GetDefaultTeamTag() const override { return TestDefaultTeamTag; }
	FGameplayTag TestDefaultTeamTag;
	void SetCombatPartyTestIdentity(const FRPGId& Id)
	{
		CharacterId = Id;
		PrepareForSubsystemSpawn(false);
		SetCharacterData(FCharacterSaveData());
		CompleteInitialization();
	}
	void SetTestAsset(const UCharacterAsset* Asset) { CharacterAsset = Asset; }
	virtual void PreloadAnimData(TFunction<void()> Callback) override { PendingInitialization = MoveTemp(Callback); }
	TFunction<void()> TakePendingInitialization() { return MoveTemp(PendingInitialization); }
	void CompleteInitialization()
	{
		if (PendingInitialization)
		{
			TFunction<void()> Callback = MoveTemp(PendingInitialization);
			Callback();
		}
	}
private:
	TFunction<void()> PendingInitialization;
};


/** Controlled navigation failure seam; tests still execute the production follow resolver. */
UCLASS()
class UPartyFollowNavigationProbeComponent : public UPartyCollaborationComponent
{
	GENERATED_BODY()
public:
	bool bRejectAll = false;
	bool bRejectNegativeY = false;
	bool bBlockBand = false;
	float BlockedX = 0.0f;
	mutable int32 ProjectionCalls = 0;
protected:
	virtual bool ProjectCandidateToNavigation(const FVector& Candidate, FVector& OutProjectedLocation) const override
	{
		++ProjectionCalls;
		if (bRejectAll || (bRejectNegativeY && Candidate.Y < -UE_SMALL_NUMBER) || (bBlockBand && FMath::Abs(Candidate.X - BlockedX) < 30.0f))
		{
			return false;
		}
		OutProjectedLocation = Candidate;
		return true;
	}
};
