#pragma once

#include "CoreMinimal.h"
#include "fluxPrime.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperBool.h"
#include "Framework/Systems/FluxPrimeBaseSystem.h"
#include "Generics/Systems/FluxPrimeSpatialGridSystem.h"
#include "FluxPrimeRaycastSystem.generated.h"

USTRUCT(BlueprintType)
struct FLUXPRIME_API FRaycastSystemDataTagConfig
{
	GENERATED_BODY()

	FRaycastSystemDataTagConfig()
	{
		EntityDataConditionAliveConfig.ExpectedStructType = FFluxPrimeWrapperBool::StaticStruct();
	}

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataLocationConfig;

	/** Optional. When bound, ShootRay ignores dead rows whose alive flag is false. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataConditionAliveConfig;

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

	virtual void GetDataConsumers(TArray<FFluxPrimeDataConsumer>& Out) const override
	{
		FFluxPrimeDataConsumer LocationConsumer;
		LocationConsumer.Config = DataTagConfig.EntityDataLocationConfig;
		LocationConsumer.Field = TEXT("DataTagConfig.EntityDataLocationConfig");
		LocationConsumer.bServer = AvailableOnLocalServer;
		LocationConsumer.bClient = AvailableOnLocalClient;
		Out.Add(MoveTemp(LocationConsumer));

		if (DataTagConfig.EntityDataConditionAliveConfig.EntityDataTag.IsValid())
		{
			FFluxPrimeDataConsumer AliveConsumer;
			AliveConsumer.Config = DataTagConfig.EntityDataConditionAliveConfig;
			AliveConsumer.Field = TEXT("DataTagConfig.EntityDataConditionAliveConfig");
			AliveConsumer.bServer = AvailableOnLocalServer;
			AliveConsumer.bClient = AvailableOnLocalClient;
			Out.Add(MoveTemp(AliveConsumer));
		}
	}

	void Initialized(TArray<FFluxPrimeArchetypeDataStore>& dataStores)
	{
		IsAllDataValid = true;
		bSpatialGridDirty = true;

		const int32 storeCount = dataStores.Num();
		EntityDataLocationID.Init(INDEX_NONE, storeCount);
		EntityDataConditionAliveID.Init(INDEX_NONE, storeCount);
		LastBuiltActiveCounts.Init(INDEX_NONE, storeCount);
		LastBuiltCompactionGenerations.Init(0, storeCount);
		
		int32 indexDataId = 0;
		for (auto& dataStore : dataStores)
		{
			TryInitializedData(dataStore, DataTagConfig.EntityDataLocationConfig, EntityDataLocationID[indexDataId]);

			if (DataTagConfig.EntityDataConditionAliveConfig.EntityDataTag.IsValid())
			{
				const UScriptStruct* expectedAliveStruct = DataTagConfig.EntityDataConditionAliveConfig.ExpectedStructType
					? DataTagConfig.EntityDataConditionAliveConfig.ExpectedStructType
					: FFluxPrimeWrapperBool::StaticStruct();
				dataStore.TryResolveTag(DataTagConfig.EntityDataConditionAliveConfig.EntityDataTag,
					expectedAliveStruct, EntityDataConditionAliveID[indexDataId]);
			}

			indexDataId++;
		}
		
		SpatialGridSystems.Initialized(dataStores);
	}

	/** Marks the cached spatial grid stale so the next ShootRay rebuilds it once. */
	void InvalidateSpatialGrid()
	{
		bSpatialGridDirty = true;
	}
	
	void ShootRay(TArray<FFluxPrimeArchetypeDataStore>& dataStores, FVector startRay, FVector endRay, 
		int32& outEntityType, int32& outEntityIndex)
	{
		FVector selectedEntityLocation;
		ShootRay(dataStores, startRay, endRay, outEntityType, outEntityIndex, selectedEntityLocation);
	}

	void ShootRay(TArray<FFluxPrimeArchetypeDataStore>& dataStores, FVector startRay, FVector endRay,
		int32& outEntityType, int32& outEntityIndex, FVector& outSelectedEntityLocation)
	{
		outEntityType = INDEX_NONE;
		outEntityIndex = INDEX_NONE;
		outSelectedEntityLocation = FVector::ZeroVector;

		if (!IsAllDataValid || !SpatialGridSystems.IsDataValid())
		{
			UE_LOG(LogFluxPrime, Verbose, TEXT("RAYCAST SYSTEM :: data invalid; system skipped"));
			return;
		}

		if (SpatialGridSystems.GetCellSize() <= KINDA_SMALL_NUMBER ||
			SpatialGridSystems.GetCellWidth() <= 0.0f ||
			SpatialGridSystems.GetCellHeight() <= 0.0f ||
			SpatialGridSystems.GetTotalCells() <= 0)
		{
			UE_LOG(LogFluxPrime, Verbose, TEXT("RAYCAST SYSTEM :: invalid spatial grid dimensions; ray skipped"));
			return;
		}
		
		EnsureSpatialGridUpToDate(dataStores);

		ScratchCellIds.Reset();
		ScratchEntityTypes.Reset();
		ScratchEntityIndices.Reset();
		
		if (!ShootRayGridTraversal(startRay, endRay, ScratchCellIds)) return;
		GetEntitysOnCellId(ScratchCellIds, ScratchEntityIndices, ScratchEntityTypes);
		GetCloserEntityOnCellId(startRay, endRay, dataStores, ScratchEntityTypes, ScratchEntityIndices,
			outEntityType, outEntityIndex, outSelectedEntityLocation);
	}
	
	virtual void ExecuteSystem(float deltaTime, TArray<FFluxPrimeArchetypeDataStore>& dataStores) override
	{
		// Defer the spatial grid rebuild until a ray is actually fired on this frame.
		bSpatialGridDirty = true;
	}

	UPROPERTY(EditAnywhere)
	FRaycastSystemDataTagConfig DataTagConfig;

	UPROPERTY(EditAnywhere)
	FFluxPrimeSpatialGridSystem SpatialGridSystems = FFluxPrimeSpatialGridSystem();
	
	UPROPERTY(EditAnywhere)
	float RaycastHitRadius = 40.0f;

private:
	void EnsureSpatialGridUpToDate(TArray<FFluxPrimeArchetypeDataStore>& dataStores)
	{
		bool bNeedsRebuild = bSpatialGridDirty ||
			LastBuiltActiveCounts.Num() != dataStores.Num() ||
			LastBuiltCompactionGenerations.Num() != dataStores.Num();

		if (!bNeedsRebuild)
		{
			for (int32 index = 0; index < dataStores.Num(); ++index)
			{
				if (LastBuiltActiveCounts[index] != dataStores[index].GetActiveEntityCount() ||
					LastBuiltCompactionGenerations[index] != dataStores[index].GetCompactionGeneration())
				{
					bNeedsRebuild = true;
					break;
				}
			}
		}

		if (!bNeedsRebuild) return;

		SpatialGridSystems.UpdateSpatialGridSystem(dataStores);
		LastBuiltActiveCounts.SetNumUninitialized(dataStores.Num());
		LastBuiltCompactionGenerations.SetNumUninitialized(dataStores.Num());
		for (int32 index = 0; index < dataStores.Num(); ++index)
		{
			LastBuiltActiveCounts[index] = dataStores[index].GetActiveEntityCount();
			LastBuiltCompactionGenerations[index] = dataStores[index].GetCompactionGeneration();
		}
		bSpatialGridDirty = false;
	}

	bool ShootRayGridTraversal(FVector startRay, FVector endRay, TArray<int32>& outCellIds)
	{
		const float cellSize = SpatialGridSystems.GetCellSize();
		if (cellSize <= KINDA_SMALL_NUMBER || SpatialGridSystems.GetTotalCells() <= 0)
		{
			return false;
		}

		const FVector direction = (endRay - startRay).GetSafeNormal();
		const float halfCellSize = cellSize * 0.5f;
		const float distance = FVector::Distance(startRay, endRay);
		const int32 stepCount = FMath::CeilToInt(distance / halfCellSize);

		for (int32 i = 0; i <= stepCount; ++i)
		{
			const float stepDistance = FMath::Min(halfCellSize * static_cast<float>(i), distance);
			const FVector forwardLocationRay = startRay + (direction * stepDistance);
			const int32 cellId = SpatialGridSystems.GetSpatialGridSystemsCellID(forwardLocationRay);
			outCellIds.AddUnique(cellId);
		}
		
		return outCellIds.Num() > 0;
	}
	
	void GetEntitysOnCellId(const TArray<int32>& cellIds, TArray<int32>& outEntityIndex, TArray<int32>& outEntityType)
	{
		outEntityType.Reset();
		outEntityIndex.Reset();

		const TArray<int32>& gridCounts = SpatialGridSystems.GetGridCounts();
		const TArray<int32>& gridOffsets = SpatialGridSystems.GetGridOffsets();
		const TArray<FFluxPrimeGridMemberData>& gridMembers = SpatialGridSystems.GetGridMembers();
		
		for (const int32 cellId : cellIds)
		{
			if (!gridCounts.IsValidIndex(cellId) || !gridOffsets.IsValidIndex(cellId)) continue;

			const int32 entityCountOnCell = gridCounts[cellId];
			if (entityCountOnCell <= 0) continue;
			
			const int32 startOffset = gridOffsets[cellId];
			for (int32 i = 0; i < entityCountOnCell; ++i)
			{
				const int32 memberIdx = startOffset + i;
				if (!gridMembers.IsValidIndex(memberIdx)) break;

				const FFluxPrimeGridMemberData& member = gridMembers[memberIdx];
				outEntityIndex.Add(member.EntityIndex);
				outEntityType.Add(member.EntityType);
			}
		}
	}
	
	void GetCloserEntityOnCellId(const FVector& startRay, const FVector& endRay, const TArray<FFluxPrimeArchetypeDataStore>& dataStores,
		const TArray<int32>& entityType, const TArray<int32>& entityIndex, int32& outEntityType, int32& outEntityIndex,
		FVector& outSelectedEntityLocation)
	{
		float closestDistSquared = TNumericLimits<float>::Max();
		int32 shortedEntityIndex = INDEX_NONE;
		
		for (int32 i = 0; i < entityIndex.Num(); ++i)
		{
			const int32 type = entityType[i];
			const int32 row = entityIndex[i];
			if (!dataStores.IsValidIndex(type) || !EntityDataLocationID.IsValidIndex(type)) continue;

			const int16 locationBufferID = EntityDataLocationID[type];
			if (locationBufferID == INDEX_NONE || !dataStores[type].IsValidBufferIndex(locationBufferID)) continue;
			if (row < 0 || row >= dataStores[type].GetActiveEntityCount()) continue;

			if (EntityDataConditionAliveID.IsValidIndex(type) && EntityDataConditionAliveID[type] != INDEX_NONE &&
				dataStores[type].IsValidBufferIndex(EntityDataConditionAliveID[type]))
			{
				const FFluxPrimeWrapperBool* aliveBuffer = reinterpret_cast<const FFluxPrimeWrapperBool*>(
					dataStores[type].GetRawBufferData(EntityDataConditionAliveID[type]));
				if (aliveBuffer && !aliveBuffer[row].ValueBool) continue;
			}

			const FVector* entityLocations = reinterpret_cast<const FVector*>(
				dataStores[type].GetRawBufferData(locationBufferID));
			if (!entityLocations) continue;
			
			const FVector entityLocation = entityLocations[row];
			const float distToLine = FMath::PointDistToSegment(entityLocation, startRay, endRay);
			if (distToLine > RaycastHitRadius) continue;
			
			const float distSquared = FVector::DistSquared(startRay, entityLocation);
			if (distSquared > closestDistSquared) continue;
			
			closestDistSquared = distSquared;
			shortedEntityIndex = i;
			outSelectedEntityLocation = entityLocation;
		}
		
		if (shortedEntityIndex == INDEX_NONE) return;
		
		outEntityType = entityType[shortedEntityIndex];
		outEntityIndex = entityIndex[shortedEntityIndex];
	}

	TArray<int16> EntityDataLocationID;
	TArray<int16> EntityDataConditionAliveID;
	TArray<int32> LastBuiltActiveCounts;
	TArray<uint32> LastBuiltCompactionGenerations;
	TArray<int32> ScratchCellIds;
	TArray<int32> ScratchEntityTypes;
	TArray<int32> ScratchEntityIndices;
	bool bSpatialGridDirty = true;
};
