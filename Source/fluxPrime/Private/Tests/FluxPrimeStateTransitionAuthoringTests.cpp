#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Framework/Systems/StateMachine/FluxPrimeBaseStateTransition.h"
#include "Domains/Crowds/Systems/State/TransitionLogics/FluxPrimeCrowdsDeadTransition.h"
#include "Domains/Crowds/Systems/State/TransitionLogics/FluxPrimeCrowdsDistanceTransition.h"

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
		Transition.SetTransitionFragmentType(0, FFluxPrimeCrowdsDistanceTransition::StaticStruct()));
	TestTrue(TEXT("Fragment holds the distance condition"),
		Transition.GetTransitionFragments()[0].TransitionFragment.GetScriptStruct() ==
			FFluxPrimeCrowdsDistanceTransition::StaticStruct());

	TestTrue(TEXT("Retype to a second condition succeeds"),
		Transition.SetTransitionFragmentType(0, FFluxPrimeCrowdsDeadTransition::StaticStruct()));
	TestTrue(TEXT("Fragment holds the dead condition"),
		Transition.GetTransitionFragments()[0].TransitionFragment.GetScriptStruct() ==
			FFluxPrimeCrowdsDeadTransition::StaticStruct());

	TestFalse(TEXT("Out-of-range retype is rejected"),
		Transition.SetTransitionFragmentType(3, FFluxPrimeCrowdsDeadTransition::StaticStruct()));
	TestFalse(TEXT("Null type is rejected"), Transition.SetTransitionFragmentType(0, nullptr));
	return true;
}

#endif
