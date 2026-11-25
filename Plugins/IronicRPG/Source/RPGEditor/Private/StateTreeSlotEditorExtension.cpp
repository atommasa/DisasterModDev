// Copyright Ironic Studio. All Rights Reserved.
#include "StateTreeSlotEditorExtension.h"
#include "StateTreeEditorData.h"
#include "StateTreeState.h"
#include "StateTreeEditorModule.h"
#include "StateTreeCompiler.h"
#include "StateTreeCompilerLog.h"
#include "StateTreeEditingSubsystem.h"
#include "Components/StateTreeAIComponentSchema.h"
#include "DetailLayoutBuilder.h"
#include "DetailCategoryBuilder.h"
#include "DetailWidgetRow.h"
#include "Widgets/Input/SComboBox.h"
#include "Widgets/Text/STextBlock.h"
#include "ScopedTransaction.h"
#include "UObject/UObjectIterator.h"
#include "UObject/UObjectGlobals.h"

namespace
{
	FDelegateHandle LoadedHandle, ValidateHandle;
	TArray<TSharedPtr<FString>> RequirementOptions = { MakeShared<FString>(TEXT("Required")), MakeShared<FString>(TEXT("Optional")) };
	void Install(UStateTree* Tree)
	{
		if (Tree)
		{
			if (auto* Data = Cast<UStateTreeEditorData>(Tree->EditorData))
			{
				if (Data->Schema && Data->Schema->IsA<UStateTreeAIComponentSchema>())
				{
					Data->GetOrCreateExtension<UStateTreeSlotEditorExtension>()->SetFlags(RF_Transactional);
				}
			}
		}
	}
}
void UStateTreeSlotEditorExtension::Register()
{
	LoadedHandle = FCoreUObjectDelegates::OnAssetLoaded.AddLambda([](UObject* Object) { Install(Cast<UStateTree>(Object)); });
	ValidateHandle = FStateTreeEditorModule::GetModule().OnPreValidateStateTree().AddLambda([](TNotNull<UStateTree*> Tree) { Install(Tree); });
	for (TObjectIterator<UStateTree> It; It; ++It) { Install(*It); }
}
void UStateTreeSlotEditorExtension::Unregister()
{
	FCoreUObjectDelegates::OnAssetLoaded.Remove(LoadedHandle);
	if (auto* Module = FStateTreeEditorModule::GetModulePtr()) { Module->OnPreValidateStateTree().Remove(ValidateHandle); }
}
EStateTreeSlotRequirement UStateTreeSlotEditorExtension::GetRequirement(const UStateTreeState& State) const
{
	for (const auto& Entry : Slots) { if (Entry.State == &State) { return Entry.Requirement; } }
	// A pasted state initially keeps its tag; copy its contract before the author assigns a new tag.
	for (const auto& Entry : Slots)
	{
		if (State.Tag.IsValid() && Entry.State && Entry.State->Tag == State.Tag) { return Entry.Requirement; }
	}
	return EStateTreeSlotRequirement::Required;
}
void UStateTreeSlotEditorExtension::Validate()
{
	TArray<UStateTreeState*> States;
	TFunction<void(UStateTreeState*)> Visit = [&](UStateTreeState* State)
	{
		if (State->Type == EStateTreeStateType::LinkedAsset) { States.Add(State); }
		for (UStateTreeState* Child : State->Children) { Visit(Child); }
	};
	for (UStateTreeState* Root : GetStateTreeEditorData()->SubTrees) { Visit(Root); }
	for (UStateTreeState* State : States)
	{
		if (!Slots.ContainsByPredicate([State](const auto& Entry) { return Entry.State == State; }))
		{
			const auto Requirement = GetRequirement(*State);
			Slots.Add({ State, Requirement });
		}
	}
	Slots.RemoveAll([&](const auto& Entry) { return !States.Contains(Entry.State.Get()); });
}
void UStateTreeSlotEditorExtension::PostEditUndo()
{
	Super::PostEditUndo();
	UStateTreeEditingSubsystem::MarkAsModified(GetStateTreeEditorData()->GetTypedOuter<UStateTree>());
}
void UStateTreeSlotEditorExtension::SetRequirement(UStateTreeState& State, EStateTreeSlotRequirement Requirement)
{
	SetFlags(RF_Transactional);
	Validate();
	for (auto& Entry : Slots) { if (Entry.State == &State) { Entry.Requirement = Requirement; return; } }
}
void UStateTreeSlotEditorExtension::CustomizeDetails(TNonNullPtr<UStateTreeState> State, IDetailLayoutBuilder& Builder)
{
	if (State->Type != EStateTreeStateType::LinkedAsset) { return; }
	const TWeakObjectPtr<UStateTreeState> WeakState(State);
	const TWeakObjectPtr<UStateTreeSlotEditorExtension> WeakThis(this);
	Builder.EditCategory(TEXT("State")).AddCustomRow(FText::FromString(TEXT("Requirement")))
	.NameContent()[SNew(STextBlock).Text(FText::FromString(TEXT("Requirement")))]
	.ValueContent()
	[
		SNew(SComboBox<TSharedPtr<FString>>).OptionsSource(&RequirementOptions)
		.OnGenerateWidget_Lambda([](TSharedPtr<FString> Value) { return SNew(STextBlock).Text(FText::FromString(*Value)); })
		.OnSelectionChanged_Lambda([WeakThis, WeakState](TSharedPtr<FString> Value, ESelectInfo::Type)
		{
			if (!WeakThis.IsValid() || !WeakState.IsValid() || !RequirementOptions.Contains(Value)) { return; }
			const FScopedTransaction Transaction(FText::FromString(TEXT("Change StateTree Slot Requirement")));
			WeakThis->Modify();
			WeakThis->GetStateTreeEditorData()->Modify();
			WeakThis->SetRequirement(*WeakState, static_cast<EStateTreeSlotRequirement>(RequirementOptions.IndexOfByKey(Value)));
			UStateTreeEditingSubsystem::MarkAsModified(WeakState->GetTypedOuter<UStateTree>());
		})
		[
			SNew(STextBlock).Text_Lambda([WeakThis, WeakState]()
			{
				const bool bOptional = WeakThis.IsValid() && WeakState.IsValid()
					&& WeakThis->GetRequirement(*WeakState) == EStateTreeSlotRequirement::Optional;
				return FText::FromString(bOptional ? TEXT("Optional") : TEXT("Required"));
			})
		]
	];
}
bool UStateTreeSlotEditorExtension::HandlePostInternalCompile(const UE::StateTree::Compiler::FPostInternalContext& Context)
{
	auto* Compiled = CastChecked<UStateTreeSlotContracts>(Context.AddExtension(UStateTreeSlotContracts::StaticClass()));
	for (const auto& Entry : Slots)
	{
		if (!Entry.State) { continue; }
		const auto Handle = Context.GetStateTree()->GetStateHandleFromId(Entry.State->ID);
		const auto* State = Context.GetStateTree()->GetStateFromHandle(Handle);
		if (!State || State->Type != EStateTreeStateType::LinkedAsset) { continue; }
		if (Entry.Requirement != EStateTreeSlotRequirement::Required && Entry.Requirement != EStateTreeSlotRequirement::Optional)
		{
			Context.GetLog().Reportf(EMessageSeverity::Error, TEXT("Invalid slot requirement.")); return false;
		}
		if (Entry.Requirement == EStateTreeSlotRequirement::Optional && (!State->Tag.IsValid() || !State->bCanOverrideLinkedAssetAtRuntime))
		{
			Context.GetLog().Reportf(EMessageSeverity::Error, TEXT("Optional slot '%s' requires a valid State Tag and runtime override support."),
				*Entry.State->Name.ToString()); return false;
		}
		Compiled->Slots.Add({ Entry.State->ID, State->Tag, Entry.Requirement });
	}
	return true;
}
