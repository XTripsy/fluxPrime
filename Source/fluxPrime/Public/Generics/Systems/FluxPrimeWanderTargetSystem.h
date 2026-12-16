#pragma once

#include "CoreMinimal.h"
#include "Engine/World.h"
#include "fluxPrime.h"
#include "Framework/Core/FluxPrimeDataStore.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperBool.h"
#include "Framework/Systems/FluxPrimeBaseSystem.h"
#include "Framework/Systems/FluxPrimeSystemInitContext.h"
#include "Math/RandomStream.h"
#include "NavigationSystem.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "UObject/ReflectedTypeAccessors.h"
#include "FluxPrimeWanderTargetSystem.generated.h"

USTRUCT(BlueprintType)
struct FLUXPRIME_API FFluxPrimeWanderTargetSystemDataTagConfig
{
	GENERATED_BODY()

public:
	bool IsValid() const
	{
		return EntityDataLocationConfig.EntityDataTag.IsValid()
			&& EntityDataTargetLocationConfig.EntityDataTag.IsValid();
	}

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataLocationConfig = {};

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataTargetLocationConfig = {};

	/** Optional FFluxPrimeWrapperBool replan flag written when a new target is selected. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataRequestNeedReplanConfig = {};
};

struct FLUXPRIME_API FFluxPrimeWanderTargetSystemContext
{
	UWorld* World = nullptr;
	TArray<FFluxPrimeArchetypeDataStore>* DataStores = nullptr;
};

/**
 * Domain-agnostic PreSimulation target generator for zero-C++ ambient/pedestrian simulations.
 *
 * For active rows that are uninitialized or within AcceptanceRadius (2D) of TargetLocation,
 * assigns either the next authored PatrolWaypoint or a deterministic random navmesh/bounds point,
 * and sets the optional RequestNeedReplan flag when bound.
 */
USTRUCT(BlueprintType)
struct FLUXPRIME_API FFluxPrimeWanderTargetSystem : public FFluxPrimeBaseSystem
{
	GENERATED_BODY()

public:
	virtual EFluxPrimeOrderClass GetOrderClass() const override { return EFluxPrimeOrderClass::PreSimulation; }

	void Initialized(const FFluxPrimeWanderTargetSystemContext& Context)
	{
		IsAllDataValid = true;
		CachedWorld = Context.World;
		RandomStream.Initialize(RandomSeed);
		EntityDataLocationID.Reset();
		EntityDataTargetLocationID.Reset();
		EntityDataRequestNeedReplanID.Reset();
		InitializedRows.Reset();
		PatrolWaypointIndices.Reset();
		PreviousActiveCounts.Reset();

		if (!Context.DataStores)
		{
			IsAllDataValid = false;
			UE_LOG(LogFluxPrime, Error,
				TEXT("WANDER TARGET SYSTEM :: cannot initialize without DataStores."));
			return;
		}

		UScriptStruct* const VectorStruct = TBaseStructure<FVector>::Get();
		if (DataTagConfig.EntityDataLocationConfig.ExpectedStructType != VectorStruct ||
			DataTagConfig.EntityDataTargetLocationConfig.ExpectedStructType != VectorStruct)
		{
			IsAllDataValid = false;
			UE_LOG(LogFluxPrime, Error,
				TEXT("WANDER TARGET SYSTEM :: Location and TargetLocation configs must expect FVector."));
			return;
		}

		const int32 StoreCount = Context.DataStores->Num();
		EntityDataLocationID.Init(INDEX_NONE, StoreCount);
		EntityDataTargetLocationID.Init(INDEX_NONE, StoreCount);
		EntityDataRequestNeedReplanID.Init(INDEX_NONE, StoreCount);
		InitializedRows.SetNum(StoreCount);
		PatrolWaypointIndices.SetNum(StoreCount);
		PreviousActiveCounts.Init(0, StoreCount);

		const bool bHasOptionalReplan = DataTagConfig.EntityDataRequestNeedReplanConfig.EntityDataTag.IsValid();
		UScriptStruct* const ExpectedReplanType = DataTagConfig.EntityDataRequestNeedReplanConfig.ExpectedStructType
			? DataTagConfig.EntityDataRequestNeedReplanConfig.ExpectedStructType
			: FFluxPrimeWrapperBool::StaticStruct();

		for (int32 StoreIndex = 0; StoreIndex < StoreCount; ++StoreIndex)
		{
			FFluxPrimeArchetypeDataStore& DataStore = (*Context.DataStores)[StoreIndex];
			TryInitializedData(DataStore, DataTagConfig.EntityDataLocationConfig, EntityDataLocationID[StoreIndex]);
			TryInitializedData(DataStore, DataTagConfig.EntityDataTargetLocationConfig,
				EntityDataTargetLocationID[StoreIndex]);

			if (bHasOptionalReplan && ExpectedReplanType == FFluxPrimeWrapperBool::StaticStruct())
			{
				DataStore.TryResolveTag(DataTagConfig.EntityDataRequestNeedReplanConfig.EntityDataTag,
					FFluxPrimeWrapperBool::StaticStruct(), EntityDataRequestNeedReplanID[StoreIndex]);
			}

			int32 SlotCapacity = FMath::Max(DataStore.GetTotalEntityCount(), 0);
			if (DataStore.IsValidBufferIndex(EntityDataLocationID[StoreIndex]))
			{
				SlotCapacity = FMath::Max(SlotCapacity, DataStore.GetElementCount(EntityDataLocationID[StoreIndex]));
			}
			if (DataStore.IsValidBufferIndex(EntityDataTargetLocationID[StoreIndex]))
			{
				SlotCapacity = FMath::Max(SlotCapacity,
					DataStore.GetElementCount(EntityDataTargetLocationID[StoreIndex]));
			}

			InitializedRows[StoreIndex].Init(0, SlotCapacity);
			PatrolWaypointIndices[StoreIndex].Init(INDEX_NONE, SlotCapacity);
		}
	}

	virtual void InitializeSystem(const FFluxPrimeSystemInitContext& Context) override
	{
		FFluxPrimeWanderTargetSystemContext WanderContext;
		WanderContext.World = Context.World;
		WanderContext.DataStores = Context.DataStores;
		Initialized(WanderContext);
	}

	virtual void ExecuteSystem(float DeltaTime, TArray<FFluxPrimeArchetypeDataStore>& DataStores) override
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(FluxPrime_WanderTarget_System);

		if (!IsAllDataValid)
		{
			UE_LOG(LogFluxPrime, Verbose, TEXT("WANDER TARGET SYSTEM :: data invalid; system skipped"));
			return;
		}

		const int32 StoreCount = FMath::Min3(DataStores.Num(), EntityDataLocationID.Num(),
			EntityDataTargetLocationID.Num());
		if (StoreCount <= 0)
		{
			return;
		}

		const float ClampedAcceptanceRadius = FMath::Max(AcceptanceRadius, 0.0f);
		const double AcceptanceRadiusSq = static_cast<double>(ClampedAcceptanceRadius) *
			static_cast<double>(ClampedAcceptanceRadius);

		const bool bUsePatrol = !PatrolWaypoints.IsEmpty();

		UNavigationSystemV1* NavSys = nullptr;
		ANavigationData* NavData = nullptr;
		if (!bUsePatrol && bUseNavMeshWhenAvailable)
		{
			if (UWorld* ActiveWorld = CachedWorld.Get())
			{
				NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(ActiveWorld);
				if (NavSys)
				{
					NavData = NavSys->GetDefaultNavDataInstance();
				}
			}
		}

		for (int32 StoreIndex = 0; StoreIndex < StoreCount; ++StoreIndex)
		{
			FFluxPrimeArchetypeDataStore& DataStore = DataStores[StoreIndex];
			const int16 LocationBufferID = EntityDataLocationID[StoreIndex];
			const int16 TargetBufferID = EntityDataTargetLocationID[StoreIndex];
			if (!DataStore.IsValidBufferIndex(LocationBufferID) || !DataStore.IsValidBufferIndex(TargetBufferID))
			{
				continue;
			}

			const FVector* Locations = reinterpret_cast<const FVector*>(DataStore.GetRawBufferData(LocationBufferID));
			FVector* TargetLocations = reinterpret_cast<FVector*>(DataStore.GetRawBufferData(TargetBufferID));
			if (!Locations || !TargetLocations)
			{
				continue;
			}

			FFluxPrimeWrapperBool* NeedReplanBuffer = nullptr;
			int32 NeedReplanCapacity = 0;
			if (EntityDataRequestNeedReplanID.IsValidIndex(StoreIndex))
			{
				const int16 ReplanBufferID = EntityDataRequestNeedReplanID[StoreIndex];
				if (ReplanBufferID != INDEX_NONE && DataStore.IsValidBufferIndex(ReplanBufferID))
				{
					NeedReplanBuffer = reinterpret_cast<FFluxPrimeWrapperBool*>(
						DataStore.GetRawBufferData(ReplanBufferID));
					NeedReplanCapacity = DataStore.GetElementCount(ReplanBufferID);
				}
			}

			const int32 BufferCapacity = FMath::Min(DataStore.GetElementCount(LocationBufferID),
				DataStore.GetElementCount(TargetBufferID));
			const int32 ActiveCount = FMath::Clamp(DataStore.GetActiveEntityCount(), 0, BufferCapacity);

			TArray<uint8>& StoreInitialized = InitializedRows[StoreIndex];
			TArray<int32>& StoreWaypoints = PatrolWaypointIndices[StoreIndex];

			// If active count shrank (compaction/despawn), clear vacated slots so future spawns start fresh.
			const int32 PrevActive = PreviousActiveCounts[StoreIndex];
			if (ActiveCount < PrevActive)
			{
				const int32 ResetEnd = FMath::Min(PrevActive, StoreInitialized.Num());
				for (int32 SlotIndex = ActiveCount; SlotIndex < ResetEnd; ++SlotIndex)
				{
					StoreInitialized[SlotIndex] = 0;
					if (StoreWaypoints.IsValidIndex(SlotIndex))
					{
						StoreWaypoints[SlotIndex] = INDEX_NONE;
					}
				}
			}
			PreviousActiveCounts[StoreIndex] = ActiveCount;

			for (int32 EntityIndex = 0; EntityIndex < ActiveCount; ++EntityIndex)
			{
				const bool bTrackedRow = StoreInitialized.IsValidIndex(EntityIndex);
				const bool bUninitialized = (bTrackedRow && StoreInitialized[EntityIndex] == 0) ||
					TargetLocations[EntityIndex].ContainsNaN();

				const bool bReachedTarget = !bUninitialized &&
					FVector::DistSquared2D(Locations[EntityIndex], TargetLocations[EntityIndex]) <= AcceptanceRadiusSq;

				if (!bUninitialized && !bReachedTarget)
				{
					continue;
				}

				const FVector NewTarget = bUsePatrol
					? SelectNextPatrolWaypoint(StoreWaypoints, EntityIndex)
					: SelectDeterministicWanderPoint(Locations[EntityIndex], AcceptanceRadiusSq, NavSys, NavData);

				TargetLocations[EntityIndex] = NewTarget;
				if (bTrackedRow)
				{
					StoreInitialized[EntityIndex] = 1;
				}

				if (NeedReplanBuffer && EntityIndex < NeedReplanCapacity)
				{
					NeedReplanBuffer[EntityIndex].ValueBool = true;
				}
			}
		}
	}

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeWanderTargetSystemDataTagConfig DataTagConfig;

	/** 2D arrival threshold within which a new target is selected. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wander", meta = (ClampMin = "0.0"))
	float AcceptanceRadius = 75.0f;

	/** When non-empty, active rows cycle through these authored patrol waypoints in order. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wander")
	TArray<FVector> PatrolWaypoints;

	/** Center of the bounds box used when PatrolWaypoints is empty. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wander")
	FVector WanderBoundsOrigin = FVector::ZeroVector;

	/** Half-extents (X, Y) of the bounds box used when PatrolWaypoints is empty. Zero falls back to WanderRadius. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wander")
	FVector WanderBoundsExtent = FVector(1000.0, 1000.0, 0.0);

	/** Fallback radial wander distance when WanderBoundsExtent is zero or navmesh random reach is queried. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wander", meta = (ClampMin = "0.0"))
	float WanderRadius = 600.0f;

	/** Projects random candidate targets onto NavMesh when an active UNavigationSystemV1 is present. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wander")
	bool bUseNavMeshWhenAvailable = true;

	/** Deterministic seed applied to FRandomStream during initialization. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Wander")
	int32 RandomSeed = 1337;

private:
	FVector SelectNextPatrolWaypoint(TArray<int32>& StoreWaypoints, const int32 EntityIndex) const
	{
		const int32 WaypointCount = PatrolWaypoints.Num();
		if (WaypointCount <= 0)
		{
			return FVector::ZeroVector;
		}

		int32 NextIndex = 0;
		if (StoreWaypoints.IsValidIndex(EntityIndex))
		{
			const int32 CurrentIndex = StoreWaypoints[EntityIndex];
			NextIndex = (CurrentIndex == INDEX_NONE) ? 0 : ((CurrentIndex + 1) % WaypointCount);
			StoreWaypoints[EntityIndex] = NextIndex;
		}

		return PatrolWaypoints[NextIndex];
	}

	FVector SampleCandidatePoint(const FVector& CurrentLocation, const double AcceptanceRadiusSq)
	{
		const double ExtentX = FMath::Max(WanderBoundsExtent.X, 0.0);
		const double ExtentY = FMath::Max(WanderBoundsExtent.Y, 0.0);
		const bool bUseBounds = (ExtentX > 0.0 || ExtentY > 0.0);

		constexpr int32 MaxAttempts = 4;
		FVector Candidate = CurrentLocation;

		for (int32 Attempt = 0; Attempt < MaxAttempts; ++Attempt)
		{
			if (bUseBounds)
			{
				const double SampleX = WanderBoundsOrigin.X +
					static_cast<double>(RandomStream.FRandRange(static_cast<float>(-ExtentX), static_cast<float>(ExtentX)));
				const double SampleY = WanderBoundsOrigin.Y +
					static_cast<double>(RandomStream.FRandRange(static_cast<float>(-ExtentY), static_cast<float>(ExtentY)));
				Candidate = FVector(SampleX, SampleY, CurrentLocation.Z);
			}
			else
			{
				const float SafeRadius = FMath::Max(WanderRadius, 0.0f);
				const float Angle = RandomStream.FRandRange(0.0f, UE_TWO_PI);
				const float Distance = FMath::Sqrt(RandomStream.FRand()) * SafeRadius;
				Candidate = FVector(
					CurrentLocation.X + static_cast<double>(FMath::Cos(Angle) * Distance),
					CurrentLocation.Y + static_cast<double>(FMath::Sin(Angle) * Distance),
					CurrentLocation.Z);
			}

			if (FVector::DistSquared2D(CurrentLocation, Candidate) > AcceptanceRadiusSq)
			{
				break;
			}
		}

		return Candidate;
	}

	FVector SelectDeterministicWanderPoint(const FVector& CurrentLocation, const double AcceptanceRadiusSq,
		UNavigationSystemV1* NavSys, ANavigationData* NavData)
	{
		const FVector Candidate = SampleCandidatePoint(CurrentLocation, AcceptanceRadiusSq);

		if (NavSys && NavData)
		{
			FNavLocation ProjectedLocation;
			if (NavSys->ProjectPointToNavigation(Candidate, ProjectedLocation, INVALID_NAVEXTENT, NavData))
			{
				return ProjectedLocation.Location;
			}

			const float SearchRadius = FMath::Max(WanderRadius, 1.0f);
			if (NavSys->GetRandomReachablePointInRadius(CurrentLocation, SearchRadius, ProjectedLocation, NavData))
			{
				return ProjectedLocation.Location;
			}
		}

		return Candidate;
	}

	TWeakObjectPtr<UWorld> CachedWorld;
	FRandomStream RandomStream;
	TArray<int16> EntityDataLocationID;
	TArray<int16> EntityDataTargetLocationID;
	TArray<int16> EntityDataRequestNeedReplanID;
	TArray<TArray<uint8>> InitializedRows;
	TArray<TArray<int32>> PatrolWaypointIndices;
	TArray<int32> PreviousActiveCounts;
};
