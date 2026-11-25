// Copyright Ironic Studio. All Rights Reserved.
#pragma once
#include "StateTree/StateTreeMeleeAttackTask.h"

namespace UE::IronicRPG::AbilityUse
{
/** Shared preparation implementation, used by the legacy adapter and skill-driven requests. */
struct FPreparationAccess
{
public:
	static EStateTreeRunStatus Begin(FStateTreeMeleeAttackInstanceData& State);
	static EStateTreeRunStatus Update(FStateTreeMeleeAttackInstanceData& State, float DeltaTime);
	static void Cancel(FStateTreeMeleeAttackInstanceData& State) { Cleanup(State); }
private:
	static EStateTreeRunStatus Fail(FStateTreeMeleeAttackInstanceData& State, EMeleeAttackFailure Reason);
	static EStateTreeRunStatus StartPrepared(FStateTreeMeleeAttackInstanceData& State, FGameplayAbilitySpecHandle Handle);
	static void Cleanup(FStateTreeMeleeAttackInstanceData& State);
};
}
