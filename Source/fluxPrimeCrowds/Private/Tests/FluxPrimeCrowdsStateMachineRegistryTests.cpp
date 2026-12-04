#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Framework/Systems/StateMachine/FluxPrimeStateMachineRegistry.h"
#include "Systems/State/StateLogics/FluxPrimeCrowdsAbilityState.h"
#include "Systems/State/StateLogics/FluxPrimeCrowdsDeadState.h"
#include "Systems/State/StateLogics/FluxPrimeCrowdsIdleState.h"
#include "Systems/State/StateLogics/FluxPrimeCrowdsWalkState.h"
#include "Systems/State/TransitionLogics/FluxPrimeCrowdsAbilityTransition.h"
#include "Systems/State/TransitionLogics/FluxPrimeCrowdsDeadTransition.h"
#include "Systems/State/TransitionLogics/FluxPrimeCrowdsDistanceTransition.h"

namespace
{
const FName CrowdsDomain(TEXT("Crowds"));
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeRegistryCrowdsStatesTest,
	"FluxPrime.StateMachine.Registry.CrowdsStatesRegistered",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeRegistryCrowdsStatesTest::RunTest(const FString& Parameters)
{
	const TArray<UScriptStruct*> States = FFluxPrimeStateMachineRegistry::Get().GetRegisteredStateStructs(CrowdsDomain);

	TestTrue(TEXT("Walk state is registered"), States.Contains(FFluxPrimeCrowdsWalkState::StaticStruct()));
	TestTrue(TEXT("Ability state is registered"), States.Contains(FFluxPrimeCrowdsAbilityState::StaticStruct()));
	TestTrue(TEXT("Idle state is registered"), States.Contains(FFluxPrimeCrowdsIdleState::StaticStruct()));
	TestTrue(TEXT("Dead state is registered"), States.Contains(FFluxPrimeCrowdsDeadState::StaticStruct()));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeRegistryCrowdsTransitionsTest,
	"FluxPrime.StateMachine.Registry.CrowdsTransitionsRegistered",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeRegistryCrowdsTransitionsTest::RunTest(const FString& Parameters)
{
	const TArray<UScriptStruct*> Transitions =
		FFluxPrimeStateMachineRegistry::Get().GetRegisteredTransitionStructs(CrowdsDomain);

	TestTrue(TEXT("Distance transition is registered"),
		Transitions.Contains(FFluxPrimeCrowdsDistanceTransition::StaticStruct()));
	TestTrue(TEXT("Dead transition is registered"),
		Transitions.Contains(FFluxPrimeCrowdsDeadTransition::StaticStruct()));
	TestFalse(TEXT("Always-true Ability transition stays unregistered"),
		Transitions.Contains(FFluxPrimeCrowdsAbilityTransition::StaticStruct()));
	return true;
}

#endif
