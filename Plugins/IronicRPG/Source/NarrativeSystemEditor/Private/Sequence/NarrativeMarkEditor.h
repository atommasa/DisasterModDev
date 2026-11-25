// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "MovieSceneTrackEditor.h"

class UNarrativeSequenceMarks;

// Sequencer commands for real ruler marks and their same-asset routing metadata; this creates no section track.
class FNarrativeMarkEditor : public FMovieSceneTrackEditor
{
public:
	explicit FNarrativeMarkEditor(TSharedRef<ISequencer> Sequencer) : FMovieSceneTrackEditor(Sequencer) {}
	static TSharedRef<ISequencerTrackEditor> Create(TSharedRef<ISequencer> Sequencer);
	static void RegisterMarkDetails();
	static void UnregisterMarkDetails();
	virtual FText GetDisplayName() const override;
	virtual bool SupportsType(TSubclassOf<UMovieSceneTrack>) const override { return false; }
	virtual bool SupportsSequence(UMovieSceneSequence* Sequence) const override;
	virtual void BuildAddTrackMenu(FMenuBuilder& Menu) override;
	void AddNarrativeMark();
	UNarrativeSequenceMarks* EnsureRules();
	void OpenRules();

private:
	bool CanEdit() const;
	void OpenCameraBlendOut();
	void HandleMovieSceneChanged(EMovieSceneDataChangeType Change);
};
