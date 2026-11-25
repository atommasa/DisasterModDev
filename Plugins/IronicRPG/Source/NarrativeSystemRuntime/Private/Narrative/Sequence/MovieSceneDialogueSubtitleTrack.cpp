// Copyright Ironic Studio. All Rights Reserved.

#include "Narrative/Sequence/MovieSceneDialogueSubtitleTrack.h"
#include "Narrative/Sequence/MovieSceneDialogueSubtitleTemplate.h"
#include "Compilation/MovieSceneSegmentCompiler.h"

UMovieSceneDialogueSubtitleSection::UMovieSceneDialogueSubtitleSection()
{
	EvalOptions.CompletionMode = EMovieSceneCompletionMode::RestoreState;
}

UMovieSceneDialogueSubtitleTrack::UMovieSceneDialogueSubtitleTrack()
{
	// UE5's evaluation tree must keep underlapping clips alive for receiver-side priority and fallback.
	BuiltInTreePopulationMode = ETreePopulationMode::Blended;
}

void UMovieSceneDialogueSubtitleTrack::AddSection(UMovieSceneSection& Section) { Sections.Add(&Section); }
void UMovieSceneDialogueSubtitleTrack::RemoveSection(UMovieSceneSection& Section) { Sections.Remove(&Section); }
void UMovieSceneDialogueSubtitleTrack::RemoveSectionAt(int32 Index) { if (Sections.IsValidIndex(Index)) { Sections.RemoveAt(Index); } }
void UMovieSceneDialogueSubtitleTrack::RemoveAllAnimationData() { Sections.Reset(); }
bool UMovieSceneDialogueSubtitleTrack::HasSection(const UMovieSceneSection& Section) const { return Sections.Contains(&Section); }
bool UMovieSceneDialogueSubtitleTrack::IsEmpty() const { return Sections.IsEmpty(); }
const TArray<UMovieSceneSection*>& UMovieSceneDialogueSubtitleTrack::GetAllSections() const { return Sections; }
bool UMovieSceneDialogueSubtitleTrack::SupportsType(TSubclassOf<UMovieSceneSection> Type) const
{
	return Type == UMovieSceneDialogueSubtitleSection::StaticClass();
}

UMovieSceneSection* UMovieSceneDialogueSubtitleTrack::CreateNewSection()
{
	return NewObject<UMovieSceneDialogueSubtitleSection>(this, NAME_None, RF_Transactional);
}

FMovieSceneTrackRowSegmentBlenderPtr UMovieSceneDialogueSubtitleTrack::GetRowSegmentBlender() const
{
	// Keep all overlapping clips active; the shared subtitle receiver resolves priority once per root evaluation.
	return FMovieSceneTrackRowSegmentBlender();
}

FMovieSceneEvalTemplatePtr UMovieSceneDialogueSubtitleTrack::CreateTemplateForSection(const UMovieSceneSection& Section) const
{
	return FMovieSceneDialogueSubtitleTemplate(*CastChecked<UMovieSceneDialogueSubtitleSection>(&Section));
}

#if WITH_EDITORONLY_DATA
FText UMovieSceneDialogueSubtitleTrack::GetDefaultDisplayName() const
{
	return NSLOCTEXT("NarrativeSequence", "SubtitleTrack", "Dialogue Subtitles");
}
#endif
