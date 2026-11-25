// Copyright Epic Games, Inc. All Rights Reserved.

#include "NarrativeSystemEditor.h"
#include "ISequencerModule.h"
#include "Sequence/DialogueSubtitleTrackEditor.h"
#include "Sequence/DialogueSequenceSpeakerDetails.h"
#include "Sequence/DialogueSequenceSpeakerIdEditor.h"
#include "Narrative/DialogueSequenceSubtitle.h"
#include "Nodes/NarrativeCutsceneNodeInfo.h"
#include "Sequence/NarrativeMarkEditor.h"
#include "AssetToolsModule.h"
#include "Assets/NarrativeAssetAction.h"
#include "Interfaces/IPluginManager.h"
#include "EdGraphUtilities.h"
#include "KismetPins/SGraphPinColor.h"
#include "EdGraph/EdGraphPin.h"
#include "Framework/Commands/GenericCommands.h"
#include "KismetCompiler.h"
#include "NarrativeAsset.h"
#include "Blueprints/DialogueBlueprintCompiler.h"
#include "Blueprints/DialogueBlueprintGeneratedClass.h"
#include "KismetCompilerModule.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Narrative/Dialogue.h"
#include "Nodes/NarrativeNodeKnot.h"
#include "Nodes/RPGGraphNodeBase.h"
#include "Nodes/RPGGraphNodeKnot.h"
#include "DialogueTrigger.h"
#include "DialogueTriggerDetails.h"
#include "Editor.h"
#include "Engine/World.h"
#include "PropertyEditorModule.h"
#include "Misc/CoreDelegates.h"
#include "Containers/Ticker.h"
#include "UObject/UObjectIterator.h"
#include "IPropertyTypeCustomization.h"
#include "DetailWidgetRow.h"
#include "IDetailChildrenBuilder.h"
#include "IDetailPropertyRow.h"
#include "PropertyHandle.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Text/STextBlock.h"
#include "Narrative/DialogueCameraTypes.h"
#include "Nodes/NarrativeSetCameraNodeInfo.h"
#include "Nodes/NarrativeMoveSpeakerNodeInfo.h"
#include "Nodes/NarrativeInteractionModeNodeInfo.h"
#include "Nodes/NarrativeQTENodeInfo.h"
#include "PropertyRestriction.h"
#include "Narrative/DialogueAnimationTypes.h"
#include "Narrative/Sequence/NarrativeSequenceSpeakers.h"
#include "LevelSequence.h"
#include "MovieScene.h"

#define LOCTEXT_NAMESPACE "FNarrativeSystemEditorModule"

class FDialogueEnemyGroupBindingCustomization : public IPropertyTypeCustomization
{
public:
	static TSharedRef<IPropertyTypeCustomization> MakeInstance() { return MakeShared<FDialogueEnemyGroupBindingCustomization>(); }
	virtual void CustomizeHeader(TSharedRef<IPropertyHandle> Handle, FDetailWidgetRow& Row, IPropertyTypeCustomizationUtils&) override
	{ Row.NameContent()[Handle->CreatePropertyNameWidget()]; }
	virtual void CustomizeChildren(TSharedRef<IPropertyHandle> Handle, IDetailChildrenBuilder& Builder, IPropertyTypeCustomizationUtils&) override
	{
		TArray<UObject*> Objects;
		Handle->GetOuterObjects(Objects);
		TWeakObjectPtr<UNarrativeCutsceneNodeInfo> Info = Objects.Num() == 1 ? Cast<UNarrativeCutsceneNodeInfo>(Objects[0]) : nullptr;
		uint32 Count = 0;
		Handle->GetNumChildren(Count);
		for (uint32 Index = 0; Index < Count; ++Index)
		{
			const auto Child = Handle->GetChildHandle(Index);
			if (!Child.IsValid()) { continue; }
			auto& Row = Builder.AddProperty(Child.ToSharedRef());
			if (Child->GetProperty()->GetFName() != GET_MEMBER_NAME_CHECKED(FDialogueSequenceEnemyGroupBinding, BindingId)) { continue; }
			Row.CustomWidget().NameContent()[Child->CreatePropertyNameWidget()].ValueContent().MinDesiredWidth(200)
			[
				SNew(SComboButton).OnGetMenuContent_Lambda([Info, Child]() -> TSharedRef<SWidget>
				{
					FMenuBuilder Menu(true, nullptr);
					auto Add = [&Menu, Child](const FText& Label, FGuid Id)
					{
						Menu.AddMenuEntry(Label, FText::GetEmpty(), FSlateIcon(), FUIAction(FExecuteAction::CreateLambda([Child, Id]()
						{ if (Child->IsValidHandle()) { Child->SetValueFromFormattedString(Id.ToString()); } })));
					};
					Add(LOCTEXT("NoEnemySpawnable", "None"), {});
					if (Info.IsValid() && Info->Cutscene && Info->Cutscene->GetMovieScene())
					{
						const UMovieScene* Scene = Info->Cutscene->GetMovieScene();
						for (const auto& Binding : Scene->GetBindings())
						{
							if (UNarrativeSequenceSpeakers::IsSpawnable(Info->Cutscene, Binding.GetObjectGuid()))
							{ Add(Info->Cutscene->GetMovieScene()->GetObjectDisplayName(Binding.GetObjectGuid()), Binding.GetObjectGuid()); }
						}
					}
					return Menu.MakeWidget();
				}).ButtonContent()
				[
					SNew(STextBlock).Text_Lambda([Info, Child]()
					{
						FString Text;
						FGuid Id;
						Child->GetValueAsFormattedString(Text);
						if (FGuid::Parse(Text, Id) && Info.IsValid() && Info->Cutscene && Info->Cutscene->GetMovieScene())
						{
							if (Info->Cutscene->GetMovieScene()->FindBinding(Id)) { return Info->Cutscene->GetMovieScene()->GetObjectDisplayName(Id); }
						}
						return LOCTEXT("MissingEnemySpawnable", "None / Missing Spawnable");
					})
				]
			];
		}
	}
};

// Camera, animation, and movement targets share the dialogue-local speaker picker.
class FDialogueTargetCustomization : public IPropertyTypeCustomization
{
public:
	static TSharedRef<IPropertyTypeCustomization> MakeInstance() { return MakeShared<FDialogueTargetCustomization>(); }

	virtual void CustomizeHeader(TSharedRef<IPropertyHandle> Handle, FDetailWidgetRow& Row, IPropertyTypeCustomizationUtils&) override
	{
		Row.NameContent()[Handle->CreatePropertyNameWidget()];
	}

	virtual void CustomizeChildren(TSharedRef<IPropertyHandle> Handle, IDetailChildrenBuilder& Builder, IPropertyTypeCustomizationUtils&) override
	{
		TArray<UObject*> Objects;
		Handle->GetOuterObjects(Objects);
		const bool bSequenceExit = Objects.ContainsByPredicate([](const UObject* Object)
		{
			return Object && Object->IsA<UNarrativeCutsceneNodeInfo>();
		});
		const bool bExplicitCamera = Objects.ContainsByPredicate([](const UObject* Object)
		{
			return Object && Object->IsA<UNarrativeSetCameraNodeInfo>();
		}) || bSequenceExit;
		const bool bQTECamera = Objects.ContainsByPredicate([](const UObject* Object)
        { return Object && Object->IsA<UNarrativeQTENodeInfo>(); });
        UBlueprint* Blueprint = Objects.Num() == 1 && Objects[0] ? Objects[0]->GetTypedOuter<UBlueprint>() : nullptr;
		TWeakObjectPtr<UDialogue> Definition = Blueprint && Blueprint->GeneratedClass ? Cast<UDialogue>(Blueprint->GeneratedClass->GetDefaultObject()) : nullptr;
		uint32 Count = 0;
		Handle->GetNumChildren(Count);
		for (uint32 Index = 0; Index < Count; ++Index)
		{
			TSharedPtr<IPropertyHandle> Child = Handle->GetChildHandle(Index);
			if (!Child.IsValid()) { continue; }
			const FName PropertyName = Child->GetProperty()->GetFName();
			if (bSequenceExit && (PropertyName == GET_MEMBER_NAME_CHECKED(FDialogueCameraShot, bUseBlend) ||
				PropertyName == GET_MEMBER_NAME_CHECKED(FDialogueCameraShot, bOverrideBlendTime) ||
				PropertyName == GET_MEMBER_NAME_CHECKED(FDialogueCameraShot, BlendTime))) { continue; }
			if (bExplicitCamera || bQTECamera)
			{
				if (PropertyName == GET_MEMBER_NAME_CHECKED(FDialogueCameraShot, Mode) ||
					PropertyName == GET_MEMBER_NAME_CHECKED(FDialogueCameraShot, Target))
				{
					const auto Restriction = MakeShared<FPropertyRestriction>(
                        LOCTEXT("ExplicitCameraOnly", "This node requires Player or an explicit Speaker target."));
					if (PropertyName == GET_MEMBER_NAME_CHECKED(FDialogueCameraShot, Mode) && bExplicitCamera)
					{
						Restriction->AddHiddenValue(TEXT("Default"));
						Restriction->AddHiddenValue(TEXT("KeepCurrent"));
					}
					else if (PropertyName == GET_MEMBER_NAME_CHECKED(FDialogueCameraShot, Target))
                    { Restriction->AddHiddenValue(TEXT("CurrentSpeaker")); }
					Child->AddRestriction(Restriction);
				}
			}
			IDetailPropertyRow& Row = Builder.AddProperty(Child.ToSharedRef());
			if (!Definition.IsValid() || Child->GetProperty()->GetFName() != GET_MEMBER_NAME_CHECKED(FDialogueCameraShot, SpeakerGuid)) { continue; }
			Row.CustomWidget().NameContent()[Child->CreatePropertyNameWidget()]
			.ValueContent().MinDesiredWidth(200)
			[
				SNew(SComboButton)
				.OnGetMenuContent_Lambda([Definition, Child]() -> TSharedRef<SWidget>
				{
					FMenuBuilder Menu(true, nullptr);
					auto AddSpeaker = [&Menu, Child](const FText& Name, FGuid Id)
					{
						Menu.AddMenuEntry(Name, FText::GetEmpty(), FSlateIcon(), FUIAction(FExecuteAction::CreateLambda([Child, Id]()
						{
							if (Child->IsValidHandle()) { Child->SetValueFromFormattedString(Id.ToString()); }
						})));
					};
					AddSpeaker(LOCTEXT("NoCameraSpeaker", "None"), FGuid());
					if (Definition.IsValid())
					{
						for (const FSpeakerData& Speaker : Definition->Speakers)
						{
							if (Speaker.SpeakerGuid.IsValid()) { AddSpeaker(Speaker.GetSpeakerDisplayName(), Speaker.SpeakerGuid); }
						}
					}
					return Menu.MakeWidget();
				})
				.ButtonContent()
				[
					SNew(STextBlock).Text_Lambda([Definition, Child]()
					{
						FString Value;
						Child->GetValueAsFormattedString(Value);
						FGuid Id;
						if (Definition.IsValid() && FGuid::Parse(Value, Id))
						{
							for (const FSpeakerData& Speaker : Definition->Speakers)
							{
								if (Speaker.SpeakerGuid == Id)
								{
									return Speaker.SpeakerSource == ESpeakerSource::CharacterId ? FText::FromString(Speaker.SpeakerId.ToString()) : Speaker.SpeakerName;
								}
							}
						}
						return LOCTEXT("UnboundCameraSpeaker", "None / Missing Speaker");
					})
				]
			];
		}
	}
};

namespace DialogueTriggerEditor
{
	FTSTicker::FDelegateHandle RefreshHandle;

	void RefreshTriggers()
	{
		for (TObjectIterator<ADialogueTrigger> It; It; ++It)
		{
			if (IsValid(*It) && !It->IsTemplate() && !It->IsActorBeingDestroyed() && It->GetWorld() && It->GetWorld()->WorldType == EWorldType::Editor)
			{
				It->RefreshSpeakerBindings();
			}
		}
	}

	void QueueRefresh()
	{
		if (RefreshHandle.IsValid()) { return; }
		// Resolving speaker labels can load assets. Never do this inside a Blueprint compile callback.
		RefreshHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([](float)
		{
			RefreshTriggers();
			RefreshHandle.Reset();
			return false;
		}));
	}
}

/*
* This class is used to create a custom pin type for the Narrative System.
*/
class SNarrativeGraphPin : public SRPGGraphPinBase
{
public:
	SLATE_BEGIN_ARGS(SNarrativeGraphPin) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, UEdGraphPin* InPin)
	{
		SRPGGraphPinBase::Construct(SRPGGraphPinBase::FArguments(), InPin);
	}

protected:
	virtual FSlateColor GetPinColor() const override
	{
		return FSlateColor(FLinearColor(1.0f, 1.0f, 1.0f));
	}
};

class SNarrativeStartGraphPin : public SRPGGraphPinBase
{
public:
	SLATE_BEGIN_ARGS(SNarrativeStartGraphPin) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, UEdGraphPin* InPin)
	{
		SRPGGraphPinBase::Construct(SRPGGraphPinBase::FArguments(), InPin);
	}

protected:
	virtual FSlateColor GetPinColor() const override
	{
		return FSlateColor(FLinearColor(1.0f, 1.0f, 1.0f));
	}
};

struct FNarrativePinFactory : public FGraphPanelPinFactory
{
public:
	virtual ~FNarrativePinFactory() {}
	virtual TSharedPtr<SGraphPin> CreatePin(UEdGraphPin* Pin) const override
	{
		if (Pin->GetOwningNode() && Pin->GetOwningNode()->IsA<URPGGraphNodeKnot>())
		{
			return SNew(SRPGNodeKnotPin, Pin);
		}
		else if (UNarrativeGraphNodeBase::PinNane == Pin->PinType.PinSubCategory || URPGGraphNodeBase::PinName == Pin->PinType.PinSubCategory)
		{
			return SNew(SNarrativeGraphPin, Pin);
		}
		else if (FName(TEXT("StartPin")) == Pin->PinType.PinSubCategory)
		{
			return SNew(SNarrativeStartGraphPin, Pin);
		}

		return nullptr;
	}
};

void FNarrativeSystemEditorModule::StartupModule()
{
	// Register custom Blueprint compiler for DialogueBlueprint
	FModuleManager::LoadModuleChecked<IKismetCompilerInterface>("KismetCompiler");
	FKismetCompilerContext::RegisterCompilerForBP(
		UDialogueBlueprint::StaticClass(),
		[](UBlueprint* Blueprint, FCompilerResultsLog& InMessageLog, const FKismetCompilerOptions& InCompileOptions) -> TSharedPtr<FKismetCompilerContext>
		{
			return MakeShareable(new FDialogueCompilerContext(CastChecked<UDialogueBlueprint>(Blueprint), InMessageLog, InCompileOptions));
		}
	);

	if (!GIsEditor) { return; }

	FNarrativeMarkEditor::RegisterMarkDetails();
	SubtitleTrackEditorHandle = FModuleManager::LoadModuleChecked<ISequencerModule>(TEXT("Sequencer"))
		.RegisterTrackEditor(FOnCreateTrackEditor::CreateStatic(&FDialogueSubtitleTrackEditor::Create));
	NarrativeMarkEditorHandle = FModuleManager::LoadModuleChecked<ISequencerModule>(TEXT("Sequencer"))
		.RegisterTrackEditor(FOnCreateTrackEditor::CreateStatic(&FNarrativeMarkEditor::Create));
	FPropertyEditorModule& PropertyEditor = FModuleManager::LoadModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor"));
	PropertyEditor.RegisterCustomPropertyTypeLayout(FDialogueAnimationSettings::StaticStruct()->GetFName(),
		FOnGetPropertyTypeCustomizationInstance::CreateStatic(&FDialogueTargetCustomization::MakeInstance));
	PropertyEditor.RegisterCustomPropertyTypeLayout(FDialogueCameraShot::StaticStruct()->GetFName(),
		FOnGetPropertyTypeCustomizationInstance::CreateStatic(&FDialogueTargetCustomization::MakeInstance));
	PropertyEditor.RegisterCustomPropertyTypeLayout(FDialogueSpeakerMoveSettings::StaticStruct()->GetFName(),
		FOnGetPropertyTypeCustomizationInstance::CreateStatic(&FDialogueTargetCustomization::MakeInstance));
	PropertyEditor.RegisterCustomPropertyTypeLayout(FDialogueStoryModeParticipant::StaticStruct()->GetFName(),
		FOnGetPropertyTypeCustomizationInstance::CreateStatic(&FDialogueTargetCustomization::MakeInstance));
	PropertyEditor.RegisterCustomPropertyTypeLayout(FDialogueSequenceEnemyGroupBinding::StaticStruct()->GetFName(),
		FOnGetPropertyTypeCustomizationInstance::CreateStatic(&FDialogueEnemyGroupBindingCustomization::MakeInstance));
	PropertyEditor.RegisterCustomClassLayout(UNarrativeCutsceneNodeInfo::StaticClass()->GetFName(),
		FOnGetDetailCustomizationInstance::CreateStatic(&FDialogueSequenceSpeakerDetails::MakeInstance));
	PropertyEditor.RegisterCustomPropertyTypeLayout(FDialogueSequenceSubtitle::StaticStruct()->GetFName(),
		FOnGetPropertyTypeCustomizationInstance::CreateStatic(&FDialogueSequenceSubtitleDetails::MakeInstance));
	PropertyEditor.RegisterCustomClassLayout(ADialogueTrigger::StaticClass()->GetFName(),
		FOnGetDetailCustomizationInstance::CreateStatic(&FDialogueTriggerDetails::MakeInstance));
	PropertyEditor.FindOrCreateSection(ADialogueTrigger::StaticClass()->GetFName(), TEXT("Dialogue"), LOCTEXT("DialogueSection", "Dialogue"))
		->AddCategory(TEXT("Dialogue"));
	DialoguePropertyChangedHandle = FCoreUObjectDelegates::OnObjectPropertyChanged.AddLambda([](UObject* Object, FPropertyChangedEvent& Event)
	{
		if (IsValid(Object) && Object->IsA<UDialogue>() && Object->IsTemplate()) { DialogueTriggerEditor::QueueRefresh(); }
	});
	RegisterDialogueCompileListener();
	DialogueEngineInitHandle = FCoreDelegates::GetOnPostEngineInit().AddRaw(this, &FNarrativeSystemEditorModule::RegisterDialogueCompileListener);
	// Register asset category and asset actions
	IAssetTools& AssetTools = IAssetTools::Get();
	EAssetTypeCategories::Type AssetType = AssetTools.RegisterAdvancedAssetCategory(
		TEXT("DialogueAssets"), LOCTEXT("DialogueAssetCategory", "Dialogue"));
	TSharedPtr<NarrativeAssetAction> AssetAction = MakeShareable(new NarrativeAssetAction(AssetType));
	AssetTools.RegisterAssetTypeActions(AssetAction.ToSharedRef());

	// Register generic editor commands
	FGenericCommands::Register();

	// Initialize and register the custom StyleSet
	FNarrativeSystemEditorStyleSet& StyleSet = FNarrativeSystemEditorStyleSet::Get();

	// Register custom pin factory
	_PinFactory = MakeShareable(new FNarrativePinFactory());
	FEdGraphUtilities::RegisterVisualPinFactory(_PinFactory);

}

void FNarrativeSystemEditorModule::RegisterDialogueCompileListener()
{
	if (GEditor && !DialogueCompiledHandle.IsValid())
	{
		DialogueCompiledHandle = GEditor->OnBlueprintCompiled().AddLambda([]() { DialogueTriggerEditor::QueueRefresh(); });
	}
}

void FNarrativeSystemEditorModule::ShutdownModule()
{
	if (!GIsEditor) { return; }

	FNarrativeMarkEditor::UnregisterMarkDetails();
	if (auto* Sequencer = FModuleManager::GetModulePtr<ISequencerModule>(TEXT("Sequencer")))
	{
		Sequencer->UnRegisterTrackEditor(SubtitleTrackEditorHandle);
		Sequencer->UnRegisterTrackEditor(NarrativeMarkEditorHandle);
	}
	FTSTicker::RemoveTicker(DialogueTriggerEditor::RefreshHandle);
	DialogueTriggerEditor::RefreshHandle.Reset();
	FCoreDelegates::GetOnPostEngineInit().Remove(DialogueEngineInitHandle);
	FCoreUObjectDelegates::OnObjectPropertyChanged.Remove(DialoguePropertyChangedHandle);
	if (GEditor) { GEditor->OnBlueprintCompiled().Remove(DialogueCompiledHandle); }
	if (FPropertyEditorModule* PropertyEditor = FModuleManager::GetModulePtr<FPropertyEditorModule>(TEXT("PropertyEditor")))
	{
		PropertyEditor->RemoveSection(ADialogueTrigger::StaticClass()->GetFName(), TEXT("Dialogue"));
		PropertyEditor->UnregisterCustomClassLayout(UNarrativeCutsceneNodeInfo::StaticClass()->GetFName());
		PropertyEditor->UnregisterCustomPropertyTypeLayout(FDialogueSequenceSubtitle::StaticStruct()->GetFName());
		PropertyEditor->UnregisterCustomClassLayout(ADialogueTrigger::StaticClass()->GetFName());
		PropertyEditor->UnregisterCustomPropertyTypeLayout(FDialogueAnimationSettings::StaticStruct()->GetFName());
		PropertyEditor->UnregisterCustomPropertyTypeLayout(FDialogueCameraShot::StaticStruct()->GetFName());
		PropertyEditor->UnregisterCustomPropertyTypeLayout(FDialogueSpeakerMoveSettings::StaticStruct()->GetFName());
		PropertyEditor->UnregisterCustomPropertyTypeLayout(FDialogueStoryModeParticipant::StaticStruct()->GetFName());
		PropertyEditor->UnregisterCustomPropertyTypeLayout(FDialogueSequenceEnemyGroupBinding::StaticStruct()->GetFName());
	}
	// This function may be called during shutdown to clean up your module.  For modules that support dynamic reloading,
	// we call this function before unloading the module.

	FGenericCommands::Unregister();

	// Unregister style
	if (_StyleSet.IsValid())
	{
		FSlateStyleRegistry::UnRegisterSlateStyle(*_StyleSet);

		ensure(_StyleSet.IsUnique());
		_StyleSet.Reset();
	}

	if (_PinFactory.IsValid())
	{
		FEdGraphUtilities::UnregisterVisualPinFactory(_PinFactory);
		_PinFactory.Reset();
	}
}

#undef LOCTEXT_NAMESPACE
	
IMPLEMENT_MODULE(FNarrativeSystemEditorModule, NarrativeSystemEditor)
