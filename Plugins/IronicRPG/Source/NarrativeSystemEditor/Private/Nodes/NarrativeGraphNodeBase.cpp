// Copyright Ironic Studio. All Rights Reserved.


#include "Nodes/NarrativeGraphNodeBase.h"
#include "NarrativeEditorUtils.h"
#include "Narrative/NarrativeNodeEvents.h"
#include "EdGraphSchema_K2.h"
#include "UObject/UnrealType.h"
#include "EdGraph/EdGraphNode.h"

FName UNarrativeGraphNodeBase::PinNane(TEXT("NarrativePin"));

UEdGraphPin* UNarrativeGraphNodeBase::CreateRPGGraphPin(EEdGraphPinDirection Direction, FName InPinName)
{
	FName Category = (Direction == EGPD_Input) ? TEXT("Input") : TEXT("Output");
	FName SubCategory = PinNane;

	UEdGraphPin* NewPin = CreatePin(Direction, Category, InPinName);
	NewPin->PinType.PinSubCategory = SubCategory;

	return NewPin;
}

void UNarrativeGraphNodeBase::GetNodeContextMenuActions(UToolMenu* Menu, UGraphNodeContextMenuContext* Context) const
{
	Super::GetNodeContextMenuActions(Menu, Context);
	FNarrativeEditorUtils::AddNodePreviewMenu(Menu, const_cast<UNarrativeGraphNodeBase*>(this), Context && Context->bIsDebugging);
}

void UNarrativeGraphNodeBase::PinConnectionListChanged(UEdGraphPin* Pin)
{
	Modify();
	GetGraph()->Modify();

	TArray<FPinConnectionData> NewConnections;
	
	for (UEdGraphPin* Linked : Pin->LinkedTo)
	{
		if (Linked)
		{
			FPinConnectionData Conn;
			Conn.FromPinId = Pin->PinId;
			Conn.ToNodeId = Linked->GetOwningNode()->NodeGuid;
			Conn.ToPinId = Linked->PinId;

			NewConnections.Add(Conn);
		}
	}

	// Save the new connections
	SavedConnections = NewConnections;
}

FName UNarrativeGraphNodeBase::CreateCallableBindingName() const
{
	FName CallableBindingName(*FString::Printf(TEXT("On%sEventTriggers_%s"), *GetClass()->GetName(), *NodeGuid.ToString()));

	GetNarrativeNodeInfo()->Modify();
	GetNarrativeNodeInfo()->CallableBindingName = CallableBindingName;

	return CallableBindingName;
}

void UNarrativeGraphNodeBase::DestroyNode()
{
	const FScopedTransaction Transaction(NSLOCTEXT("Narrative", "DeleteNode", "Delete Node"));
	Modify();
	GetGraph()->Modify();

	for (UEdGraphPin * Pin : Pins)
	{
		for (UEdGraphPin* Linked : Pin->LinkedTo)
		{
			if (Linked)
			{
				FPinConnectionData Conn;
				Conn.FromPinId = Pin->PinId;
				Conn.ToNodeId = Linked->GetOwningNode()->NodeGuid;
				Conn.ToPinId = Linked->PinId;
				SavedConnections.Add(Conn);
			}
		}
	}

	Super::DestroyNode();
}



ECallableBindingType UNarrativeGraphNodeBase::GetCallableBindingType() const
{
 return UNarrativeNodeEventSignatures::Find(GetNarrativeNodeInfo()) ? ECallableBindingType::CBT_Event : ECallableBindingType::CBT_None;
}

void UNarrativeGraphNodeBase::CreateCallableBindingParameterPins(UK2Node_EditablePinBase* InNode)
{
 if (const auto* Signature = UNarrativeNodeEventSignatures::Find(GetNarrativeNodeInfo()))
 {
  for (TFieldIterator<FProperty> It(Signature); It && It->HasAnyPropertyFlags(CPF_Parm); ++It)
  {
   FEdGraphPinType Type;
   if (GetDefault<UEdGraphSchema_K2>()->ConvertPropertyToPinType(*It, Type))
   { FNarrativeEditorUtils::CreateUserDefinedPinFor(InNode, It->GetFName(), Type, EGPD_Output); }
  }
 }
}

FText UNarrativeGraphNodeBase::CreateCallableBindingComment() const
{
 const auto* Signature = UNarrativeNodeEventSignatures::Find(GetNarrativeNodeInfo());
 if (!Signature) { return Super::CreateCallableBindingComment(); }
 return Signature->GetToolTipText();
}
