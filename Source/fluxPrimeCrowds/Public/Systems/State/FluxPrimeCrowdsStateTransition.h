#pragma once

#include "CoreMinimal.h"
#include "Framework/Core/FluxPrimeDataStore.h"
#include "Framework/Systems/StateMachine/FluxPrimeBaseStateTransition.h"
#include "Framework/Systems/StateMachine/FluxPrimeStateMachineRegistry.h"
#include "FluxPrimeCrowdsStateTransition.generated.h"

USTRUCT()
struct FLUXPRIMECROWDS_API FFluxPrimeCrowdsStateTransitionContext
{
	GENERATED_BODY()
	
	FGetStateID getStateID = nullptr;
	TArray<FFluxPrimeArchetypeDataStore>* dataStores = nullptr;
};

/** Crowds transition wrapper: registers every fragment whose condition is present in the registry. */
USTRUCT(BlueprintType)
struct FLUXPRIMECROWDS_API FFluxPrimeCrowdsStateTransition : public FFluxPrimeBaseStateTransition
{
	GENERATED_BODY()
	
private:
	void RegisterTransitions(TArray<FFluxPrimeArchetypeDataStore>& dataStores, const FGetStateID getStateID)
	{
		Transition.Reset();

		const FFluxPrimeStateMachineRegistry& Registry = FFluxPrimeStateMachineRegistry::Get();

		for (auto& pair : TransitionFragments)
		{
			const FFluxPrimeRegisteredTransitionType* Entry = Registry.FindTransition(pair.TransitionFragment.GetScriptStruct());
			if (!Entry || !Entry->Condition) continue;

			const int32 currentIndex = RegisterTransition(Entry->Condition, getStateID, pair.TransitionFragment,
				pair.FromStateTag, pair.ToStateTag);
			if (currentIndex == INDEX_NONE) continue;

			if (Entry->Init) Entry->Init(pair.TransitionFragment, dataStores);
		}
	}
	
public:
	void Initialized(FFluxPrimeCrowdsStateTransitionContext context)
	{
		check(context.getStateID);
		check(context.dataStores);
		
		RegisterTransitions(*context.dataStores, context.getStateID);
	}
};
