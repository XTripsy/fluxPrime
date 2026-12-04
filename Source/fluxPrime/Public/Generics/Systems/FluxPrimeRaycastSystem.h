#pragma once

#include "CoreMinimal.h"
#include "fluxPrime.h"
#include "Framework/Systems/FluxPrimeBaseSystem.h"
#include "Generics/Systems/FluxPrimeSpatialGridSystem.h"
#include "FluxPrimeRaycastSystem.generated.h"

USTRUCT(BlueprintType)
struct FLUXPRIME_API FRaycastSystemDataTagConfig
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataLocationConfig;

	bool IsValid() const
	{
		return EntityDataLocationConfig.EntityDataTag.IsValid();
	}
};

USTRUCT(BlueprintType)
struct FLUXPRIME_API FFluxPrimeRaycastSystem : public FFluxPrimeBaseSystem
{
	GENERATED_BODY()
	
public:
	virtual EFluxPrimeOrderClass GetOrderClass() const override { return EFluxPrimeOrderClass::Prerequisite; }

private:
	UPROPERTY(EditAnywhere)
	FRaycastSystemDataTagConfig DataTagConfig;

	TArray<int16> EntityDataLocationID;
	
	UPROPERTY(EditAnywhere)
	FFluxPrimeSpatialGridSystem SpatialGridSystems = FFluxPrimeSpatialGridSystem();
	
	UPROPERTY(EditAnywhere)
	float RaycastHitRadius = 40.0f;
	
private:
	bool ShootRayGridTraversal(FVector startRay, FVector endRay, TArray<int32>& outCellIds)
	{
		FVector direction = (endRay - startRay).GetSafeNormal();
		
		const float halfCellSize = SpatialGridSystems.GetCellSize() / 2;
		float distance = FVector::Distance(startRay, endRay);
		
		int32 stepCount = FMath::CeilToInt(distance / halfCellSize);

		for (int i = 0; i < stepCount; ++i)
		{
			float stepDistance = halfCellSize * i;
			stepDistance = FMath::Min(stepDistance, distance);
			FVector forwardLocationRay = startRay + (direction * stepDistance);
			
			int32 cellId = SpatialGridSystems.GetSpatialGridSystemsCellID(forwardLocationRay);
			outCellIds.AddUnique(cellId);
		}
		
		return outCellIds.Num() > 0;
	}
	
	void GetEntitysOnCellId(const TArray<int32>& cellIds, TArray<int32>& outEntityIndex, TArray<int32>& outEntityType)
	{
		outEntityType.Empty();
		outEntityIndex.Empty();
		
		for (auto& cellId : cellIds)
		{
			int32 entityCountOnCell = SpatialGridSystems.GetGridCounts()[cellId];
			
			if (entityCountOnCell <= 0) continue;
			
			int32 startOffset = SpatialGridSystems.GetGridOffsets()[cellId];

			FFluxPrimeGridMemberData tempDataMember = FFluxPrimeGridMemberData();
			for (int i = 0; i < entityCountOnCell; ++i)
			{
				tempDataMember = SpatialGridSystems.GetGridMembers()[startOffset + i];
				
				outEntityIndex.Add(tempDataMember.EntityIndex);
				outEntityType.Add(tempDataMember.EntityType);
			}
		}
	}
	
	void GetCloserEntityOnCellId(const FVector& startRay, const FVector& endRay, const TArray<FFluxPrimeArchetypeDataStore>& dataStores,
		const TArray<int32>& entityType, const TArray<int32>& entityIndex, int32& outEntityType, int32& outEntityIndex)
	{
		float closestDistSquared = TNumericLimits<float>::Max();
		int32 shortedEntityIndex = INDEX_NONE;
		
		for (int i = 0; i < entityIndex.Num(); ++i)
		{
			FVector* entityLocations = reinterpret_cast<FVector*>(dataStores[entityType[i]].GetRawBufferData(EntityDataLocationID[entityType[i]]));
			
			check(entityLocations);
			
			FVector entityLocation = entityLocations[entityIndex[i]];
			float distToLine = FMath::PointDistToSegment(entityLocation, startRay, endRay);
			
			if (distToLine > RaycastHitRadius) continue;
			
			float distSquared = FVector::DistSquared(startRay, entityLocation);
        
			if (distSquared > closestDistSquared) continue;
			
			closestDistSquared = distSquared;
			shortedEntityIndex = i;
		}
		
		if (shortedEntityIndex == INDEX_NONE) return;
		
		outEntityType = entityType[shortedEntityIndex];
		outEntityIndex = entityIndex[shortedEntityIndex];
	}
	
public:
	void Initialized(TArray<FFluxPrimeArchetypeDataStore>& dataStores)
	{
		EntityDataLocationID.Init(0, dataStores.Num());
		
		int32 indexDataId = 0;
		for (auto& dataStore : dataStores)
		{
			TryInitializedData(dataStore, DataTagConfig.EntityDataLocationConfig, EntityDataLocationID[indexDataId]);
			indexDataId++;
		}
		
		SpatialGridSystems.Initialized(dataStores);
	}
	
	void ShootRay(TArray<FFluxPrimeArchetypeDataStore>& dataStores, FVector startRay, FVector endRay, 
		int32& outEntityType, int32& outEntityIndex)
	{
		if (!IsAllDataValid)
		{
			UE_LOG(LogFluxPrime, Verbose, TEXT("RAYCAST SYSTEM :: data invalid; system skipped"));
			return;
		}
		
		TArray<int32> cellIds;
		TArray<int32> entityType;
		TArray<int32> entityIndex;
		
		outEntityType = INDEX_NONE;
		outEntityIndex = INDEX_NONE;
		
		SpatialGridSystems.UpdateSpatialGridSystem(dataStores);
		
		if (!ShootRayGridTraversal(startRay, endRay, cellIds)) return;
		GetEntitysOnCellId(cellIds, entityIndex, entityType);
		GetCloserEntityOnCellId(startRay, endRay ,dataStores, entityType, entityIndex, outEntityType, outEntityIndex);
	}
	
	void ExecuteSystem(float deltaTime, TArray<FFluxPrimeArchetypeDataStore>& dataStores)
	{
		
	}
};
