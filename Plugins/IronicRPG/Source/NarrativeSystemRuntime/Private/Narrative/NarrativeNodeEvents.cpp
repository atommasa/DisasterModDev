// Copyright Ironic Studio. All Rights Reserved.
#include "Narrative/NarrativeNodeEvents.h"
#include "NarrativeSystemComponent.h"
#include "Narrative/Dialogue.h"
#include "Nodes/NarrativeQTENodeInfo.h"
#include "Nodes/NarrativeShowUINodeInfo.h"
#include "Nodes/NarrativeSetVariablesNodeInfo.h"
#include "Nodes/NarrativeSetCameraNodeInfo.h"
#include "Nodes/NarrativeInteractionModeNodeInfo.h"
#include "Nodes/NarrativeFadeNodeInfo.h"
#include "Nodes/NarrativeCutsceneNodeInfo.h"
#include "UObject/StructOnScope.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"

UFunction* UNarrativeNodeEventSignatures::Find(const UNarrativeNodeInfo* Info)
{
 if (!Info) { return nullptr; }
 FName Name;
 if (Info->IsA<UNarrativeQTENodeInfo>()) { Name = GET_FUNCTION_NAME_CHECKED(UNarrativeNodeEventSignatures, QTEResolved); }
 else if (Info->IsA<UNarrativeShowUINodeInfo>()) { Name = GET_FUNCTION_NAME_CHECKED(UNarrativeNodeEventSignatures, PresentationFinished); }
 else if (Info->IsA<UNarrativeSetVariablesNodeInfo>()) { Name = GET_FUNCTION_NAME_CHECKED(UNarrativeNodeEventSignatures, VariablesApplied); }
 else if (Info->IsA<UNarrativeSetCameraNodeInfo>()) { Name = GET_FUNCTION_NAME_CHECKED(UNarrativeNodeEventSignatures, CameraApplied); }
 else if (Info->IsA<UNarrativeInteractionModeNodeInfo>()) { Name = GET_FUNCTION_NAME_CHECKED(UNarrativeNodeEventSignatures, InteractionModeApplied); }
 else if (Info->IsA<UNarrativeFadeNodeInfo>()) { Name = GET_FUNCTION_NAME_CHECKED(UNarrativeNodeEventSignatures, FadeFinished); }
 else if (Info->IsA<UNarrativeCutsceneNodeInfo>()) { Name = GET_FUNCTION_NAME_CHECKED(UNarrativeNodeEventSignatures, SequenceEvent); }
 return Name.IsNone() ? nullptr : StaticClass()->FindFunctionByName(Name);
}

bool UNarrativeNodeEventSignatures::Matches(const UFunction* Function, const UFunction* Signature)
{
 if (!Function || !Signature || Function->NumParms != Signature->NumParms) { return false; }
 for (TFieldIterator<FProperty> It(Signature); It && It->HasAnyPropertyFlags(CPF_Parm); ++It)
 {
  const auto* Parameter = FindFProperty<FProperty>(Function, It->GetFName());
  if (!Parameter || !Parameter->HasAnyPropertyFlags(CPF_Parm) ||
   Parameter->HasAnyPropertyFlags(CPF_OutParm | CPF_ReturnParm | CPF_ReferenceParm)) { return false; }
  if (!Parameter->SameType(*It))
  {
   auto EnumType = [](const FProperty* Property) -> const UEnum*
   {
    if (const auto* Enum = CastField<FEnumProperty>(Property)) { return Enum->GetEnum(); }
    if (const auto* Byte = CastField<FByteProperty>(Property)) { return Byte->Enum; }
    return nullptr;
   };
   if (!Parameter || Parameter->HasAnyPropertyFlags(CPF_OutParm | CPF_ReturnParm | CPF_ReferenceParm) ||
    !EnumType(Parameter) || EnumType(Parameter) != EnumType(*It)) { return false; }
  }
 }
 return true;
}

bool UNarrativeSystemComponent::NotifyNodeEvent(UNarrativeNodeInfo* Info, const FNarrativeNodeEventData& Data)
{
 if (!Info || !ActiveDialogue || bEndingPlay) { return false; }
 UFunction* Function = ActiveDialogue->FindFunction(Info->CallableBindingName);
 if (!Function) { return true; }
 if (!UNarrativeNodeEventSignatures::Matches(Function, UNarrativeNodeEventSignatures::Find(Info)))
 {
  const FString Diagnostic = FString::Printf(
   TEXT("Node notification %s has an incompatible parameter signature."), *Info->CallableBindingName.ToString());
  if (!bFinishing) { Finish(ENarrativeEndReason::Failed, Diagnostic); }
  else { LastDiagnostic = Diagnostic; }
  return false;
 }
 TStrongObjectPtr<UNarrativeSystemComponent> Self(this);
 TStrongObjectPtr<UDialogue> Session(ActiveDialogue);
 TStrongObjectPtr<UNarrativeNodeInfo> Source(Info);
 FStructOnScope Parameters(Function);
 for (TFieldIterator<FProperty> It(Function); It && It->HasAnyPropertyFlags(CPF_Parm); ++It)
 {
  void* Value = It->ContainerPtrToValuePtr<void>(Parameters.GetStructMemory());
  const FName Name = It->GetFName();
  if (auto* Bool = CastField<FBoolProperty>(*It)) { Bool->SetPropertyValue(Value, Data.QTEResult == ENarrativeQTEResult::Success); }
  else if (auto* NameProperty = CastField<FNameProperty>(*It)) { NameProperty->SetPropertyValue(Value, Data.MarkID); }
  else
  {
   uint64 Number = 0;
   if (Name == TEXT("Result"))
   {
    if (Info->IsA<UNarrativeShowUINodeInfo>()) { Number = uint64(Data.UIResult); }
    else { Number = Info->IsA<UNarrativeQTENodeInfo>() ? uint64(Data.QTEResult) : uint64(Data.FadeResult); }
   }
   else if (Name == TEXT("PreviousMode")) { Number = uint64(Data.PreviousMode); }
   else if (Name == TEXT("NewMode")) { Number = uint64(Data.NewMode); }
   else if (Name == TEXT("EventType")) { Number = uint64(Data.EventType); }
   if (auto* Enum = CastField<FEnumProperty>(*It)) { Enum->GetUnderlyingProperty()->SetIntPropertyValue(Value, Number); }
   else if (auto* Byte = CastField<FByteProperty>(*It)) { Byte->SetPropertyValue(Value, uint8(Number)); }
  }
 }
 const uint64 Expected = Generation;
 TGuardValue<bool> Guard(bPumping, true);
 TGuardValue<bool> Notifying(bNotifyingNodeEvent, true);
 Session->ProcessEvent(Function, Parameters.GetStructMemory());
 return ActiveDialogue == Session.Get() && Expected == Generation;
}
