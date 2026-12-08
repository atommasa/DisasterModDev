// Copyright Ironic Studio. All Rights Reserved.
#include "Assets/EquipmentAuthoring.h"
#include "Characters/CharacterAsset.h"
#include "Settings/EquipmentSettings.h"
#include "Assets/RPGAssetLibrary.h"
#include "Assets/RPGAssetManager.h"
#include "Items/ItemFragment.h"
#include "Items/ItemAsset.h"
#include "SRPGIdAssetPicker.h"
#include "DetailCategoryBuilder.h"
#include "DetailLayoutBuilder.h"
#include "DetailWidgetRow.h"
#include "IDetailChildrenBuilder.h"
#include "IDetailCustomNodeBuilder.h"
#include "IDetailGroup.h"
#include "IDetailPropertyRow.h"
#include "IPropertyTypeCustomization.h"
#include "IPropertyUtilities.h"
#include "PropertyEditorModule.h"
#include "PropertyHandle.h"
#include "ScopedTransaction.h"
#include "Framework/Notifications/NotificationManager.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Notifications/SNotificationList.h"
#include "Widgets/Text/STextBlock.h"

namespace EquipmentAuthoring
{
	static FArrayProperty* SlotsProperty() { return FindFProperty<FArrayProperty>(UCharacterAsset::StaticClass(), TEXT("EquipmentSlots")); }
	static FMapProperty* DefaultsProperty() { return FindFProperty<FMapProperty>(UCharacterAsset::StaticClass(), TEXT("DefaultEquipment")); }

	TArray<FSlotRow> GetSlotRows(const UCharacterAsset& Character)
	{
		TArray<FSlotRow> Rows;
		for (const auto& Pair : GetDefault<UEquipmentSettings>()->SlotTypes)
		{
			Rows.Add({ Pair.Key, Pair.Value.IsEmpty() ? FText::FromName(Pair.Key.GetTagName()) : Pair.Value, true });
		}
		for (const auto& Slot : Character.GetEquipmentSlots())
		{
			if (!Rows.ContainsByPredicate([&Slot](const auto& Row) { return Row.Slot == Slot.Slot; }))
			{
				Rows.Add({ Slot.Slot, FText::FromString(TEXT("Unregistered: ") + Slot.Slot.ToString()), false });
			}
		}
		for (const auto& Pair : *DefaultsProperty()->ContainerPtrToValuePtr<TMap<FGameplayTag, FRPGId>>(&Character))
		{
			if (!Rows.ContainsByPredicate([&Pair](const auto& Row) { return Row.Slot == Pair.Key; }))
			{
				Rows.Add({ Pair.Key, FText::FromString(TEXT("Unregistered / unsupported: ") + Pair.Key.ToString()), false });
			}
		}
		return Rows;
	}

	bool SetSlotEnabled(UCharacterAsset& Character, FGameplayTag Slot, bool bEnabled)
	{
		if (bEnabled && !GetDefault<UEquipmentSettings>()->IsSlotRegistered(Slot)) { return false; }
		FScopedTransaction Transaction(NSLOCTEXT("Equipment", "EditSlot", "Change supported equipment slot"));
		Character.Modify();
		Character.PreEditChange(SlotsProperty());
		auto& Slots = *SlotsProperty()->ContainerPtrToValuePtr<TArray<FEquipmentSlotDefinition>>(&Character);
		if (bEnabled)
		{
			if (!Slots.ContainsByPredicate([Slot](const auto& Entry) { return Entry.Slot == Slot; }))
			{
				Slots.AddDefaulted_GetRef().Slot = Slot;
			}
		}
		else
		{
			Slots.RemoveAll([Slot](const auto& Entry) { return Entry.Slot == Slot; });
			DefaultsProperty()->ContainerPtrToValuePtr<TMap<FGameplayTag, FRPGId>>(&Character)->Remove(Slot);
		}
		FPropertyChangedEvent Event(SlotsProperty());
		static_cast<UObject&>(Character).PostEditChangeProperty(Event);
		return true;
	}

	bool SetDefaultItem(UCharacterAsset& Character, FGameplayTag Slot, FRPGId ItemId)
	{
		const FEquipmentSlotDefinition* SlotDefinition = Character.FindEquipmentSlot(Slot);
		if (!SlotDefinition || !GetDefault<UEquipmentSettings>()->IsSlotRegistered(Slot)) { return false; }
		if (ItemId.IsValid())
		{
			if (ItemId.GetRebuiltIdType() != TEXT("Item")) { return false; }
			const UItemAsset* Item = Cast<UItemAsset>(URPGAssetLibrary::LoadAssetByRPGId(ItemId));
			if (!Item || Item->IsInstanced() || !Item->MatchesEquipmentSlot(*SlotDefinition)) { return false; }
		}
		FScopedTransaction Transaction(NSLOCTEXT("Equipment", "DefaultItem", "Change default equipment"));
		Character.Modify();
		Character.PreEditChange(DefaultsProperty());
		auto& Defaults = *DefaultsProperty()->ContainerPtrToValuePtr<TMap<FGameplayTag, FRPGId>>(&Character);
		if (ItemId.IsValid()) { Defaults.Add(Slot, ItemId); }
		else { Defaults.Remove(Slot); }
		FPropertyChangedEvent Event(DefaultsProperty());
		static_cast<UObject&>(Character).PostEditChangeProperty(Event);
		return true;
	}

	class FCharacterSlots : public IDetailCustomNodeBuilder, public TSharedFromThis<FCharacterSlots>
	{
	public:
		FCharacterSlots(UCharacterAsset* InCharacter, TSharedRef<IPropertyHandle> InSlots, TSharedPtr<IPropertyUtilities> InUtilities)
			: Character(InCharacter), Slots(InSlots), Utilities(InUtilities) {}
		virtual ~FCharacterSlots() override
		{
			FCoreUObjectDelegates::OnObjectPropertyChanged.RemoveAll(this);
			FCoreUObjectDelegates::OnObjectTransacted.RemoveAll(this);
		}
		void Bind()
		{
			FCoreUObjectDelegates::OnObjectPropertyChanged.AddSP(this, &FCharacterSlots::Changed);
			FCoreUObjectDelegates::OnObjectTransacted.AddSP(this, &FCharacterSlots::Transacted);
		}
		virtual void SetOnRebuildChildren(FSimpleDelegate Delegate) override {}
		virtual FName GetName() const override { return TEXT("RegisteredEquipmentSlots"); }
		virtual bool InitiallyCollapsed() const override { return false; }
		virtual bool RequiresTick() const override { return false; }
		virtual void Tick(float) override {}
		virtual void GenerateHeaderRowContent(FDetailWidgetRow&) override {}
		virtual void GenerateChildContent(IDetailChildrenBuilder& Builder) override
		{
			if (!Character.IsValid()) { return; }
			for (const FSlotRow& Row : GetSlotRows(*Character))
			{
				const FGameplayTag Slot = Row.Slot;
				const TWeakObjectPtr<UCharacterAsset> WeakCharacter = Character;
				const TWeakPtr<IPropertyUtilities> WeakUtilities = Utilities;
				const int32 Index = Character->GetEquipmentSlots().IndexOfByPredicate([Slot](const auto& Entry) { return Entry.Slot == Slot; });
				const bool bEnabled = Index != INDEX_NONE;
				const bool bConfigured = bEnabled || Character->GetDefaultData().Equipment.Slots.Contains(Slot);
				IDetailGroup& Group = Builder.AddGroup(Slot.GetTagName(), Row.Label);
				Group.HeaderRow().NameContent()[SNew(STextBlock).Text(Row.Label).ToolTipText(FText::FromName(Slot.GetTagName()))]
					.ValueContent()[SNew(SCheckBox).IsChecked(
						(Row.bRegistered ? bEnabled : bConfigured) ? ECheckBoxState::Checked : ECheckBoxState::Unchecked)
					.IsEnabled(Row.bRegistered || bConfigured).ToolTipText(FText::FromString(TEXT("Support this slot on this character")))
					.OnCheckStateChanged_Lambda([WeakCharacter, WeakUtilities, Slot](ECheckBoxState State)
					{
						if (WeakCharacter.IsValid()) { SetSlotEnabled(*WeakCharacter, Slot, State == ECheckBoxState::Checked); }
						if (auto Utils = WeakUtilities.Pin()) { Utils->RequestForceRefresh(); }
					})];
				if (!Row.bRegistered)
				{
					Group.AddWidgetRow().WholeRowContent()[SNew(STextBlock).Text(FText::FromString(
						TEXT("Register this slot in Equipment Settings, or disable it to remove the authored configuration.")))];
				}
				if (!bEnabled) { continue; }
				const auto Element = Slots->AsArray()->GetElement(Index);
				for (const FName Field : { GET_MEMBER_NAME_CHECKED(FEquipmentSlotDefinition, SocketName),
					GET_MEMBER_NAME_CHECKED(FEquipmentSlotDefinition, VisualTransform),
					GET_MEMBER_NAME_CHECKED(FEquipmentSlotDefinition, RequiredItemTags),
					GET_MEMBER_NAME_CHECKED(FEquipmentSlotDefinition, TagMatchMode) })
				{
					Group.AddPropertyRow(Element->GetChildHandle(Field).ToSharedRef()).IsEnabled(Row.bRegistered);
				}
				Group.AddWidgetRow().NameContent()[SNew(STextBlock).Text(FText::FromString(TEXT("Default Equipment")))]
					.ValueContent().MinDesiredWidth(300)[SNew(SRPGIdAssetPicker)
					.LimitedType(FName(*DefaultsProperty()->GetMetaData(TEXT("IdType")))).IsEnabled(Row.bRegistered)
					.OnShouldFilterAsset_Lambda([](const FAssetData& Asset)
					{
						return !Asset.IsInstanceOf(UItemAsset::StaticClass(), EResolveClass::Yes);
					})
					.ObjectPath_Lambda([WeakCharacter, Slot]()
					{
						const FRPGId Id = WeakCharacter.IsValid() ? WeakCharacter->GetDefaultData().Equipment.Slots.FindRef(Slot) : FRPGId();
						return URPGAssetManager::Get().GetPrimaryAssetPath(FPrimaryAssetId(TEXT("Item"), Id.Id)).ToString();
					})
					.OnObjectChanged_Lambda([WeakCharacter, Slot](const FAssetData& Asset)
					{
						if (!WeakCharacter.IsValid()) { return; }
						if (!SetDefaultItem(*WeakCharacter, Slot, FRPGId(Asset.GetPrimaryAssetId().PrimaryAssetName)))
						{
							FNotificationInfo Info(NSLOCTEXT("Equipment", "IncompatibleDefaultItem",
								"Choose a counted item that supports this slot and matches its required tags."));
							FSlateNotificationManager::Get().AddNotification(Info);
						}
					})];
			}
		}

	private:
		void Changed(UObject* Object, FPropertyChangedEvent&)
		{
			if (Object == GetDefault<UEquipmentSettings>()) { Refresh(); }
		}
		void Transacted(UObject* Object, const FTransactionObjectEvent&) { if (Object == Character.Get()) { Refresh(); } }
		void Refresh() { if (auto Utils = Utilities.Pin()) { Utils->RequestForceRefresh(); } }

	private:
		TWeakObjectPtr<UCharacterAsset> Character;
		TSharedRef<IPropertyHandle> Slots;
		TWeakPtr<IPropertyUtilities> Utilities;
	};

	void CustomizeCharacter(IDetailLayoutBuilder& Layout)
	{
		Layout.EditCategory(TEXT("Equipment")).SetToolTip(NSLOCTEXT("Equipment", "SlotTypesHelp",
			"Slot types: Project Settings > Ironic > Equipment. Enable supported slots below."));
		const auto Slots = Layout.GetProperty(TEXT("EquipmentSlots"), UCharacterAsset::StaticClass());
		Layout.HideProperty(Slots);
		Layout.HideProperty(TEXT("DefaultEquipment"), UCharacterAsset::StaticClass());
		TArray<TWeakObjectPtr<UObject>> Objects;
		Layout.GetObjectsBeingCustomized(Objects);
		if (Objects.Num() == 1)
		{
			auto Builder = MakeShared<FCharacterSlots>(Cast<UCharacterAsset>(Objects[0].Get()), Slots, Layout.GetPropertyUtilities());
			Builder->Bind();
			Layout.EditCategory(TEXT("Equipment")).AddCustomBuilder(Builder);
		}
		else
		{
			Layout.EditCategory(TEXT("Equipment")).AddCustomRow(FText::FromString(TEXT("Equipment"))).WholeRowContent()
			[SNew(STextBlock).Text(FText::FromString(TEXT("Edit one character at a time to configure equipment slots.")))];
		}
	}

	class FAllowedSlotsIdentifier : public IPropertyTypeIdentifier
	{
	public:
		virtual bool IsPropertyTypeCustomized(const IPropertyHandle& Handle) const override { return Handle.HasMetaData(TEXT("EquipmentSlotReference")); }
	};

	class FAllowedSlots : public IPropertyTypeCustomization
	{
	public:
		virtual ~FAllowedSlots() override { FCoreUObjectDelegates::OnObjectPropertyChanged.RemoveAll(this); }
		static TSharedRef<IPropertyTypeCustomization> MakeInstance() { return MakeShared<FAllowedSlots>(); }
		virtual void CustomizeHeader(TSharedRef<IPropertyHandle> Handle, FDetailWidgetRow& Row, IPropertyTypeCustomizationUtils&) override
		{ Row.NameContent()[Handle->CreatePropertyNameWidget()]; }
		virtual void CustomizeChildren(TSharedRef<IPropertyHandle> Handle, IDetailChildrenBuilder& Builder, IPropertyTypeCustomizationUtils& Utils) override
		{
			Utilities = Utils.GetPropertyUtilities();
			FCoreUObjectDelegates::OnObjectPropertyChanged.RemoveAll(this);
			FCoreUObjectDelegates::OnObjectPropertyChanged.AddSP(this, &FAllowedSlots::Changed);
			TArray<FGameplayTag> Options;
			GetDefault<UEquipmentSettings>()->SlotTypes.GetKeys(Options);
			void* Raw = nullptr;
			if (Handle->GetValueData(Raw) == FPropertyAccess::Success && Raw)
			{
				for (FGameplayTag Slot : *static_cast<FGameplayTagContainer*>(Raw)) { Options.AddUnique(Slot); }
			}
			if (Options.IsEmpty())
			{
				Builder.AddCustomRow(FText::FromString(TEXT("No slots"))).WholeRowContent()
				[SNew(STextBlock).Text(FText::FromString(TEXT("Register slots in Project Settings > Ironic > Equipment.")))];
			}
			for (FGameplayTag Slot : Options)
			{
				const bool bRegistered = GetDefault<UEquipmentSettings>()->IsSlotRegistered(Slot);
				const FText* Label = GetDefault<UEquipmentSettings>()->SlotTypes.Find(Slot);
				const FText Text = !bRegistered ? FText::FromString(TEXT("Unregistered: ") + Slot.ToString())
					: Label && !Label->IsEmpty() ? *Label : FText::FromName(Slot.GetTagName());
				Builder.AddCustomRow(Text).NameContent()[SNew(STextBlock).Text(Text).ToolTipText(FText::FromName(Slot.GetTagName()))]
				.ValueContent()[SNew(SCheckBox).IsEnabled(Handle->GetNumPerObjectValues() == 1 && Handle->IsEditable())
				.IsChecked_Lambda([Handle, Slot]()
				{
					void* Value = nullptr;
					return Handle->GetValueData(Value) == FPropertyAccess::Success && Value &&
						static_cast<FGameplayTagContainer*>(Value)->HasTagExact(Slot) ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
				})
				.OnCheckStateChanged_Lambda([Handle, Slot, bRegistered](ECheckBoxState State)
				{
					void* Value = nullptr;
					if (Handle->GetValueData(Value) != FPropertyAccess::Success || !Value) { return; }
					FGameplayTagContainer Edited = *static_cast<FGameplayTagContainer*>(Value);
					if (State == ECheckBoxState::Checked && bRegistered) { Edited.AddTag(Slot); }
					else { Edited.RemoveTag(Slot); }
					// ToString explicitly exports an empty GameplayTags array; exporting against null defaults produces a no-op "()".
					Handle->SetValueFromFormattedString(Edited.ToString());
				})];
			}
		}
	private:
		void Changed(UObject* Object, FPropertyChangedEvent&)
		{
			if (Object == GetDefault<UEquipmentSettings>())
			{
				if (auto Utils = Utilities.Pin()) { Utils->RequestForceRefresh(); }
			}
		}
	private:
		TWeakPtr<IPropertyUtilities> Utilities;
	};

	static TSharedPtr<FAllowedSlotsIdentifier> Identifier;
	void Register()
	{
		Identifier = MakeShared<FAllowedSlotsIdentifier>();
		FModuleManager::LoadModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor")).RegisterCustomPropertyTypeLayout(
			TEXT("GameplayTagContainer"), FOnGetPropertyTypeCustomizationInstance::CreateStatic(&FAllowedSlots::MakeInstance), Identifier);
	}
	void Unregister()
	{
		if (FModuleManager::Get().IsModuleLoaded(TEXT("PropertyEditor")))
		{
			FModuleManager::GetModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor"))
				.UnregisterCustomPropertyTypeLayout(TEXT("GameplayTagContainer"), Identifier);
		}
		Identifier.Reset();
	}
}
