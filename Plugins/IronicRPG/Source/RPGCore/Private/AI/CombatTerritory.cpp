// Copyright Ironic Studio. All Rights Reserved.
#include "AI/CombatTerritory.h"
#include "Components/SphereComponent.h"

ACombatTerritory::ACombatTerritory()
{
	PrimaryActorTick.bCanEverTick = false;
	OuterSphere = CreateDefaultSubobject<USphereComponent>(TEXT("OuterSphere"));
	SetRootComponent(OuterSphere);
	OuterSphere->InitSphereRadius(2000.0f);
	OuterSphere->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	OuterSphere->SetGenerateOverlapEvents(false);
	OuterSphere->SetCanEverAffectNavigation(false);
	OuterSphere->ShapeColor = FColor::Red;
	InnerSphere = CreateDefaultSubobject<USphereComponent>(TEXT("InnerSphere"));
	InnerSphere->SetupAttachment(OuterSphere);
	InnerSphere->InitSphereRadius(InnerRadius);
	InnerSphere->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	InnerSphere->SetGenerateOverlapEvents(false);
	InnerSphere->SetCanEverAffectNavigation(false);
	InnerSphere->ShapeColor = FColor::Green;
}

void ACombatTerritory::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	InnerSphere->SetSphereRadius(FMath::Clamp(InnerRadius, 1.0f, OuterSphere->GetUnscaledSphereRadius()));
}

float ACombatTerritory::GetOuterRadius() const
{
	return OuterSphere->GetScaledSphereRadius();
}

float ACombatTerritory::GetInnerRadius() const
{
	return FMath::Clamp(InnerRadius, 1.0f, OuterSphere->GetUnscaledSphereRadius()) * OuterSphere->GetShapeScale();
}

bool ACombatTerritory::Contains(const FVector& Location, bool bInner) const
{
	return !Location.ContainsNaN() && FVector::DistSquared(Location, GetActorLocation()) <= FMath::Square(bInner ? GetInnerRadius() : GetOuterRadius());
}

FVector ACombatTerritory::Constrain(const FVector& Location, float Radius) const
{
	return GetActorLocation() + (Location - GetActorLocation()).GetClampedToMaxSize(FMath::Max(0.0f, Radius));
}
