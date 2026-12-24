// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Framework/Data/FluxPrimeIdentityData.h"
#include "Engine/DataAsset.h"
#include "FluxPrimeEntityCatalogConfiguration.generated.h"

UCLASS(BlueprintType)
class FLUXPRIME_API UFluxPrimeEntityCatalogConfiguration : public UPrimaryDataAsset
{
	GENERATED_BODY()
	
public:
	UPROPERTY(EditAnywhere)
	TArray<FFluxPrimeArchetypeEntityCatalog> ArchetypeEntityCatalog;
};
