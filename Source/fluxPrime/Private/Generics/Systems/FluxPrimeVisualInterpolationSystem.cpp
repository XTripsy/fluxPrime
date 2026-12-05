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

	const int32 count = dataStores.Num();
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
	for (auto& dataStore : dataStores)
	{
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
