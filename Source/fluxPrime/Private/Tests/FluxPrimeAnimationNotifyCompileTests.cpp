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
	FFluxCrowdsAnimationNotify& Notify = Definition.Notifies.AddDefaulted_GetRef();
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
#endif
