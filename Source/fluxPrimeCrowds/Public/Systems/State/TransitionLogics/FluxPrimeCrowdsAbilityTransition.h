#pragma once

#include "CoreMinimal.h"
#include "Framework/Core/FluxPrimeDataStore.h"
#include "Framework/Systems/StateMachine/FluxPrimeBaseTransition.h"
#include "FluxPrimeCrowdsAbilityTransition.generated.h"

USTRUCT(BlueprintType)
struct FLUXPRIMECROWDS_API FFluxPrimeCrowdsAbilityTransition : public FFluxPrimeBaseTransition
{
	GENERATED_BODY()
	
	virtual bool ExecuteTransition(int32 indexDataID, int32 indexEntity, FFluxPrimeArchetypeDataStore& dataStore) override
	{
		return true;
	}
};
