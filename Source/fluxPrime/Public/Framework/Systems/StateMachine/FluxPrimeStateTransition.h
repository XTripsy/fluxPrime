#pragma once

#include "CoreMinimal.h"
#include "Containers/ArrayView.h"
#include "fluxPrime.h"
#include "Framework/Core/FluxPrimeDataStore.h"
#include "Framework/Systems/StateMachine/FluxPrimeBaseStateTransition.h"
#include "Framework/Systems/StateMachine/FluxPrimeStateMachineRegistry.h"
#include "FluxPrimeStateTransition.generated.h"

/**
 * Borrowed initialization inputs for FFluxPrimeStateTransition.
 * Global state IDs are resolved directly via GlobalStateTags without TFunction lambdas.
 */
struct FLUXPRIME_API FFluxPrimeStateTransitionContext
{
	TConstArrayView<FGameplayTag> GlobalStateTags;
	TArray<FFluxPrimeArchetypeDataStore>* DataStores = nullptr;
};

/**
 * Domain-agnostic default transition wrapper registered under NAME_None.
 * Registers and initializes every authored transition fragment present in FFluxPrimeStateMachineRegistry.
 */
USTRUCT(BlueprintType)
struct FLUXPRIME_API FFluxPrimeStateTransition : public FFluxPrimeBaseStateTransition
{
	GENERATED_BODY()

public:
	void Initialized(const FFluxPrimeStateTransitionContext& Context)
	{
		Transition.Reset();

		if (!Context.DataStores)
		{
			UE_LOG(LogFluxPrime, Error,
				TEXT("Core state transition wrapper cannot initialize: DataStores is null."));
			return;
		}

		if (Context.GlobalStateTags.IsEmpty())
		{
			if (!TransitionFragments.IsEmpty())
			{
				UE_LOG(LogFluxPrime, Warning,
					TEXT("Core state transition wrapper cannot register %d transition(s): GlobalStateTags is empty."),
					TransitionFragments.Num());
			}
			return;
		}

		RegisterTransitions(*Context.DataStores, Context.GlobalStateTags);
	}

	/** Replaces authored transition fragments programmatically (usable outside WITH_EDITOR). */
	void SetTransitionFragments(TArray<FFluxPrimeTransitionFragment> InFragments)
	{
		TransitionFragments = MoveTemp(InFragments);
	}

	/** Appends one authored transition fragment programmatically (usable outside WITH_EDITOR). */
	void AddFragment(FFluxPrimeTransitionFragment InFragment)
	{
		TransitionFragments.Add(MoveTemp(InFragment));
	}

	/** Number of transition executors currently bound for runtime evaluation. */
	int32 GetRegisteredTransitionCount() const { return Transition.Num(); }

private:
	void RegisterTransitions(TArray<FFluxPrimeArchetypeDataStore>& DataStores,
		TConstArrayView<FGameplayTag> GlobalStateTags)
	{
		const FFluxPrimeStateMachineRegistry& Registry = FFluxPrimeStateMachineRegistry::Get();

		for (FFluxPrimeTransitionFragment& Fragment : TransitionFragments)
		{
			if (!Fragment.TransitionFragment.IsValid())
			{
				continue;
			}

			const FFluxPrimeRegisteredTransitionType* Entry =
				Registry.FindTransition(Fragment.TransitionFragment.GetScriptStruct());
			if (!Entry || !Entry->Condition)
			{
				UE_LOG(LogFluxPrime, Warning,
					TEXT("Core state transition wrapper skipped unregistered transition struct '%s'."),
					Fragment.TransitionFragment.GetScriptStruct()
						? *Fragment.TransitionFragment.GetScriptStruct()->GetName()
						: TEXT("null"));
				continue;
			}

			const int32 RegisteredIndex = RegisterTransition(Entry->Condition, GlobalStateTags,
				Fragment.TransitionFragment, Fragment.FromStateTag, Fragment.ToStateTag);
			if (RegisteredIndex == INDEX_NONE)
			{
				continue;
			}

			if (Entry->Init)
			{
				Entry->Init(Fragment.TransitionFragment, DataStores);
			}
		}
	}
};
