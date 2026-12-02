#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Framework/Systems/StateMachine/FluxPrimeStateMachineRegistry.h"
#include "FluxPrimeStateMachineTestTypes.h"
#include "Domains/Crowds/Systems/State/StateLogics/FluxPrimeCrowdsAbilityState.h"
#include "Domains/Crowds/Systems/State/StateLogics/FluxPrimeCrowdsDeadState.h"
#include "Domains/Crowds/Systems/State/StateLogics/FluxPrimeCrowdsIdleState.h"
#include "Domains/Crowds/Systems/State/StateLogics/FluxPrimeCrowdsWalkState.h"
#include "Domains/Crowds/Systems/State/TransitionLogics/FluxPrimeCrowdsAbilityTransition.h"
#include "Domains/Crowds/Systems/State/TransitionLogics/FluxPrimeCrowdsDeadTransition.h"
#include "Domains/Crowds/Systems/State/TransitionLogics/FluxPrimeCrowdsDistanceTransition.h"

/** Registration exactly as a user domain would write it; must be visible without touching fluxPrimeEditor. */
FLUXPRIME_REGISTER_STATE(RegistryTest, FFluxPrimeRegistryTestState);
FLUXPRIME_REGISTER_TRANSITION(RegistryTest, FFluxPrimeRegistryTestTransition);

namespace
{
const FName CrowdsDomain(TEXT("Crowds"));
const FName TestDomain(TEXT("RegistryTest"));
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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeRegistryCustomDomainTest,
	"FluxPrime.StateMachine.Registry.CustomTypeVisibleToItsDomainOnly",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeRegistryCustomDomainTest::RunTest(const FString& Parameters)
{
	const FFluxPrimeStateMachineRegistry& Registry = FFluxPrimeStateMachineRegistry::Get();

	TestTrue(TEXT("Custom state is visible in its own domain"),
		Registry.GetRegisteredStateStructs(TestDomain).Contains(FFluxPrimeRegistryTestState::StaticStruct()));
	TestTrue(TEXT("Custom transition is visible in its own domain"),
		Registry.GetRegisteredTransitionStructs(TestDomain).Contains(FFluxPrimeRegistryTestTransition::StaticStruct()));

	TestFalse(TEXT("Custom state does not leak into Crowds"),
		Registry.GetRegisteredStateStructs(CrowdsDomain).Contains(FFluxPrimeRegistryTestState::StaticStruct()));
	TestFalse(TEXT("Crowds state is not registered in the custom domain"),
		Registry.GetRegisteredStateStructs(TestDomain).Contains(FFluxPrimeCrowdsWalkState::StaticStruct()));

	TestTrue(TEXT("Registered custom state resolves"),
		Registry.IsStateRegistered(TestDomain, FFluxPrimeRegistryTestState::StaticStruct()));
	TestFalse(TEXT("Unregistered custom state does not resolve in Crowds"),
		Registry.IsStateRegistered(CrowdsDomain, FFluxPrimeRegistryTestState::StaticStruct()));
	return true;
}

#endif
