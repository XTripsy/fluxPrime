#pragma once

#include "CoreMinimal.h"
#include "Generics/Systems/Ability/FluxPrimeBaseAbility.h"
#include "FluxPrimeCrowdsCustomAbilityFallbackTestTypes.generated.h"

/** Custom Tier-2 ability used to verify FFluxPrimeCrowdsAbilitySystem's generic fallback branch. */
USTRUCT()
struct FFluxPrimeCrowdsTestCustomAbility : public FFluxPrimeBaseAbility
{
	GENERATED_BODY()

public:
	virtual void InitializeAbility(const FFluxPrimeAbilityInitContext& Context) override
	{
		++InitCallCount;
		bSawWorld = (Context.World != nullptr);
		ObservedStoreCount = Context.DataStores ? Context.DataStores->Num() : INDEX_NONE;
	}

	virtual void Execute(FVector Location, FRotator Rotation, float Damage) override
	{
		++ExecuteCallCount;
		LastLocation = Location;
		LastRotation = Rotation;
		LastDamage = Damage;
		AccumulatedDamage += Damage;
	}

	int32 InitCallCount = 0;
	int32 ExecuteCallCount = 0;
	int32 ObservedStoreCount = INDEX_NONE;
	bool bSawWorld = false;
	FVector LastLocation = FVector::ZeroVector;
	FRotator LastRotation = FRotator::ZeroRotator;
	float LastDamage = 0.0f;
	float AccumulatedDamage = 0.0f;
};
