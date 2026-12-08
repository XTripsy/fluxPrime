#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "Framework/Capabilities/FluxPrimeCapabilities.h"
#include "FluxPrimeBaseTransition.generated.h"

USTRUCT(BlueprintType)
struct FLUXPRIME_API FFluxPrimeBaseTransition
{
	GENERATED_BODY()

public:
	virtual ~FFluxPrimeBaseTransition() = default;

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
