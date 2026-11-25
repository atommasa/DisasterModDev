// Copyright Ironic Studio. All Rights Reserved.

#include "Characters/Components/CharacterAppearanceComponent.h"
#include "GameFramework/Character.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"
#include "Engine/SkeletalMesh.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimClassInterface.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialInstanceDynamic.h"

UCharacterAppearanceComponent::UCharacterAppearanceComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

USkeletalMeshComponent* UCharacterAppearanceComponent::GetMainMesh() const
{
	const ACharacter* Character = Cast<ACharacter>(GetOwner());
	return Character ? Character->GetMesh() : nullptr;
}

void UCharacterAppearanceComponent::SetVisualBaseTransform(const FTransform& Transform)
{
	VisualBaseTransform = Transform;
	bHasVisualBase = true;
}

void UCharacterAppearanceComponent::SettleRequest(bool bSucceeded, const FString& Error)
{
	const FRPGId Id = PendingId.IsValid() ? PendingId : (PendingAppearance ? PendingAppearance->GetId() : FRPGId());
	auto Completion = MoveTemp(RequestCompletion);
	PendingAppearance = nullptr;
	PendingReference.Reset();
	LoadHandle.Reset();
	// Commit the caller's persistent state before publishing the result.
	if (Completion) { Completion(bSucceeded, Error); }
	OnAppearanceRequestFinished.Broadcast(Id, bSucceeded, Error);
}

void UCharacterAppearanceComponent::CancelRequest()
{
	++RequestSerial;
	if (LoadHandle) { LoadHandle->CancelHandle(); }
	if (RequestCompletion) { SettleRequest(false, TEXT("Appearance request canceled.")); }
	else
	{
		LoadHandle.Reset();
		PendingAppearance = nullptr;
		PendingReference.Reset();
	}
}

void UCharacterAppearanceComponent::RequestAppearance(
	TSoftObjectPtr<UCharacterAppearanceAsset> Preset, TFunction<void(bool, const FString&)> Completion, FRPGId ExpectedId)
{
	// Retire the previous request before installing a replacement. Reentrant requests win.
	const uint32 BeforeCancel = RequestSerial;
	CancelRequest();
	if (RequestSerial != BeforeCancel + 1)
	{
		if (Completion) { Completion(false, TEXT("Appearance request superseded during cancellation.")); }
		return;
	}
	if (bEndedPlay || !GetMainMesh() || Preset.IsNull())
	{
		if (Completion) { Completion(false, TEXT("An active character and a valid appearance reference are required.")); }
		return;
	}
	const uint32 Serial = RequestSerial;
	PendingReference = Preset;
	PendingId = ExpectedId;
	RequestCompletion = MoveTemp(Completion);
	if (Preset.IsValid()) { LoadResources(Serial); return; }
	LoadHandle = UAssetManager::GetStreamableManager().RequestAsyncLoad(Preset.ToSoftObjectPath(),
		FStreamableDelegate::CreateWeakLambda(this, [this, Serial]() { LoadResources(Serial); }));
	if (!LoadHandle) { SettleRequest(false, TEXT("Could not request the appearance asset.")); }
}

void UCharacterAppearanceComponent::LoadResources(uint32 Serial)
{
	if (Serial != RequestSerial || bEndedPlay) { return; }
	PendingAppearance = PendingReference.Get();
	if (!PendingAppearance) { SettleRequest(false, TEXT("Could not load the appearance asset.")); return; }
	if (PendingId.IsValid() && PendingAppearance->GetId() != PendingId)
	{
		SettleRequest(false, TEXT("Loaded appearance does not match the requested RPG Id."));
		return;
	}
	TArray<FSoftObjectPath> Paths;
	PendingAppearance->GatherResourcePaths(Paths);
	const bool bLoaded = !Paths.ContainsByPredicate([](const FSoftObjectPath& Path) { return !Path.ResolveObject(); });
	if (bLoaded) { FinishRequest(Serial); return; }
	LoadHandle = UAssetManager::GetStreamableManager().RequestAsyncLoad(Paths,
		FStreamableDelegate::CreateWeakLambda(this, [this, Serial]() { FinishRequest(Serial); }));
	if (!LoadHandle) { SettleRequest(false, TEXT("Could not request appearance resources.")); }
}

void UCharacterAppearanceComponent::FinishRequest(uint32 Serial)
{
	if (Serial != RequestSerial || bEndedPlay) { return; }
	FString Error;
	const bool bSucceeded = ApplyLoadedAppearance(PendingAppearance, Error);
	SettleRequest(bSucceeded, Error);
}

void UCharacterAppearanceComponent::ClearGeneratedComponents()
{
	for (USceneComponent* Component : GeneratedComponents)
	{
		if (IsValid(Component)) { GetOwner()->RemoveInstanceComponent(Component); Component->DestroyComponent(); }
	}
	GeneratedComponents.Reset();
}

void UCharacterAppearanceComponent::RestoreLegacyAppearance(USkeletalMesh* Mesh)
{
	ClearGeneratedComponents();
	CurrentAppearance = nullptr;
	if (USkeletalMeshComponent* Main = GetMainMesh())
	{
		const USkeletalMeshComponent* Template = CastChecked<USkeletalMeshComponent>(Main->GetArchetype());
		Main->SetLeaderPoseComponent(nullptr);
		Main->SetSkeletalMesh(Mesh ? Mesh : Template->GetSkeletalMeshAsset());
		Main->EmptyOverrideMaterials();
		Main->OverrideMaterials = Template->OverrideMaterials;
		Main->SetVisibility(Template->IsVisible());
		Main->VisibilityBasedAnimTickOption = Template->VisibilityBasedAnimTickOption;
		if (bHasVisualBase) { Main->SetRelativeTransform(VisualBaseTransform); }
	}
}

bool UCharacterAppearanceComponent::ApplyLoadedAppearance(const UCharacterAppearanceAsset* Preset, FString& OutError)
{
	USkeletalMeshComponent* Main = GetMainMesh();
	if (!Main || !Preset) { OutError = TEXT("Missing character mesh or appearance."); return false; }
	if (Main->GetAnimInstance() && Main->GetAnimInstance()->IsAnyMontagePlaying())
	{
		OutError = TEXT("Appearance changes require a safe animation point with no playing montage.");
		return false;
	}
	const USkeletalMesh* Existing = Main->GetSkeletalMeshAsset();
	const IAnimClassInterface* AnimationClass = IAnimClassInterface::GetFromClass(Main->GetAnimClass());
	if (AnimationClass && !Preset->ValidateLoadedResources(OutError, AnimationClass->GetTargetSkeleton())) { return false; }
	// Preserve the existing animation contract; arbitrary cross-skeleton transformations are not clothing changes.
	if (!Preset->ValidateLoadedResources(OutError, Existing ? Existing->GetSkeleton() : nullptr)) { return false; }
	if (!bHasVisualBase) { SetVisualBaseTransform(Main->GetRelativeTransform()); }
	ClearGeneratedComponents();
	Main->SetLeaderPoseComponent(nullptr);
	Main->SetSkeletalMesh(Preset->MainMesh.Get());
	Main->SetRelativeTransform(Preset->VisualOffset * VisualBaseTransform);
	Main->EmptyOverrideMaterials();
	auto ApplyMaterials = [](USkeletalMeshComponent* Target, const TArray<FCharacterAppearanceMaterial>& Materials)
	{
		for (const FCharacterAppearanceMaterial& Entry : Materials)
		{
			Target->SetMaterial(Target->GetMaterialIndex(Entry.MaterialSlotName), Entry.CreateDynamicMaterial(Target));
		}
	};
	ApplyMaterials(Main, Preset->MaterialOverrides);
	const bool bModular = Preset->AssemblyMode == ECharacterAppearanceAssembly::Modular;
	Main->SetVisibility(!bModular || Preset->bMainMeshVisible);
	const USkeletalMeshComponent* Template = CastChecked<USkeletalMeshComponent>(Main->GetArchetype());
	Main->VisibilityBasedAnimTickOption = bModular && !Preset->bMainMeshVisible
		? EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones : Template->VisibilityBasedAnimTickOption;
	TMap<FGameplayTag, USkeletalMeshComponent*> SlotMeshes;
	if (bModular)
	{
		for (const FCharacterAppearancePart& Part : Preset->Parts)
		{
			USkeletalMeshComponent* Component = NewObject<USkeletalMeshComponent>(GetOwner(), NAME_None, RF_Transient);
			GetOwner()->AddInstanceComponent(Component);
			Component->SetupAttachment(Main);
			Component->SetSkeletalMesh(Part.Mesh.Get());
			Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Component->SetLeaderPoseComponent(Main);
			Component->RegisterComponent();
			ApplyMaterials(Component, Part.MaterialOverrides);
			GeneratedComponents.Add(Component);
			SlotMeshes.Add(Part.SlotTag, Component);
		}
	}
	for (const FCharacterAppearanceAttachment& Attachment : Preset->Attachments)
	{
		USkeletalMeshComponent* Parent = Attachment.ParentSlot.IsValid() ? SlotMeshes.FindRef(Attachment.ParentSlot) : Main;
		UStaticMeshComponent* Component = NewObject<UStaticMeshComponent>(GetOwner(), NAME_None, RF_Transient);
		GetOwner()->AddInstanceComponent(Component);
		Component->SetupAttachment(Parent, Attachment.SocketName);
		Component->SetStaticMesh(Attachment.Mesh.Get());
		Component->SetRelativeTransform(Attachment.RelativeTransform);
		Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Component->RegisterComponent();
		GeneratedComponents.Add(Component);
	}
	CurrentAppearance = Preset;
	return true;
}

void UCharacterAppearanceComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	bEndedPlay = true;
	CancelRequest();
	ClearGeneratedComponents();
	Super::EndPlay(EndPlayReason);
}

void UCharacterAppearanceComponent::OnComponentDestroyed(bool bDestroyingHierarchy)
{
	bEndedPlay = true;
	CancelRequest();
	ClearGeneratedComponents();
	Super::OnComponentDestroyed(bDestroyingHierarchy);
}
