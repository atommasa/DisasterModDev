// Copyright Ironic Studio. All Rights Reserved.
#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITORONLY_DATA
#include "Tests/RPGConditionTestTypes.h"
#include "Misc/AutomationTest.h"
#include "UObject/StrongObjectPtr.h"
#include "Serialization/ObjectAndNameAsStringProxyArchive.h"
#include "Serialization/MemoryWriter.h"
#include "Serialization/MemoryReader.h"

namespace RPGConditionTests
{
	FWorldConditionEditable Row(UObject* Outer, bool Value, EWorldConditionOperator Op, uint8 Depth = 0, bool Invert = false)
	{
		FWorldConditionRPGPredicate Adapter;
		auto* Condition = NewObject<URPGConditionTestPredicate>(Outer);
		Condition->bValue = Value; Adapter.Condition = Condition;
		return FWorldConditionEditable(Depth, Op, Invert, FConstStructView::Make(Adapter));
	}
	void Set(FRPGConditionQuery& Query, TConstArrayView<FWorldConditionEditable> Rows)
	{ for (const auto& Row : Rows) { Query.Conditions.AddCondition(Row); } }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRPGConditionBooleanTest, "IronicRPG.RPGCore.Conditions.OfficialOperatorsAndParentheses",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRPGConditionBooleanTest::RunTest(const FString&)
{
	using namespace RPGConditionTests;
	TStrongObjectPtr<UObject> Owner(NewObject<URPGConditionTestContext>());
	FString Diagnostic;
	FRPGConditionQuery Empty;
	TestTrue(TEXT("No prerequisites is allowed"), Empty.Evaluate(Owner.Get(), nullptr, Diagnostic));
	for (int32 Bits = 0; Bits < 8; ++Bits)
	{
		const bool A = (Bits & 1) != 0, B = (Bits & 2) != 0, C = (Bits & 4) != 0;
		FRPGConditionQuery Left, Right;
		Set(Left, { Row(Owner.Get(), A, EWorldConditionOperator::Copy), Row(Owner.Get(), B, EWorldConditionOperator::Or, 1),
			Row(Owner.Get(), C, EWorldConditionOperator::And) });
		Set(Right, { Row(Owner.Get(), A, EWorldConditionOperator::Copy), Row(Owner.Get(), B, EWorldConditionOperator::Or),
			Row(Owner.Get(), C, EWorldConditionOperator::And, 1) });
		TestEqual(TEXT("(A OR B) AND C"), Left.Evaluate(Owner.Get(), nullptr, Diagnostic), (A || B) && C);
		TestEqual(TEXT("A OR (B AND C)"), Right.Evaluate(Owner.Get(), nullptr, Diagnostic), A || (B && C));
	}
	FRPGConditionQuery Inverted;
	Set(Inverted, { Row(Owner.Get(), false, EWorldConditionOperator::Copy, 0, true) });
	TestTrue(TEXT("Official NOT is applied"), Inverted.Evaluate(Owner.Get(), nullptr, Diagnostic));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRPGConditionInvalidTest, "IronicRPG.RPGCore.Conditions.InvalidRowsNeverAllowAcceptance",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRPGConditionInvalidTest::RunTest(const FString&)
{
	using namespace RPGConditionTests;
	TStrongObjectPtr<UObject> Owner(NewObject<URPGConditionTestContext>());
	FString Diagnostic;
	FRPGConditionQuery EmptyRow;
	Set(EmptyRow, { Row(Owner.Get(), true, EWorldConditionOperator::Copy), FWorldConditionEditable() });
	TestFalse(TEXT("The engine skipping an empty row must not silently allow the quest"), EmptyRow.Evaluate(Owner.Get(), nullptr, Diagnostic));
	TestTrue(TEXT("Invalid row is identified"), Diagnostic.Contains(TEXT("row 2")));
	FRPGConditionQuery MissingObject;
	FWorldConditionRPGPredicate Missing;
	Set(MissingObject, { Row(Owner.Get(), true, EWorldConditionOperator::Copy),
		FWorldConditionEditable(0, EWorldConditionOperator::Or, FConstStructView::Make(Missing)) });
	TestFalse(TEXT("OR true does not hide a missing predicate"), MissingObject.Evaluate(Owner.Get(), nullptr, Diagnostic));
	FRPGConditionQuery InvalidDepth;
	Set(InvalidDepth, { Row(Owner.Get(), true, EWorldConditionOperator::Copy, 4) });
	TestFalse(TEXT("Corrupt depth is rejected"), InvalidDepth.Evaluate(Owner.Get(), nullptr, Diagnostic));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRPGConditionIsolationTest, "IronicRPG.RPGCore.Conditions.ContextIsolationReevaluationAndGC",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRPGConditionIsolationTest::RunTest(const FString&)
{
	TStrongObjectPtr<UObject> Source(NewObject<URPGConditionTestContext>());
	TStrongObjectPtr<URPGConditionTestContext> Context(NewObject<URPGConditionTestContext>());
	Context->ExpectedSource = Source.Get();
	const auto Row = RPGConditionTests::Row(Source.Get(), true, EWorldConditionOperator::Copy);
	auto* Definition = CastChecked<URPGConditionTestPredicate>(Row.Condition.Get<FWorldConditionRPGPredicate>().Condition);
	Definition->bCollectGarbage = true;
	FRPGConditionQuery Query;
	RPGConditionTests::Set(Query, { Row });
	FString Diagnostic;
	TestTrue(TEXT("Context and source reach an independent instance"), Query.Evaluate(Source.Get(), Context.Get(), Diagnostic));
	Context->bValue = false;
	TestFalse(TEXT("A later attempt reevaluates facts"), Query.Evaluate(Source.Get(), Context.Get(), Diagnostic));
	TestEqual(TEXT("No stale cache"), Context->Evaluations, 2);
	TestEqual(TEXT("Definition did not execute"), Definition->LocalEvaluations, 0);
	TestNull(TEXT("Definition did not retain context"), Definition->GetContextObject());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRPGConditionSerializationTest, "IronicRPG.RPGCore.Conditions.SerializationAndCopy",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRPGConditionSerializationTest::RunTest(const FString&)
{
	TStrongObjectPtr<UObject> Owner(NewObject<URPGConditionTestContext>());
	FRPGConditionQuery Original;
	RPGConditionTests::Set(Original, { RPGConditionTests::Row(Owner.Get(), false, EWorldConditionOperator::Copy, 0, true) });
	TArray<uint8> Bytes;
	{
		FMemoryWriter Memory(Bytes); FObjectAndNameAsStringProxyArchive Archive(Memory, false); Original.Serialize(Archive);
	}
	FRPGConditionQuery Loaded;
	{
		FMemoryReader Memory(Bytes); FObjectAndNameAsStringProxyArchive Archive(Memory, false); Loaded.Serialize(Archive);
	}
	FString Diagnostic;
	TestTrue(TEXT("Official expression roundtrips"), Loaded.Evaluate(Owner.Get(), nullptr, Diagnostic));
	const FRPGConditionQuery Copy = Loaded;
	TestTrue(TEXT("Value copy works"), Copy.Evaluate(Owner.Get(), nullptr, Diagnostic));
	return true;
}
#endif
