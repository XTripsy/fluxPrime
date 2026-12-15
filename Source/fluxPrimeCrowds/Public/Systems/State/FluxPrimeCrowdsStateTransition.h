#pragma once

#include "CoreMinimal.h"
#include "Containers/ArrayView.h"
#include "Framework/Core/FluxPrimeDataStore.h"
#include "Framework/Systems/StateMachine/FluxPrimeBaseStateTransition.h"
#include "Framework/Systems/StateMachine/FluxPrimeStateMachineRegistry.h"
#include "FluxPrimeCrowdsStateTransition.generated.h"

USTRUCT()
struct FLUXPRIMECROWDS_API FFluxPrimeCrowdsStateTransitionContext
{
	GENERATED_BODY()
	
	/** Preferred borrowed state tag table (index == runtime int8 state ID). */
	TConstArrayView<FGameplayTag> GlobalStateTags;

	FGetStateID getStateID = nullptr;
	TArray<FFluxPrimeArchetypeDataStore>* dataStores = nullptr;
};

/** Crowds transition wrapper: registers every fragment whose condition is present in the registry. */
USTRUCT(BlueprintType)
struct FLUXPRIMECROWDS_API FFluxPrimeCrowdsStateTransition : public FFluxPrimeBaseStateTransition
{
	GENERATED_BODY()
	
public:
	void Initialized(FFluxPrimeCrowdsStateTransitionContext context)
	{
		check(context.dataStores);
		
		RegisterTransitions(*context.dataStores, context.GlobalStateTags,
			context.GlobalStateTags.IsEmpty() ? context.getStateID : FGetStateID());
	}

private:
	void RegisterTransitions(TArray<FFluxPrimeArchetypeDataStore>& dataStores,
		TConstArrayView<FGameplayTag> GlobalStateTags, const FGetStateID& getStateID)
	{
		Transition.Reset();

		const bool bUseTablePath = !GlobalStateTags.IsEmpty();
		if (!bUseTablePath && !getStateID)
		{
			if (!TransitionFragments.IsEmpty())
			{
				UE_LOG(LogFluxPrime, Warning,
					TEXT("Crowds state transition wrapper cannot register %d transition(s): both GlobalStateTags and getStateID are empty."),
					TransitionFragments.Num());
			}
			return;
		}

		const FFluxPrimeStateMachineRegistry& Registry = FFluxPrimeStateMachineRegistry::Get();

		for (auto& pair : TransitionFragments)
		{
			const FFluxPrimeRegisteredTransitionType* Entry = Registry.FindTransition(pair.TransitionFragment.GetScriptStruct());
			if (!Entry || !Entry->Condition) continue;

			const int32 currentIndex = bUseTablePath
				? RegisterTransition(Entry->Condition, GlobalStateTags, pair.TransitionFragment,
					pair.FromStateTag, pair.ToStateTag)
				: RegisterTransition(Entry->Condition, getStateID, pair.TransitionFragment,
					pair.FromStateTag, pair.ToStateTag);
			if (currentIndex == INDEX_NONE) continue;

			if (Entry->Init) Entry->Init(pair.TransitionFragment, dataStores);
		}
	}
};
