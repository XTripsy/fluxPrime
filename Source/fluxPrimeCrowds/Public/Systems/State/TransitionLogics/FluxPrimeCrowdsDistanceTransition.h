#pragma once

#include "CoreMinimal.h"
#include "Framework/Systems/StateMachine/FluxPrimeBaseTransition.h"
#include "Framework/Core/FluxPrimeDataStore.h"
#include "FluxPrimeCrowdsDistanceTransition.generated.h"

UENUM(BlueprintType)
enum class EFluxPrimeComparison : uint8
{
	Equal           UMETA(DisplayName = "=="),
	NotEqual        UMETA(DisplayName = "!="),
	GreaterThan     UMETA(DisplayName = ">"),
	GreaterEqual    UMETA(DisplayName = ">="),
	LessThan        UMETA(DisplayName = "<"),
	LessEqual       UMETA(DisplayName = "<="),
};

USTRUCT(BlueprintType)
struct FLUXPRIMECROWDS_API FDistanceTransitionDataTagConfig
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataLocationConfig;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataTargetLocationConfig;

	bool IsValid() const
	{
		return EntityDataLocationConfig.EntityDataTag.IsValid() 
		   && EntityDataTargetLocationConfig.EntityDataTag.IsValid();
	}
};

USTRUCT(BlueprintType)
struct FLUXPRIMECROWDS_API FFluxPrimeCrowdsDistanceTransition : public FFluxPrimeBaseTransition
{
	GENERATED_BODY()
	
public:
	UPROPERTY(EditAnywhere)
	FDistanceTransitionDataTagConfig DataTagConfig;

	TArray<int16> EntityDataLocationID, EntityDataTargetLocationID;
	
	UPROPERTY(EditAnywhere)
	float Threshold = 0;
	
	UPROPERTY(EditAnywhere)
	EFluxPrimeComparison Condition = EFluxPrimeComparison::Equal;

private:
	bool IsAllDataValid = true;

	void TryInitializedData(FFluxPrimeArchetypeDataStore& dataStore, FFluxPrimeDataConfig dataConfig, int16& dataID)
	{
		dataID = INDEX_NONE;
		if (!IsAllDataValid) return;
		IsAllDataValid = dataStore.TryResolveTag(dataConfig.EntityDataTag, dataConfig.ExpectedStructType, dataID);
	}
	
public:
	void Initialized(TArray<FFluxPrimeArchetypeDataStore>& dataStores)
	{
		IsAllDataValid = true;
		const int32 countData = dataStores.Num();
		EntityDataLocationID.Init(INDEX_NONE, countData);
		EntityDataTargetLocationID.Init(INDEX_NONE, countData);

		int32 indexDataId = 0;
		for (auto& dataStore : dataStores)
		{
			TryInitializedData(dataStore, DataTagConfig.EntityDataLocationConfig, EntityDataLocationID[indexDataId]);
			TryInitializedData(dataStore, DataTagConfig.EntityDataTargetLocationConfig, EntityDataTargetLocationID[indexDataId]);
			indexDataId++;
		}
	}
	
	virtual bool ExecuteTransition(int32 indexDataID, int32 indexEntity, FFluxPrimeArchetypeDataStore& dataStore) override
	{
		if (!IsAllDataValid)
		{
			return false;
		}
		if (!EntityDataLocationID.IsValidIndex(indexDataID) || !EntityDataTargetLocationID.IsValidIndex(indexDataID)) return false;
		if (!dataStore.IsValidBufferIndex(EntityDataLocationID[indexDataID]) || !dataStore.IsValidBufferIndex(EntityDataTargetLocationID[indexDataID])) return false;
		if (indexEntity < 0 || indexEntity >= dataStore.GetActiveEntityCount()) return false;
		
		FVector* entityDataLocation = reinterpret_cast<FVector*>(dataStore.GetRawBufferData(EntityDataLocationID[indexDataID]));
		FVector* entityDataTargetLocation = reinterpret_cast<FVector*>(dataStore.GetRawBufferData(EntityDataTargetLocationID[indexDataID]));
		if (!entityDataLocation || !entityDataTargetLocation) return false;
		
		const float distance = FVector::Dist2D(entityDataLocation[indexEntity], entityDataTargetLocation[indexEntity]);
		
		switch (Condition)
		{
		case EFluxPrimeComparison::Equal:
			return FMath::IsNearlyEqual(distance, Threshold, KINDA_SMALL_NUMBER);

		case EFluxPrimeComparison::NotEqual:
			return !FMath::IsNearlyEqual(distance, Threshold, KINDA_SMALL_NUMBER);

		case EFluxPrimeComparison::GreaterThan:
			return distance > Threshold;

		case EFluxPrimeComparison::GreaterEqual:
			return distance >= Threshold;

		case EFluxPrimeComparison::LessThan:
			return distance < Threshold;

		case EFluxPrimeComparison::LessEqual:
			return distance <= Threshold;

		default:
			return false;
		}
	}
};
