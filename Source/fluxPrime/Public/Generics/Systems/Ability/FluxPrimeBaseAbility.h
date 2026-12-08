#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "Framework/Capabilities/FluxPrimeCapabilities.h"
#include "FluxPrimeBaseAbility.generated.h"

USTRUCT(BlueprintType)
struct FLUXPRIME_API FFluxPrimeBaseAbility
{
	GENERATED_BODY()
	
public:
	virtual ~FFluxPrimeBaseAbility() = default;

	virtual void Execute(FVector location, FRotator rotation, float damage)
	{
	}

	/** Nested data consumers declared by this ability fragment. */
	virtual void GetDataConsumers(TArray<FFluxPrimeDataConsumer>& Out) const
	{
	}

	/** Domain/fragment configuration invariants for authoring validation. */
	virtual void ValidateConfiguration(const FFluxPrimeConfigurationView& View,
		TArray<FFluxPrimeConfigDiagnostic>& Out) const
	{
	}

	UPROPERTY(EditAnywhere)
	FGameplayTag Identity;
};