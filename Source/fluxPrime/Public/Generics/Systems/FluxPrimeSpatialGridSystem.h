#pragma once

#include "CoreMinimal.h"
#include "CoreGlobals.h"
#include "Algo/Sort.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperInt.h"
#include "Framework/Core/FluxPrimeDataStore.h"
#include "Generics/Data/FluxPrimeSpatialGridData.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "FluxPrimeSpatialGridSystem.generated.h"

USTRUCT(BlueprintType)
struct FLUXPRIME_API FFluxPrimeSpatialGridDataConfig
{
    GENERATED_BODY()

public:
    bool operator==(const FFluxPrimeSpatialGridDataConfig& Other) const
    {
        return EntityDataTag == Other.EntityDataTag
            && ExpectedStructType == Other.ExpectedStructType;
    }

    bool operator!=(const FFluxPrimeSpatialGridDataConfig& Other) const
    {
        return !(*this == Other);
    }

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
    FGameplayTag EntityDataTag;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Type Config")
    UScriptStruct* ExpectedStructType = nullptr;
};

USTRUCT(BlueprintType)
struct FLUXPRIME_API FSpatialGridSystemDataTagConfig
{
    GENERATED_BODY()

public:
    bool IsValid() const
    {
        return EntityDataLocationConfig.EntityDataTag.IsValid()
           && EntityDataCellIdConfig.EntityDataTag.IsValid();
    }

    bool operator==(const FSpatialGridSystemDataTagConfig& Other) const
    {
        return EntityDataLocationConfig == Other.EntityDataLocationConfig
            && EntityDataCellIdConfig == Other.EntityDataCellIdConfig;
    }

    bool operator!=(const FSpatialGridSystemDataTagConfig& Other) const
    {
        return !(*this == Other);
    }

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
    FFluxPrimeSpatialGridDataConfig EntityDataLocationConfig;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
    FFluxPrimeSpatialGridDataConfig EntityDataCellIdConfig;
};

/**
 * Runtime-only shared backing store and frame/generation stamp for FFluxPrimeSpatialGridSystem.
 *
 * Lets an earlier pre-Movement system (Navigation) promote its UpdateCellIds pass into a full
 * spatial-grid build and lets downstream pre-Movement consumers (Boids) skip the redundant rebuild
 * when GFrameCounter, per-archetype ActiveEntityCount, and CompactionGeneration all match.
 */
struct FLUXPRIME_API FFluxPrimeSharedSpatialGridState
{
public:
    void Invalidate()
    {
        bHasBuilt = false;
        BuiltFrameCounter = 0;
        BuiltDataStores = nullptr;
        BuiltActiveCounts.Reset();
        BuiltCompactionGenerations.Reset();
    }

    void ResetStats()
    {
        BuildCount = 0;
        SharedSkipCount = 0;
    }

    bool IsUpToDate(const TArray<FFluxPrimeArchetypeDataStore>& dataStores, const int32 expectedTotalCells) const
    {
        if (!bHasBuilt || BuiltFrameCounter != GFrameCounter || BuiltDataStores != &dataStores)
        {
            return false;
        }

        if (GridCounts.Num() != expectedTotalCells || GridOffsets.Num() != expectedTotalCells)
        {
            return false;
        }

        const int32 storeCount = dataStores.Num();
        if (BuiltActiveCounts.Num() != storeCount || BuiltCompactionGenerations.Num() != storeCount)
        {
            return false;
        }

        for (int32 index = 0; index < storeCount; ++index)
        {
            if (BuiltActiveCounts[index] != dataStores[index].GetActiveEntityCount() ||
                BuiltCompactionGenerations[index] != dataStores[index].GetCompactionGeneration())
            {
                return false;
            }
        }

        return true;
    }

    void StampBuilt(const TArray<FFluxPrimeArchetypeDataStore>& dataStores)
    {
        const int32 storeCount = dataStores.Num();
        BuiltActiveCounts.SetNumUninitialized(storeCount);
        BuiltCompactionGenerations.SetNumUninitialized(storeCount);

        for (int32 index = 0; index < storeCount; ++index)
        {
            BuiltActiveCounts[index] = dataStores[index].GetActiveEntityCount();
            BuiltCompactionGenerations[index] = dataStores[index].GetCompactionGeneration();
        }

        BuiltFrameCounter = GFrameCounter;
        BuiltDataStores = &dataStores;
        bHasBuilt = true;
        ++BuildCount;
    }

    TArray<int32> GridOffsets;
    TArray<int32> GridCounts;
    TArray<FFluxPrimeGridMemberData> GridMembers;
    TArray<int32> GridInsertCursors;
    TArray<int32> TouchedCells;

    TArray<int32> BuiltActiveCounts;
    TArray<uint32> BuiltCompactionGenerations;
    const TArray<FFluxPrimeArchetypeDataStore>* BuiltDataStores = nullptr;
    uint64 BuiltFrameCounter = 0;
    uint64 BuildCount = 0;
    uint64 SharedSkipCount = 0;
    bool bHasBuilt = false;
};

USTRUCT(BlueprintType)
struct FLUXPRIME_API FFluxPrimeSpatialGridSystem
{
    GENERATED_BODY()

public:
    /** Public read-only check for owners that compose a grid. */
    bool IsDataValid() const { return IsAllDataValid; }

    /**
     * Binds this grid to a shared runtime backing store.
     *
     * When bInPromoteCellIdsToFullBuild is true (producer, e.g. Navigation), UpdateCellIds builds
     * the full shared grid and stamps the frame/active-count/compaction state. When false
     * (consumer, e.g. Boids), UpdateSpatialGridSystem skips rebuilding if the shared stamp is
     * already up to date. Passing an invalid pointer unbinds the grid back to local storage.
     */
    void BindSharedGrid(const TSharedPtr<FFluxPrimeSharedSpatialGridState>& InSharedState,
        const bool bInPromoteCellIdsToFullBuild)
    {
        SharedGridState = InSharedState;
        bPromoteCellIdsToFullBuild = InSharedState.IsValid() && bInPromoteCellIdsToFullBuild;
        if (SharedGridState.IsValid())
        {
            GridOffsets.Empty();
            GridCounts.Empty();
            GridMembers.Empty();
            GridInsertCursors.Empty();
            TouchedCells.Empty();
        }
    }

    void UnbindSharedGrid()
    {
        SharedGridState.Reset();
        bPromoteCellIdsToFullBuild = false;
    }

    bool IsUsingSharedGrid() const { return SharedGridState.IsValid(); }

    bool DoesPromoteCellIdsToFullBuild() const { return SharedGridState.IsValid() && bPromoteCellIdsToFullBuild; }

    const TSharedPtr<FFluxPrimeSharedSpatialGridState>& GetSharedGridState() const { return SharedGridState; }

    /** Returns true when geometry and data-tag bindings match another grid for safe sharing. */
    bool HasMatchingConfig(const FFluxPrimeSpatialGridSystem& Other) const
    {
        return CellWidth == Other.CellWidth
            && CellHeight == Other.CellHeight
            && CellWidth > 0
            && CellHeight > 0
            && CellSize > KINDA_SMALL_NUMBER
            && FMath::IsNearlyEqual(CellSize, Other.CellSize, KINDA_SMALL_NUMBER)
            && Origin.Equals(Other.Origin, KINDA_SMALL_NUMBER)
            && DataTagConfig == Other.DataTagConfig;
    }

    /** Total element count currently allocated in this instance's local (non-shared) grid buffers. */
    int32 GetLocalGridBufferElementCount() const
    {
        return GridCounts.Num() + GridOffsets.Num() + GridInsertCursors.Num() + GridMembers.Num();
    }

    void Initialized(TArray<FFluxPrimeArchetypeDataStore>& dataStores)
    {
        IsAllDataValid = true;
        TotalCells = FMath::Max(0, CellWidth * CellHeight);
        // Reset the running member total: Initialized can be called again, and a stale total
        // multiplies the GridMembers allocation on every call.
        TotalEntity = 0;

        // Defer GridCounts/GridOffsets/GridInsertCursors allocation until the first full
        // UpdateSpatialGridSystem build so cell-id-only consumers (Navigation, Animation) and idle
        // grids avoid paying ~480 KB each upfront.
        GridCounts.Empty();
        GridOffsets.Empty();
        GridInsertCursors.Empty();
        GridMembers.Empty();
        TouchedCells.Reset();

        if (SharedGridState.IsValid())
        {
            SharedGridState->Invalidate();
        }

        const int32 countData = dataStores.Num();
        EntityDataLocationID.Init(INDEX_NONE, countData);
        EntityDataCellIdID.Init(INDEX_NONE, countData);

        int32 indexDataId = 0;
        for (auto& dataStore : dataStores)
        {
            TryInitializedData(dataStore, DataTagConfig.EntityDataLocationConfig, EntityDataLocationID[indexDataId]);
            TryInitializedData(dataStore, DataTagConfig.EntityDataCellIdConfig, EntityDataCellIdID[indexDataId]);

            indexDataId++;
            TotalEntity += dataStore.GetTotalEntityCount();
        }
    }

    /**
     * Writes each entity's current cell id without rebuilding the member index.
     *
     * Consumers that only need the cell id (Animation, or unbound Navigation) pay for the
     * floor/clamp per entity and allocate zero cell-count/offset arrays. When bound to a shared
     * pre-Movement grid with bPromoteCellIdsToFullBuild enabled, this call builds the full shared
     * grid once so downstream pre-Movement consumers (Boids) reuse it without rebuilding.
     */
    void UpdateCellIds(TArray<FFluxPrimeArchetypeDataStore>& dataStores)
    {
        if (SharedGridState.IsValid() && bPromoteCellIdsToFullBuild)
        {
            if (!IsAllDataValid)
            {
                UE_LOG(LogFluxPrime, Verbose, TEXT("SPATIAL GRID SYSTEM :: data invalid; cell ids skipped"));
                return;
            }

            if (TotalCells > 0)
            {
                BuildGridBuffers(dataStores,
                    SharedGridState->GridCounts,
                    SharedGridState->GridOffsets,
                    SharedGridState->GridInsertCursors,
                    SharedGridState->TouchedCells,
                    SharedGridState->GridMembers);
                SharedGridState->StampBuilt(dataStores);
                return;
            }
        }

        TRACE_CPUPROFILER_EVENT_SCOPE(FluxPrime_SpatialGrid_CellIds);

        if (!IsAllDataValid)
        {
            UE_LOG(LogFluxPrime, Verbose, TEXT("SPATIAL GRID SYSTEM :: data invalid; cell ids skipped"));
            return;
        }

        int16 indexDataID = 0;
        for (auto& dataStore : dataStores)
        {
            if (!EntityDataLocationID.IsValidIndex(indexDataID) || !EntityDataCellIdID.IsValidIndex(indexDataID))
            {
                break;
            }

            FVector* entityDataLocation = reinterpret_cast<FVector*>(dataStore.GetRawBufferData(EntityDataLocationID[indexDataID]));
            FFluxPrimeWrapperInt32* entityDataCellId = reinterpret_cast<FFluxPrimeWrapperInt32*>(dataStore.GetRawBufferData(EntityDataCellIdID[indexDataID]));
            indexDataID++;

            if (!entityDataLocation || !entityDataCellId) continue;

            const int32 activeCount = dataStore.GetActiveEntityCount();
            for (int32 i = 0; i < activeCount; ++i)
            {
                entityDataCellId[i].ValueInt32 = GetSpatialGridSystemsCellID(entityDataLocation[i]);
            }
        }
    }

    void UpdateSpatialGridSystem(TArray<FFluxPrimeArchetypeDataStore>& dataStores)
    {
        if (!IsAllDataValid)
        {
            UE_LOG(LogFluxPrime, Verbose, TEXT("SPATIAL GRID SYSTEM :: data invalid; system skipped"));
            return;
        }

        if (TotalCells <= 0)
        {
            return;
        }

        if (SharedGridState.IsValid())
        {
            if (!bPromoteCellIdsToFullBuild && SharedGridState->IsUpToDate(dataStores, TotalCells))
            {
                ++SharedGridState->SharedSkipCount;
                return;
            }

            BuildGridBuffers(dataStores,
                SharedGridState->GridCounts,
                SharedGridState->GridOffsets,
                SharedGridState->GridInsertCursors,
                SharedGridState->TouchedCells,
                SharedGridState->GridMembers);
            SharedGridState->StampBuilt(dataStores);
            return;
        }

        BuildGridBuffers(dataStores, GridCounts, GridOffsets, GridInsertCursors, TouchedCells, GridMembers);
    }

    int32 GetSpatialGridSystemsCellID(FVector location) const
    {
        if (CellSize <= KINDA_SMALL_NUMBER || CellWidth <= 0 || CellHeight <= 0)
        {
            return 0;
        }

        int32 CellX = FMath::FloorToInt((location.X - Origin.X) / CellSize);
        int32 CellY = FMath::FloorToInt((location.Y - Origin.Y) / CellSize);

        CellX = FMath::Clamp(CellX, 0, CellWidth - 1);
        CellY = FMath::Clamp(CellY, 0, CellHeight - 1);

        return (CellY * CellWidth) + CellX;
    }

    FVector GetOrigin() const
    {
        return Origin;
    }

    int32 GetTotalCells() const
    {
        return TotalCells;
    }

    float GetCellSize() const
    {
        return CellSize;
    }

    float GetCellWidth() const
    {
        return CellWidth;
    }

    float GetCellHeight() const
    {
        return CellHeight;
    }

    TArray<int32>& GetGridOffsets()
    {
        return SharedGridState.IsValid() ? SharedGridState->GridOffsets : GridOffsets;
    }

    TArray<int32>& GetGridCounts()
    {
        return SharedGridState.IsValid() ? SharedGridState->GridCounts : GridCounts;
    }

    /**
     * Cells that currently hold at least one member, ascending. Kept alive after the rebuild
     * because the boids scan walks occupied cells instead of re-deriving a cell id per entity.
     */
    const TArray<int32>& GetOccupiedCells() const
    {
        return SharedGridState.IsValid() ? SharedGridState->TouchedCells : TouchedCells;
    }

    TArray<FFluxPrimeGridMemberData>& GetGridMembers()
    {
        return SharedGridState.IsValid() ? SharedGridState->GridMembers : GridMembers;
    }

private:
    void TryInitializedData(FFluxPrimeArchetypeDataStore& dataStore, FFluxPrimeSpatialGridDataConfig dataConfig, int16& dataID)
    {
        dataID = INDEX_NONE;
        FGameplayTag dataTag = dataConfig.EntityDataTag;
        UScriptStruct* dataType = dataConfig.ExpectedStructType;

        if (!IsAllDataValid) return;
        if (dataStore.TryResolveTag(dataTag, dataType, dataID)) return;

        IsAllDataValid = false;
        UE_LOG(LogFluxPrime, Error,
            TEXT("Data tag '%s' (expected struct '%s') was not found in this archetype's data store. ")
            TEXT("The owning system will not run. Add the tag and its struct to UFluxPrimeDataStoreConfiguration."),
            *dataTag.ToString(),
            dataType ? *dataType->GetName() : TEXT("null"));
    }

    void BuildGridBuffers(
        TArray<FFluxPrimeArchetypeDataStore>& dataStores,
        TArray<int32>& counts,
        TArray<int32>& offsets,
        TArray<int32>& insertCursors,
        TArray<int32>& touchedCells,
        TArray<FFluxPrimeGridMemberData>& members) const
    {
        TRACE_CPUPROFILER_EVENT_SCOPE(FluxPrime_SpatialGrid_Systems);

        // Sparse rebuild: the 40k-cell grid is mostly empty, so only the cells that hold a
        // member are visited at all. Allocate lazily on first full build (or resize if TotalCells
        // changed); on subsequent builds clear only TouchedCells from the previous rebuild.
        if (counts.Num() != TotalCells || offsets.Num() != TotalCells || insertCursors.Num() != TotalCells)
        {
            counts.Init(0, TotalCells);
            offsets.Init(0, TotalCells);
            insertCursors.Init(0, TotalCells);
            touchedCells.Reset();
        }
        else
        {
            for (const int32 cellId : touchedCells)
            {
                if (counts.IsValidIndex(cellId))
                {
                    counts[cellId] = 0;
                }
            }
            touchedCells.Reset();
        }

        int16 indexDataID = 0;
        for (auto& dataStore : dataStores)
        {
            if (!EntityDataLocationID.IsValidIndex(indexDataID) || !EntityDataCellIdID.IsValidIndex(indexDataID))
            {
                break;
            }

            FVector* entityDataLocation = reinterpret_cast<FVector*>(dataStore.GetRawBufferData(EntityDataLocationID[indexDataID]));
            FFluxPrimeWrapperInt32* entityDataCellId = reinterpret_cast<FFluxPrimeWrapperInt32*>(dataStore.GetRawBufferData(EntityDataCellIdID[indexDataID]));
            indexDataID++;

            if (!entityDataLocation || !entityDataCellId) continue;

            const int32 activeCount = dataStore.GetActiveEntityCount();
            for (int32 i = 0; i < activeCount; ++i)
            {
                const int32 cellId = GetSpatialGridSystemsCellID(entityDataLocation[i]);
                entityDataCellId[i].ValueInt32 = cellId;

                if (counts[cellId]++ == 0) touchedCells.Add(cellId);
            }
        }

        // Ascending order keeps GridOffsets identical to the dense prefix sum for every
        // occupied cell. Empty cells keep a stale offset, which no consumer reads because
        // they all fetch the count first.
        Algo::Sort(touchedCells);

        int32 currentOffset = 0;
        for (const int32 cellId : touchedCells)
        {
            offsets[cellId] = currentOffset;
            insertCursors[cellId] = currentOffset;
            currentOffset += counts[cellId];
        }

        members.SetNumUninitialized(FMath::Max(TotalEntity, currentOffset));

        indexDataID = 0;
        for (auto& dataStore : dataStores)
        {
            if (!EntityDataLocationID.IsValidIndex(indexDataID) || !EntityDataCellIdID.IsValidIndex(indexDataID))
            {
                break;
            }

            FVector* entityDataLocation = reinterpret_cast<FVector*>(dataStore.GetRawBufferData(EntityDataLocationID[indexDataID]));
            FFluxPrimeWrapperInt32* entityDataCellId = reinterpret_cast<FFluxPrimeWrapperInt32*>(dataStore.GetRawBufferData(EntityDataCellIdID[indexDataID]));
            const int16 currentType = indexDataID;
            indexDataID++;

            if (!entityDataLocation || !entityDataCellId) continue;

            const int32 activeCount = dataStore.GetActiveEntityCount();
            for (int32 i = 0; i < activeCount; ++i)
            {
                const int32 cellId = entityDataCellId[i].ValueInt32;
                const int32 memberIndex = insertCursors[cellId]++;

                members[memberIndex].EntityType = currentType;
                members[memberIndex].EntityIndex = i;
                members[memberIndex].LocationX = entityDataLocation[i].X;
                members[memberIndex].LocationY = entityDataLocation[i].Y;
            }
        }
    }

    UPROPERTY(EditAnywhere)
    FSpatialGridSystemDataTagConfig DataTagConfig;

    UPROPERTY(EditAnywhere)
    float CellSize = 100.0f;

    UPROPERTY(EditAnywhere)
    FVector Origin = FVector(-10000.0f, -10000.0f, 0.0f);

    UPROPERTY(EditAnywhere)
    int32 CellWidth = 200;

    UPROPERTY(EditAnywhere)
    int32 CellHeight = 200;

    TArray<int16> EntityDataLocationID;
    TArray<int16> EntityDataCellIdID;
    int32 TotalEntity = 0;
    int32 TotalCells = 100;
    TArray<int32> GridOffsets;
    TArray<int32> GridCounts;
    TArray<FFluxPrimeGridMemberData> GridMembers;
    /** Per-update insert cursor. Reused so rebuilding the grid does not allocate a copy per call. */
    TArray<int32> GridInsertCursors;
    /** Cells touched by the rebuild in progress, ascending after the prefix pass. */
    TArray<int32> TouchedCells;
    /** Optional shared backing store bound at init between pre-Movement consumers. */
    TSharedPtr<FFluxPrimeSharedSpatialGridState> SharedGridState;
    bool bPromoteCellIdsToFullBuild = false;
    bool IsAllDataValid = true;
};