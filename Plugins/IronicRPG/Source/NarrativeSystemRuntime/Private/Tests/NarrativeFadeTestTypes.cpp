// Copyright Ironic Studio. All Rights Reserved.

#include "Tests/NarrativeRuntimeTestTypes.h"
#include "Animation/WidgetAnimation.h"
#include "Animation/WidgetAnimationState.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Image.h"
#include "MovieScene.h"
#include "Tracks/MovieSceneFloatTrack.h"
#include "Sections/MovieSceneFloatSection.h"
#include "GameFramework/PlayerController.h"

void UNarrativeFadeTestWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	WidgetTree->RootWidget = WidgetTree->ConstructWidget<UImage>();
	auto Create = [this](float From, float To)
	{
		auto* Animation = NewObject<UWidgetAnimation>(this);
		Animation->MovieScene = NewObject<UMovieScene>(Animation);
		UMovieScene* Scene = Animation->MovieScene;
		Scene->SetTickResolutionDirectly(FFrameRate(30, 1));
		Scene->SetDisplayRate(FFrameRate(30, 1));
		// Nonzero animation origins exercise absolute seek and stop/finish classification.
		Scene->SetPlaybackRange(15, 31);
		const FGuid Id = Scene->AddPossessable(TEXT("TransitionRoot"), UUserWidget::StaticClass());
		auto* Track = Scene->AddTrack<UMovieSceneFloatTrack>(Id);
		Track->SetPropertyNameAndPath(TEXT("RenderOpacity"), TEXT("RenderOpacity"));
		auto* Section = CastChecked<UMovieSceneFloatSection>(Track->CreateNewSection());
		Section->SetRange(TRange<FFrameNumber>::All());
		Section->GetChannel().AddLinearKey(FFrameNumber(15), From);
		Section->GetChannel().AddLinearKey(FFrameNumber(45), To);
		Track->AddSection(*Section);
		FWidgetAnimationBinding Binding;
		Binding.AnimationGuid = Id;
		Binding.bIsRootWidget = true;
		Animation->AnimationBindings.Add(Binding);
		return Animation;
	};
	TransitionInAnimation = Create(0, 1);
	TransitionOutAnimation = Create(1, 0);
}

void UNarrativeFadeTestWidget::TickTestAnimation(float DeltaTime)
{
	FlushAnimations();
	for (UWidgetAnimation* Animation : { TransitionInAnimation.Get(), TransitionOutAnimation.Get() })
	{
		if (auto State = GetAnimationState(Animation)) { State->Tick(DeltaTime); }
	}
	FlushAnimations();
}

void UNarrativeFadeTestWidget::StopTestAnimation()
{
	StopAnimation(TransitionInAnimation);
	StopAnimation(TransitionOutAnimation);
	FlushAnimations();
}

void UNarrativeFadeCancellingWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	if (APlayerController* Player = GetOwningPlayer())
	{
		if (auto* Playback = Player->FindComponentByClass<UNarrativeSystemComponent>()) { Playback->StopDialogue(); }
	}
}
