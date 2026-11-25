// Copyright Ironic Studio. All Rights Reserved.
#include "Nodes/NarrativeShowUINodeInfo.h"

bool UNarrativeShowUINodeInfo::ValidatePresentation(FString& Diagnostic) const
{
	if (!WidgetClass || WidgetClass->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists))
	{ Diagnostic = TEXT("Show UI requires a concrete NarrativePresentationWidget class."); return false; }
	if (Layer != ERPGUILayer::Menu && Layer != ERPGUILayer::Modal && Layer != ERPGUILayer::System)
	{ Diagnostic = TEXT("Show UI requires a valid UI layer."); return false; }
	return true;
}
