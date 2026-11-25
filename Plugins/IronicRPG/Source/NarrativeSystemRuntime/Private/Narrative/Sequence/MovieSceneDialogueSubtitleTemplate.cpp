// Copyright Ironic Studio. All Rights Reserved.

#include "Narrative/Sequence/MovieSceneDialogueSubtitleTemplate.h"
#include "Narrative/Sequence/MovieSceneDialogueSubtitleTrack.h"
#include "Narrative/NarrativeSequenceLibrary.h"
#include "IMovieScenePlayer.h"
#include "LevelSequencePlayer.h"

namespace
{
	struct FSubtitleSectionInstance : IPersistentEvaluationData
	{
		FGuid Handle;
		TWeakObjectPtr<ULevelSequencePlayer> Source;
	};

	struct FSubtitleSectionToken : IMovieSceneExecutionToken
	{
		FSubtitleSectionToken(const FDialogueSequenceSubtitle& InSubtitle, FGuid InKey, int32 InPriority)
			: Subtitle(InSubtitle), Key(InKey), Priority(InPriority) {}

		virtual void Execute(const FMovieSceneContext& Context, const FMovieSceneEvaluationOperand& Operand,
			FPersistentEvaluationData& PersistentData, IMovieScenePlayer& Player) override
		{
			auto* Source = Cast<ULevelSequencePlayer>(Player.AsUObject());
			if (!Source) { return; }
			auto& Instance = PersistentData.GetOrAddSectionData<FSubtitleSectionInstance>();
			if (Context.IsPreRoll() || Context.IsPostRoll())
			{
				UNarrativeSequenceLibrary::UnregisterSubtitleSection(Source, Instance.Handle);
				Instance.Handle.Invalidate();
				return;
			}
			if (!Instance.Handle.IsValid()) { Instance.Handle = FGuid::NewGuid(); Instance.Source = Source; }
			UNarrativeSequenceLibrary::RegisterSubtitleSection(Source, Instance.Handle, Key, Operand.SequenceID.GetInternalValue(), Priority, Subtitle);
		}

	private:
		FDialogueSequenceSubtitle Subtitle;
		FGuid Key;
		int32 Priority;
	};
}

FMovieSceneDialogueSubtitleTemplate::FMovieSceneDialogueSubtitleTemplate(const UMovieSceneDialogueSubtitleSection& Section)
	: Subtitle(Section.Subtitle), SectionKey(Section.GetSignature()), Priority(Section.Priority)
{
	SetCompletionMode(EMovieSceneCompletionMode::RestoreState);
}

void FMovieSceneDialogueSubtitleTemplate::Evaluate(const FMovieSceneEvaluationOperand&, const FMovieSceneContext&,
	const FPersistentEvaluationData&, FMovieSceneExecutionTokens& Tokens) const
{
	Tokens.Add(FSubtitleSectionToken(Subtitle, SectionKey, Priority));
}

void FMovieSceneDialogueSubtitleTemplate::TearDown(FPersistentEvaluationData& PersistentData, IMovieScenePlayer&) const
{
	if (auto* Instance = PersistentData.FindSectionData<FSubtitleSectionInstance>())
	{
		UNarrativeSequenceLibrary::UnregisterSubtitleSection(Instance->Source.Get(), Instance->Handle);
		Instance->Handle.Invalidate();
	}
}
