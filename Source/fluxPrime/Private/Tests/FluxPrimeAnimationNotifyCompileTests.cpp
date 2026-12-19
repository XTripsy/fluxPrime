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
	Animation->SampleRate = 30.0f;
	Animation->NumFrames = 41;
	Animation->Animations.AddDefaulted_GetRef().EndFrame = 40;
	Animation->DataAnimations.SetNum(DefinitionCount);
	for (auto& Definition : Animation->DataAnimations)
	{
		Definition.Variants.AddDefaulted_GetRef().AnimationEndFrame = 40;
	}
	Out.Add(Animation);
	return Animation;
}

void AddNotify(FFluxPrimeAnimationVariant& Clip, FGameplayTag Tag, int32 Frame)
{
	FFluxCrowdsAnimationNotify& Notify = Clip.Notifies.AddDefaulted_GetRef();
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
	const auto Alias = FluxPrimeAnimationNotifyCompile::Compile(Data, [](FGameplayTag) { return CompileStateId; },
		MakeNotifyIDs(), CompileStateCount, Table);
	TestFalse(TEXT("Distinct tags resolving to one slot also fail"), Alias.bSuccess);
	TestTrue(TEXT("Alias diagnostic names the second tag"), Alias.Errors.Num() == 1
		&& Alias.Errors[0].StateTag == TAG_CompileStateOther && Alias.Errors[0].Field == TEXT("DataAnimations[1].StateTag"));

	// The same slot is legal in a different archetype. Only a duplicate within it invalidates the whole table.
	auto* Other = MakeAnimation(Data, 1);
	Other->DataAnimations[0].StateTag = TAG_CompileState;
	auto& Extra = Other->DataAnimations[0].Variants.AddDefaulted_GetRef();
	Extra.AnimationEndFrame = 40;
	Extra.Weight = 3.f;
	AddNotify(Extra, TAG_CompileNotifyB, 2);
	FluxPrimeAnimationNotifyCompile::FCompiledAnimationTable Weighted;
	const auto Recompile = [&]()
	{
		return FluxPrimeAnimationNotifyCompile::Compile(Data, MakeStateIDs(), MakeNotifyIDs(), CompileStateCount, Weighted);
	};
	if (!TestTrue(TEXT("Shared state across archetypes compiles"), Recompile().bSuccess)) return false;
	TestEqual(TEXT("Only the second archetype needs a sampler"), Weighted.FlatSamplers.Num(), 2);
	TestEqual(TEXT("First archetype retains its single slice"), Weighted.Table.GetRange(0, CompileStateId).Count, 1);
	TestEqual(TEXT("Legacy lookup cannot merge variant events"), Weighted.Table.GetRange(1, CompileStateId).Count, 0);
	Other->DataAnimations.Add(First);
	const auto Duplicate = Recompile();
	TestFalse(TEXT("Late duplicate invalidates the previous compile"), Duplicate.bSuccess);
	TestTrue(TEXT("Duplicate belongs to archetype one"), Duplicate.Errors.Num() == 1
		&& Duplicate.Errors[0].Archetype == 1 && Duplicate.Errors[0].Field == TEXT("DataAnimations[1].StateTag"));
	TestTrue(TEXT("No earlier archetype or sampler survives"), Weighted.Table.StateClipRanges.IsEmpty()
		&& Weighted.Table.StateRanges.IsEmpty() && Weighted.Table.FlatClips.IsEmpty()
		&& Weighted.Table.FlatNotifies.IsEmpty() && Weighted.FlatSamplers.IsEmpty());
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
	auto& Clip = Walk.Variants[0];
	for (int32 Index = 0; Index < 12; ++Index)
	{
		AddNotify(Clip, TAG_CompileNotifyA, Index);
	}

	FFluxPrimeRuntimeAnimationNotifyTable Table;
	if (!TestTrue(TEXT("Initial compile succeeds"),
		FluxPrimeAnimationNotifyCompile::Compile(Data, MakeStateIDs(), MakeNotifyIDs(), CompileStateCount, Table).bSuccess)) return false;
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
	TestTrue(TEXT("Failed compile drops every old slice"), Table.FlatClips.IsEmpty() && Table.StateClipRanges.IsEmpty()
		&& Table.FlatNotifies.IsEmpty() && Table.StateRanges.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeNotifyCompileSlicesTest, "FluxPrime.High.NotifyCompileSlices",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeNotifyCompileSlicesTest::RunTest(const FString& Parameters)
{
	TArray<TObjectPtr<UFluxPrimeAnimationData>> Data;
	auto* Animation = MakeAnimation(Data, 2);
	Animation->NumFrames = 65535;
	Animation->Animations[0].EndFrame = 65533;
	auto& Last = Animation->Animations.AddDefaulted_GetRef();
	Last.StartFrame = Last.EndFrame = 65534;

	auto& Other = Animation->DataAnimations[0];
	Other.StateTag = TAG_CompileStateOther;
	Other.Variants[0].AnimationIndex = 1;
	Other.Variants[0].AnimationStartFrame = Other.Variants[0].AnimationEndFrame = 65534;
	auto& State = Animation->DataAnimations[1];
	State.StateTag = TAG_CompileState;
	State.AnimationForceNotify = true;
	State.bRerollOnLoop = true;
	State.Variants.SetNum(2);
	for (auto& Clip : State.Variants) Clip.AnimationEndFrame = 65533;
	AddNotify(State.Variants[0], TAG_CompileNotifyA, 65533);
	AddNotify(State.Variants[0], TAG_CompileNotifyB, 5);
	AddNotify(State.Variants[0], TAG_CompileNotifyA, 5);
	AddNotify(State.Variants[1], TAG_CompileNotifyB, 0);
	auto* Second = MakeAnimation(Data, 1);
	Second->DataAnimations[0].StateTag = TAG_CompileState;
	AddNotify(Second->DataAnimations[0].Variants[0], TAG_CompileNotifyA, 2);

	int32 Resolutions = 0;
	const auto Resolve = MakeNotifyIDs();
	FFluxPrimeRuntimeAnimationNotifyTable Table;
	const auto Result = FluxPrimeAnimationNotifyCompile::Compile(Data, MakeStateIDs(),
		[&](FGameplayTag Tag) { ++Resolutions; return Resolve(Tag); }, CompileStateCount, Table);
	if (!TestTrue(TEXT("65535 frames with repeated bake references compile"), Result.bSuccess)) return false;
	TestEqual(TEXT("One resolution per notify"), Resolutions, 5);
	if (!TestEqual(TEXT("Every slot exists"), Table.StateClipRanges.Num(), 2 * CompileStateCount)
		|| !TestEqual(TEXT("Every variant exists"), Table.FlatClips.Num(), 4)
		|| !TestEqual(TEXT("Every event exists"), Table.FlatNotifies.Num(), 5)) return false;
	TestEqual(TEXT("Unauthored slot"), Table.StateClipRanges[0].Count, 0);
	const auto& Range = Table.StateClipRanges[CompileStateId];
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
	const auto Overflow = FluxPrimeAnimationNotifyCompile::Compile(Data, MakeStateIDs(), MakeNotifyIDs(), CompileStateCount, Table);
	TestFalse(TEXT("65536 frames fail even when all selected indices fit"), Overflow.bSuccess);
	TestTrue(TEXT("Frame budget diagnostic"), Overflow.Errors.Num() == 1 && Overflow.Errors[0].Field == TEXT("NumFrames"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeNotifyCompileBoundsTest, "FluxPrime.High.NotifyCompileBounds",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeNotifyCompileBoundsTest::RunTest(const FString& Parameters)
{
	TArray<TObjectPtr<UFluxPrimeAnimationData>> Data;
	auto* Animation = MakeAnimation(Data, 1);
	Animation->DataAnimations[0].StateTag = TAG_CompileState;
	auto& Clip = Animation->DataAnimations[0].Variants[0];
	FFluxPrimeRuntimeAnimationNotifyTable Table;
	auto Compile = [&]()
	{
		return FluxPrimeAnimationNotifyCompile::Compile(Data, MakeStateIDs(), MakeNotifyIDs(), CompileStateCount, Table).bSuccess;
	};
	Clip.AnimationIndex = INDEX_NONE;
	TestFalse(TEXT("Invalid VAT index"), Compile());
	Clip.AnimationIndex = 0;
	Clip.AnimationEndFrame = 39;
	TestFalse(TEXT("Stale cached bounds"), Compile());
	Clip.AnimationEndFrame = 40;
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
#endif
