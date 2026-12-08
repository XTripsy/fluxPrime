#include "Generics/Systems/FluxPrimeVisualInterpolationSystem.h"

#include "Engine/World.h"
#include "Framework/Configurations/FluxPrimeSystemsConfiguration.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperFloat.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"

void FFluxPrimeVisualInterpolationSystem::ValidateConfiguration(const FFluxPrimeConfigurationView& View,
	TArray<FFluxPrimeConfigDiagnostic>& Out) const
{
	if (DataTagConfig.IsValid()) return;

	FluxPrimeCapabilities::AddDiagnostic(Out, EFluxPrimeConfigSeverity::Error,
		TEXT("Interpolation.TagMissing"), TEXT("DataTagConfig"),
		TEXT("One or more interpolation tag bindings are unset. The system will not run on clients ")
		TEXT("until every binding resolves."),
		EFluxPrimeConfigRole::Client, View.SystemsConfiguration,
		TEXT("Bind every tag in DataTagConfig."));
}

double FFluxPrimeVisualInterpolationSystem::Now() const
{
	// The snapshot apply stamps arrivals with the same world clock, so a client evaluates the
	// window in the time base it was written in. Pause and dilation then affect both sides
	// equally instead of skewing the alpha.
	return World ? static_cast<double>(World->GetTimeSeconds()) : LocalClock;
}

void FFluxPrimeVisualInterpolationSystem::Initialized(TArray<FFluxPrimeArchetypeDataStore>& dataStores,
	UWorld* InWorld)
{
	IsAllDataValid = true;
	World = InWorld;
	LocalClock = 0.0;
	CompactionGeneration = 0;

	const int32 count = dataStores.Num();
	ObservedStoreCompactionGenerations.SetNumUninitialized(count);
	EntityDataLocationID.Init(INDEX_NONE, count);
	EntityDataRotationID.Init(INDEX_NONE, count);
	EntityDataCurrentWaypointLocationID.Init(INDEX_NONE, count);
	EntityDataSnapshotSampleTimeID.Init(INDEX_NONE, count);
	EntityDataSnapshotTargetRotationID.Init(INDEX_NONE, count);
	EntityDataSnapshotPrevLocationID.Init(INDEX_NONE, count);
	EntityDataSnapshotPrevRotationID.Init(INDEX_NONE, count);
	EntityDataSnapshotIntervalID.Init(INDEX_NONE, count);
	EntityDataSnapshotConsumedTimeID.Init(INDEX_NONE, count);

	int32 indexDataId = 0;
	for (auto& dataStore : dataStores)
	{
		ObservedStoreCompactionGenerations[indexDataId] = dataStore.GetCompactionGeneration();
		TryInitializedData(dataStore, DataTagConfig.EntityDataLocationConfig, EntityDataLocationID[indexDataId]);
		TryInitializedData(dataStore, DataTagConfig.EntityDataRotationConfig, EntityDataRotationID[indexDataId]);
		TryInitializedData(dataStore, DataTagConfig.EntityDataCurrentWaypointLocationConfig, EntityDataCurrentWaypointLocationID[indexDataId]);
		TryInitializedData(dataStore, DataTagConfig.EntityDataSnapshotSampleTimeConfig, EntityDataSnapshotSampleTimeID[indexDataId]);
		TryInitializedData(dataStore, DataTagConfig.EntityDataSnapshotTargetRotationConfig, EntityDataSnapshotTargetRotationID[indexDataId]);
		TryInitializedData(dataStore, DataTagConfig.EntityDataSnapshotPrevLocationConfig, EntityDataSnapshotPrevLocationID[indexDataId]);
		TryInitializedData(dataStore, DataTagConfig.EntityDataSnapshotPrevRotationConfig, EntityDataSnapshotPrevRotationID[indexDataId]);
		TryInitializedData(dataStore, DataTagConfig.EntityDataSnapshotIntervalConfig, EntityDataSnapshotIntervalID[indexDataId]);
		TryInitializedData(dataStore, DataTagConfig.EntityDataSnapshotConsumedTimeConfig, EntityDataSnapshotConsumedTimeID[indexDataId]);
		indexDataId++;
	}
}

void FFluxPrimeVisualInterpolationSystem::NotifyCompaction(TArray<FFluxPrimeArchetypeDataStore>& DataStores)
{
	++CompactionGeneration;
	ResetInterpolation(DataStores);
}

void FFluxPrimeVisualInterpolationSystem::ResetInterpolation(TArray<FFluxPrimeArchetypeDataStore>& DataStores)
{
	if (!IsAllDataValid) return;

	if (ObservedStoreCompactionGenerations.Num() != DataStores.Num())
	{
		ObservedStoreCompactionGenerations.SetNumZeroed(DataStores.Num());
	}

	for (int32 Archetype = 0; Archetype < DataStores.Num(); ++Archetype)
	{
		ResetArchetypeInterpolation(DataStores[Archetype], Archetype);
		ObservedStoreCompactionGenerations[Archetype] = DataStores[Archetype].GetCompactionGeneration();
	}
}

void FFluxPrimeVisualInterpolationSystem::ResetArchetypeInterpolation(
	FFluxPrimeArchetypeDataStore& DataStore, const int32 ArchetypeIndex)
{
	if (!IsAllDataValid || !EntityDataLocationID.IsValidIndex(ArchetypeIndex)) return;

	const int32 TotalCount = DataStore.GetTotalEntityCount();
	for (int32 Row = 0; Row < TotalCount; ++Row)
	{
		ResetRowInterpolation(DataStore, ArchetypeIndex, Row);
	}
}

void FFluxPrimeVisualInterpolationSystem::ResetRowInterpolation(
	FFluxPrimeArchetypeDataStore& DataStore, const int32 ArchetypeIndex, const int32 RowIndex)
{
	if (!IsAllDataValid || !EntityDataLocationID.IsValidIndex(ArchetypeIndex)) return;
	if (RowIndex < 0 || RowIndex >= DataStore.GetTotalEntityCount()) return;

	FVector* Location = reinterpret_cast<FVector*>(DataStore.GetRawBufferData(EntityDataLocationID[ArchetypeIndex]));
	FRotator* Rotation = reinterpret_cast<FRotator*>(DataStore.GetRawBufferData(EntityDataRotationID[ArchetypeIndex]));
	FVector* Waypoint = reinterpret_cast<FVector*>(DataStore.GetRawBufferData(EntityDataCurrentWaypointLocationID[ArchetypeIndex]));
	FVector* PrevLocation = reinterpret_cast<FVector*>(DataStore.GetRawBufferData(EntityDataSnapshotPrevLocationID[ArchetypeIndex]));
	FRotator* PrevRotation = reinterpret_cast<FRotator*>(DataStore.GetRawBufferData(EntityDataSnapshotPrevRotationID[ArchetypeIndex]));
	FRotator* TargetRotation = reinterpret_cast<FRotator*>(DataStore.GetRawBufferData(EntityDataSnapshotTargetRotationID[ArchetypeIndex]));
	FFluxPrimeWrapperFloat* SampleTime = reinterpret_cast<FFluxPrimeWrapperFloat*>(DataStore.GetRawBufferData(EntityDataSnapshotSampleTimeID[ArchetypeIndex]));
	FFluxPrimeWrapperFloat* Interval = reinterpret_cast<FFluxPrimeWrapperFloat*>(DataStore.GetRawBufferData(EntityDataSnapshotIntervalID[ArchetypeIndex]));
	FFluxPrimeWrapperFloat* ArrivalTime = reinterpret_cast<FFluxPrimeWrapperFloat*>(DataStore.GetRawBufferData(EntityDataSnapshotConsumedTimeID[ArchetypeIndex]));

	if (!Location || !Rotation || !Waypoint || !PrevLocation || !PrevRotation ||
		!TargetRotation || !SampleTime || !Interval || !ArrivalTime)
	{
		return;
	}

	SampleTime[RowIndex].ValueFloat = 0.0f;
	Interval[RowIndex].ValueFloat = 0.0f;
	ArrivalTime[RowIndex].ValueFloat = 0.0f;
	PrevLocation[RowIndex] = Waypoint[RowIndex];
	PrevRotation[RowIndex] = TargetRotation[RowIndex];
	Location[RowIndex] = Waypoint[RowIndex];
	Rotation[RowIndex] = TargetRotation[RowIndex];
}

void FFluxPrimeVisualInterpolationSystem::OnRowSwapped(FFluxPrimeArchetypeDataStore& DataStore,
	const int32 ArchetypeIndex, const int32 RowA, const int32 RowB)
{
	if (!IsAllDataValid) return;

	ResetRowInterpolation(DataStore, ArchetypeIndex, RowA);
	if (RowB != RowA)
	{
		ResetRowInterpolation(DataStore, ArchetypeIndex, RowB);
	}

	if (ObservedStoreCompactionGenerations.IsValidIndex(ArchetypeIndex))
	{
		ObservedStoreCompactionGenerations[ArchetypeIndex] = DataStore.GetCompactionGeneration();
	}
}

void FFluxPrimeVisualInterpolationSystem::ScrubInactivePoolTail(
	FFluxPrimeArchetypeDataStore& DataStore, const int32 ArchetypeIndex)
{
	const int32 ActiveCount = FMath::Max(DataStore.GetActiveEntityCount(), 0);
	const int32 TotalCount = DataStore.GetTotalEntityCount();
	for (int32 Row = ActiveCount; Row < TotalCount; ++Row)
	{
		ResetRowInterpolation(DataStore, ArchetypeIndex, Row);
	}
}

void FFluxPrimeVisualInterpolationSystem::ExecuteSystem(float deltaTime,
	TArray<FFluxPrimeArchetypeDataStore>& dataStores)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(FluxPrime_VisualInterpolation_Systems);

	if (!IsAllDataValid)
	{
		UE_LOG(LogFluxPrime, Verbose, TEXT("VISUAL INTERPOLATION SYSTEM :: data invalid; system skipped"));
		return;
	}

	// One clock for every row. The apply stamps arrivals from the same source, so this is a phase
	// measurement, not a race between two clocks.
	const double now = Now();
	LocalClock += deltaTime;

	int16 indexDataID = 0;
	if (ObservedStoreCompactionGenerations.Num() != dataStores.Num())
	{
		ObservedStoreCompactionGenerations.SetNumZeroed(dataStores.Num());
	}

	for (auto& dataStore : dataStores)
	{
		if (ObservedStoreCompactionGenerations[indexDataID] != dataStore.GetCompactionGeneration())
		{
			ObservedStoreCompactionGenerations[indexDataID] = dataStore.GetCompactionGeneration();
			++CompactionGeneration;
			ScrubInactivePoolTail(dataStore, indexDataID);
		}

		FVector* entityDataLocation = reinterpret_cast<FVector*>(dataStore.GetRawBufferData(EntityDataLocationID[indexDataID]));
		FRotator* entityDataRotation = reinterpret_cast<FRotator*>(dataStore.GetRawBufferData(EntityDataRotationID[indexDataID]));
		FVector* entityDataCurrentWaypointLocation = reinterpret_cast<FVector*>(dataStore.GetRawBufferData(EntityDataCurrentWaypointLocationID[indexDataID]));
		FVector* entityDataSnapshotPrevLocation = reinterpret_cast<FVector*>(dataStore.GetRawBufferData(EntityDataSnapshotPrevLocationID[indexDataID]));
		FRotator* entityDataSnapshotPrevRotation = reinterpret_cast<FRotator*>(dataStore.GetRawBufferData(EntityDataSnapshotPrevRotationID[indexDataID]));
		FRotator* entityDataSnapshotTargetRotation = reinterpret_cast<FRotator*>(dataStore.GetRawBufferData(EntityDataSnapshotTargetRotationID[indexDataID]));

		FFluxPrimeWrapperFloat* entityDataSnapshotInterval = reinterpret_cast<FFluxPrimeWrapperFloat*>(
			dataStore.GetRawBufferData(EntityDataSnapshotIntervalID[indexDataID]));
		FFluxPrimeWrapperFloat* entityDataSnapshotArrivalTime = reinterpret_cast<FFluxPrimeWrapperFloat*>(
			dataStore.GetRawBufferData(EntityDataSnapshotConsumedTimeID[indexDataID]));

		check(entityDataLocation);
		check(entityDataRotation);
		check(entityDataCurrentWaypointLocation);
		check(entityDataSnapshotPrevLocation);
		check(entityDataSnapshotPrevRotation);
		check(entityDataSnapshotTargetRotation);
		check(entityDataSnapshotInterval);
		check(entityDataSnapshotArrivalTime);

		const int32 activeCount = dataStore.GetActiveEntityCount();

		for (int32 i = 0; i < activeCount; ++i)
		{
			const float span = entityDataSnapshotInterval[i].ValueFloat;
			const float arrival = entityDataSnapshotArrivalTime[i].ValueFloat;

			// span == 0 is the first sample of a row. A span beyond MaxSampleGap is a reused or
			// long-idle row: easing across it would slide the entity for the whole gap.
			if (span <= 0.0f || span > MaxSampleGap)
			{
				entityDataLocation[i] = entityDataCurrentWaypointLocation[i];
				entityDataRotation[i] = entityDataSnapshotTargetRotation[i];
				continue;
			}

			const double elapsed = now - static_cast<double>(arrival);
			const float alpha = FMath::Clamp(static_cast<float>(elapsed / span), 0.0f, 1.0f);

			entityDataLocation[i] = FMath::Lerp(entityDataSnapshotPrevLocation[i],
				entityDataCurrentWaypointLocation[i], alpha);

			FRotator rotation = entityDataRotation[i];
			rotation.Yaw = YawLerp(entityDataSnapshotPrevRotation[i].Yaw,
				entityDataSnapshotTargetRotation[i].Yaw, alpha);
			entityDataRotation[i] = rotation;
		}

		indexDataID++;
	}
}
