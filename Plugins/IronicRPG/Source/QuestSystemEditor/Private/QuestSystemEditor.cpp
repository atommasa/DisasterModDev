// Copyright Ironic Studio. All Rights Reserved.
#include "Modules/ModuleManager.h"
#include "Assets/QuestAssetActions.h"
#include "Blueprints/QuestBlueprintCompiler.h"
#include "AssetToolsModule.h"
#include "EdGraphUtilities.h"
#include "Nodes/RPGGraphNodeStyle.h"
#include "Nodes/RPGGraphNodeKnot.h"
#include "QuestGraphSchema.h"
#include "QuestNodeInfo.h"
#include "QuestPlayDialogueDetails.h"
#include "PropertyEditorModule.h"
#include "Styling/SlateStyle.h"
#include "Styling/SlateStyleRegistry.h"
#include "Brushes/SlateImageBrush.h"
#include "Misc/Paths.h"

class SQuestGraphPin : public SRPGGraphPinBase
{
public:
	SLATE_BEGIN_ARGS(SQuestGraphPin) {}
	SLATE_END_ARGS()
	void Construct(const FArguments&, UEdGraphPin* Pin) { SRPGGraphPinBase::Construct(SRPGGraphPinBase::FArguments(), Pin); }
protected:
	virtual FSlateColor GetPinColor() const override { return FLinearColor::White; }
};

class FQuestPinFactory : public FGraphPanelPinFactory
{
public:
	virtual TSharedPtr<SGraphPin> CreatePin(UEdGraphPin* Pin) const override
	{
		if (Pin && Pin->GetOwningNode() && Pin->GetOwningNode()->GetSchema()->IsA<UQuestGraphSchema>())
		{
			if (Pin->GetOwningNode()->IsA<URPGGraphNodeKnot>()) { return SNew(SRPGNodeKnotPin, Pin); }
			if (Pin->PinType.PinSubCategory == TEXT("QuestGraphPin")) { return SNew(SQuestGraphPin, Pin); }
		}
		return nullptr;
	}
};

class FQuestSystemEditorModule : public IModuleInterface
{
public:
	virtual bool SupportsDynamicReloading() override { return false; }
	virtual void StartupModule() override
	{
		FModuleManager::LoadModuleChecked<IKismetCompilerInterface>(TEXT("KismetCompiler")).GetCompilers().Add(&Compiler);
		FKismetCompilerContext::RegisterCompilerForBP(UQuestBlueprint::StaticClass(),
			[](UBlueprint* Blueprint, FCompilerResultsLog& Log, const FKismetCompilerOptions& Options) -> TSharedPtr<FKismetCompilerContext>
			{ return MakeShared<FQuestCompilerContext>(Blueprint, Log, Options); });

		if (!GIsEditor) { return; }

		auto& Tools = FModuleManager::LoadModuleChecked<FAssetToolsModule>(TEXT("AssetTools")).Get();
		const auto Category = Tools.RegisterAdvancedAssetCategory(TEXT("QuestAssets"), NSLOCTEXT("QuestEditor", "Category", "Quest Assets"));
		Style = MakeShared<FSlateStyleSet>(TEXT("QuestSystemEditor"));
		Style->SetContentRoot(FPaths::ProjectPluginsDir() / TEXT("IronicRPG/Resources"));
		const FString IconPath = Style->RootToContentDir(TEXT("Icons/Quest"), TEXT(".svg"));
		Style->Set(TEXT("ClassIcon.Quest"), new FSlateVectorImageBrush(IconPath, FVector2D(16, 16)));
		Style->Set(TEXT("ClassIcon.QuestBlueprint"), new FSlateVectorImageBrush(IconPath, FVector2D(16, 16)));
		Style->Set(TEXT("ClassThumbnail.Quest"), new FSlateVectorImageBrush(IconPath, FVector2D(64, 64)));
		Style->Set(TEXT("ClassThumbnail.QuestBlueprint"), new FSlateVectorImageBrush(IconPath, FVector2D(64, 64)));
		FSlateStyleRegistry::RegisterSlateStyle(*Style);
		Actions = MakeShared<FQuestAssetActions>(Category);
		Tools.RegisterAssetTypeActions(Actions.ToSharedRef());
		Pins = MakeShared<FQuestPinFactory>();
		FEdGraphUtilities::RegisterVisualPinFactory(Pins);
		FModuleManager::LoadModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor"))
			.RegisterCustomClassLayout(UQuestPlayDialogueNodeInfo::StaticClass()->GetFName(),
				FOnGetDetailCustomizationInstance::CreateLambda([] { return MakeShared<FQuestPlayDialogueDetails>(); }));

	}
	virtual void ShutdownModule() override
	{
		if (auto* PropertyEditor = FModuleManager::GetModulePtr<FPropertyEditorModule>(TEXT("PropertyEditor")))
		{
			PropertyEditor->UnregisterCustomClassLayout(UQuestPlayDialogueNodeInfo::StaticClass()->GetFName());
		}
		if (Pins) { FEdGraphUtilities::UnregisterVisualPinFactory(Pins); }
		Pins.Reset();
		if (FModuleManager::Get().IsModuleLoaded(TEXT("AssetTools")) && Actions)
		{ FModuleManager::GetModuleChecked<FAssetToolsModule>(TEXT("AssetTools")).Get().UnregisterAssetTypeActions(Actions.ToSharedRef()); }
		Actions.Reset();
		if (Style) { FSlateStyleRegistry::UnRegisterSlateStyle(*Style); Style.Reset(); }
		if (FModuleManager::Get().IsModuleLoaded(TEXT("KismetCompiler")))
		{ FModuleManager::GetModuleChecked<IKismetCompilerInterface>(TEXT("KismetCompiler")).GetCompilers().Remove(&Compiler); }
	}

private:
	FQuestBlueprintCompiler Compiler;
	TSharedPtr<FQuestAssetActions> Actions;
	TSharedPtr<FSlateStyleSet> Style;
	TSharedPtr<FQuestPinFactory> Pins;
};
IMPLEMENT_MODULE(FQuestSystemEditorModule, QuestSystemEditor)
