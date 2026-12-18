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
	UScriptStruct* StructType = nullptr;
	
	UPROPERTY(EditAnywhere, meta = (ToolTip = "Is system can run on local client"))
	bool AvailableOnLocalClient = false;
};

USTRUCT(BlueprintType)
struct FLUXPRIME_API FFluxPrimeDataConfig
{
	GENERATED_BODY()
	
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FGameplayTag EntityDataTag;
	
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Type Config")
	UScriptStruct* ExpectedStructType = nullptr;
};


UCLASS()
class FLUXPRIME_API UFluxPrimeDataStoreConfiguration : public UPrimaryDataAsset
{
	GENERATED_BODY()
	
public:
	UPROPERTY(EditAnywhere)
	TArray<FFluxPrimeDataConfigEditor> DataConfigEditors;
};
