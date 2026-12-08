// Copyright Ironic Studio. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "Characters/Attributes/CombatAttributeSet.h"
#include "Characters/Attributes/LevelAttributeSet.h"
#include "Characters/CharacterAsset.h"
#include "Editor.h"
#include "IDetailTreeNode.h"
#include "IPropertyRowGenerator.h"
#include "Misc/AutomationTest.h"
#include "PropertyEditorModule.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableText.h"
#include "Widgets/Text/STextBlock.h"

namespace CharacterAttributeAuthoring
{
	TSharedPtr<SWidget> FindAttributeRow(const TArray<TSharedRef<IDetailTreeNode>>& Nodes, const FString& AttributeName)
	{
		for (const TSharedRef<IDetailTreeNode>& Node : Nodes)
		{
			const FNodeWidgets Widgets = Node->CreateNodeWidgets();
			if (Widgets.NameWidget && Widgets.NameWidget->GetType() == TEXT("STextBlock")
				&& StaticCastSharedPtr<STextBlock>(Widgets.NameWidget)->GetText().ToString() == AttributeName)
			{
				return Widgets.ValueWidget;
			}

			TArray<TSharedRef<IDetailTreeNode>> Children;
			Node->GetChildren(Children, true);
			if (const TSharedPtr<SWidget> Row = FindAttributeRow(Children, AttributeName))
			{
				return Row;
			}
		}
		return nullptr;
	}

	TSharedPtr<SWidget> FindWidget(const TSharedPtr<SWidget>& Widget, FName Type)
	{
		if (!Widget) { return nullptr; }
		if (Widget->GetType() == Type) { return Widget; }

		FChildren* Children = Widget->GetChildren();
		for (int32 Index = 0; Children && Index < Children->Num(); ++Index)
		{
			if (const TSharedPtr<SWidget> Found = FindWidget(Children->GetChildAt(Index), Type))
			{
				return Found;
			}
		}
		return nullptr;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCharacterAttributeAuthoringClampTest, "IronicRPG.Character.Editor.AttributeClamp",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCharacterAttributeAuthoringClampTest::RunTest(const FString&)
{
	using namespace CharacterAttributeAuthoring;

	TStrongObjectPtr<UCharacterAsset> First(NewObject<UCharacterAsset>(GetTransientPackage(), NAME_None, RF_Transactional));
	TStrongObjectPtr<UCharacterAsset> Second(NewObject<UCharacterAsset>(GetTransientPackage(), NAME_None, RF_Transactional));
	const FStructProperty* DefaultData = FindFProperty<FStructProperty>(UCharacterAsset::StaticClass(), TEXT("DefaultData"));
	if (!TestNotNull(TEXT("Character assets expose DefaultData"), DefaultData)) { return false; }
	auto& FirstAttributes = DefaultData->ContainerPtrToValuePtr<FCharacterSaveData>(First.Get())->Attributes;
	auto& SecondAttributes = DefaultData->ContainerPtrToValuePtr<FCharacterSaveData>(Second.Get())->Attributes;
	const FGameplayAttribute Health = UCombatAttributeSet::GetHealthAttribute();
	const FGameplayAttribute MaxHealth = UCombatAttributeSet::GetMaxHealthAttribute();
	const FGameplayAttribute Exp = ULevelAttributeSet::GetCurrentExpAttribute();
	const FGameplayAttribute ExpToNextLevel = ULevelAttributeSet::GetExpToNextLevelAttribute();
	FirstAttributes.Add(Health, 25.0f);
	FirstAttributes.Add(MaxHealth, 100.0f);
	SecondAttributes.Add(Health, 30.0f);
	SecondAttributes.Add(MaxHealth, 200.0f);
	FirstAttributes.Add(Exp, 10.0f);
	FirstAttributes.Add(ExpToNextLevel, 100.0f);

	const TSharedRef<IPropertyRowGenerator> Rows = FModuleManager::LoadModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor"))
		.CreatePropertyRowGenerator(FPropertyRowGeneratorArgs());
	Rows->SetObjects({ First.Get(), Second.Get() });
	const TSharedPtr<SWidget> HealthRow = FindAttributeRow(Rows->GetRootTreeNodes(), Health.GetName());
	const TSharedPtr<SWidget> MaxHealthRow = FindAttributeRow(Rows->GetRootTreeNodes(), MaxHealth.GetName());
	const auto HealthText = StaticCastSharedPtr<SEditableText>(FindWidget(HealthRow, TEXT("SEditableText")));
	const auto MaxHealthText = StaticCastSharedPtr<SEditableText>(FindWidget(MaxHealthRow, TEXT("SEditableText")));
	const auto ExpLimitText = StaticCastSharedPtr<SEditableText>(
		FindWidget(FindAttributeRow(Rows->GetRootTreeNodes(), ExpToNextLevel.GetName()), TEXT("SEditableText")));
	if (!TestTrue(TEXT("The customized Details rows expose numeric inputs"), HealthText && MaxHealthText && ExpLimitText)) { return false; }
	const auto FillHealthButton = StaticCastSharedPtr<SButton>(FindWidget(HealthRow, TEXT("SButton")));
	if (!TestTrue(TEXT("Health has a set-to-max button"), FillHealthButton.IsValid())) { return false; }
	TestFalse(TEXT("MaxHealth has no set-to-max button"), FindWidget(MaxHealthRow, TEXT("SButton")).IsValid());

	ISlateEditableTextWidget& MaxHealthEditor = *MaxHealthText;
	MaxHealthEditor.OnTextCommitted(FText::FromString(TEXT("100")), ETextCommit::OnUserMovedFocus);
	TestEqual(TEXT("Leaving an untouched max field preserves Health"), FirstAttributes.FindRef(Health), 25.0f);
	TestEqual(TEXT("Leaving an untouched max field preserves the other selection's max"), SecondAttributes.FindRef(MaxHealth), 200.0f);

	FillHealthButton->SimulateClick();
	TestEqual(TEXT("The button fills Health to the first max"), FirstAttributes.FindRef(Health), 100.0f);
	TestEqual(TEXT("The button fills Health to the second max"), SecondAttributes.FindRef(Health), 200.0f);
	TestEqual(TEXT("Filling Health preserves the first max"), FirstAttributes.FindRef(MaxHealth), 100.0f);
	TestEqual(TEXT("Filling Health preserves the second max"), SecondAttributes.FindRef(MaxHealth), 200.0f);
	GEditor->UndoTransaction();
	TestEqual(TEXT("One Undo restores the first selected Health"), FirstAttributes.FindRef(Health), 25.0f);
	TestEqual(TEXT("The same Undo restores the second selected Health"), SecondAttributes.FindRef(Health), 30.0f);

	ISlateEditableTextWidget& HealthEditor = *HealthText;
	const FText RaisedHealth = FText::FromString(TEXT("150"));
	HealthEditor.OnTextChanged(RaisedHealth);
	HealthEditor.OnTextCommitted(RaisedHealth, ETextCommit::OnUserMovedFocus);
	TestEqual(TEXT("Health retains the value above the first max"), FirstAttributes.FindRef(Health), 150.0f);
	TestEqual(TEXT("Health raises the first max"), FirstAttributes.FindRef(MaxHealth), 150.0f);
	TestEqual(TEXT("Health is set on the second selection too"), SecondAttributes.FindRef(Health), 150.0f);
	TestEqual(TEXT("Health below the second max leaves it alone"), SecondAttributes.FindRef(MaxHealth), 200.0f);

	GEditor->UndoTransaction();
	TestEqual(TEXT("One Undo restores Health"), FirstAttributes.FindRef(Health), 25.0f);
	TestEqual(TEXT("The same Undo restores MaxHealth"), FirstAttributes.FindRef(MaxHealth), 100.0f);
	GEditor->RedoTransaction();
	TestEqual(TEXT("One Redo restores the Health edit"), FirstAttributes.FindRef(Health), 150.0f);
	TestEqual(TEXT("The same Redo restores MaxHealth"), FirstAttributes.FindRef(MaxHealth), 150.0f);

	HealthEditor.OnTextCommitted(FText::FromString(TEXT("150")), ETextCommit::OnEnter);
	TestEqual(TEXT("Health equal to MaxHealth keeps the max"), FirstAttributes.FindRef(MaxHealth), 150.0f);

	MaxHealthEditor.OnTextCommitted(FText::FromString(TEXT("220")), ETextCommit::OnEnter);
	TestEqual(TEXT("Raising MaxHealth fills Health"), FirstAttributes.FindRef(Health), 220.0f);
	TestEqual(TEXT("The MaxHealth edit sets the max"), FirstAttributes.FindRef(MaxHealth), 220.0f);
	MaxHealthEditor.OnTextCommitted(FText::FromString(TEXT("90")), ETextCommit::OnEnter);
	TestEqual(TEXT("Lowering MaxHealth sets Health to the new max"), FirstAttributes.FindRef(Health), 90.0f);
	TestEqual(TEXT("Health is synced for the other selection too"), SecondAttributes.FindRef(Health), 90.0f);
	TestEqual(TEXT("The lower MaxHealth is stored"), FirstAttributes.FindRef(MaxHealth), 90.0f);

	ISlateEditableTextWidget& ExpLimitEditor = *ExpLimitText;
	ExpLimitEditor.OnTextCommitted(FText::FromString(TEXT("80")), ETextCommit::OnEnter);
	TestEqual(TEXT("The existing experience clamp pair uses the same behavior"), FirstAttributes.FindRef(Exp), 80.0f);
	TestEqual(TEXT("Editing experience leaves Health alone"), FirstAttributes.FindRef(Health), 90.0f);
	return true;
}

#endif
