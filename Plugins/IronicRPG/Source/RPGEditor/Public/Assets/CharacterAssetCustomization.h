// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Assets/RPGPrimaryAssetCustomization.h"
#include "Assets/EquipmentAuthoring.h"

#include "Characters/CharacterAsset.h"
#include "Characters/CharacterAppearanceAsset.h"
#include "Characters/BaseCharacter.h"
#include "Characters/Components/CharacterAppearanceComponent.h"
#include "Engine/World.h"
#include "Characters/Profiles/EnemyProfile.h"

#include "SEditorViewport.h"
#include "AdvancedPreviewScene.h"
#include "Engine/SkeletalMesh.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/CapsuleComponent.h"

class SCapsuleEditorViewport : public SEditorViewport
{
public:
	SLATE_BEGIN_ARGS(SCapsuleEditorViewport) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs)
	{
		PreviewScene = MakeShareable(new FAdvancedPreviewScene(FPreviewScene::ConstructionValues()));

		SEditorViewport::Construct(SEditorViewport::FArguments());
		FCoreUObjectDelegates::OnObjectPropertyChanged.AddSP(this, &SCapsuleEditorViewport::OnPreviewPropertyChanged);
		FCoreUObjectDelegates::OnObjectTransacted.AddSP(this, &SCapsuleEditorViewport::OnPreviewTransacted);
	}

	virtual ~SCapsuleEditorViewport() override
	{
		FCoreUObjectDelegates::OnObjectPropertyChanged.RemoveAll(this);
		FCoreUObjectDelegates::OnObjectTransacted.RemoveAll(this);
		if (PreviewCharacter.IsValid()) { PreviewCharacter->Destroy(); }
	}

	void SetCharacterAsset(UCharacterAsset* Asset)
	{
		Definition = Asset;
		RebuildPreview();
	}

	virtual void Tick(const FGeometry& Geometry, double Time, float DeltaTime) override
	{
		SEditorViewport::Tick(Geometry, Time, DeltaTime);
		if (bPreviewDirty) { RebuildPreview(); }
	}

	void RebuildPreview()
	{
		bPreviewDirty = false;
		UCharacterAsset* Asset = Definition.Get();
		if (!Asset) { return; }
		if (!PreviewCharacter.IsValid())
		{
			FActorSpawnParameters Spawn;
			Spawn.ObjectFlags = RF_Transient;
			PreviewCharacter = PreviewScene->GetWorld()->SpawnActor<ABaseCharacter>(Spawn);
		}
		ABaseCharacter* Character = PreviewCharacter.Get();
		if (!Character) { return; }
		PreviewSkeletalMeshComp = Character->GetMesh();
		Character->SetActorLocation(FVector(0.f, 0.f, Asset->GetDefaultCapsuleHalfHeight()));
		SetCapsuleSize(Asset->GetDefaultCapsuleHalfHeight(), Asset->GetDefaultCapsuleRadius());
		FTransform Base = CastChecked<USkeletalMeshComponent>(PreviewSkeletalMeshComp->GetArchetype())->GetRelativeTransform();
		Base.SetLocation(FVector(0.f, 0.f, -Asset->GetDefaultCapsuleHalfHeight()));
		Character->AppearanceComponent->SetVisualBaseTransform(Base);
		Character->AppearanceComponent->RestoreLegacyAppearance(nullptr);
		if (Asset->GetModelMode() == ECharacterModelMode::SkeletalMesh)
		{
			Character->AppearanceComponent->RestoreLegacyAppearance(Asset->GetDefaultData().CharacterMesh.Get());
			return;
		}
		UCharacterAppearanceAsset* Appearance = Asset->GetDefaultAppearance().LoadSynchronous();
		if (!Appearance) { return; }
		const FRPGId ExpectedId = Asset->GetDefaultAppearanceId();
		if (ExpectedId.IsValid() && Appearance->GetId() != ExpectedId) { return; }
		TArray<FSoftObjectPath> Paths;
		Appearance->GatherResourcePaths(Paths);
		for (const FSoftObjectPath& Path : Paths) { Path.TryLoad(); }
		FString Error;
		Character->AppearanceComponent->ApplyLoadedAppearance(Appearance, Error);
	}

	void SetCapsuleSize(float HalfHeight, float Radius)
	{
		if (!PreviewCapsule)
		{
			PreviewCapsule = NewObject<UCapsuleComponent>();
			PreviewCapsule->SetCapsuleHalfHeight(HalfHeight);
			PreviewCapsule->SetCapsuleRadius(Radius);
			PreviewScene->AddComponent(PreviewCapsule, FTransform::Identity);
		}
		
		PreviewCapsule->SetCapsuleHalfHeight(HalfHeight);
		PreviewCapsule->SetCapsuleRadius(Radius);
		PreviewCapsule->SetWorldLocation(FVector(0.f, 0.f, HalfHeight));
	}

	USkeletalMeshComponent* GetPreviewMeshComponent() const { return PreviewSkeletalMeshComp; }

protected:
	virtual TSharedRef<FEditorViewportClient> MakeEditorViewportClient() override
	{
		ViewportClient = MakeShareable(new FEditorViewportClient(nullptr, PreviewScene.Get()));
		ViewportClient->SetViewMode(VMI_Lit);
		ViewportClient->SetRealtime(true);
		ViewportClient->SetViewRotation(FRotator(-10.f, -90.f, 0.f));
		ViewportClient->SetViewLocationForOrbiting(FVector(0.f, 0.f, 88.f));
		ViewportClient->SetCameraSpeedSetting(4.0f);
		return ViewportClient.ToSharedRef();
	}

private:
	void OnPreviewPropertyChanged(UObject* Object, FPropertyChangedEvent&) { MarkPreviewDirty(Object); }
	void OnPreviewTransacted(UObject* Object, const FTransactionObjectEvent&) { MarkPreviewDirty(Object); }
	void MarkPreviewDirty(UObject* Object)
	{
		if (Object == Definition.Get() || (Definition.IsValid() && Object == Definition->GetDefaultAppearance().Get())) { bPreviewDirty = true; }
	}
	TWeakObjectPtr<UCharacterAsset> Definition;
	TWeakObjectPtr<ABaseCharacter> PreviewCharacter;
	bool bPreviewDirty = false;
	TSharedPtr<FEditorViewportClient> ViewportClient;
	TSharedPtr<class FAdvancedPreviewScene> PreviewScene;

	USkeletalMeshComponent* PreviewSkeletalMeshComp = nullptr;
	UCapsuleComponent* PreviewCapsule = nullptr;
};

/**
 *
 */
class FCharacterAssetCustomization : public FRPGPrimaryAssetCustomization<UCharacterAsset>
{
public:
	static TSharedRef<IDetailCustomization> MakeInstance() { return MakeShareable(new FCharacterAssetCustomization()); }

protected:
	virtual void CustomizeDetails(IDetailLayoutBuilder& DetailBuilder) override
	{
		FRPGPrimaryAssetCustomization<UCharacterAsset>::CustomizeDetails(DetailBuilder);
		// Hide the default row before the nested DefaultData customization reparents this property.
		DetailBuilder.HideProperty(TEXT("ModelMode"), UCharacterAsset::StaticClass());
		DetailBuilder.HideProperty(TEXT("DefaultAppearanceId"), UCharacterAsset::StaticClass());
		EquipmentAuthoring::CustomizeCharacter(DetailBuilder);

		IDetailCategoryBuilder& CapsuleCategory = DetailBuilder.EditCategory("Capsule");

		CapsuleCategory.AddCustomRow(FText::FromString(TEXT("Capsule Viewer")))
			.ValueContent()
			[
				SAssignNew(CapsuleViewport, SCapsuleEditorViewport)
			];

		CapsuleViewport->SetCharacterAsset(CurrtentObject.Get());

		DetailBuilder.SortCategories([](const TMap<FName, IDetailCategoryBuilder*>& Categories)
			{
				const TMap<FName, int32> CustomOrder = {
					{"RPGPrimaryAsset", 1}, // General Category
					{"Character", 2},
					{"Profile", 3},
					{"Capsule", 4},
					{"Animation", 5},
					{"AI", 6},
				};
				
				for (auto& Pair : Categories)
				{
					const int32* ForcedOrder = CustomOrder.Find(Pair.Key);
					if (ForcedOrder)
					{
						Pair.Value->SetSortOrder(*ForcedOrder);
					}
					else
					{
						// push others to bottom
						Pair.Value->SetSortOrder(Pair.Value->GetSortOrder() + 100);
					}
				}
			});
	}

	virtual void RefreshViewportFromAsset() override
	{
		if (!CapsuleViewport)
		{
			return;
		}

		CapsuleViewport->SetCapsuleSize(
			CurrtentObject->GetDefaultCapsuleHalfHeight(),
			CurrtentObject->GetDefaultCapsuleRadius()
		);

		CapsuleViewport->SetCharacterAsset(CurrtentObject.Get());
	}

private:
	TSharedPtr<SCapsuleEditorViewport> CapsuleViewport;

};
