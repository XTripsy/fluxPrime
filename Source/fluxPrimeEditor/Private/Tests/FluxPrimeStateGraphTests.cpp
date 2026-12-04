#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Framework/Configurations/FluxPrimeStateConfiguration.h"
#include "Framework/Systems/StateMachine/FluxPrimeBaseState.h"
#include "Framework/Systems/StateMachine/FluxPrimeStateMachineRegistry.h"
#include "Framework/Systems/StateMachine/FluxPrimeBaseStateTransition.h"
#include "Tests/FluxPrimeEditorTestUtils.h"
#include "Workbench/FluxPrimeStateGraphModel.h"

namespace
{
UFluxPrimeStateConfiguration* MakeIdentity()
{
	UFluxPrimeStateConfiguration* Identity = NewObject<UFluxPrimeStateConfiguration>();
	return Identity;
}

UScriptStruct* WalkType() { return FFluxPrimeEditorTestStateA::StaticStruct(); }
UScriptStruct* DeadStateType() { return FFluxPrimeEditorTestStateB::StaticStruct(); }
UScriptStruct* DistanceType() { return FFluxPrimeEditorTestTransitionA::StaticStruct(); }
UScriptStruct* DeadTransitionType() { return FFluxPrimeEditorTestTransitionB::StaticStruct(); }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeGraphAddStateTest,
	"FluxPrime.Editor.StateGraph.AddState",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeGraphAddStateTest::RunTest(const FString& Parameters)
{
	FluxPrimeEditorTest::FScopedEditorTestDomain DomainScope;
	UFluxPrimeStateConfiguration* Identity = MakeIdentity();
	FFluxPrimeStateGraphModel Model(Identity, FluxPrimeEditorTest::EditorTestDomainName);
	FString Error;

	const FGameplayTag Idle = FGameplayTag::RequestGameplayTag(TEXT("fluxPrime.States.Idle"), false);
	TestTrue(TEXT("Registered state type is accepted"), Model.AddState(Idle, WalkType(), Error) != INDEX_NONE);
	TestEqual(TEXT("One state exists"), Model.NumStates(), 1);

	TestEqual(TEXT("Duplicate tag is rejected"), Model.AddState(Idle, WalkType(), Error), INDEX_NONE);
	TestTrue(TEXT("Duplicate rejection explains itself"), !Error.IsEmpty());

	const FGameplayTag Dead = FGameplayTag::RequestGameplayTag(TEXT("fluxPrime.States.Dead"), false);
	TestEqual(TEXT("Unregistered state type is rejected"),
		Model.AddState(Dead, FFluxPrimeBaseState::StaticStruct(), Error), INDEX_NONE);

	TestEqual(TEXT("Still one state exists"), Model.NumStates(), 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeGraphAddTransitionTest,
	"FluxPrime.Editor.StateGraph.AddTransitionCreatesWrapper",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeGraphAddTransitionTest::RunTest(const FString& Parameters)
{
	FluxPrimeEditorTest::FScopedEditorTestDomain DomainScope;
	UFluxPrimeStateConfiguration* Identity = MakeIdentity();
	FFluxPrimeStateGraphModel Model(Identity, FluxPrimeEditorTest::EditorTestDomainName);
	FString Error;

	const FGameplayTag Idle = FGameplayTag::RequestGameplayTag(TEXT("fluxPrime.States.Idle"), false);
	const FGameplayTag Dead = FGameplayTag::RequestGameplayTag(TEXT("fluxPrime.States.Dead"), false);
	Model.AddState(Idle, WalkType(), Error);
	Model.AddState(Dead, DeadStateType(), Error);

	TestNull(TEXT("No transition wrapper before the first arrow"),
		Identity->StateData[0].Transition.GetScriptStruct());

	TestEqual(TEXT("Arrow is appended to the source state"),
		Model.AddTransition(0, Idle, Dead, DistanceType(), Error), 0);
	TestTrue(TEXT("Transition wrapper is created from the domain registration"),
		Identity->StateData[0].Transition.GetScriptStruct() != nullptr);
	TestEqual(TEXT("Wrapper holds one fragment"),
		Model.NumTransitions(0), 1);

	const FFluxPrimeTransitionFragment* Fragment = Model.GetTransition(0, 0);
	TestTrue(TEXT("Fragment resolves"), Fragment != nullptr);
	if (!Fragment) return false;

	TestTrue(TEXT("From tag is wired"), Fragment->FromStateTag == Idle);
	TestTrue(TEXT("To tag is wired"), Fragment->ToStateTag == Dead);
	TestTrue(TEXT("Condition type is wired"),
		Fragment->TransitionFragment.GetScriptStruct() == DistanceType());

	TestEqual(TEXT("Unregistered condition is rejected"),
		Model.AddTransition(0, Idle, Dead, FFluxPrimeBaseState::StaticStruct(), Error), INDEX_NONE);
	TestEqual(TEXT("Still one fragment"), Model.NumTransitions(0), 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeGraphTransitionEditsTest,
	"FluxPrime.Editor.StateGraph.RetypeRemoveReorder",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeGraphTransitionEditsTest::RunTest(const FString& Parameters)
{
	FluxPrimeEditorTest::FScopedEditorTestDomain DomainScope;
	UFluxPrimeStateConfiguration* Identity = MakeIdentity();
	FFluxPrimeStateGraphModel Model(Identity, FluxPrimeEditorTest::EditorTestDomainName);
	FString Error;

	const FGameplayTag Idle = FGameplayTag::RequestGameplayTag(TEXT("fluxPrime.States.Idle"), false);
	const FGameplayTag Walk = FGameplayTag::RequestGameplayTag(TEXT("fluxPrime.States.Walk"), false);
	const FGameplayTag Dead = FGameplayTag::RequestGameplayTag(TEXT("fluxPrime.States.Dead"), false);
	Model.AddState(Idle, WalkType(), Error);
	Model.AddState(Walk, WalkType(), Error);
	Model.AddState(Dead, DeadStateType(), Error);

	Model.AddTransition(0, Idle, Walk, DistanceType(), Error);
	Model.AddTransition(0, Idle, Dead, DistanceType(), Error);
	TestEqual(TEXT("Two fragments"), Model.NumTransitions(0), 2);

	TestTrue(TEXT("Priority move succeeds"), Model.MoveTransitionPriority(0, 0, 1, Error));
	const FFluxPrimeTransitionFragment* Front = Model.GetTransition(0, 0);
	TestTrue(TEXT("Front fragment resolves"), Front != nullptr);
	if (Front) TestTrue(TEXT("Dead arrow moved to the front"), Front->ToStateTag == Dead);

	TestTrue(TEXT("Retype succeeds"), Model.RetypeTransition(0, 0, DeadTransitionType(), Error));
	Front = Model.GetTransition(0, 0);
	TestTrue(TEXT("Front fragment still resolves"), Front != nullptr);
	if (Front)
	{
		TestTrue(TEXT("Retype kept the tags"), Front->ToStateTag == Dead);
		TestTrue(TEXT("Retype changed the condition"),
			Front->TransitionFragment.GetScriptStruct() == DeadTransitionType());
	}

	TestTrue(TEXT("Remove succeeds"), Model.RemoveTransition(0, 1, Error));
	TestEqual(TEXT("One fragment remains"), Model.NumTransitions(0), 1);
	TestFalse(TEXT("Out-of-range remove is rejected"), Model.RemoveTransition(0, 9, Error));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeGraphReadOnlyTest,
	"FluxPrime.Editor.StateGraph.ReadOnlyBlocksMutations",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeGraphReadOnlyTest::RunTest(const FString& Parameters)
{
	FluxPrimeEditorTest::FScopedEditorTestDomain DomainScope;
	UFluxPrimeStateConfiguration* Identity = MakeIdentity();
	FFluxPrimeStateGraphModel Model(Identity, FluxPrimeEditorTest::EditorTestDomainName);
	FString Error;

	const FGameplayTag Idle = FGameplayTag::RequestGameplayTag(TEXT("fluxPrime.States.Idle"), false);
	Model.SetReadOnly(true);

	TestEqual(TEXT("Add state is blocked"), Model.AddState(Idle, WalkType(), Error), INDEX_NONE);
	TestEqual(TEXT("No state was created"), Model.NumStates(), 0);

	Model.SetReadOnly(false);
	TestTrue(TEXT("Add state works again"), Model.AddState(Idle, WalkType(), Error) != INDEX_NONE);
	return true;
}

#endif
