#include "Framework/Systems/StateMachine/FluxPrimeStateMachineRegistry.h"
#include "Domains/Crowds/Systems/State/FluxPrimeCrowdsStateTransition.h"
#include "Domains/Crowds/Systems/State/StateLogics/FluxPrimeCrowdsAbilityState.h"
#include "Domains/Crowds/Systems/State/StateLogics/FluxPrimeCrowdsDeadState.h"
#include "Domains/Crowds/Systems/State/StateLogics/FluxPrimeCrowdsIdleState.h"
#include "Domains/Crowds/Systems/State/StateLogics/FluxPrimeCrowdsWalkState.h"
#include "Domains/Crowds/Systems/State/TransitionLogics/FluxPrimeCrowdsDeadTransition.h"
#include "Domains/Crowds/Systems/State/TransitionLogics/FluxPrimeCrowdsDistanceTransition.h"

/**
 * Crowds domain registrations.
 *
 * These replace the hardcoded if-chains that used to live in FFluxPrimeCrowdsStateMachineSystem and
 * FFluxPrimeCrowdsStateTransition. FFluxPrimeCrowdsAbilityTransition is intentionally absent: it
 * returns true unconditionally, so registering it would fire on the first evaluation.
 */
namespace
{
void InitializeAbilityState(FInstancedStruct& Data, const FFluxPrimeStateInitContext& Context)
{
	if (!Context.DataStores) return;
	Data.GetMutable<FFluxPrimeCrowdsAbilityState>().Initialized(*Context.DataStores, Context.MeshOrientation);
}

void InitializeDeadState(FInstancedStruct& Data, const FFluxPrimeStateInitContext& Context)
{
	if (!Context.DataStores) return;
	Data.GetMutable<FFluxPrimeCrowdsDeadState>().Initialized(*Context.DataStores);
}

void InitializeDistanceTransition(FInstancedStruct& Data, TArray<FFluxPrimeArchetypeDataStore>& DataStores)
{
	Data.GetMutable<FFluxPrimeCrowdsDistanceTransition>().Initialized(DataStores);
}

void InitializeDeadTransition(FInstancedStruct& Data, TArray<FFluxPrimeArchetypeDataStore>& DataStores)
{
	Data.GetMutable<FFluxPrimeCrowdsDeadTransition>().Initialized(DataStores);
}

void InitializeCrowdsTransitionWrapper(FInstancedStruct& Data, const FFluxPrimeTransitionInitContext& Context)
{
	if (!Context.DataStores) return;

	FFluxPrimeCrowdsStateTransitionContext WrapperContext;
	WrapperContext.getStateID = Context.GetStateID;
	WrapperContext.dataStores = Context.DataStores;
	Data.GetMutable<FFluxPrimeCrowdsStateTransition>().Initialized(WrapperContext);
}
}

FLUXPRIME_REGISTER_STATE(Crowds, FFluxPrimeCrowdsWalkState);
FLUXPRIME_REGISTER_STATE(Crowds, FFluxPrimeCrowdsIdleState);
FLUXPRIME_REGISTER_STATE_INIT(Crowds, FFluxPrimeCrowdsAbilityState, &InitializeAbilityState);
FLUXPRIME_REGISTER_STATE_INIT(Crowds, FFluxPrimeCrowdsDeadState, &InitializeDeadState);

FLUXPRIME_REGISTER_TRANSITION_INIT(Crowds, FFluxPrimeCrowdsDistanceTransition, &InitializeDistanceTransition);
FLUXPRIME_REGISTER_TRANSITION_INIT(Crowds, FFluxPrimeCrowdsDeadTransition, &InitializeDeadTransition);

FLUXPRIME_REGISTER_TRANSITION_WRAPPER_INIT(Crowds, FFluxPrimeCrowdsStateTransition, &InitializeCrowdsTransitionWrapper);
