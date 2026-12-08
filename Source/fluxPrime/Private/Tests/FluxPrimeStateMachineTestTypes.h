#pragma once

#include "CoreMinimal.h"
#include "Framework/Core/FluxPrimeDataStore.h"
#include "Framework/Systems/StateMachine/FluxPrimeBaseState.h"
#include "Framework/Systems/StateMachine/FluxPrimeBaseTransition.h"
#include "FluxPrimeStateMachineTestTypes.generated.h"

/** Registry fixture: a state type outside the Crowds domain, registered only by the test. */
USTRUCT()
struct FFluxPrimeRegistryTestState : public FFluxPrimeBaseState
{
	GENERATED_BODY()

	virtual void ExecuteState(float, int32, int32, FFluxPrimeArchetypeDataStore&) override {}
};

/** Registry fixture: a transition condition outside the Crowds domain. */
USTRUCT()
struct FFluxPrimeRegistryTestTransition : public FFluxPrimeBaseTransition
{
	GENERATED_BODY()

	bool ExecuteTransition(int32, int32, FFluxPrimeArchetypeDataStore&) { return true; }
};

/** Second registry fixture transition for retype tests. */
USTRUCT()
struct FFluxPrimeRegistryTestTransitionB : public FFluxPrimeBaseTransition
{
	GENERATED_BODY()

	bool ExecuteTransition(int32, int32, FFluxPrimeArchetypeDataStore&) { return false; }
};
