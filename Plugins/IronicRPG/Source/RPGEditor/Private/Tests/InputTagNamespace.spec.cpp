// Copyright Ironic Studio. All Rights Reserved.
#if WITH_DEV_AUTOMATION_TESTS
#include "Input/NativeInputTags.h"
#include "GameplayTagContainer.h"
#include "Engine/Blueprint.h"
#include "EdGraph/EdGraphNode.h"
#include "EdGraph/EdGraphPin.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "StructUtils/InstancedStruct.h"
#include "UObject/UObjectHash.h"
#include "UObject/UnrealType.h"
#include "Misc/AutomationTest.h"

namespace InputTagAssetTests
{
 struct FReport
 {
  int32 InputTags = 0;
  int32 LegacyTags = 0;
  int32 LegacyPins = 0;
  TArray<FString> Errors;
 };
 const TArray<FString> Assets = { TEXT("/Game/BP_Controller.BP_Controller"),
  TEXT("/Game/Abilities/GameplayAbilities/GA_Test.GA_Test"), TEXT("/Game/DataAssets/Character/DA_Atom.DA_Atom"),
  TEXT("/Game/DataAssets/Character/DA_Galaxy.DA_Galaxy"), TEXT("/Game/DataAssets/Character/DA_Optics.DA_Optics") };
 void Tag(const FGameplayTag& Value, const FString& Path, FReport& Report)
 {
  const FString Name = Value.ToString();
  if (Name == TEXT("Input") || Name.StartsWith(TEXT("Input.")))
  {
   ++Report.InputTags;
   if (FGameplayTag::RequestGameplayTag(Value.GetTagName(), false) != Value) { Report.Errors.Add(Path + TEXT(": unregistered ") + Name); }
  }
  else if (Name == TEXT("Ability.Input") || Name.StartsWith(TEXT("Ability.Input.")))
  {
   ++Report.LegacyTags;
   Report.Errors.Add(Path + TEXT(": ") + Name);
  }
 }
 void Value(FProperty* Property, const void* Data, const FString& Path, FReport& Report);
 void Struct(const UStruct* Type, const void* Data, const FString& Path, FReport& Report)
 {
  for (TFieldIterator<FProperty> It(Type); It; ++It)
  {
   if (It->HasAnyPropertyFlags(CPF_Transient | CPF_Deprecated)) { continue; }
   for (int32 Index = 0; Index < It->ArrayDim; ++Index)
   { Value(*It, It->ContainerPtrToValuePtr<void>(Data, Index), Path + TEXT(".") + It->GetName(), Report); }
  }
 }
 void Value(FProperty* Property, const void* Data, const FString& Path, FReport& Report)
 {
  if (const auto* Item = CastField<FStructProperty>(Property))
  {
   if (Item->Struct == FGameplayTag::StaticStruct()) { Tag(*static_cast<const FGameplayTag*>(Data), Path, Report); }
   else if (Item->Struct == FGameplayTagContainer::StaticStruct())
   { for (const auto& Entry : *static_cast<const FGameplayTagContainer*>(Data)) { Tag(Entry, Path, Report); } }
   else if (Item->Struct == FGameplayTagQuery::StaticStruct())
   { for (const auto& Entry : static_cast<const FGameplayTagQuery*>(Data)->GetGameplayTagArray()) { Tag(Entry, Path, Report); } }
   else if (Item->Struct == FInstancedStruct::StaticStruct())
   {
    const auto* Instance = static_cast<const FInstancedStruct*>(Data);
    if (Instance->IsValid()) { Struct(Instance->GetScriptStruct(), Instance->GetMemory(), Path, Report); }
   }
   else { Struct(Item->Struct, Data, Path, Report); }
  }
  else if (const auto* Array = CastField<FArrayProperty>(Property))
  {
   FScriptArrayHelper Items(Array, Data);
   for (int32 Index = 0; Index < Items.Num(); ++Index) { Value(Array->Inner, Items.GetRawPtr(Index), Path, Report); }
  }
  else if (const auto* Map = CastField<FMapProperty>(Property))
  {
   FScriptMapHelper Items(Map, Data);
   for (int32 Index = 0; Index < Items.GetMaxIndex(); ++Index)
   {
    if (!Items.IsValidIndex(Index)) { continue; }
    Value(Map->KeyProp, Items.GetKeyPtr(Index), Path + TEXT("[key]"), Report);
    Value(Map->ValueProp, Items.GetValuePtr(Index), Path, Report);
   }
  }
  else if (const auto* Set = CastField<FSetProperty>(Property))
  {
   FScriptSetHelper Items(Set, Data);
   for (int32 Index = 0; Index < Items.GetMaxIndex(); ++Index)
   { if (Items.IsValidIndex(Index)) { Value(Set->ElementProp, Items.GetElementPtr(Index), Path, Report); } }
  }
 }
 void Package(UObject* Asset, FReport& Report)
 {
  TArray<UObject*> Objects;
  GetObjectsWithPackage(Asset->GetPackage(), Objects);
  for (const auto* Object : Objects)
  {
   if (!IsValid(Object) || Object->HasAnyFlags(RF_Transient)) { continue; }
   Struct(Object->GetClass(), Object, Object->GetPathName(), Report);
   const auto* Node = Cast<UEdGraphNode>(Object);
   if (!Node) { continue; }
   for (const auto* Pin : Node->Pins)
   {
    if (Pin && Pin->DefaultValue.Contains(TEXT("Ability.Input")))
    {
     ++Report.LegacyPins;
     Report.Errors.Add(Node->GetPathName() + TEXT(": legacy pin ") + Pin->PinName.ToString());
    }
   }
  }
 }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FInputTagAuthoredAssets, "IronicRPG.RPGEditor.InputTagNamespace.AuthoredAssets",
 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FInputTagAuthoredAssets::RunTest(const FString&)
{
 InputTagAssetTests::FReport Report;
 for (const auto& Path : InputTagAssetTests::Assets)
 {
  auto* Asset = LoadObject<UObject>(nullptr, *Path);
  if (!TestNotNull(TEXT("Migrated asset loads"), Asset)) { continue; }
  if (auto* Blueprint = Cast<UBlueprint>(Asset))
  {
   FKismetEditorUtilities::CompileBlueprint(Blueprint, EBlueprintCompileOptions::SkipGarbageCollection);
   TestTrue(TEXT("Migrated Blueprint compiles"), Blueprint->Status != BS_Error);
   if (Blueprint->GeneratedClass) { Blueprint->GeneratedClass->GetDefaultObject(); }
  }
  InputTagAssetTests::Package(Asset, Report);
 }
 for (const auto& Error : Report.Errors) { AddError(Error); }
 TestEqual(TEXT("No serialized tag values or query entries remain in the old namespace"), Report.LegacyTags, 0);
 TestEqual(TEXT("Blueprint pin literals are migrated"), Report.LegacyPins, 0);
 TestTrue(TEXT("Real authored neutral input tags were inspected"), Report.InputTags > 0);
 return true;
}
#endif
