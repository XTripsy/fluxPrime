#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "FluxPrimeBaseTransition.generated.h"

USTRUCT(BlueprintType)
struct FLUXPRIME_API FFluxPrimeBaseTransition
{
	GENERATED_BODY()
	
	virtual ~FFluxPrimeBaseTransition() = default;
	
	virtual bool ExecuteTransition(int32 indexDataID, int32 indexEntity, FFluxPrimeArchetypeDataStore& dataStore)
	{
		return false;
	}
};
