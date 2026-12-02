// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "StructUtils/InstancedStruct.h"
#include "FluxPrimeModuleConfiguration.generated.h"

UCLASS(BlueprintType)
class FLUXPRIME_API UFluxPrimeModuleConfiguration : public UPrimaryDataAsset
{
	GENERATED_BODY()
	
public:
	UPROPERTY(EditAnywhere, meta=(BaseStruct="FluxPrimeBaseModule", ExcludeBaseStruct))
	TArray<FInstancedStruct> ModuleFragments;
};
