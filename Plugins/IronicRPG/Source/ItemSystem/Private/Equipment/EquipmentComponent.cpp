// Copyright Ironic Studio. All Rights Reserved.
#include "Equipment/EquipmentComponent.h"
#include "Equipment/EquipmentLoading.h"
#include "Characters/BaseCharacter.h"
#include "Characters/CharacterAsset.h"
#include "Components/StaticMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/GameInstance.h"
#include "Characters/Components/CharacterAbilitySystemComponent.h"
#include "Characters/Attributes/RPGAttributeSet.h"

UEquipmentComponent::UEquipmentComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

void UEquipmentComponent::BeginPlay()
{
	Super::BeginPlay();
	Character = Cast<ABaseCharacter>(GetOwner());
	if (!Character.IsValid()) { OnEquipmentReady.Broadcast(false, TEXT("Equipment requires a BaseCharacter owner.")); return; }
	if (Character->FindComponentByClass<UEquipmentComponent>() != this)
	{
		bEnded = true;
		FailPresentation(TEXT("Only one equipment component may apply effects on a character."));
		return;
	}
	InitializedHandle = Character->OnCharacterDataInitialized.AddUObject(this, &UEquipmentComponent::HandleCharacterInitialized);
	InitializingHandle = Character->OnCharacterDataInitializing.AddUObject(this, &UEquipmentComponent::HandleCharacterInitializing);
	if (UGameInstance* GI = GetOwner()->GetGameInstance())
	{
		Inventory = GI->GetSubsystem<UInventorySubsystem>();
		if (Inventory.IsValid() && Character->UsesCharacterDataMap())
		{
			Inventory->OnEquipmentChanged.AddDynamic(this, &UEquipmentComponent::HandleEquipmentChanged);
			Inventory->OnEquipmentPrepared.AddDynamic(this, &UEquipmentComponent::HandleEquipmentPrepared);
			InvalidatedHandle = Inventory->OnEquipmentInvalidated.AddUObject(this, &UEquipmentComponent::InvalidatePresentation);
		}
	}
	InvalidatePresentation();
	RefreshEquipment();
}

void UEquipmentComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	bEnded = true;
	InvalidatePresentation();
	FSimpleDelegate Completion = MoveTemp(FinishResourceRestoration);
	Completion.ExecuteIfBound();
	if (Character.IsValid() && !Character->HasCharacterEndedPlay() && Character->IsCharacterDataInitialized())
	{
		Character->TryFinishAttributeResourceRestoration();
	}
	if (Character.IsValid())
	{
		Character->OnCharacterDataInitialized.Remove(InitializedHandle);
		Character->OnCharacterDataInitializing.Remove(InitializingHandle);
	}
	if (Inventory.IsValid())
	{
		Inventory->OnEquipmentChanged.RemoveDynamic(this, &UEquipmentComponent::HandleEquipmentChanged);
		Inventory->OnEquipmentPrepared.RemoveDynamic(this, &UEquipmentComponent::HandleEquipmentPrepared);
		Inventory->OnEquipmentInvalidated.Remove(InvalidatedHandle);
	}
	Super::EndPlay(Reason);
}

void UEquipmentComponent::ClearVisuals()
{
	for (const auto& Pair : Visuals)
	{
		if (IsValid(Pair.Value))
		{
			if (AActor* Owner = GetOwner()) { Owner->RemoveInstanceComponent(Pair.Value); }
			Pair.Value->DestroyComponent();
		}
	}
	Visuals.Reset();
}

void UEquipmentComponent::InvalidatePresentation()
{
	++PresentationRevision;
	bReady = false;
	if (!bEnded && Character.IsValid() && !FinishResourceRestoration.IsBound())
	{
		FinishResourceRestoration = Character->DeferAttributeResourceRestoration(this);
	}
	UnbindFormulaInputs();
	ClearAttributeEffects();
	ClearVisuals();
}

void UEquipmentComponent::HandleCharacterInitialized(ABaseCharacter*) { RefreshEquipment(); }
void UEquipmentComponent::HandleCharacterInitializing(ABaseCharacter*)
{
	FinishResourceRestoration.Unbind();
	InvalidatePresentation();
}

void UEquipmentComponent::FailPresentation(const FString& Diagnostic)
{
	bReady = false;
	LastDiagnostic = Diagnostic;
	OnEquipmentReady.Broadcast(false, Diagnostic);
}

void UEquipmentComponent::HandleEquipmentChanged(FRPGId CharacterId, FGameplayTag)
{
	if (Character.IsValid() && Character->UsesCharacterDataMap() && Character->GetId() == CharacterId) { RefreshEquipment(); }
}

void UEquipmentComponent::HandleEquipmentPrepared(const FInventoryResult& Result)
{
	if (!Result.IsSuccess())
	{
		InvalidatePresentation();
		FailPresentation(Result.Diagnostic);
		return;
	}
	RefreshEquipment();
}

FRPGId UEquipmentComponent::GetEquippedItem(FGameplayTag Slot) const
{
	return Character.IsValid() ? Character->GetEquipmentData().Slots.FindRef(Slot) : FRPGId();
}

UStaticMeshComponent* UEquipmentComponent::GetEquipmentVisual(FGameplayTag Slot) const { return Visuals.FindRef(Slot); }

void UEquipmentComponent::RefreshEquipment()
{
	if (bEnded || bApplyingEffects || !Character.IsValid() || !Character->IsCharacterDataInitialized()) { return; }
	if (Character->UsesCharacterDataMap() && (!Inventory.IsValid() || !Inventory->IsEquipmentReady())) { bReady = false; return; }
	const uint64 Revision = ++PresentationRevision;
	bReady = false;
	const FEquipmentSaveData Data = Character->GetEquipmentData();
	TArray<FRPGId> Ids;
	for (const auto& Slot : Data.Slots) { Ids.AddUnique(Slot.Value); }
	if (Ids.IsEmpty()) { FinishPresentation(Revision, Data, {}); return; }
	TWeakObjectPtr<UEquipmentComponent> WeakThis(this);
	EquipmentLoading::Load(Ids, [WeakThis, Revision, Data](TArray<UObject*> Assets)
	{
		if (UEquipmentComponent* Component = WeakThis.Get()) { Component->FinishPresentation(Revision, Data, MoveTemp(Assets)); }
	});
}

void UEquipmentComponent::FinishPresentation(uint64 Revision, const FEquipmentSaveData& Data, TArray<UObject*> Assets)
{
	if (bEnded || Revision != PresentationRevision || !Character.IsValid() || !Character->IsCharacterDataInitialized()) { return; }
	if (!(Character->GetEquipmentData() == Data)) { RefreshEquipment(); return; }
	const UCharacterAsset* Definition = Character->GetCharacterAsset();
	FString Error;
	if (!Definition || !Definition->ValidateEquipmentDefinitions(Error))
	{
		FailPresentation(TEXT("Character equipment definition is invalid.")); return;
	}
	for (const auto& Pair : Data.Slots)
	{
		const auto* Slot = Definition->GetEquipmentSlots().FindByPredicate([&Pair](const auto& Entry) { return Entry.Slot == Pair.Key; });
		const UItemAsset* Item = URPGAssetLibrary::GetRPGAsset<UItemAsset>(Pair.Value);
		if (!Slot || !EquipmentLoading::ValidateItem(Item, Pair.Key, Error))
		{
			FailPresentation(Error.IsEmpty() ? TEXT("Unknown equipment slot.") : Error); return;
		}
		const auto* Visual = Cast<UItemFragment_WorldVisual>(Item->FindFragmentByClass(UItemFragment_WorldVisual::StaticClass()));
		if (Visual && Visual->Mesh.Get() && !Slot->SocketName.IsNone() && !Character->GetMesh()->DoesSocketExist(Slot->SocketName))
		{
			FailPresentation(TEXT("Equipment attachment socket does not exist.")); return;
		}
		if (!ValidateItemAttributes(Item, Error)) { FailPresentation(Error); return; }
	}
	if (!UpdateAttributeEffects(Data, Error))
	{
		if (!bEnded && Revision != PresentationRevision) { RefreshEquipment(); return; }
		FailPresentation(Error);
		return;
	}
	// All assets and attachment points are valid before replacing the old presentation.
	ClearVisuals();
	for (const auto& Pair : Data.Slots)
	{
		const UItemAsset* Item = URPGAssetLibrary::GetRPGAsset<UItemAsset>(Pair.Value);
		const auto* Visual = Cast<UItemFragment_WorldVisual>(Item->FindFragmentByClass(UItemFragment_WorldVisual::StaticClass()));
		if (!Visual || !Visual->Mesh.Get()) { continue; }
		const auto* Slot = Definition->GetEquipmentSlots().FindByPredicate([&Pair](const auto& Entry) { return Entry.Slot == Pair.Key; });
		UStaticMeshComponent* Mesh = NewObject<UStaticMeshComponent>(Character.Get(), NAME_None, RF_Transient);
		Character->AddInstanceComponent(Mesh);
		Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Mesh->SetGenerateOverlapEvents(false);
		Mesh->SetStaticMesh(Visual->Mesh.Get());
		Mesh->SetupAttachment(Character->GetMesh(), Slot->SocketName);
		Mesh->SetRelativeTransform(Slot->VisualTransform);
		Mesh->RegisterComponent();
		Visuals.Add(Pair.Key, Mesh);
	}
	BindFormulaInputs(Data);
	bReady = true;
	LastDiagnostic.Reset();
	FSimpleDelegate Completion = MoveTemp(FinishResourceRestoration);
	FinishResourceRestoration.Unbind();
	Completion.ExecuteIfBound();
	OnEquipmentReady.Broadcast(true, FString());
}

FInventoryResult UEquipmentComponent::EquipItem(FGameplayTag Slot, FRPGId ItemId)
{
	if (bApplyingEffects || !Character.IsValid() || !Character->IsCharacterDataInitialized())
	{
		return FInventoryResult::Make(EInventoryResult::Failed, TEXT("Character is not initialized."));
	}
	if (Character->UsesCharacterDataMap())
	{
		return Inventory.IsValid() ? Inventory->EquipItem(Character->GetId(), Slot, ItemId)
			: FInventoryResult::Make(EInventoryResult::Failed, TEXT("Inventory is unavailable."));
	}
	const UCharacterAsset* Definition = Character->GetCharacterAsset();
	FString Error;
	if (!Definition || !Definition->GetEquipmentSlots().ContainsByPredicate([Slot](const auto& Entry) { return Entry.Slot == Slot; }) ||
		!EquipmentLoading::ValidateItem(URPGAssetLibrary::GetRPGAsset<UItemAsset>(ItemId), Slot, Error))
	{
		return FInventoryResult::Make(EInventoryResult::Failed, Error.IsEmpty() ? TEXT("Invalid equipment slot.") : Error);
	}
	if (!ValidateItemAttributes(URPGAssetLibrary::GetRPGAsset<UItemAsset>(ItemId), Error))
	{
		return FInventoryResult::Make(EInventoryResult::Failed, Error);
	}
	const auto* SlotDefinition = Definition->GetEquipmentSlots().FindByPredicate([Slot](const auto& Entry) { return Entry.Slot == Slot; });
	const UItemAsset* Item = URPGAssetLibrary::GetRPGAsset<UItemAsset>(ItemId);
	const auto* Visual = Cast<UItemFragment_WorldVisual>(Item->FindFragmentByClass(UItemFragment_WorldVisual::StaticClass()));
	if (Visual && Visual->Mesh.Get() && !SlotDefinition->SocketName.IsNone() &&
		!Character->GetMesh()->DoesSocketExist(SlotDefinition->SocketName))
	{
		return FInventoryResult::Make(EInventoryResult::Failed, TEXT("Equipment attachment socket does not exist."));
	}
	FEquipmentSaveData Data = Character->GetEquipmentData();
	Data.Slots.Add(Slot, ItemId);
	const FEquipmentSaveData Previous = Character->GetEquipmentData();
	Character->SetEquipmentData(Data);
	RefreshEquipment();
	if (!bReady)
	{
		const FString Diagnostic = LastDiagnostic;
		Character->SetEquipmentData(Previous);
		RefreshEquipment();
		return FInventoryResult::Make(EInventoryResult::Failed, Diagnostic);
	}
	return FInventoryResult();
}

FInventoryResult UEquipmentComponent::UnequipItem(FGameplayTag Slot)
{
	if (bApplyingEffects || !Character.IsValid()) { return FInventoryResult::Make(EInventoryResult::Failed, TEXT("Character is unavailable.")); }
	if (Character->UsesCharacterDataMap())
	{
		return Inventory.IsValid() ? Inventory->UnequipItem(Character->GetId(), Slot)
			: FInventoryResult::Make(EInventoryResult::Failed, TEXT("Inventory is unavailable."));
	}
	FEquipmentSaveData Data = Character->GetEquipmentData();
	if (!Data.Slots.Remove(Slot)) { return FInventoryResult::Make(EInventoryResult::Failed, TEXT("Slot is empty.")); }
	Character->SetEquipmentData(Data);
	RefreshEquipment();
	return FInventoryResult();
}
