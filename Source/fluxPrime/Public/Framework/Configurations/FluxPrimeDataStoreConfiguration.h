// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "Engine/DataAsset.h"
#include "FluxPrimeDataStoreConfiguration.generated.h"

USTRUCT()
struct FLUXPRIME_API FFluxPrimeDataConfigEditor 
{
	GENERATED_BODY()
    
	UPROPERTY(EditAnywhere)
	FGameplayTag DataTag;
	
	UPROPERTY(EditAnywhere)
	UScriptStruct* StructType;
	
	UPROPERTY(EditAnywhere, meta = (ToolTip = "Is system can run on local client"))
	bool AvailableOnLocalClient;
};

USTRUCT(BlueprintType)
struct FLUXPRIME_API FFluxPrimeDataConfig
{
	GENERATED_BODY()
	
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FGameplayTag EntityDataTag;
	
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Type Config")
	UScriptStruct* ExpectedStructType;
};


UCLASS(BlueprintType)
class FLUXPRIME_API UFluxPrimeDataStoreConfiguration : public UPrimaryDataAsset
{
	GENERATED_BODY()
	
public:
	UPROPERTY(EditAnywhere)
	TArray<FFluxPrimeDataConfigEditor> DataConfigEditors;
};
