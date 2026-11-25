// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "MovieSceneSection.h"
#include "MovieSceneNameableTrack.h"
#include "Compilation/IMovieSceneTrackTemplateProducer.h"
#include "Narrative/DialogueSequenceSubtitle.h"
#include "MovieSceneDialogueSubtitleTrack.generated.h"

// One subtitle state over an editable, half-open frame range.
UCLASS()
class NARRATIVESYSTEMRUNTIME_API UMovieSceneDialogueSubtitleSection : public UMovieSceneSection
{
	GENERATED_BODY()

public:
	UMovieSceneDialogueSubtitleSection();

public:
	UPROPERTY(EditAnywhere, Category="Dialogue", meta=(ShowOnlyInnerProperties))
	FDialogueSequenceSubtitle Subtitle;

	// Higher values win when clips overlap. The previous active clip resumes when the winner ends.
	UPROPERTY(EditAnywhere, Category="Dialogue", AdvancedDisplay)
	int32 Priority = 0;
};

UCLASS()
class NARRATIVESYSTEMRUNTIME_API UMovieSceneDialogueSubtitleTrack : public UMovieSceneNameableTrack,
	public IMovieSceneTrackTemplateProducer
{
	GENERATED_BODY()

public:
	UMovieSceneDialogueSubtitleTrack();
	virtual void AddSection(UMovieSceneSection& Section) override;
	virtual void RemoveSection(UMovieSceneSection& Section) override;
	virtual void RemoveSectionAt(int32 Index) override;
	virtual void RemoveAllAnimationData() override;
	virtual bool HasSection(const UMovieSceneSection& Section) const override;
	virtual bool IsEmpty() const override;
	virtual const TArray<UMovieSceneSection*>& GetAllSections() const override;
	virtual bool SupportsType(TSubclassOf<UMovieSceneSection> SectionClass) const override;
	virtual UMovieSceneSection* CreateNewSection() override;
	virtual bool SupportsMultipleRows() const override { return false; }
	virtual int8 GetEvaluationFieldVersion() const override { return 2; }
	virtual FMovieSceneTrackRowSegmentBlenderPtr GetRowSegmentBlender() const override;
	virtual FMovieSceneEvalTemplatePtr CreateTemplateForSection(const UMovieSceneSection& Section) const override;

#if WITH_EDITORONLY_DATA
	virtual FText GetDefaultDisplayName() const override;
#endif

private:
	UPROPERTY()
	TArray<TObjectPtr<UMovieSceneSection>> Sections;
};
