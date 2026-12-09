#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "FluxPrimeBaseAbility.generated.h"

USTRUCT(BlueprintType)
struct FLUXPRIME_API FFluxPrimeBaseAbility
{
	GENERATED_BODY()
	
	UPROPERTY(EditAnywhere)
	FGameplayTag Identity;
	
	virtual void Execute(FVector location, FRotator rotation, float damage) {};
};