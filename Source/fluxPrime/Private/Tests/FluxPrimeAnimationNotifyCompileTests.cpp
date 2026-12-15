#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Generics/Data/FluxPrimeAnimationIdentity.h"
#include "Generics/Systems/Animation/FluxPrimeAnimationNotifyCompile.h"
#include "NativeGameplayTags.h"

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_CompileNotifyA, "FluxPrime.Tests.NotifyCompile.A");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_CompileNotifyB, "FluxPrime.Tests.NotifyCompile.B");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_CompileState, "FluxPrime.Tests.NotifyCompile.State");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_CompileStateOther, "FluxPrime.Tests.NotifyCompile.StateOther");

namespace
{
constexpr int32 CompileStateId = 1;
constexpr int32 CompileOtherStateId = 2;
constexpr int32 CompileStateCount = 4;

UFluxPrimeAnimationData* MakeAnimation(TArray<TObjectPtr<UFluxPrimeAnimationData>>& Out, int32 DefinitionCount)
{
	UFluxPrimeAnimationData* Animation = NewObject<UFluxPrimeAnimationData>();
	Animation->DataAnimations.SetNum(DefinitionCount);
	Out.Add(Animation);
	return Animation;
}

void AddNotify(FFluxPrimeAnimationDefinition& Definition, FGameplayTag Tag, int32 Frame)
{
	FFluxPrimeAnimationNotify& Notify = Definition.Notifies.AddDefaulted_GetRef();
	Notify.AnimationNotifyTag = Tag;
	Notify.AnimationNotifyFrame = Frame;
}

FGetStateID MakeStateIDs()
{
	return [](FGameplayTag Tag) -> int32
	{
		if (Tag == TAG_CompileState) return CompileStateId;
		if (Tag == TAG_CompileStateOther) return CompileOtherStateId;
		return INDEX_NONE;
	};
}

FGetNotifyID MakeNotifyIDs()
{
	return [](FGameplayTag Tag) -> int32
	{
		if (Tag == TAG_CompileNotifyA) return 7;
		if (Tag == TAG_CompileNotifyB) return 9;
		return INDEX_NONE;
	};
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeNotifyCompileManyTest, "FluxPrime.High.NotifyCompileMany",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeNotifyCompileManyTest::RunTest(const FString& Parameters)
{
	TArray<TObjectPtr<UFluxPrimeAnimationData>> Data;
	UFluxPrimeAnimationData* Animation = MakeAnimation(Data, 1);

	FFluxPrimeAnimationDefinition& Walk = Animation->DataAnimations[0];
	Walk.StateTag = TAG_CompileState;
	Walk.AnimationStartFrame = 0;
	Walk.AnimationEndFrame = 40;
	for (int32 Index = 0; Index < 12; ++Index)
	{
		AddNotify(Walk, (Index % 2 == 0) ? TAG_CompileNotifyA : TAG_CompileNotifyB, 40 - Index);
	}

	FFluxPrimeRuntimeAnimationNotifyTable Table;
	const FFluxPrimeAnimationNotifyCompileResult Result =
		FluxPrimeAnimationNotifyCompile::Compile(Data, MakeStateIDs(), MakeNotifyIDs(), CompileStateCount, Table);

	TestTrue(TEXT("Twelve notifies compile"), Result.bSuccess);
	TestEqual(TEXT("State ranges cover the global state table"), Table.StateRanges.Num(), CompileStateCount);

	const FFluxPrimeRuntimeNotifyRange& Range = Table.GetRange(0, CompileStateId);
	TestEqual(TEXT("All twelve notifies are packed"), Range.Count, 12);
	TestEqual(TEXT("Empty states stay holes"), Table.GetRange(0, 0).Count, 0);
	TestEqual(TEXT("Flat buffer holds every notify"), Table.FlatNotifies.Num(), 12);

	for (int32 Index = 1; Index < Range.Count; ++Index)
	{
		TestTrue(TEXT("Notify slice is sorted by frame"),
			Table.FlatNotifies[Range.Start + Index - 1].AnimationNotifyFrame <=
			Table.FlatNotifies[Range.Start + Index].AnimationNotifyFrame);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeNotifyCompileDuplicateStateTest, "FluxPrime.High.NotifyCompileDuplicateState",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeNotifyCompileDuplicateStateTest::RunTest(const FString& Parameters)
{
	TArray<TObjectPtr<UFluxPrimeAnimationData>> Data;
	UFluxPrimeAnimationData* Animation = MakeAnimation(Data, 2);

	FFluxPrimeAnimationDefinition& First = Animation->DataAnimations[0];
	First.StateTag = TAG_CompileState;
	First.AnimationStartFrame = 0;
	First.AnimationEndFrame = 10;
	AddNotify(First, TAG_CompileNotifyA, 5);

	FFluxPrimeAnimationDefinition& Second = Animation->DataAnimations[1];
	Second.StateTag = TAG_CompileState;
	Second.AnimationStartFrame = 0;
	Second.AnimationEndFrame = 10;
	AddNotify(Second, TAG_CompileNotifyA, 1);
	AddNotify(Second, TAG_CompileNotifyA, 2);
	AddNotify(Second, TAG_CompileNotifyA, 3);

	FFluxPrimeRuntimeAnimationNotifyTable Table;
	const FFluxPrimeAnimationNotifyCompileResult Result =
		FluxPrimeAnimationNotifyCompile::Compile(Data, MakeStateIDs(), MakeNotifyIDs(), CompileStateCount, Table);

	TestTrue(TEXT("Duplicate state compiles"), Result.bSuccess);
	TestEqual(TEXT("Last definition wins without accumulation"), Table.GetRange(0, CompileStateId).Count, 3);
	TestEqual(TEXT("Flat buffer matches the winning slice"), Table.FlatNotifies.Num(), 3);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeNotifyCompileRejectTest, "FluxPrime.High.NotifyCompileReject",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeNotifyCompileRejectTest::RunTest(const FString& Parameters)
{
	{
		TArray<TObjectPtr<UFluxPrimeAnimationData>> Data;
		UFluxPrimeAnimationData* Animation = MakeAnimation(Data, 1);
		FFluxPrimeAnimationDefinition& Walk = Animation->DataAnimations[0];
		Walk.StateTag = TAG_CompileState;
		Walk.AnimationStartFrame = 0;
		Walk.AnimationEndFrame = 10;
		AddNotify(Walk, TAG_CompileState, 5); // valid state tag, unregistered as a notify

		FFluxPrimeRuntimeAnimationNotifyTable Table;
		const FFluxPrimeAnimationNotifyCompileResult Result =
			FluxPrimeAnimationNotifyCompile::Compile(Data, MakeStateIDs(), MakeNotifyIDs(), CompileStateCount, Table);
		TestFalse(TEXT("Unregistered notify tag is rejected"), Result.bSuccess);
		TestTrue(TEXT("Rejection reports an error"), Result.Errors.Num() > 0);
	}

	{
		TArray<TObjectPtr<UFluxPrimeAnimationData>> Data;
		UFluxPrimeAnimationData* Animation = MakeAnimation(Data, 1);
		FFluxPrimeAnimationDefinition& Walk = Animation->DataAnimations[0];
		Walk.StateTag = TAG_CompileState;
		Walk.AnimationStartFrame = 0;
		Walk.AnimationEndFrame = 10;
		AddNotify(Walk, TAG_CompileNotifyA, 11); // outside the clip

		FFluxPrimeRuntimeAnimationNotifyTable Table;
		const FFluxPrimeAnimationNotifyCompileResult Result =
			FluxPrimeAnimationNotifyCompile::Compile(Data, MakeStateIDs(), MakeNotifyIDs(), CompileStateCount, Table);
		TestFalse(TEXT("Notify outside the clip is rejected"), Result.bSuccess);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeNotifyCompileReinitTest, "FluxPrime.High.NotifyCompileReinit",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeNotifyCompileReinitTest::RunTest(const FString& Parameters)
{
	TArray<TObjectPtr<UFluxPrimeAnimationData>> Data;
	UFluxPrimeAnimationData* Animation = MakeAnimation(Data, 1);
	FFluxPrimeAnimationDefinition& Walk = Animation->DataAnimations[0];
	Walk.StateTag = TAG_CompileState;
	Walk.AnimationStartFrame = 0;
	Walk.AnimationEndFrame = 40;
	for (int32 Index = 0; Index < 12; ++Index)
	{
		AddNotify(Walk, TAG_CompileNotifyA, Index);
	}

	FFluxPrimeRuntimeAnimationNotifyTable Table;
	FluxPrimeAnimationNotifyCompile::Compile(Data, MakeStateIDs(), MakeNotifyIDs(), CompileStateCount, Table);
	TestEqual(TEXT("Initial compile packs twelve"), Table.GetRange(0, CompileStateId).Count, 12);

	Walk.Notifies.SetNum(2);
	Walk.Notifies[0].AnimationNotifyFrame = 1;
	Walk.Notifies[1].AnimationNotifyFrame = 2;
	const FFluxPrimeAnimationNotifyCompileResult Result =
		FluxPrimeAnimationNotifyCompile::Compile(Data, MakeStateIDs(), MakeNotifyIDs(), CompileStateCount, Table);

	TestTrue(TEXT("Recompile succeeds"), Result.bSuccess);
	TestEqual(TEXT("Recompile replaces the slice"), Table.GetRange(0, CompileStateId).Count, 2);
	TestEqual(TEXT("Recompile drops stale entries"), Table.FlatNotifies.Num(), 2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeGlobalNotifyTableTest, "FluxPrime.High.NotifyCompileGlobalNotifyTable",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeGlobalNotifyTableTest::RunTest(const FString& Parameters)
{
	FFluxPrimeGlobalNotifyTable Table;
	TestTrue(TEXT("Fresh notify table starts empty"), Table.IsEmpty());
	TestEqual(TEXT("Fresh notify table has Num 0"), Table.Num(), 0);
	TestEqual(TEXT("Invalid tag registration returns INDEX_NONE"), Table.RegisterNotify(FGameplayTag()), static_cast<int32>(INDEX_NONE));
	TestTrue(TEXT("Invalid tag does not mutate table"), Table.IsEmpty());

	const int32 IdA = Table.RegisterNotify(TAG_CompileNotifyA);
	const int32 IdB = Table.RegisterNotify(TAG_CompileNotifyB);
	TestEqual(TEXT("First notify gets id 0"), IdA, 0);
	TestEqual(TEXT("Second notify gets id 1"), IdB, 1);
	TestEqual(TEXT("Duplicate registration returns existing id"), Table.RegisterNotify(TAG_CompileNotifyA), 0);
	TestEqual(TEXT("Table count remains deduplicated"), Table.Num(), 2);
	TestFalse(TEXT("Populated table is not empty"), Table.IsEmpty());

	TestEqual(TEXT("Member FindNotifyID finds registered tag"), Table.FindNotifyID(TAG_CompileNotifyB), 1);
	TestEqual(TEXT("Static View FindNotifyID finds registered tag"),
		FFluxPrimeGlobalNotifyTable::FindNotifyID(Table.View(), TAG_CompileNotifyA), 0);
	TestEqual(TEXT("FindNotifyID returns INDEX_NONE for unregistered tag"),
		Table.FindNotifyID(TAG_CompileState), static_cast<int32>(INDEX_NONE));
	TestEqual(TEXT("FindNotifyID returns INDEX_NONE for invalid tag"),
		Table.FindNotifyID(FGameplayTag()), static_cast<int32>(INDEX_NONE));

	TestEqual(TEXT("FindNotifyTag resolves id 1"), Table.FindNotifyTag(1), TAG_CompileNotifyB.GetTag());
	TestFalse(TEXT("FindNotifyTag returns invalid tag for out-of-range id"), Table.FindNotifyTag(99).IsValid());
	TestFalse(TEXT("FindNotifyTag returns invalid tag for negative id"), Table.FindNotifyTag(-1).IsValid());

	Table.Reset();
	TestTrue(TEXT("Reset clears notify table"), Table.IsEmpty());
	TestEqual(TEXT("Reset resets count to 0"), Table.Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeNotifyCompileFromTablesTest, "FluxPrime.High.NotifyCompileFromTables",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeNotifyCompileFromTablesTest::RunTest(const FString& Parameters)
{
	FFluxPrimeGlobalStateTable StateTable;
	StateTable.RegisterState(TAG_CompileState);      // 0
	StateTable.RegisterState(TAG_CompileStateOther); // 1

	FFluxPrimeGlobalNotifyTable NotifyTable;
	const int32 NotifyIdA = NotifyTable.RegisterNotify(TAG_CompileNotifyA); // 0
	const int32 NotifyIdB = NotifyTable.RegisterNotify(TAG_CompileNotifyB); // 1

	// View overload: packs and frame-sorts multiple archetypes & states with exact table-index IDs.
	{
		TArray<TObjectPtr<UFluxPrimeAnimationData>> Data;
		UFluxPrimeAnimationData* Archetype0 = MakeAnimation(Data, 1);
		Archetype0->DataAnimations[0].StateTag = TAG_CompileState;
		Archetype0->DataAnimations[0].AnimationStartFrame = 0;
		Archetype0->DataAnimations[0].AnimationEndFrame = 40;
		for (int32 Index = 0; Index < 10; ++Index)
		{
			AddNotify(Archetype0->DataAnimations[0], (Index % 2 == 0) ? TAG_CompileNotifyA : TAG_CompileNotifyB, 30 - Index);
		}

		UFluxPrimeAnimationData* Archetype1 = MakeAnimation(Data, 1);
		Archetype1->DataAnimations[0].StateTag = TAG_CompileStateOther;
		Archetype1->DataAnimations[0].AnimationStartFrame = 5;
		Archetype1->DataAnimations[0].AnimationEndFrame = 15;
		AddNotify(Archetype1->DataAnimations[0], TAG_CompileNotifyB, 12);
		AddNotify(Archetype1->DataAnimations[0], TAG_CompileNotifyA, 7);

		FFluxPrimeRuntimeAnimationNotifyTable Table;
		const FFluxPrimeAnimationNotifyCompileResult Result =
			FluxPrimeAnimationNotifyCompile::Compile(Data, StateTable.View(), NotifyTable.View(), Table);

		TestTrue(TEXT("View-based compile succeeds"), Result.bSuccess);
		TestEqual(TEXT("GlobalStateCount matches StateTable.Num()"), Table.GlobalStateCount, 2);
		TestEqual(TEXT("StateRanges sized to Archetypes * States"), Table.StateRanges.Num(), 4);
		TestEqual(TEXT("FlatNotifies holds all 12 notifies"), Table.FlatNotifies.Num(), 12);

		const FFluxPrimeRuntimeNotifyRange& Range0 = Table.GetRange(0, 0);
		TestEqual(TEXT("Archetype 0 State 0 packs 10 notifies"), Range0.Count, 10);
		for (int32 Index = 1; Index < Range0.Count; ++Index)
		{
			TestTrue(TEXT("Archetype 0 slice is sorted by frame"),
				Table.FlatNotifies[Range0.Start + Index - 1].AnimationNotifyFrame <=
				Table.FlatNotifies[Range0.Start + Index].AnimationNotifyFrame);
		}

		const FFluxPrimeRuntimeNotifyRange& Range1 = Table.GetRange(1, 1);
		TestEqual(TEXT("Archetype 1 State 1 packs 2 notifies"), Range1.Count, 2);
		TestEqual(TEXT("First sorted notify has frame 7"), Table.FlatNotifies[Range1.Start].AnimationNotifyFrame, 7);
		TestEqual(TEXT("First sorted notify has NotifyIdA"), Table.FlatNotifies[Range1.Start].AnimationNotifyID, NotifyIdA);
		TestEqual(TEXT("Second sorted notify has frame 12"), Table.FlatNotifies[Range1.Start + 1].AnimationNotifyFrame, 12);
		TestEqual(TEXT("Second sorted notify has NotifyIdB"), Table.FlatNotifies[Range1.Start + 1].AnimationNotifyID, NotifyIdB);
		TestEqual(TEXT("Unauthored Archetype 1 State 0 stays empty"), Table.GetRange(1, 0).Count, 0);
	}

	// Convenience overloads: (StateView, NotifyTable) and (StateTable, NotifyTable).
	{
		TArray<TObjectPtr<UFluxPrimeAnimationData>> Data;
		UFluxPrimeAnimationData* Animation = MakeAnimation(Data, 1);
		Animation->DataAnimations[0].StateTag = TAG_CompileState;
		Animation->DataAnimations[0].AnimationStartFrame = 0;
		Animation->DataAnimations[0].AnimationEndFrame = 10;
		AddNotify(Animation->DataAnimations[0], TAG_CompileNotifyB, 6);

		FFluxPrimeRuntimeAnimationNotifyTable TableA;
		const FFluxPrimeAnimationNotifyCompileResult ResultA =
			FluxPrimeAnimationNotifyCompile::Compile(Data, StateTable.View(), NotifyTable, TableA);
		TestTrue(TEXT("(StateView, NotifyTable) convenience overload succeeds"), ResultA.bSuccess);
		TestEqual(TEXT("(StateView, NotifyTable) resolves NotifyIdB"), TableA.FlatNotifies[0].AnimationNotifyID, NotifyIdB);

		FFluxPrimeRuntimeAnimationNotifyTable TableB;
		const FFluxPrimeAnimationNotifyCompileResult ResultB =
			FluxPrimeAnimationNotifyCompile::Compile(Data, StateTable, NotifyTable, TableB);
		TestTrue(TEXT("(StateTable, NotifyTable) convenience overload succeeds"), ResultB.bSuccess);
		TestEqual(TEXT("(StateTable, NotifyTable) resolves NotifyIdB"), TableB.FlatNotifies[0].AnimationNotifyID, NotifyIdB);
	}

	// Empty GlobalNotifyTable succeeds when definitions author no notifies, and rejects when one is authored.
	{
		TArray<TObjectPtr<UFluxPrimeAnimationData>> Data;
		UFluxPrimeAnimationData* Animation = MakeAnimation(Data, 1);
		Animation->DataAnimations[0].StateTag = TAG_CompileState;
		Animation->DataAnimations[0].AnimationStartFrame = 0;
		Animation->DataAnimations[0].AnimationEndFrame = 10;

		FFluxPrimeGlobalNotifyTable EmptyNotifyTable;
		FFluxPrimeRuntimeAnimationNotifyTable Table;
		const FFluxPrimeAnimationNotifyCompileResult NoNotifyResult =
			FluxPrimeAnimationNotifyCompile::Compile(Data, StateTable, EmptyNotifyTable, Table);
		TestTrue(TEXT("Empty notify table succeeds when no notifies are authored"), NoNotifyResult.bSuccess);
		TestEqual(TEXT("No notifies produces empty flat buffer"), Table.FlatNotifies.Num(), 0);

		AddNotify(Animation->DataAnimations[0], TAG_CompileNotifyA, 4);
		const FFluxPrimeAnimationNotifyCompileResult MissingNotifyResult =
			FluxPrimeAnimationNotifyCompile::Compile(Data, StateTable, EmptyNotifyTable, Table);
		TestFalse(TEXT("Authored notify against empty notify table is rejected"), MissingNotifyResult.bSuccess);
		TestTrue(TEXT("Rejection records an error"), MissingNotifyResult.Errors.Num() > 0);
	}

	// Reject empty state table, overflow (> 128), unregistered state tag, and out-of-range frame.
	{
		TArray<TObjectPtr<UFluxPrimeAnimationData>> Data;
		UFluxPrimeAnimationData* Animation = MakeAnimation(Data, 1);
		Animation->DataAnimations[0].StateTag = TAG_CompileState;
		Animation->DataAnimations[0].AnimationStartFrame = 0;
		Animation->DataAnimations[0].AnimationEndFrame = 10;

		FFluxPrimeGlobalStateTable EmptyStateTable;
		FFluxPrimeRuntimeAnimationNotifyTable Table;
		const FFluxPrimeAnimationNotifyCompileResult EmptyResult =
			FluxPrimeAnimationNotifyCompile::Compile(Data, EmptyStateTable, NotifyTable, Table);
		TestFalse(TEXT("Empty state table is rejected"), EmptyResult.bSuccess);

		TArray<FGameplayTag> OverflowStates;
		OverflowStates.SetNum(FluxPrimeMaxGlobalStateCount + 1);
		const FFluxPrimeAnimationNotifyCompileResult OverflowResult =
			FluxPrimeAnimationNotifyCompile::Compile(Data, OverflowStates, NotifyTable, Table);
		TestFalse(TEXT("State table exceeding int8 limit is rejected"), OverflowResult.bSuccess);

		FFluxPrimeGlobalStateTable OnlyOtherState;
		OnlyOtherState.RegisterState(TAG_CompileStateOther);
		const FFluxPrimeAnimationNotifyCompileResult UnregisteredStateResult =
			FluxPrimeAnimationNotifyCompile::Compile(Data, OnlyOtherState, NotifyTable, Table);
		TestFalse(TEXT("Unregistered state tag is rejected"), UnregisteredStateResult.bSuccess);

		AddNotify(Animation->DataAnimations[0], TAG_CompileNotifyA, 25);
		const FFluxPrimeAnimationNotifyCompileResult OutOfRangeResult =
			FluxPrimeAnimationNotifyCompile::Compile(Data, StateTable, NotifyTable, Table);
		TestFalse(TEXT("Out-of-range notify frame is rejected"), OutOfRangeResult.bSuccess);
	}

	return true;
}
#endif
