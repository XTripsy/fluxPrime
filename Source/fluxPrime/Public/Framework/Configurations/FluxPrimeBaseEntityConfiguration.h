// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "FluxPrimeStateConfiguration.h"
#include "Engine/DataAsset.h"
#include "FluxPrimeBaseEntityConfiguration.generated.h"

UCLASS(Abstract)
class FLUXPRIME_API UFluxPrimeBaseEntityConfiguration : public UPrimaryDataAsset
{
	GENERATED_BODY()
	
public:
	UPROPERTY(EditAnywhere)
	TSoftObjectPtr<UStaticMesh> Mesh;
	
	UPROPERTY(EditAnywhere)
	TObjectPtr<UFluxPrimeStateConfiguration> StateIdentity;
	
	UPROPERTY(EditAnywhere)
	FName Identity;
	
	UPROPERTY(EditAnywhere)
	int32 Size;
};
