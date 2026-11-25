// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Evaluation/MovieSceneEvalTemplate.h"
#include "Narrative/DialogueSequenceSubtitle.h"
#include "MovieSceneDialogueSubtitleTemplate.generated.h"

class UMovieSceneDialogueSubtitleSection;

USTRUCT()
struct FMovieSceneDialogueSubtitleTemplate : public FMovieSceneEvalTemplate
{
	GENERATED_BODY()

public:
	FMovieSceneDialogueSubtitleTemplate() = default;
	explicit FMovieSceneDialogueSubtitleTemplate(const UMovieSceneDialogueSubtitleSection& Section);

private:
	virtual UScriptStruct& GetScriptStructImpl() const override { return *StaticStruct(); }
	virtual void SetupOverrides() override { EnableOverrides(RequiresTearDownFlag); }
	virtual void Evaluate(const FMovieSceneEvaluationOperand& Operand, const FMovieSceneContext& Context,
		const FPersistentEvaluationData& PersistentData, FMovieSceneExecutionTokens& Tokens) const override;
	virtual void TearDown(FPersistentEvaluationData& PersistentData, IMovieScenePlayer& Player) const override;

private:
	UPROPERTY()
	FDialogueSequenceSubtitle Subtitle;

	UPROPERTY()
	FGuid SectionKey;

	UPROPERTY()
	int32 Priority = 0;
};
