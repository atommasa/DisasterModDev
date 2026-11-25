// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "Widgets/SCompoundWidget.h"
#include "Narrative/Sequence/NarrativeSequenceMarks.h"

class ISequencer;
class ULevelSequence;

// Resolves rules by mark ID on each edit; never retains pointers into the native marks or rules arrays.
class SNarrativeMarkProperties : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SNarrativeMarkProperties) {} SLATE_END_ARGS()
	void Construct(const FArguments& Args, TSharedRef<ISequencer> Sequencer, FName MarkID);
	bool CanEdit() const;
	FName GetJumpTarget() const;
	bool GetAdvanceDialogue() const;
	bool SetJumpTarget(FName Target);
	bool SetAdvanceDialogue(bool bAdvance);

private:
	FNarrativeMarkRule ReadRule() const;
	bool WriteRule(const FNarrativeMarkRule& Rule);
	TSharedRef<SWidget> BuildJumpMenu();

private:
	TWeakPtr<ISequencer> WeakSequencer;
	TWeakObjectPtr<ULevelSequence> WeakSequence;
	FName SelectedMarkID;
};
