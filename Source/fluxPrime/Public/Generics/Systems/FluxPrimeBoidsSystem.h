#pragma once

#include "CoreMinimal.h"
#include "fluxPrime.h"
#include "Framework/Systems/FluxPrimeBaseSystem.h"
#include "FluxPrimeSpatialGridSystem.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperInt.h"
#include "FluxPrimeBoidsSystem.generated.h"

USTRUCT(BlueprintType)
struct FLUXPRIME_API FBoidsSystemDataTagConfig
{
	GENERATED_BODY()

public:
	bool IsValid() const
	{
		return EntityDataLocationConfig.EntityDataTag.IsValid()
		   && EntityDataAccelerationConfig.EntityDataTag.IsValid()
		   && EntityDataSizeConfig.EntityDataTag.IsValid();
	}

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataLocationConfig;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataAccelerationConfig;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataSizeConfig;
};

USTRUCT(BlueprintType)
struct FLUXPRIME_API FFluxPrimeBoidsSystem : public FFluxPrimeBaseSystem
{
	GENERATED_BODY()

public:
	virtual EFluxPrimeOrderClass GetOrderClass() const override { return EFluxPrimeOrderClass::Boids; }

	void Initialized(TArray<FFluxPrimeArchetypeDataStore>& dataStores);

	virtual void ExecuteSystem(float deltaTime, TArray<FFluxPrimeArchetypeDataStore>& dataStores) override;

	/** Resolves whether the neighbor gather executes in parallel (honors Flux.Boids.ParallelGather override). */
	bool ResolveUseParallelNeighborScan() const;

	/** Resolves the active contributing-neighbor cap (honors Flux.Boids.MaxNeighbors override; 0 = unbounded). */
	int32 ResolveMaxNeighborsPerEntity() const;

	/** Enables race-free ParallelFor over the read-only 3x3 neighbor gather. */
	UPROPERTY(EditAnywhere, Category = "Boids")
	bool bUseParallelNeighborScan = true;

	/** Optional cap on contributing separation neighbors per entity (0 = unbounded baseline). */
	UPROPERTY(EditAnywhere, Category = "Boids", meta = (ClampMin = "0"))
	int32 MaxNeighborsPerEntity = 0;

private:
	struct FCellNeighborRanges
	{
		int32 CellStart = 0;
		int32 CellEnd = 0;
		int32 RowStarts[3] = { 0, 0, 0 };
		int32 RowEnds[3] = { 0, 0, 0 };
	};

	UPROPERTY(EditAnywhere)
	FBoidsSystemDataTagConfig DataTagConfig;

	UPROPERTY(EditAnywhere)
	float SeparationWeight = 0.0f;

	UPROPERTY(EditAnywhere)
	FFluxPrimeSpatialGridSystem SpatialGridSystem = FFluxPrimeSpatialGridSystem();

	TArray<int16> EntityDataLocationID;
	TArray<int16> EntityDataAccelerationID;
	TArray<int16> EntityDataSizeID;

	/** Buffer pointers of each archetype, resolved once per frame instead of per neighbor. */
	TArray<FVector*> EntityDataLocationBuffers;
	TArray<FVector*> EntityDataAccelerationBuffers;
	TArray<FFluxPrimeWrapperInt16*> EntityDataSizeBuffers;

	/** Separation kernel and LWC-safe XY coordinates of every active entity, packed in grid member order. */
	TArray<float> EntitySeparationDiameter;
	TArray<float> EntitySeparationRadius;
	TArray<double> EntityPackedLocationX;
	TArray<double> EntityPackedLocationY;

	/** Precomputed 3x3 neighbor index ranges per occupied cell and member-to-cell lookup. */
	TArray<FCellNeighborRanges> OccupiedCellRanges;
	TArray<int32> MemberToOccupiedCell;

	int32 CellWidth = 200;
	int32 CellHeight = 200;
};
