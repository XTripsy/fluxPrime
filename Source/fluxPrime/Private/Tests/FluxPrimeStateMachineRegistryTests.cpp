#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Framework/Systems/StateMachine/FluxPrimeStateMachineRegistry.h"
#include "FluxPrimeStateMachineTestTypes.h"

/** Registration exactly as a user domain would write it; must be visible without touching fluxPrimeEditor. */
FLUXPRIME_REGISTER_STATE(RegistryTest, FFluxPrimeRegistryTestState);
FLUXPRIME_REGISTER_TRANSITION(RegistryTest, FFluxPrimeRegistryTestTransition);

namespace
{
const FName TestDomain(TEXT("RegistryTest"));
const FName OtherDomain(TEXT("OtherRegistryTest"));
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

	TestFalse(TEXT("Custom state does not leak into another domain"),
		Registry.GetRegisteredStateStructs(OtherDomain).Contains(FFluxPrimeRegistryTestState::StaticStruct()));

	TestTrue(TEXT("Registered custom state resolves"),
		Registry.IsStateRegistered(TestDomain, FFluxPrimeRegistryTestState::StaticStruct()));
	TestFalse(TEXT("Unregistered custom state does not resolve in another domain"),
		Registry.IsStateRegistered(OtherDomain, FFluxPrimeRegistryTestState::StaticStruct()));
	return true;
}

#endif
