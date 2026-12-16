#include "Framework/Systems/StateMachine/FluxPrimeStateMachineRegistry.h"
#include "Framework/Systems/StateMachine/FluxPrimeStateTransition.h"
#include "Generics/Systems/StateMachine/FluxPrimeCoreStates.h"
#include "Generics/Systems/StateMachine/FluxPrimeCoreTransitions.h"

/**
 * Core neutral (NAME_None) state machine registrations owned by the fluxPrime module.
 *
 * Registered under Domain = None (FName(TEXT("None")) == NAME_None) so Tier-1/Tier-2
 * domain-agnostic profiles and any domain with bAcceptsNeutralStates == true can author
 * these shared states, transitions, and the default transition wrapper with zero C++ glue.
 */
namespace
{
void InitializeStopMovementState(FInstancedStruct& Data, const FFluxPrimeStateInitContext& Context)
{
	if (!Context.DataStores)
	{
		return;
	}

	Data.GetMutable<FFluxPrimeStopMovementState>().Initialized(*Context.DataStores);
}

void InitializeDistanceTransition(FInstancedStruct& Data, TArray<FFluxPrimeArchetypeDataStore>& DataStores)
{
	Data.GetMutable<FFluxPrimeDistanceTransition>().Initialized(DataStores);
}

void InitializeBoolTransition(FInstancedStruct& Data, TArray<FFluxPrimeArchetypeDataStore>& DataStores)
{
	Data.GetMutable<FFluxPrimeBoolTransition>().Initialized(DataStores);
}

void InitializeIntThresholdTransition(FInstancedStruct& Data, TArray<FFluxPrimeArchetypeDataStore>& DataStores)
{
	Data.GetMutable<FFluxPrimeIntThresholdTransition>().Initialized(DataStores);
}

void InitializeCoreTransitionWrapper(FInstancedStruct& Data, const FFluxPrimeTransitionInitContext& Context)
{
	if (!Context.DataStores)
	{
		return;
	}

	FFluxPrimeStateTransitionContext WrapperContext;
	WrapperContext.GlobalStateTags = Context.GlobalStateTags;
	WrapperContext.DataStores = Context.DataStores;
	Data.GetMutable<FFluxPrimeStateTransition>().Initialized(WrapperContext);
}
}

FLUXPRIME_REGISTER_STATE_OWNED(fluxPrime, None, FFluxPrimeIdleState);
FLUXPRIME_REGISTER_STATE_OWNED(fluxPrime, None, FFluxPrimeWalkState);
FLUXPRIME_REGISTER_STATE_INIT_OWNED(fluxPrime, None, FFluxPrimeStopMovementState, &InitializeStopMovementState);

FLUXPRIME_REGISTER_TRANSITION_INIT_OWNED(fluxPrime, None, FFluxPrimeDistanceTransition, &InitializeDistanceTransition);
FLUXPRIME_REGISTER_TRANSITION_INIT_OWNED(fluxPrime, None, FFluxPrimeBoolTransition, &InitializeBoolTransition);
FLUXPRIME_REGISTER_TRANSITION_INIT_OWNED(fluxPrime, None, FFluxPrimeIntThresholdTransition, &InitializeIntThresholdTransition);

FLUXPRIME_REGISTER_TRANSITION_WRAPPER_DEFAULT_OWNED(fluxPrime, None, FFluxPrimeStateTransition, &InitializeCoreTransitionWrapper);
