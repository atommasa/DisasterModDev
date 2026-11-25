// Copyright Ironic Studio. All Rights Reserved.
#include "Characters/CharacterStateTreeConfig.h"
#include "Components/StateTreeAIComponentSchema.h"
#include "StateTree.h"
#include "UObject/UnrealType.h"

namespace
{
	bool SameParameterType(const FPropertyBagPropertyDesc* A, const FPropertyBagPropertyDesc* B)
	{
		return A && B && A->CachedProperty && B->CachedProperty && A->CachedProperty->SameType(B->CachedProperty);
	}

	FString GetStatePath(const UStateTree& Tree, const FCompactStateTreeState& State)
	{
		FString Path = State.Name.ToString();
		const FCompactStateTreeState* Parent = Tree.GetStateFromHandle(State.Parent);
		int32 RemainingParents = Tree.GetStates().Num();
		while (Parent && RemainingParents-- > 0)
		{
			Path = Parent->Name.ToString() + TEXT("/") + Path;
			Parent = Tree.GetStateFromHandle(Parent->Parent);
		}
		return Path;
	}
}

bool FRPGStateTreeReference::BuildReference(FStateTreeReference& OutReference, FString& OutError) const
{
	OutReference = FStateTreeReference();
	OutError.Reset();
	UStateTree* Tree = StateTree.Get();
	if (!Tree || !Tree->IsReadyToRun())
	{
		OutError = FString::Printf(TEXT("StateTree '%s' is not loaded or compiled."), *StateTree.ToString());
		return false;
	}
	const FInstancedPropertyBag& Defaults = Tree->GetDefaultParameters();
	for (const FGuid Id : PropertyOverrides)
	{
		const FPropertyBagPropertyDesc* Stored = Parameters.FindPropertyDescByID(Id);
		const FPropertyBagPropertyDesc* Current = Defaults.FindPropertyDescByID(Id);
		if (!SameParameterType(Stored, Current))
		{
			OutError = FString::Printf(TEXT("StateTree '%s' has a removed or incompatible parameter override '%s' (%s). "
				"Reopen the character asset to synchronize it."),
				*Tree->GetName(), Stored ? *Stored->Name.ToString() : TEXT("Unknown"), *Id.ToString());
			return false;
		}
	}
	OutReference.SetStateTree(Tree);
	for (const FGuid Id : PropertyOverrides) { OutReference.SetPropertyOverridden(Id, true); }
	OutReference.GetMutableParameters().CopyMatchingValuesByID(Parameters, MakeConstArrayView(PropertyOverrides));
	return true;
}

void FRPGStateTreeReference::SyncParameters(const UStateTree& Tree, TArray<FString>& OutChanges)
{
	const FInstancedPropertyBag& Defaults = Tree.GetDefaultParameters();
	PropertyOverrides.RemoveAll([&](FGuid Id)
	{
		const FPropertyBagPropertyDesc* Stored = Parameters.FindPropertyDescByID(Id);
		if (SameParameterType(Stored, Defaults.FindPropertyDescByID(Id))) { return false; }
		OutChanges.Add(FString::Printf(TEXT("Removed incompatible override '%s' (%s) for %s."),
			Stored ? *Stored->Name.ToString() : TEXT("Unknown"), *Id.ToString(), *Tree.GetName()));
		return true;
	});
	Parameters.MigrateToNewBagInstanceWithOverrides(Defaults, PropertyOverrides);
}

void FRPGStateTreeReference::SetPropertyOverridden(FGuid Id, bool bOverridden)
{
	if (bOverridden) { PropertyOverrides.AddUnique(Id); }
	else
	{
		PropertyOverrides.Remove(Id);
		if (const UStateTree* Tree = StateTree.Get())
		{
			TArray<FString> Changes;
			SyncParameters(*Tree, Changes);
		}
	}
}

void FCharacterStateTreeConfig::GetAssetPaths(TArray<FSoftObjectPath>& OutPaths) const
{
	if (!Root.StateTree.IsNull()) { OutPaths.AddUnique(Root.StateTree.ToSoftObjectPath()); }
	for (const FRPGLinkedStateTreeOverride& Item : LinkedOverrides)
	{
		if (Item.Mode == EStateTreeSlotMode::Replace && !Item.Reference.StateTree.IsNull())
		{ OutPaths.AddUnique(Item.Reference.StateTree.ToSoftObjectPath()); }
	}
}

namespace
{
	bool ResolveConfig(const FCharacterStateTreeConfig& Config, FStateTreeReference& OutRoot,
		FStateTreeReferenceOverrides& OutOverrides, TArray<FCharacterStateTreeSlotDescription>& Descriptions, FString& OutError)
	{
		OutRoot = FStateTreeReference();
		OutOverrides.Reset();
		Descriptions.Reset();
		OutError.Reset();
		FStateTreeReference RootReference;
		if (!Config.Root.BuildReference(RootReference, OutError)) { return false; }
		const UStateTree* RootTree = RootReference.GetStateTree();
		if (!RootTree->GetSchema() || !RootTree->GetSchema()->IsA<UStateTreeAIComponentSchema>())
		{
			OutError = TEXT("The root StateTree requires the AI Component schema.");
			return false;
		}
		TMap<FGameplayTag, const FRPGLinkedStateTreeOverride*> Settings;
		for (const FRPGLinkedStateTreeOverride& Item : Config.LinkedOverrides)
		{
			if (!Item.StateTag.IsValid() || Settings.Contains(Item.StateTag))
			{
				OutError = FString::Printf(TEXT("Invalid or duplicate Linked Asset override tag '%s'."), *Item.StateTag.ToString());
				return false;
			}
			Settings.Add(Item.StateTag, &Item);
		}
		TSet<const UStateTree*> Visited, Active, KnownTrees;
		TSet<FGameplayTag> UsedTags, KnownTags, ExplicitTags, ConflictingTags;
		TMap<FGameplayTag, FStateTreeReference> Resolved;
		// Preserve inactive descendant settings without treating an arbitrary typo as a valid slot.
		TFunction<void(const UStateTree*)> GatherKnown = [&](const UStateTree* Tree)
		{
			if (!Tree || KnownTrees.Contains(Tree)) { return; }
			KnownTrees.Add(Tree);
			for (const FCompactStateTreeState& State : Tree->GetStates())
			{
				if (State.Type != EStateTreeStateType::LinkedAsset) { continue; }
				if (State.Tag.IsValid()) { KnownTags.Add(State.Tag); }
				GatherKnown(State.LinkedAsset);
			}
		};
		GatherKnown(RootTree);
		TFunction<bool(const UStateTree*)> Visit = [&](const UStateTree* Tree)
		{
			if (!Tree || !Tree->IsReadyToRun() || !Tree->GetSchema()
				|| Tree->GetSchema()->GetClass() != RootTree->GetSchema()->GetClass() || !Tree->HasCompatibleContextData(RootTree))
			{
				OutError = FString::Printf(TEXT("Linked StateTree '%s' is uncompiled or has incompatible schema/context."), *GetNameSafe(Tree));
				return false;
			}
			if (Active.Contains(Tree))
			{
				OutError = FString::Printf(TEXT("Linked StateTree cycle at '%s'."), *Tree->GetName());
				return false;
			}
			if (Visited.Contains(Tree)) { return true; }
			GatherKnown(Tree);
			Active.Add(Tree);
			const UStateTreeSlotContracts* Contracts = Tree->GetExtension<UStateTreeSlotContracts>();
			for (int32 Index = 0; Index < Tree->GetStates().Num(); ++Index)
			{
				const FCompactStateTreeState& State = Tree->GetStates()[Index];
				if (State.Type != EStateTreeStateType::LinkedAsset) { continue; }
				const EStateTreeSlotRequirement Requirement = Contracts
					? Contracts->GetRequirement(Tree->GetStateIdFromHandle(FStateTreeStateHandle(Index))) : EStateTreeSlotRequirement::Required;
				if (Requirement != EStateTreeSlotRequirement::Required && Requirement != EStateTreeSlotRequirement::Optional)
				{ OutError = TEXT("Invalid StateTree slot requirement."); return false; }
				if (State.Tag.IsValid())
				{
					UsedTags.Add(State.Tag);
					Descriptions.Add({ State.Tag, Tree->GetName() + TEXT("/") + GetStatePath(*Tree, State), Requirement,
						State.LinkedAsset.Get(), State.bCanOverrideLinkedAssetAtRuntime != 0 });
				}
				const FRPGLinkedStateTreeOverride* Item = Settings.FindRef(State.Tag);
				const EStateTreeSlotMode Mode = Item ? Item->Mode : EStateTreeSlotMode::Inherit;
				if (Mode != EStateTreeSlotMode::Replace && Mode != EStateTreeSlotMode::Inherit && Mode != EStateTreeSlotMode::Disabled)
				{
					OutError = TEXT("Invalid StateTree slot mode."); return false;
				}
				if (Mode == EStateTreeSlotMode::Disabled && Requirement != EStateTreeSlotRequirement::Optional)
				{
					OutError = FString::Printf(TEXT("Required StateTree slot '%s' cannot be disabled."), *State.Tag.ToString()); return false;
				}
				FStateTreeReference Reference;
				const UStateTree* Child = State.LinkedAsset;
				if (Mode == EStateTreeSlotMode::Replace)
				{
					if (!Item->Reference.BuildReference(Reference, OutError)) { return false; }
					Child = Reference.GetStateTree();
				}
				else if (Mode == EStateTreeSlotMode::Disabled) { Child = nullptr; }
				else if (Child)
				{
					Reference.SetStateTree(const_cast<UStateTree*>(Child));
					if (State.ParameterTemplateIndex.IsValid())
					{
						const auto* Parameters = Tree->GetDefaultInstanceData().GetStruct(State.ParameterTemplateIndex.Get())
							.GetPtr<FCompactStateTreeParameters>();
						if (Parameters && Parameters->GetValue().IsValid()
							&& Parameters->GetValue().GetScriptStruct() == Reference.GetParameters().GetValue().GetScriptStruct())
						{
							for (const auto& Desc : Reference.GetParameters().GetPropertyBagStruct()->GetPropertyDescs())
							{ Reference.SetPropertyOverridden(Desc.ID, true); }
							Parameters->GetValue().GetScriptStruct()->CopyScriptStruct(
								Reference.GetMutableParameters().GetMutableValue().GetMemory(), Parameters->GetValue().GetMemory());
						}
					}
				}
				const bool bNeedsOverride = Mode != EStateTreeSlotMode::Inherit;
				if (bNeedsOverride) { ExplicitTags.Add(State.Tag); }
				if ((bNeedsOverride || Requirement == EStateTreeSlotRequirement::Optional)
					&& (!State.Tag.IsValid() || !State.bCanOverrideLinkedAssetAtRuntime))
				{
					OutError = FString::Printf(TEXT("Linked Asset '%s' cannot be overridden; remove bindings to its parameters and enable runtime override."),
						*State.Tag.ToString()); return false;
				}
				if (!Child && Requirement == EStateTreeSlotRequirement::Required)
				{
					OutError = FString::Printf(TEXT("Linked Asset state '%s' in StateTree '%s' has no effective child asset (State Tag: '%s'). "
						"Assign a default Linked Asset or assign a State Tag and provide a matching character override."),
						*GetStatePath(*Tree, State), *Tree->GetPathName(), *State.Tag.ToString()); return false;
				}
				// Include identity entries to shield child tags from UE's hierarchical override lookup.
				if (State.Tag.IsValid() && State.bCanOverrideLinkedAssetAtRuntime)
				{
					if (const FStateTreeReference* Previous = Resolved.Find(State.Tag))
					{
						if (Previous->GetStateTree() != Child)
						{
							ConflictingTags.Add(State.Tag);
						}
					}
					Resolved.Add(State.Tag, Reference);
				}
				if (Child && !Visit(Child)) { return false; }
			}
			Active.Remove(Tree); Visited.Add(Tree); return true;
		};
		if (!Visit(RootTree)) { return false; }
		for (const auto& Pair : Settings)
		{
			if (!UsedTags.Contains(Pair.Key) && !KnownTags.Contains(Pair.Key))
			{
				OutError = FString::Printf(TEXT("No reachable overridable Linked Asset uses exact tag '%s'."), *Pair.Key.ToString()); return false;
			}
		}
		TArray<FGameplayTag> Tags; Resolved.GetKeys(Tags);
		Tags.Sort([](const FGameplayTag& A, const FGameplayTag& B) { return A.ToString().Len() > B.ToString().Len(); });
		FStateTreeReferenceOverrides RuntimeOverrides;
		for (FGameplayTag Tag : Tags)
		{
			bool bEmit = ExplicitTags.Contains(Tag);
			for (FGameplayTag Parent : ExplicitTags) { bEmit |= Tag.MatchesTag(Parent); }
			if (!bEmit) { continue; }
			if (ConflictingTags.Contains(Tag))
			{
				OutError = FString::Printf(TEXT("Slot tag '%s' has conflicting effective child assets."), *Tag.ToString()); return false;
			}
			RuntimeOverrides.AddOverride(Tag, Resolved[Tag]);
		}
		OutRoot = MoveTemp(RootReference);
		OutOverrides = MoveTemp(RuntimeOverrides);
		return true;
	}
}

bool FCharacterStateTreeConfig::BuildReferences(FStateTreeReference& OutRoot, FStateTreeReferenceOverrides& OutOverrides, FString& OutError) const
{
	TArray<FCharacterStateTreeSlotDescription> Slots;
	return ResolveConfig(*this, OutRoot, OutOverrides, Slots, OutError);
}

bool FCharacterStateTreeConfig::GetSlotDescriptions(TArray<FCharacterStateTreeSlotDescription>& OutSlots, FString& OutError) const
{
	OutSlots.Reset(); OutError.Reset();
	const UStateTree* RootTree = Root.StateTree.Get();
	if (!RootTree) { OutError = TEXT("Load and compile the root StateTree to discover its slots."); return false; }
	TSet<const UStateTree*> Visited;
	TFunction<void(const UStateTree*)> Visit = [&](const UStateTree* Tree)
	{
		if (!Tree || Visited.Contains(Tree)) { return; }
		Visited.Add(Tree);
		const auto* Contracts = Tree->GetExtension<UStateTreeSlotContracts>();
		for (int32 Index = 0; Index < Tree->GetStates().Num(); ++Index)
		{
			const auto& State = Tree->GetStates()[Index];
			if (State.Type != EStateTreeStateType::LinkedAsset) { continue; }
			const auto Requirement = Contracts ? Contracts->GetRequirement(Tree->GetStateIdFromHandle(FStateTreeStateHandle(Index)))
				: EStateTreeSlotRequirement::Required;
			if (State.Tag.IsValid())
			{
				OutSlots.Add({ State.Tag, Tree->GetName() + TEXT("/") + GetStatePath(*Tree, State), Requirement,
					State.LinkedAsset.Get(), State.bCanOverrideLinkedAssetAtRuntime != 0 });
			}
			const auto* Item = LinkedOverrides.FindByPredicate([&](const auto& Value) { return Value.StateTag == State.Tag; });
			if (Item && Item->Mode == EStateTreeSlotMode::Disabled) { continue; }
			Visit(Item && Item->Mode == EStateTreeSlotMode::Replace ? Item->Reference.StateTree.Get() : State.LinkedAsset.Get());
		}
	};
	Visit(RootTree);
	return true;
}
