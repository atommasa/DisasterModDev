// Copyright Ironic Studio. All Rights Reserved.
#pragma once
#include "StateTreeEditorDataExtension.h"
#include "Characters/StateTreeSlotContracts.h"
#include "StateTreeSlotEditorExtension.generated.h"

USTRUCT()
struct FStateTreeEditorSlotContract
{
	GENERATED_BODY()
public:
	UPROPERTY()
	TObjectPtr<UStateTreeState> State = nullptr;
	UPROPERTY()
	EStateTreeSlotRequirement Requirement = EStateTreeSlotRequirement::Required;
};

UCLASS(DisplayName="RPG StateTree Slot Contracts")
class UStateTreeSlotEditorExtension : public UStateTreeEditorDataExtension
{
	GENERATED_BODY()
public:
	virtual void Validate() override;
	virtual void PostEditUndo() override;
	virtual void CustomizeDetails(TNonNullPtr<UStateTreeState> State, IDetailLayoutBuilder& Builder) override;
	virtual bool HandlePostInternalCompile(const UE::StateTree::Compiler::FPostInternalContext& Context) override;
	void SetRequirement(UStateTreeState& State, EStateTreeSlotRequirement Requirement);
	EStateTreeSlotRequirement GetRequirement(const UStateTreeState& State) const;
	static void Register();
	static void Unregister();
public:
	UPROPERTY()
	TArray<FStateTreeEditorSlotContract> Slots;
};
