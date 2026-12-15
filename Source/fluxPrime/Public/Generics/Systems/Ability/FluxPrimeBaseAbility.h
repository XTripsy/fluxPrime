#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "Framework/Capabilities/FluxPrimeCapabilities.h"
#include "FluxPrimeBaseAbility.generated.h"

class UWorld;
struct FFluxPrimeArchetypeDataStore;

/**
 * Borrowed initialization inputs passed to generic and Tier-2 custom abilities.
 *
 * Abilities must copy any needed world/store handles during InitializeAbility() rather than
 * retaining references to this struct.
 */
struct FLUXPRIME_API FFluxPrimeAbilityInitContext
{
	UWorld* World = nullptr;
	TArray<FFluxPrimeArchetypeDataStore>* DataStores = nullptr;
};

USTRUCT(BlueprintType)
struct FLUXPRIME_API FFluxPrimeBaseAbility
{
	GENERATED_BODY()

public:
	virtual ~FFluxPrimeBaseAbility() = default;

	/** Polymorphic initialization entry point overridden by generic and Tier-2 custom abilities. */
	virtual void InitializeAbility(const FFluxPrimeAbilityInitContext& Context)
	{
	}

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