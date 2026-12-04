// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "FluxPrimeCrowdsPayloadData.generated.h"

class UFluxPrimeCrowdsIdentity;

USTRUCT(BlueprintType)
struct FLUXPRIMECROWDS_API FFluxPrimeCrowdsSpawnPayload
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	TObjectPtr<UFluxPrimeCrowdsIdentity> Identity = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FVector Location = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FRotator Rotation = FRotator::ZeroRotator;
	
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FVector RandomBoundingBox = FVector::ZeroVector;
	
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FGameplayTag NewState;
	
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	int32 TotalEntityToSpawn;
};

USTRUCT(BlueprintType)
struct FLUXPRIMECROWDS_API FFluxPrimeCrowdsShootRayPayload
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FVector StartRayLocation;
	
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FVector EndRayLocation;
	
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	int32 CrowdDamageTaken;
	
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FUniqueNetIdRepl UniqueId; 
};

USTRUCT()
struct FLUXPRIMECROWDS_API FFluxPrimeCrwodsSpawnActionPayload
{
	GENERATED_BODY()
	
	UPROPERTY()
	TObjectPtr<UFluxPrimeCrowdsIdentity> Identity;
	
	UPROPERTY()
	TArray<FVector_NetQuantize10> Locations;
	
	UPROPERTY()
	FRotator Rotation = FRotator::ZeroRotator;
	
	UPROPERTY()
	FGameplayTag NewState;
};

USTRUCT()
struct FLUXPRIMECROWDS_API FFluxPrimeCrwodsUpdatePriorityActionPayload
{
	GENERATED_BODY()
	
	UPROPERTY()
	FUniqueNetIdRepl PlayerID;
	
	UPROPERTY()
	int32 NewPriority = INDEX_NONE;
};

