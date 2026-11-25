// Copyright Ironic Studio. All Rights Reserved.
#pragma once

#include "Nodes/RPGGraphNodeBase.h"
#include "RPGGraphSchema.h"
#include "Engine/Blueprint.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "RPGGraphTestTypes.generated.h"

UCLASS()
class URPGGraphFixturePayload : public UObject
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, Category="Fixture")
	int32 Value = 7;
};

UCLASS()
class URPGGraphFixtureNode : public URPGGraphNodeBase
{
	GENERATED_BODY()
public:
	virtual void AllocateDefaultPins() override;
	virtual TSharedPtr<SGraphNode> CreateVisualWidget() override;
	virtual FName GetCustomEventGraphName() const override { return TEXT("FixtureEvents"); }
	virtual ECallableBindingType GetCallableBindingType() const override { return ECallableBindingType::CBT_Event; }
	virtual FName CreateCallableBindingName() const override { return FName(*FString::Printf(TEXT("Fixture_%s"), *NodeGuid.ToString())); }
	virtual void CreateCallableBindingParameterPins(UK2Node_EditablePinBase* Node) override;
};

UCLASS()
class URPGGraphFixtureEntry : public URPGGraphFixtureNode
{
	GENERATED_BODY()
public:
	virtual void AllocateDefaultPins() override;
};

UCLASS()
class URPGGraphFixtureSchema : public URPGGraphSchema
{
	GENERATED_BODY()
public:
	virtual void CreateDefaultNodesForGraph(UEdGraph& Graph) const override;
	virtual bool SupportsNodeClass(const UClass* NodeClass) const override;
};

// Editor-only fixture data deliberately does not use Narrative runtime objects.
UCLASS()
class URPGGraphFixtureSnapshot : public UObject
{
	GENERATED_BODY()
public:
	UPROPERTY()
	TArray<FGuid> NodeIds;
	UPROPERTY()
	TArray<int32> Values;
	UPROPERTY()
	TArray<FGuid> FromPins;
	UPROPERTY()
	TArray<FGuid> ToPins;
};

UCLASS()
class URPGGraphFixtureGeneratedClass : public UBlueprintGeneratedClass
{
	GENERATED_BODY()
public:
	UPROPERTY()
	TObjectPtr<URPGGraphFixtureSnapshot> Snapshot;
};

UCLASS()
class URPGGraphFixtureBlueprint : public UBlueprint
{
	GENERATED_BODY()
};
