// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "MovieSceneTrackEditor.h"

class FDialogueSubtitleTrackEditor : public FMovieSceneTrackEditor
{
public:
	explicit FDialogueSubtitleTrackEditor(TSharedRef<ISequencer> Sequencer) : FMovieSceneTrackEditor(Sequencer) {}
	static TSharedRef<ISequencerTrackEditor> Create(TSharedRef<ISequencer> Sequencer);
	virtual FText GetDisplayName() const override;
	virtual bool SupportsType(TSubclassOf<UMovieSceneTrack> Type) const override;
	virtual bool SupportsSequence(UMovieSceneSequence* Sequence) const override;
	virtual void BuildAddTrackMenu(FMenuBuilder& Menu) override;
	virtual void BuildObjectBindingContextMenu(FMenuBuilder& Menu, const TArray<FGuid>& Bindings, const UClass* ObjectClass) override;
	virtual TSharedRef<ISequencerSection> MakeSectionInterface(UMovieSceneSection& Section, UMovieSceneTrack& Track, FGuid Binding) override;
	virtual TSharedPtr<SWidget> BuildOutlinerEditWidget(const FGuid& Binding, UMovieSceneTrack* Track,
		const FBuildEditWidgetParams& Params) override;
	void AddSubtitleTrack();
	void AddSubtitleClip(UMovieSceneTrack* Track);

private:
	bool CanAddSubtitleTrack() const;
	void AddClipInternal(UMovieSceneTrack* Track);
};
