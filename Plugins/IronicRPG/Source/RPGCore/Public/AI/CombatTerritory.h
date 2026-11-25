// Copyright Ironic Studio. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "CombatTerritory.generated.h"

class USphereComponent;

/** Authored, nonblocking combat territory. Distances use actor centers in three dimensions. */
UCLASS()
class RPGCORE_API ACombatTerritory : public AActor
{
	GENERATED_BODY()
public:
	ACombatTerritory();
	virtual void OnConstruction(const FTransform& Transform) override;
	bool Contains(const FVector& Location, bool bInner = false) const;
	float GetOuterRadius() const;
	float GetInnerRadius() const;
	FVector Constrain(const FVector& Location, float Radius) const;

public:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Combat Territory")
	TObjectPtr<USphereComponent> OuterSphere;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Combat Territory")
	TObjectPtr<USphereComponent> InnerSphere;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Combat Territory", meta=(ClampMin="1.0", Units="cm"))
	float InnerRadius = 1500.0f;

	/** Higher priority wins automatic binding. Equal-priority overlaps require an explicit reference. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Combat Territory")
	int32 Priority = 0;
};
