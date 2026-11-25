// Copyright Ironic Studio. All Rights Reserved.

#include "Nodes/K2Node_LoadRPGAssets.h"

#include "BlueprintActionDatabaseRegistrar.h"
#include "BlueprintFunctionNodeSpawner.h"
#include "EdGraphSchema_K2.h"
#include "K2Node_CallFunction.h"
#include "K2Node_DynamicCast.h"
#include "Kismet/BlueprintAsyncActionBase.h"
#include "KismetCompiler.h"

namespace
{
	const FName AssetClassPinName(TEXT("AssetClass"));
	const FName AssetOutputMetadata(TEXT("RPGAssetOutput"));
	const FName AssetArrayAdapterMetadata(TEXT("RPGAssetArrayAdapter"));
}

void UK2Node_LoadRPGAssets::GetMenuActions(FBlueprintActionDatabaseRegistrar& ActionRegistrar) const
{
	UClass* NodeClass = GetClass();
	ActionRegistrar.RegisterClassFactoryActions<UBlueprintAsyncActionBase>(
		FBlueprintActionDatabaseRegistrar::FMakeFuncSpawnerDelegate::CreateLambda([NodeClass](const UFunction* Factory)
		{
			if (!Factory || !Factory->HasMetaData(AssetOutputMetadata)) { return static_cast<UBlueprintNodeSpawner*>(nullptr); }

			auto* Spawner = UBlueprintFunctionNodeSpawner::Create(Factory);
			Spawner->NodeClass = NodeClass;
			const TWeakObjectPtr<const UFunction> WeakFactory(Factory);
			Spawner->CustomizeNodeDelegate = UBlueprintNodeSpawner::FCustomizeNodeDelegate::CreateLambda(
				[WeakFactory](UEdGraphNode* Node, bool)
				{
					if (const UFunction* Function = WeakFactory.Get())
					{
						CastChecked<UK2Node_LoadRPGAssets>(Node)->InitializeProxyFromFunction(Function);
					}
				});
			return static_cast<UBlueprintNodeSpawner*>(Spawner);
		}));
}

void UK2Node_LoadRPGAssets::AllocateDefaultPins()
{
	Super::AllocateDefaultPins();
	RefreshAssetOutputType(FindPin(AssetClassPinName, EGPD_Input));
}

void UK2Node_LoadRPGAssets::ReallocatePinsDuringReconstruction(TArray<UEdGraphPin*>& OldPins)
{
	Super::ReallocatePinsDuringReconstruction(OldPins);
	for (const UEdGraphPin* Pin : OldPins)
	{
		if (Pin->PinName == AssetClassPinName && Pin->Direction == EGPD_Input && !Pin->bOrphanedPin)
		{
			RefreshAssetOutputType(Pin);
			break;
		}
	}
}

void UK2Node_LoadRPGAssets::PostReconstructNode()
{
	Super::PostReconstructNode();
	RefreshAssetOutputType(FindPin(AssetClassPinName, EGPD_Input));
}

void UK2Node_LoadRPGAssets::PinDefaultValueChanged(UEdGraphPin* Pin)
{
	Super::PinDefaultValueChanged(Pin);
	if (Pin && Pin->PinName == AssetClassPinName) { RefreshAssetOutputType(Pin); }
}

void UK2Node_LoadRPGAssets::NotifyPinConnectionListChanged(UEdGraphPin* Pin)
{
	Super::NotifyPinConnectionListChanged(Pin);
	if (Pin && Pin->PinName == AssetClassPinName) { RefreshAssetOutputType(Pin); }
}

UEdGraphPin* UK2Node_LoadRPGAssets::GetAssetOutputPin() const
{
	const UFunction* Factory = GetFactoryFunction();
	return Factory ? FindPin(FName(*Factory->GetMetaData(AssetOutputMetadata)), EGPD_Output) : nullptr;
}

void UK2Node_LoadRPGAssets::RefreshAssetOutputType(const UEdGraphPin* ClassPin)
{
	UEdGraphPin* AssetPin = GetAssetOutputPin();
	if (!ClassPin || !AssetPin) { return; }

	UClass* BaseClass = Cast<UClass>(ClassPin->PinType.PinSubCategoryObject.Get());
	UClass* SelectedClass = ClassPin->LinkedTo.IsEmpty() ? Cast<UClass>(ClassPin->DefaultObject)
		: Cast<UClass>(ClassPin->LinkedTo[0]->PinType.PinSubCategoryObject.Get());
	if (!BaseClass || !SelectedClass || !SelectedClass->IsChildOf(BaseClass)) { SelectedClass = BaseClass; }
	if (AssetPin->PinType.PinSubCategoryObject.Get() != SelectedClass)
	{
		AssetPin->PinType.PinSubCategoryObject = SelectedClass;
		if (UEdGraph* Graph = GetGraph()) { Graph->NotifyGraphChanged(); }
	}
}

void UK2Node_LoadRPGAssets::ExpandNode(FKismetCompilerContext& CompilerContext, UEdGraph* SourceGraph)
{
	const UEdGraphPin* ClassPin = FindPin(AssetClassPinName, EGPD_Input);
	RefreshAssetOutputType(ClassPin);
	UEdGraphPin* AssetPin = GetAssetOutputPin();
	if (!AssetPin || !ClassPin || AssetPin->PinType.PinSubCategoryObject == ClassPin->PinType.PinSubCategoryObject)
	{
		Super::ExpandNode(CompilerContext, SourceGraph);
		return;
	}
	if (AssetPin->LinkedTo.IsEmpty())
	{
		AssetPin->PinType.PinSubCategoryObject = ClassPin->PinType.PinSubCategoryObject;
		Super::ExpandNode(CompilerContext, SourceGraph);
		return;
	}

	const UEdGraphSchema_K2* Schema = CompilerContext.GetSchema();
	UClass* SelectedClass = CastChecked<UClass>(AssetPin->PinType.PinSubCategoryObject.Get());
	UEdGraphPin* AdapterInput = nullptr;
	UEdGraphPin* AdapterOutput = nullptr;
	if (AssetPin->PinType.IsArray())
	{
		const FName AdapterName(*GetFactoryFunction()->GetMetaData(AssetArrayAdapterMetadata));
		UFunction* AdapterFunction = ProxyClass->FindFunctionByName(AdapterName);
		if (!AdapterFunction)
		{
			CompilerContext.MessageLog.Error(TEXT("Missing typed asset array adapter on @@."), this);
			BreakAllNodeLinks();
			return;
		}
		auto* Adapter = CompilerContext.SpawnIntermediateNode<UK2Node_CallFunction>(this, SourceGraph);
		Adapter->SetFromFunction(AdapterFunction);
		Adapter->AllocateDefaultPins();
		Schema->TrySetDefaultObject(*Adapter->FindPinChecked(AssetClassPinName), SelectedClass, false);
		AdapterInput = Adapter->FindPinChecked(AssetPin->PinName, EGPD_Input);
		AdapterOutput = Adapter->GetReturnValuePin();
	}
	else
	{
		auto* Adapter = CompilerContext.SpawnIntermediateNode<UK2Node_DynamicCast>(this, SourceGraph);
		Adapter->TargetType = SelectedClass;
		Adapter->SetPurity(true);
		Adapter->AllocateDefaultPins();
		AdapterInput = Adapter->GetCastSourcePin();
		AdapterOutput = Adapter->GetCastResultPin();
	}

	// The stock async expansion assigns the delegate's reflected base type.
	const bool bMoved = CompilerContext.MovePinLinksToIntermediate(*AssetPin, *AdapterOutput).CanSafeConnect();
	AssetPin->PinType.PinSubCategoryObject = ClassPin->PinType.PinSubCategoryObject;
	if (!bMoved || !Schema->TryCreateConnection(AssetPin, AdapterInput))
	{
		CompilerContext.MessageLog.Error(TEXT("Unable to connect typed asset output on @@."), this);
		BreakAllNodeLinks();
		return;
	}
	Super::ExpandNode(CompilerContext, SourceGraph);
}
