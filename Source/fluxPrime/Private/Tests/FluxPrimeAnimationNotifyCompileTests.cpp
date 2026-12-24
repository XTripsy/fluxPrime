#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Generics/Data/FluxPrimeAnimationIdentity.h"
#include "Generics/Systems/Animation/FluxPrimeAnimationNotifyCompile.h"
#include "NativeGameplayTags.h"
#include <limits>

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
	Animation->SampleRate = 30.0f;
	Animation->NumFrames = 41;
	Animation->Animations.AddDefaulted_GetRef().EndFrame = 40;
	Animation->DataAnimations.SetNum(DefinitionCount);
	for (FFluxPrimeAnimationDefinition& Definition : Animation->DataAnimations)
	{
		Definition.Variants.AddDefaulted_GetRef().AnimationEndFrame = 40;
	}
	Out.Add(Animation);
	return Animation;
}

void AddNotify(FFluxPrimeAnimationVariant& Clip, FGameplayTag Tag, int32 Frame)
{
	FFluxPrimeAnimationNotify& Notify = Clip.Notifies.AddDefaulted_GetRef();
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
	for (int32 Index = 0; Index < 12; ++Index)
	{
		AddNotify(Walk.Variants[0], (Index % 2 == 0) ? TAG_CompileNotifyA : TAG_CompileNotifyB, 40 - Index);
	}

	FFluxPrimeRuntimeAnimationNotifyTable Table;
	const FFluxPrimeAnimationNotifyCompileResult Result =
		FluxPrimeAnimationNotifyCompile::Compile(Data, MakeStateIDs(), MakeNotifyIDs(), CompileStateCount, Table);

	if (!TestTrue(TEXT("Twelve notifies compile"), Result.bSuccess)) return false;
	TestEqual(TEXT("State ranges cover the global state table"), Table.StateRanges.Num(), CompileStateCount);
	TestEqual(TEXT("State clip ranges cover the global state table"), Table.StateClipRanges.Num(), CompileStateCount);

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
	AddNotify(First.Variants[0], TAG_CompileNotifyA, 5);

	FFluxPrimeAnimationDefinition& Second = Animation->DataAnimations[1];
	Second.StateTag = TAG_CompileState;
	AddNotify(Second.Variants[0], TAG_CompileNotifyA, 1);

	FFluxPrimeRuntimeAnimationNotifyTable Table;
	const FFluxPrimeAnimationNotifyCompileResult Result =
		FluxPrimeAnimationNotifyCompile::Compile(Data, MakeStateIDs(), MakeNotifyIDs(), CompileStateCount, Table);

	TestFalse(TEXT("Duplicate state fails"), Result.bSuccess);
	if (!TestEqual(TEXT("One duplicate diagnostic"), Result.Errors.Num(), 1)) return false;
	TestEqual(TEXT("Duplicate field"), Result.Errors[0].Field, FString(TEXT("DataAnimations[1].StateTag")));
	TestTrue(TEXT("Original field identified"), Result.Errors[0].Message.Contains(TEXT("DataAnimations[0].StateTag")));
	TestEqual(TEXT("Diagnostic archetype"), Result.Errors[0].Archetype, 0);
	TestTrue(TEXT("Diagnostic state"), Result.Errors[0].StateTag == TAG_CompileState);
	TestTrue(TEXT("Duplicate publishes neither definition"), Table.FlatClips.IsEmpty() && Table.FlatNotifies.IsEmpty());

	Second.StateTag = TAG_CompileStateOther;
	const FFluxPrimeAnimationNotifyCompileResult Alias = FluxPrimeAnimationNotifyCompile::Compile(
		Data,
		[](FGameplayTag) { return CompileStateId; },
		MakeNotifyIDs(),
		CompileStateCount,
		Table);
	TestFalse(TEXT("Distinct tags resolving to one slot also fail"), Alias.bSuccess);
	TestTrue(TEXT("Alias diagnostic names the second tag"),
		Alias.Errors.Num() == 1
		&& Alias.Errors[0].StateTag == TAG_CompileStateOther
		&& Alias.Errors[0].Field == TEXT("DataAnimations[1].StateTag"));

	// The same slot is legal in a different archetype. Only a duplicate within it invalidates the whole table.
	UFluxPrimeAnimationData* Other = MakeAnimation(Data, 1);
	Other->DataAnimations[0].StateTag = TAG_CompileState;
	FFluxPrimeAnimationVariant& Extra = Other->DataAnimations[0].Variants.AddDefaulted_GetRef();
	Extra.AnimationEndFrame = 40;
	Extra.Weight = 3.0f;
	AddNotify(Extra, TAG_CompileNotifyB, 2);

	FFluxPrimeGlobalStateTable StateTable;
	StateTable.RegisterState(TAG_CompileState);      // 0
	StateTable.RegisterState(TAG_CompileStateOther); // 1
	FFluxPrimeGlobalNotifyTable NotifyTable;
	NotifyTable.RegisterNotify(TAG_CompileNotifyA);
	NotifyTable.RegisterNotify(TAG_CompileNotifyB);

	FluxPrimeAnimationNotifyCompile::FCompiledAnimationTable Compiled;
	const auto Recompile = [&]()
	{
		return FluxPrimeAnimationNotifyCompile::Compile(Data, StateTable.View(), NotifyTable.View(), Compiled);
	};
	if (!TestTrue(TEXT("Shared state across archetypes compiles on TConstArrayView path"), Recompile().bSuccess)) return false;
	TestEqual(TEXT("First archetype retains its single-clip StateRanges slice"), Compiled.Table.GetRange(0, 0).Count, 1);
	TestEqual(TEXT("Multi-variant archetype never merges legacy StateRanges"), Compiled.Table.GetRange(1, 0).Count, 0);
	TestEqual(TEXT("Multi-variant archetype exposes 2 clips in StateClipRanges"), Compiled.Table.StateClipRanges[2].Count, 2);

	Other->DataAnimations.Add(First);
	const FFluxPrimeAnimationNotifyCompileResult Duplicate = Recompile();
	TestFalse(TEXT("Late duplicate invalidates the previous compile"), Duplicate.bSuccess);
	TestTrue(TEXT("Duplicate belongs to archetype one"),
		Duplicate.Errors.Num() == 1
		&& Duplicate.Errors[0].Archetype == 1
		&& Duplicate.Errors[0].Field == TEXT("DataAnimations[1].StateTag"));
	TestTrue(TEXT("No earlier archetype or slice survives failed recompile"),
		Compiled.Table.GlobalStateCount == 0
		&& Compiled.Table.StateClipRanges.IsEmpty()
		&& Compiled.Table.StateRanges.IsEmpty()
		&& Compiled.Table.FlatClips.IsEmpty()
		&& Compiled.Table.FlatNotifies.IsEmpty());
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
		AddNotify(Walk.Variants[0], TAG_CompileState, 5); // valid state tag, unregistered as a notify

		FFluxPrimeRuntimeAnimationNotifyTable Table;
		const FFluxPrimeAnimationNotifyCompileResult Result =
			FluxPrimeAnimationNotifyCompile::Compile(Data, MakeStateIDs(), MakeNotifyIDs(), CompileStateCount, Table);
		TestFalse(TEXT("Unregistered notify tag is rejected"), Result.bSuccess);
		if (!TestEqual(TEXT("Rejection reports an error"), Result.Errors.Num(), 1)) return false;
		TestEqual(TEXT("Unregistered notify path"), Result.Errors[0].Field,
			FString(TEXT("DataAnimations[0].Variants[0].Notifies[0].AnimationNotifyTag")));
	}

	{
		TArray<TObjectPtr<UFluxPrimeAnimationData>> Data;
		UFluxPrimeAnimationData* Animation = MakeAnimation(Data, 1);
		FFluxPrimeAnimationDefinition& Walk = Animation->DataAnimations[0];
		Walk.StateTag = TAG_CompileState;
		AddNotify(Walk.Variants[0], TAG_CompileNotifyA, 41); // outside the clip

		FFluxPrimeRuntimeAnimationNotifyTable Table;
		const FFluxPrimeAnimationNotifyCompileResult Result =
			FluxPrimeAnimationNotifyCompile::Compile(Data, MakeStateIDs(), MakeNotifyIDs(), CompileStateCount, Table);
		TestFalse(TEXT("Notify outside the clip is rejected"), Result.bSuccess);
		if (!TestEqual(TEXT("One frame rejection"), Result.Errors.Num(), 1)) return false;
		TestEqual(TEXT("Frame path"), Result.Errors[0].Field,
			FString(TEXT("DataAnimations[0].Variants[0].Notifies[0].AnimationNotifyFrame")));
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
	FFluxPrimeAnimationVariant& Clip = Walk.Variants[0];
	for (int32 Index = 0; Index < 12; ++Index)
	{
		AddNotify(Clip, TAG_CompileNotifyA, Index);
	}

	FFluxPrimeRuntimeAnimationNotifyTable Table;
	if (!TestTrue(TEXT("Initial compile succeeds"),
		FluxPrimeAnimationNotifyCompile::Compile(Data, MakeStateIDs(), MakeNotifyIDs(), CompileStateCount, Table).bSuccess))
	{
		return false;
	}
	TestEqual(TEXT("Initial compile packs twelve"), Table.GetRange(0, CompileStateId).Count, 12);

	Clip.Notifies.SetNum(2);
	Clip.Notifies[0].AnimationNotifyFrame = 1;
	Clip.Notifies[1].AnimationNotifyFrame = 2;
	const FFluxPrimeAnimationNotifyCompileResult Result =
		FluxPrimeAnimationNotifyCompile::Compile(Data, MakeStateIDs(), MakeNotifyIDs(), CompileStateCount, Table);

	if (!TestTrue(TEXT("Recompile succeeds"), Result.bSuccess)) return false;
	TestEqual(TEXT("Recompile replaces the slice"), Table.GetRange(0, CompileStateId).Count, 2);
	TestEqual(TEXT("Recompile drops stale entries"), Table.FlatNotifies.Num(), 2);

	Clip.Notifies[1].AnimationNotifyFrame = -1;
	TestFalse(TEXT("Recompile fails after a valid prefix"),
		FluxPrimeAnimationNotifyCompile::Compile(Data, MakeStateIDs(), MakeNotifyIDs(), CompileStateCount, Table).bSuccess);
	TestEqual(TEXT("Failed compile resets dimensions"), Table.GlobalStateCount, 0);
	TestTrue(TEXT("Failed compile drops every old slice"),
		Table.FlatClips.IsEmpty()
		&& Table.StateClipRanges.IsEmpty()
		&& Table.FlatNotifies.IsEmpty()
		&& Table.StateRanges.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeNotifyCompileSlicesTest, "FluxPrime.High.NotifyCompileSlices",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeNotifyCompileSlicesTest::RunTest(const FString& Parameters)
{
	TArray<TObjectPtr<UFluxPrimeAnimationData>> Data;
	UFluxPrimeAnimationData* Animation = MakeAnimation(Data, 2);
	Animation->NumFrames = 65535;
	Animation->Animations[0].EndFrame = 65533;
	FAnimToTextureAnimInfo& Last = Animation->Animations.AddDefaulted_GetRef();
	Last.StartFrame = 65534;
	Last.EndFrame = 65534;

	FFluxPrimeAnimationDefinition& Other = Animation->DataAnimations[0];
	Other.StateTag = TAG_CompileStateOther;
	Other.Variants[0].AnimationIndex = 1;
	Other.Variants[0].AnimationStartFrame = 65534;
	Other.Variants[0].AnimationEndFrame = 65534;

	FFluxPrimeAnimationDefinition& State = Animation->DataAnimations[1];
	State.StateTag = TAG_CompileState;
	State.AnimationForceNotify = true;
	State.bRerollOnLoop = true;
	State.Variants.SetNum(2);
	for (FFluxPrimeAnimationVariant& Clip : State.Variants)
	{
		Clip.AnimationEndFrame = 65533;
	}
	AddNotify(State.Variants[0], TAG_CompileNotifyA, 65533);
	AddNotify(State.Variants[0], TAG_CompileNotifyB, 5);
	AddNotify(State.Variants[0], TAG_CompileNotifyA, 5);
	AddNotify(State.Variants[1], TAG_CompileNotifyB, 0);

	UFluxPrimeAnimationData* Second = MakeAnimation(Data, 1);
	Second->DataAnimations[0].StateTag = TAG_CompileState;
	AddNotify(Second->DataAnimations[0].Variants[0], TAG_CompileNotifyA, 2);

	int32 Resolutions = 0;
	const FGetNotifyID Resolve = MakeNotifyIDs();
	FFluxPrimeRuntimeAnimationNotifyTable Table;
	const FFluxPrimeAnimationNotifyCompileResult Result = FluxPrimeAnimationNotifyCompile::Compile(
		Data,
		MakeStateIDs(),
		[&](FGameplayTag Tag) { ++Resolutions; return Resolve(Tag); },
		CompileStateCount,
		Table);

	if (!TestTrue(TEXT("65535 frames with repeated bake references compile"), Result.bSuccess)) return false;
	TestEqual(TEXT("One resolution per notify"), Resolutions, 5);
	if (!TestEqual(TEXT("Every slot exists"), Table.StateClipRanges.Num(), 2 * CompileStateCount)
		|| !TestEqual(TEXT("Every variant exists"), Table.FlatClips.Num(), 4)
		|| !TestEqual(TEXT("Every event exists"), Table.FlatNotifies.Num(), 5))
	{
		return false;
	}

	TestEqual(TEXT("Unauthored slot"), Table.StateClipRanges[0].Count, 0);
	const FFluxPrimeRuntimeStateClipRange& Range = Table.StateClipRanges[CompileStateId];
	TestEqual(TEXT("Slot order precedes definition order"), Range.Start, 0);
	TestEqual(TEXT("Two clips"), Range.Count, 2);
	TestTrue(TEXT("State flags preserved"), Range.bForceNotify && Range.bRerollOnLoop);
	TestEqual(TEXT("First slice length"), Table.FlatClips[0].NotifyRange.Count, 3);
	TestEqual(TEXT("Stable first tie"), Table.FlatNotifies[0].AnimationNotifyID, 9);
	TestEqual(TEXT("Stable second tie"), Table.FlatNotifies[1].AnimationNotifyID, 7);
	TestEqual(TEXT("Last frame in first slice"), Table.FlatNotifies[2].AnimationNotifyFrame, 65533);
	TestEqual(TEXT("Second slice offset"), Table.FlatClips[1].NotifyRange.Start, 3);
	TestEqual(TEXT("Second slice length"), Table.FlatClips[1].NotifyRange.Count, 1);
	TestEqual(TEXT("Second clip starts at frame zero"), Table.FlatNotifies[3].AnimationNotifyFrame, 0);
	TestEqual(TEXT("One-frame clip start"), Table.FlatClips[2].StartFrame, uint16(65534));
	TestEqual(TEXT("One-frame clip end"), Table.FlatClips[2].EndFrame, uint16(65534));
	TestEqual(TEXT("Silent clip remains valid"), Table.FlatClips[2].NotifyRange.Count, 0);
	TestEqual(TEXT("Second archetype offset"), Table.StateClipRanges[CompileStateCount + CompileStateId].Start, 3);
	TestEqual(TEXT("Second archetype notify offset"), Table.GetRange(1, CompileStateId).Start, 4);

	Animation->NumFrames = 65536;
	const FFluxPrimeAnimationNotifyCompileResult Overflow =
		FluxPrimeAnimationNotifyCompile::Compile(Data, MakeStateIDs(), MakeNotifyIDs(), CompileStateCount, Table);
	TestFalse(TEXT("65536 frames fail even when all selected indices fit"), Overflow.bSuccess);
	TestTrue(TEXT("Frame budget diagnostic"), Overflow.Errors.Num() == 1 && Overflow.Errors[0].Field == TEXT("NumFrames"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeNotifyCompileBoundsTest, "FluxPrime.High.NotifyCompileBounds",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeNotifyCompileBoundsTest::RunTest(const FString& Parameters)
{
	TArray<TObjectPtr<UFluxPrimeAnimationData>> Data;
	UFluxPrimeAnimationData* Animation = MakeAnimation(Data, 1);
	Animation->DataAnimations[0].StateTag = TAG_CompileState;
	FFluxPrimeAnimationVariant& Clip = Animation->DataAnimations[0].Variants[0];

	FFluxPrimeGlobalStateTable StateTable;
	StateTable.RegisterState(TAG_CompileState);
	FFluxPrimeGlobalNotifyTable NotifyTable;

	FluxPrimeAnimationNotifyCompile::FCompiledAnimationTable Compiled;
	auto Compile = [&]()
	{
		return FluxPrimeAnimationNotifyCompile::Compile(Data, StateTable.View(), NotifyTable.View(), Compiled).bSuccess;
	};

	Clip.AnimationIndex = INDEX_NONE;
	TestFalse(TEXT("Invalid VAT index"), Compile());
	Clip.AnimationIndex = 0;

	Clip.AnimationEndFrame = 39;
	TestFalse(TEXT("Stale cached bounds"), Compile());
	Clip.AnimationEndFrame = 40;

	Clip.Weight = 0.0f;
	TestFalse(TEXT("Zero weight rejected"), Compile());
	Clip.Weight = -1.0f;
	TestFalse(TEXT("Negative weight rejected"), Compile());
	Clip.Weight = std::numeric_limits<float>::quiet_NaN();
	TestFalse(TEXT("NaN weight rejected"), Compile());
	Clip.Weight = std::numeric_limits<float>::infinity();
	TestFalse(TEXT("Infinite weight rejected"), Compile());
	Clip.Weight = 1.0f;

	Animation->Animations.AddDefaulted_GetRef().EndFrame = 41;
	TestFalse(TEXT("Unreferenced bake out of bounds"), Compile());
	Animation->Animations.SetNum(1);

	Animation->SampleRate = 0.0f;
	TestFalse(TEXT("Invalid sample rate"), Compile());
	Animation->SampleRate = 30.0f;

	Data.Init(Animation, 128);
	TestTrue(TEXT("Archetype 127 fits"), Compile());
	Data.Add(Animation);
	TestFalse(TEXT("Archetype 128 cannot fit"), Compile());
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
		for (int32 Index = 0; Index < 10; ++Index)
		{
			AddNotify(Archetype0->DataAnimations[0].Variants[0],
				(Index % 2 == 0) ? TAG_CompileNotifyA : TAG_CompileNotifyB, 30 - Index);
		}

		UFluxPrimeAnimationData* Archetype1 = MakeAnimation(Data, 1);
		Archetype1->Animations[0].StartFrame = 5;
		Archetype1->Animations[0].EndFrame = 15;
		Archetype1->DataAnimations[0].StateTag = TAG_CompileStateOther;
		Archetype1->DataAnimations[0].Variants[0].AnimationStartFrame = 5;
		Archetype1->DataAnimations[0].Variants[0].AnimationEndFrame = 15;
		AddNotify(Archetype1->DataAnimations[0].Variants[0], TAG_CompileNotifyB, 12);
		AddNotify(Archetype1->DataAnimations[0].Variants[0], TAG_CompileNotifyA, 7);

		FluxPrimeAnimationNotifyCompile::FCompiledAnimationTable Compiled;
		const FFluxPrimeAnimationNotifyCompileResult Result =
			FluxPrimeAnimationNotifyCompile::Compile(Data, StateTable.View(), NotifyTable.View(), Compiled);

		const FFluxPrimeRuntimeAnimationNotifyTable& Table = Compiled.Table;
		if (!TestTrue(TEXT("View-based compile succeeds"), Result.bSuccess)) return false;
		TestEqual(TEXT("GlobalStateCount matches StateTable.Num()"), Table.GlobalStateCount, 2);
		TestEqual(TEXT("StateRanges sized to Archetypes * States"), Table.StateRanges.Num(), 4);
		TestEqual(TEXT("StateClipRanges sized to Archetypes * States"), Table.StateClipRanges.Num(), 4);
		TestEqual(TEXT("FlatClips holds both single-clip variants"), Table.FlatClips.Num(), 2);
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
		AddNotify(Animation->DataAnimations[0].Variants[0], TAG_CompileNotifyB, 6);

		FFluxPrimeRuntimeAnimationNotifyTable TableA;
		const FFluxPrimeAnimationNotifyCompileResult ResultA =
			FluxPrimeAnimationNotifyCompile::Compile(Data, StateTable.View(), NotifyTable, TableA);
		if (!TestTrue(TEXT("(StateView, NotifyTable) convenience overload succeeds"), ResultA.bSuccess)) return false;
		TestEqual(TEXT("(StateView, NotifyTable) resolves NotifyIdB"), TableA.FlatNotifies[0].AnimationNotifyID, NotifyIdB);

		FFluxPrimeRuntimeAnimationNotifyTable TableB;
		const FFluxPrimeAnimationNotifyCompileResult ResultB =
			FluxPrimeAnimationNotifyCompile::Compile(Data, StateTable, NotifyTable, TableB);
		if (!TestTrue(TEXT("(StateTable, NotifyTable) convenience overload succeeds"), ResultB.bSuccess)) return false;
		TestEqual(TEXT("(StateTable, NotifyTable) resolves NotifyIdB"), TableB.FlatNotifies[0].AnimationNotifyID, NotifyIdB);
	}

	// Empty GlobalNotifyTable succeeds when definitions author no notifies, and rejects when one is authored.
	{
		TArray<TObjectPtr<UFluxPrimeAnimationData>> Data;
		UFluxPrimeAnimationData* Animation = MakeAnimation(Data, 1);
		Animation->DataAnimations[0].StateTag = TAG_CompileState;

		FFluxPrimeGlobalNotifyTable EmptyNotifyTable;
		FFluxPrimeRuntimeAnimationNotifyTable Table;
		const FFluxPrimeAnimationNotifyCompileResult NoNotifyResult =
			FluxPrimeAnimationNotifyCompile::Compile(Data, StateTable, EmptyNotifyTable, Table);
		TestTrue(TEXT("Empty notify table succeeds when no notifies are authored"), NoNotifyResult.bSuccess);
		TestEqual(TEXT("No notifies produces empty flat buffer"), Table.FlatNotifies.Num(), 0);

		AddNotify(Animation->DataAnimations[0].Variants[0], TAG_CompileNotifyA, 4);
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

		AddNotify(Animation->DataAnimations[0].Variants[0], TAG_CompileNotifyA, 45);
		const FFluxPrimeAnimationNotifyCompileResult OutOfRangeResult =
			FluxPrimeAnimationNotifyCompile::Compile(Data, StateTable, NotifyTable, Table);
		TestFalse(TEXT("Out-of-range notify frame is rejected"), OutOfRangeResult.bSuccess);
	}

	return true;
}
#endif
