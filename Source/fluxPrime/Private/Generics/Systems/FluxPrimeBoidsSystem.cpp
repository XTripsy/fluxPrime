#include "Generics/Systems/FluxPrimeBoidsSystem.h"

#include "Async/ParallelFor.h"
#include "HAL/IConsoleManager.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"

namespace
{
	TAutoConsoleVariable<int32> CVarFluxBoidsParallelGather(
		TEXT("Flux.Boids.ParallelGather"),
		-1,
		TEXT("Override FFluxPrimeBoidsSystem parallel 3x3 neighbor gather. -1 = use system property (default), 0 = force serial gather, 1 = force parallel gather."),
		ECVF_Default);

	TAutoConsoleVariable<int32> CVarFluxBoidsMaxNeighbors(
		TEXT("Flux.Boids.MaxNeighbors"),
		-1,
		TEXT("Override FFluxPrimeBoidsSystem MaxNeighborsPerEntity cap. -1 = use system property (default), 0 = unbounded, >0 = max contributing neighbors per entity."),
		ECVF_Default);

	constexpr int32 FluxPrimeBoidsParallelMinBatchSize = 32;
}

void FFluxPrimeBoidsSystem::Initialized(TArray<FFluxPrimeArchetypeDataStore>& dataStores)
{
	IsAllDataValid = true;

	const int32 countData = dataStores.Num();
	EntityDataLocationID.Init(0, countData);
	EntityDataAccelerationID.Init(0, countData);
	EntityDataSizeID.Init(0, countData);

	int32 indexDataId = 0;
	for (auto& dataStore : dataStores)
	{
		TryInitializedData(dataStore, DataTagConfig.EntityDataLocationConfig, EntityDataLocationID[indexDataId]);
		TryInitializedData(dataStore, DataTagConfig.EntityDataAccelerationConfig, EntityDataAccelerationID[indexDataId]);
		TryInitializedData(dataStore, DataTagConfig.EntityDataSizeConfig, EntityDataSizeID[indexDataId]);
		indexDataId++;
	}

	SpatialGridSystem.Initialized(dataStores);

	CellWidth = static_cast<int32>(SpatialGridSystem.GetCellWidth());
	CellHeight = static_cast<int32>(SpatialGridSystem.GetCellHeight());
}

bool FFluxPrimeBoidsSystem::ResolveUseParallelNeighborScan() const
{
	const int32 CVarOverride = CVarFluxBoidsParallelGather.GetValueOnGameThread();
	if (CVarOverride == 0)
	{
		return false;
	}
	if (CVarOverride > 0)
	{
		return true;
	}
	return bUseParallelNeighborScan;
}

int32 FFluxPrimeBoidsSystem::ResolveMaxNeighborsPerEntity() const
{
	const int32 CVarOverride = CVarFluxBoidsMaxNeighbors.GetValueOnGameThread();
	if (CVarOverride >= 0)
	{
		return CVarOverride;
	}
	return FMath::Max(0, MaxNeighborsPerEntity);
}

void FFluxPrimeBoidsSystem::ExecuteSystem(float deltaTime, TArray<FFluxPrimeArchetypeDataStore>& dataStores)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(FluxPrime_Boids_Systems);

	if (!IsAllDataValid)
	{
		UE_LOG(LogFluxPrime, Verbose, TEXT("BOIDS SYSTEM :: data invalid; system skipped"));
		return;
	}

	SpatialGridSystem.UpdateSpatialGridSystem(dataStores);

	TRACE_CPUPROFILER_EVENT_SCOPE(FluxPrime_Boids_NeighborScan);

	if (SeparationWeight == 0.0f)
	{
		return;
	}

	// Resolve buffers once per tick so compaction/reallocation cannot leave stale pointers.
	const int32 dataStoreCount = dataStores.Num();
	EntityDataLocationBuffers.SetNumUninitialized(dataStoreCount);
	EntityDataAccelerationBuffers.SetNumUninitialized(dataStoreCount);
	EntityDataSizeBuffers.SetNumUninitialized(dataStoreCount);

	int32 totalActive = 0;
	for (int32 dataIndex = 0; dataIndex < dataStoreCount; ++dataIndex)
	{
		FFluxPrimeArchetypeDataStore& dataStore = dataStores[dataIndex];

		EntityDataLocationBuffers[dataIndex] = reinterpret_cast<FVector*>(dataStore.GetRawBufferData(EntityDataLocationID[dataIndex]));
		EntityDataAccelerationBuffers[dataIndex] = reinterpret_cast<FVector*>(dataStore.GetRawBufferData(EntityDataAccelerationID[dataIndex]));
		EntityDataSizeBuffers[dataIndex] = reinterpret_cast<FFluxPrimeWrapperInt16*>(dataStore.GetRawBufferData(EntityDataSizeID[dataIndex]));

		check(EntityDataLocationBuffers[dataIndex]);
		check(EntityDataAccelerationBuffers[dataIndex]);
		check(EntityDataSizeBuffers[dataIndex]);

		totalActive += dataStore.GetActiveEntityCount();
	}

	const TArray<int32>& gridOffsets = SpatialGridSystem.GetGridOffsets();
	const TArray<int32>& gridCounts = SpatialGridSystem.GetGridCounts();
	const TArray<int32>& occupiedCells = SpatialGridSystem.GetOccupiedCells();
	const int32 occupiedCount = occupiedCells.Num();

	if (totalActive <= 0 || occupiedCount <= 0 || CellWidth <= 0 || CellHeight <= 0)
	{
		return;
	}

	const FFluxPrimeGridMemberData* const gridMemberData = SpatialGridSystem.GetGridMembers().GetData();
	const FVector* const* const locationBuffers = EntityDataLocationBuffers.GetData();
	FVector* const* const accelerationBuffers = EntityDataAccelerationBuffers.GetData();
	const FFluxPrimeWrapperInt16* const* const sizeBuffers = EntityDataSizeBuffers.GetData();

	check(SpatialGridSystem.GetGridMembers().Num() >= totalActive);

	// Pack per-member separation kernels and exact LWC double XY positions in grid-member order
	// so worker threads read only contiguous const buffers with zero cross-entity indirection.
	EntitySeparationDiameter.SetNumUninitialized(totalActive);
	EntitySeparationRadius.SetNumUninitialized(totalActive);
	EntityPackedLocationX.SetNumUninitialized(totalActive);
	EntityPackedLocationY.SetNumUninitialized(totalActive);

	float* const diameters = EntitySeparationDiameter.GetData();
	float* const radii = EntitySeparationRadius.GetData();
	double* const packedXWrite = EntityPackedLocationX.GetData();
	double* const packedYWrite = EntityPackedLocationY.GetData();

	for (int32 member = 0; member < totalActive; ++member)
	{
		const int16 entityType = gridMemberData[member].EntityType;
		const int32 entityIndex = gridMemberData[member].EntityIndex;
		const FVector& location = locationBuffers[entityType][entityIndex];
		packedXWrite[member] = location.X;
		packedYWrite[member] = location.Y;

		const float diameter = sizeBuffers[entityType][entityIndex].ValueInt16 * 1.2f;
		diameters[member] = diameter;
		radii[member] = diameter > KINDA_SMALL_NUMBER ? FMath::Max(1.0f, FMath::Square(diameter)) : 0.0f;
	}

	// Because SpatialGridSystem sorts occupied cells in ascending cellId order, any occupied
	// cells among the 3 adjacent X columns of a given Y row occupy a single contiguous member
	// range. Precompute those 3 row ranges once per occupied cell and map each member to its cell.
	OccupiedCellRanges.SetNumUninitialized(occupiedCount);
	MemberToOccupiedCell.SetNumUninitialized(totalActive);

	FCellNeighborRanges* const cellRangesWrite = OccupiedCellRanges.GetData();
	int32* const memberCellWrite = MemberToOccupiedCell.GetData();

	for (int32 occIdx = 0; occIdx < occupiedCount; ++occIdx)
	{
		const int32 cellId = occupiedCells[occIdx];
		const int32 cellStart = gridOffsets[cellId];
		const int32 cellEnd = cellStart + gridCounts[cellId];
		const int32 cellX = cellId % CellWidth;
		const int32 cellY = cellId / CellWidth;
		const int32 minX = FMath::Max(cellX - 1, 0);
		const int32 maxX = FMath::Min(cellX + 1, CellWidth - 1);

		FCellNeighborRanges& ranges = cellRangesWrite[occIdx];
		ranges.CellStart = cellStart;
		ranges.CellEnd = cellEnd;

		for (int32 dy = -1; dy <= 1; ++dy)
		{
			const int32 neighborY = cellY + dy;
			int32 rowStart = 0;
			int32 rowEnd = 0;
			if (neighborY >= 0 && neighborY < CellHeight)
			{
				const int32 rowBase = neighborY * CellWidth;
				bool bFoundFirst = false;
				for (int32 nx = minX; nx <= maxX; ++nx)
				{
					const int32 neighborCellId = rowBase + nx;
					const int32 count = gridCounts[neighborCellId];
					if (count > 0)
					{
						if (!bFoundFirst)
						{
							rowStart = gridOffsets[neighborCellId];
							rowEnd = rowStart + count;
							bFoundFirst = true;
						}
						else
						{
							checkSlow(gridOffsets[neighborCellId] == rowEnd);
							rowEnd += count;
						}
					}
				}
			}
			ranges.RowStarts[dy + 1] = rowStart;
			ranges.RowEnds[dy + 1] = rowEnd;
		}

		for (int32 m = cellStart; m < cellEnd; ++m)
		{
			memberCellWrite[m] = occIdx;
		}
	}

	// Strictly const read views shared across worker threads. Each iteration m owns a unique
	// (EntityType, EntityIndex) slot and writes exclusively to accelerationBuffers[selfChunk][selfAgent].
	const float* const separationDiameters = EntitySeparationDiameter.GetData();
	const float* const separationRadii = EntitySeparationRadius.GetData();
	const double* const packedX = EntityPackedLocationX.GetData();
	const double* const packedY = EntityPackedLocationY.GetData();
	const FCellNeighborRanges* const cellRanges = OccupiedCellRanges.GetData();
	const int32* const memberToOccupiedCell = MemberToOccupiedCell.GetData();
	const double separationWeight = static_cast<double>(SeparationWeight);
	const bool bUseParallel = ResolveUseParallelNeighborScan();
	const int32 maxNeighbors = ResolveMaxNeighborsPerEntity();

	auto GatherMemberUnbounded = [gridMemberData, separationDiameters, separationRadii, packedX, packedY, cellRanges, memberToOccupiedCell, accelerationBuffers, separationWeight](const int32 m)
	{
		const float selfDiameter = separationDiameters[m];
		if (selfDiameter <= KINDA_SMALL_NUMBER)
		{
			return;
		}

		const float selfRadius = separationRadii[m];
		const float invSelfDiameter = 1.0f / selfDiameter;
		const double selfX = packedX[m];
		const double selfY = packedY[m];
		const FCellNeighborRanges& ranges = cellRanges[memberToOccupiedCell[m]];

		double forceX = 0.0;
		double forceY = 0.0;

		auto ScanRange = [selfX, selfY, selfRadius, invSelfDiameter, packedX, packedY, &forceX, &forceY](const int32 rangeStart, const int32 rangeEnd)
		{
			for (int32 k = rangeStart; k < rangeEnd; ++k)
			{
				const float diffX = static_cast<float>(selfX - packedX[k]);
				const float diffY = static_cast<float>(selfY - packedY[k]);
				const float distSq = (diffX * diffX) + (diffY * diffY);

				// Positive range test also skips NaN distances without extra checks.
				if (!(distSq > 0.1f && distSq < selfRadius))
				{
					continue;
				}

				const float dist = FMath::Sqrt(distSq);
				const float scale = (1.0f / dist) - invSelfDiameter;
				forceX += static_cast<double>(diffX * scale);
				forceY += static_cast<double>(diffY * scale);
			}
		};

		// Strictly ascending neighbor index order across all 3 rows, excluding self (m).
		ScanRange(ranges.RowStarts[0], ranges.RowEnds[0]);
		ScanRange(ranges.RowStarts[1], m);
		ScanRange(m + 1, ranges.RowEnds[1]);
		ScanRange(ranges.RowStarts[2], ranges.RowEnds[2]);

		if (forceX != 0.0 || forceY != 0.0)
		{
			const int16 selfChunk = gridMemberData[m].EntityType;
			const int32 selfAgent = gridMemberData[m].EntityIndex;
			FVector& selfAcceleration = accelerationBuffers[selfChunk][selfAgent];
			selfAcceleration.X += forceX * separationWeight;
			selfAcceleration.Y += forceY * separationWeight;
		}
	};

	auto GatherMemberBounded = [gridMemberData, separationDiameters, separationRadii, packedX, packedY, cellRanges, memberToOccupiedCell, accelerationBuffers, separationWeight, maxNeighbors](const int32 m)
	{
		const float selfDiameter = separationDiameters[m];
		if (selfDiameter <= KINDA_SMALL_NUMBER)
		{
			return;
		}

		const float selfRadius = separationRadii[m];
		const float invSelfDiameter = 1.0f / selfDiameter;
		const double selfX = packedX[m];
		const double selfY = packedY[m];
		const FCellNeighborRanges& ranges = cellRanges[memberToOccupiedCell[m]];

		double forceX = 0.0;
		double forceY = 0.0;
		int32 appliedNeighbors = 0;

		auto ScanRangeBounded = [selfX, selfY, selfRadius, invSelfDiameter, packedX, packedY, maxNeighbors, &forceX, &forceY, &appliedNeighbors](const int32 rangeStart, const int32 rangeEnd) -> bool
		{
			for (int32 k = rangeStart; k < rangeEnd; ++k)
			{
				const float diffX = static_cast<float>(selfX - packedX[k]);
				const float diffY = static_cast<float>(selfY - packedY[k]);
				const float distSq = (diffX * diffX) + (diffY * diffY);

				if (!(distSq > 0.1f && distSq < selfRadius))
				{
					continue;
				}

				const float dist = FMath::Sqrt(distSq);
				const float scale = (1.0f / dist) - invSelfDiameter;
				forceX += static_cast<double>(diffX * scale);
				forceY += static_cast<double>(diffY * scale);

				if (++appliedNeighbors >= maxNeighbors)
				{
					return true;
				}
			}
			return false;
		};

		// Prioritize own cell first so close overlapping neighbors are never starved by adjacent
		// rows when MaxNeighborsPerEntity is active, while keeping traversal 100% deterministic.
		if (!ScanRangeBounded(ranges.CellStart, m)
			&& !ScanRangeBounded(m + 1, ranges.CellEnd)
			&& !ScanRangeBounded(ranges.RowStarts[1], ranges.CellStart)
			&& !ScanRangeBounded(ranges.CellEnd, ranges.RowEnds[1])
			&& !ScanRangeBounded(ranges.RowStarts[0], ranges.RowEnds[0]))
		{
			ScanRangeBounded(ranges.RowStarts[2], ranges.RowEnds[2]);
		}

		if (forceX != 0.0 || forceY != 0.0)
		{
			const int16 selfChunk = gridMemberData[m].EntityType;
			const int32 selfAgent = gridMemberData[m].EntityIndex;
			FVector& selfAcceleration = accelerationBuffers[selfChunk][selfAgent];
			selfAcceleration.X += forceX * separationWeight;
			selfAcceleration.Y += forceY * separationWeight;
		}
	};

	if (maxNeighbors <= 0)
	{
		if (bUseParallel)
		{
			ParallelForTemplate(TEXT("FluxPrime_Boids_NeighborScan"), totalActive, FluxPrimeBoidsParallelMinBatchSize, GatherMemberUnbounded);
		}
		else
		{
			for (int32 m = 0; m < totalActive; ++m)
			{
				GatherMemberUnbounded(m);
			}
		}
	}
	else
	{
		if (bUseParallel)
		{
			ParallelForTemplate(TEXT("FluxPrime_Boids_NeighborScan"), totalActive, FluxPrimeBoidsParallelMinBatchSize, GatherMemberBounded);
		}
		else
		{
			for (int32 m = 0; m < totalActive; ++m)
			{
				GatherMemberBounded(m);
			}
		}
	}
}
