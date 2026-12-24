// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Framework/Data/FluxPrimeStateData.h"
#include "Engine/DataAsset.h"
#include "FluxPrimeStateConfiguration.generated.h"

/**
 * 
 */
UCLASS(BlueprintType)
class FLUXPRIME_API UFluxPrimeStateConfiguration : public UPrimaryDataAsset
{
	GENERATED_BODY()
	
public:
	UPROPERTY(EditAnywhere)
	TArray<FFluxPrimeStateDataEditor> StateData;
};
