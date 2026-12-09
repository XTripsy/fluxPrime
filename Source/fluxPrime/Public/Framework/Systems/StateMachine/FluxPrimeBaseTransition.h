#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "Framework/Capabilities/FluxPrimeCapabilities.h"
#include "FluxPrimeBaseTransition.generated.h"

struct FFluxPrimeArchetypeDataStore;

USTRUCT(BlueprintType)
struct FLUXPRIME_API FFluxPrimeBaseTransition
{
	GENERATED_BODY()

public:
	virtual ~FFluxPrimeBaseTransition() = default;

	virtual bool ExecuteTransition(int32 indexDataID, int32 indexEntity, FFluxPrimeArchetypeDataStore& dataStore)
	{
		return false;
	}

	/** Nested data consumers declared by this transition condition fragment. */
	virtual void GetDataConsumers(TArray<FFluxPrimeDataConsumer>& Out) const
	{
	}

	/** Domain/fragment configuration invariants for authoring validation. */
	virtual void ValidateConfiguration(const FFluxPrimeConfigurationView& View,
		TArray<FFluxPrimeConfigDiagnostic>& Out) const
	{
	}
};
