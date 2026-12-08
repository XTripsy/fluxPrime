#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Framework/Data/Wrapper/FluxPrimeWrapperInt.h"
#include "Framework/Systems/StateMachine/FluxPrimeBaseStateMachineSystem.h"
#include "Framework/Systems/StateMachine/FluxPrimeBaseStateTransition.h"
#include "FluxPrimeStateMachineTestTypes.h"
#include "NativeGameplayTags.h"

UE_DEFINE_GAMEPLAY_TAG_STATIC(TagTransitionTestS0, "FluxPrime.Tests.Transition.S0");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagTransitionTestS1, "FluxPrime.Tests.Transition.S1");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagTransitionTestS2, "FluxPrime.Tests.Transition.S2");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagTransitionTestOverflow, "FluxPrime.Tests.Transition.Overflow");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagTransitionTestStateBuf, "FluxPrime.Tests.Transition.StateBuf");

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeTransitionFragmentAddTest,
	"FluxPrime.StateMachine.Authoring.AddTransitionFragment",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeTransitionFragmentAddTest::RunTest(const FString& Parameters)
{
	FFluxPrimeBaseStateTransition Transition;
	TestEqual(TEXT("Starts empty"), Transition.GetTransitionFragments().Num(), 0);

	FFluxPrimeTransitionFragment& Added = Transition.AddTransitionFragment();
	TestEqual(TEXT("Add appends one fragment"), Transition.GetTransitionFragments().Num(), 1);
	TestTrue(TEXT("Added fragment returns the stored entry"), &Added == &Transition.GetTransitionFragments()[0]);

	Transition.AddTransitionFragment();
	TestEqual(TEXT("Add appends again"), Transition.GetTransitionFragments().Num(), 2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeTransitionFragmentRemoveTest,
	"FluxPrime.StateMachine.Authoring.RemoveTransitionFragment",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeTransitionFragmentRemoveTest::RunTest(const FString& Parameters)
{
	FFluxPrimeBaseStateTransition Transition;
	FFluxPrimeTransitionFragment& First = Transition.AddTransitionFragment();
	First.FromStateTag = FGameplayTag::RequestGameplayTag(TEXT("FluxPrime.Tests.Authoring.Idle"), false);
	Transition.AddTransitionFragment();

	TestFalse(TEXT("Out-of-range removal is rejected"), Transition.RemoveTransitionFragment(5));
	TestTrue(TEXT("Removal succeeds"), Transition.RemoveTransitionFragment(0));
	TestEqual(TEXT("One fragment remains"), Transition.GetTransitionFragments().Num(), 1);

	TestTrue(TEXT("Removing the last fragment succeeds"), Transition.RemoveTransitionFragment(0));
	TestEqual(TEXT("No fragments remain"), Transition.GetTransitionFragments().Num(), 0);
	TestFalse(TEXT("Removing from an empty list is rejected"), Transition.RemoveTransitionFragment(0));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeTransitionFragmentRetypeTest,
	"FluxPrime.StateMachine.Authoring.SetTransitionFragmentType",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeTransitionFragmentRetypeTest::RunTest(const FString& Parameters)
{
	FFluxPrimeBaseStateTransition Transition;
	Transition.AddTransitionFragment();

	TestTrue(TEXT("Retype to a registered condition succeeds"),
		Transition.SetTransitionFragmentType(0, FFluxPrimeRegistryTestTransition::StaticStruct()));
	TestTrue(TEXT("Fragment holds the first condition"),
		Transition.GetTransitionFragments()[0].TransitionFragment.GetScriptStruct() ==
			FFluxPrimeRegistryTestTransition::StaticStruct());

	TestTrue(TEXT("Retype to a second condition succeeds"),
		Transition.SetTransitionFragmentType(0, FFluxPrimeRegistryTestTransitionB::StaticStruct()));
	TestTrue(TEXT("Fragment holds the second condition"),
		Transition.GetTransitionFragments()[0].TransitionFragment.GetScriptStruct() ==
			FFluxPrimeRegistryTestTransitionB::StaticStruct());

	TestFalse(TEXT("Out-of-range retype is rejected"),
		Transition.SetTransitionFragmentType(3, FFluxPrimeRegistryTestTransitionB::StaticStruct()));
	TestFalse(TEXT("Null type is rejected"), Transition.SetTransitionFragmentType(0, nullptr));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeTransitionExecutionAndLimitTest,
	"FluxPrime.StateMachine.Runtime.TransitionBreakAndInt8Limit",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeTransitionExecutionAndLimitTest::RunTest(const FString& Parameters)
{
	struct FTestableStateTransition : FFluxPrimeBaseStateTransition
	{
		int32 Register(FFluxPrimeTransitionConditionExecute Fn, const FGetStateID& Resolver,
			FInstancedStruct& Data, FGameplayTag From, FGameplayTag To)
		{
			return RegisterTransition(Fn, Resolver, Data, From, To);
		}
	};

	const FGetStateID Resolver = [](FGameplayTag Tag) -> int32
	{
		if (Tag == TagTransitionTestS0) return 0;
		if (Tag == TagTransitionTestS1) return 1;
		if (Tag == TagTransitionTestS2) return 127;
		if (Tag == TagTransitionTestOverflow) return 128;
		return INDEX_NONE;
	};

	int32 EvaluatedCount = 0;
	const FFluxPrimeTransitionConditionExecute AlwaysTrue =
		[](FInstancedStruct& Data, const int32, const int32, FFluxPrimeArchetypeDataStore&) -> bool
	{
		return true;
	};

	FInstancedStruct DummyA = FInstancedStruct::Make<FFluxPrimeRegistryTestTransition>();
	FInstancedStruct DummyB = FInstancedStruct::Make<FFluxPrimeRegistryTestTransition>();
	FTestableStateTransition Wrapper;

	AddExpectedError(TEXT("outside valid int8 range"), EAutomationExpectedErrorFlags::Contains, 1);
	TestEqual(TEXT("State ID 128 (> 127) is rejected"),
		Wrapper.Register(AlwaysTrue, Resolver, DummyA, TagTransitionTestS0, TagTransitionTestOverflow),
		INDEX_NONE);

	TestTrue(TEXT("State ID 127 (<= 127) is accepted"),
		Wrapper.Register(AlwaysTrue, Resolver, DummyA, TagTransitionTestS0, TagTransitionTestS1) != INDEX_NONE);
	// Register a chained S1 -> S2 (127) transition: with break after ChangeState, S0 -> S1 must not cascade to S2 in one tick.
	TestTrue(TEXT("Chained S1 -> 127 transition registered"),
		Wrapper.Register(AlwaysTrue, Resolver, DummyB, TagTransitionTestS1, TagTransitionTestS2) != INDEX_NONE);

	FFluxPrimeArchetypeDataStore Store;
	int8 CurrentState = 0;
	Wrapper.ExecuteStateTransition(CurrentState, 0, 0, Store);
	(void)EvaluatedCount;
	TestEqual(TEXT("ExecuteStateTransition breaks after first ChangeState without cascading"), CurrentState, int8(1));

	// Verify FFluxPrimeBaseStateMachineSystem::ExecuteSystem handles INDEX_NONE state values and unbound buffer IDs safely.
	TArray<FFluxPrimeArchetypeDataStore> Stores;
	Stores.SetNum(1);
	Stores[0].SetTotalEntityCount(2);
	Stores[0].SetActiveEntityCount(2);
	Stores[0].AddBuffer(TagTransitionTestStateBuf, FFluxPrimeWrapperInt8::StaticStruct(), sizeof(FFluxPrimeWrapperInt8), 2);
	FFluxPrimeWrapperInt8* StateBuf = reinterpret_cast<FFluxPrimeWrapperInt8*>(
		Stores[0].GetRawBufferData(Stores[0].GetDataID(TagTransitionTestStateBuf)));
	StateBuf[0].ValueInt8 = INDEX_NONE;
	StateBuf[1].ValueInt8 = 0;

	struct FTestableFSM : FFluxPrimeBaseStateMachineSystem
	{
		void SetupEmptyRuntime()
		{
			RuntimeDataStateMachine.SetNum(1);
			RuntimeDataStateMachine[0].State.SetNum(2);
			RuntimeDataStateMachine[0].Transition.SetNum(2);
		}
	};

	FTestableFSM FSM;
	FSM.SetupEmptyRuntime();
	FSM.EntityDataStateID.Add(INDEX_NONE);
	FSM.ExecuteSystem(0.016f, Stores);
	TestEqual(TEXT("INDEX_NONE buffer ID is safely skipped"), StateBuf[0].ValueInt8, int8(INDEX_NONE));

	FSM.EntityDataStateID[0] = static_cast<int16>(Stores[0].GetDataID(TagTransitionTestStateBuf));
	FSM.ExecuteSystem(0.016f, Stores);
	TestEqual(TEXT("INDEX_NONE entity state row is safely skipped"), StateBuf[0].ValueInt8, int8(INDEX_NONE));

	return true;
}

#endif
