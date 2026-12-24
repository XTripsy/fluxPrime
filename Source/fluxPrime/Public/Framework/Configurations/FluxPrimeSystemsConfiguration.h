// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "StructUtils/InstancedStruct.h"
#include "Generics/Data/FluxPrimeMeshOrientationConfig.h"
#include "FluxPrimeSystemsConfiguration.generated.h"

/**
 * 
 */
UCLASS(BlueprintType)
class FLUXPRIME_API UFluxPrimeSystemsConfiguration : public UPrimaryDataAsset
{
	GENERATED_BODY()
	
public:
	UPROPERTY(EditAnywhere, Category = "Mesh Orientation")
	FFluxPrimeMeshOrientationConfig MeshOrientation;

	UPROPERTY(EditAnywhere, meta=(BaseStruct="FluxPrimeBaseSystem", ExcludeBaseStruct))
	TArray<FInstancedStruct> SystemFragments;
};
