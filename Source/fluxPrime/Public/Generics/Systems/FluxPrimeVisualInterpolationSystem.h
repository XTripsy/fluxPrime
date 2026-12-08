#pragma once

#include "CoreMinimal.h"
#include "fluxPrime.h"
#include "Framework/Systems/FluxPrimeBaseSystem.h"
#include "FluxPrimeVisualInterpolationSystem.generated.h"

class UWorld;

/**
 * Tag bindings for client-side visual interpolation.
 *
 * Every binding is required. The system only runs on clients, and the snapshot system always
 * publishes a sample time and a travel yaw with the rows it replicates, so there is no
 * configuration in which a subset of these tags is correct. A missing binding is an authoring
 * error, reported by ValidateConfiguration, not a mode.
 */
USTRUCT(BlueprintType)
struct FLUXPRIME_API FVisualInterpolationSystemDataTagConfig
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataLocationConfig;
	
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataRotationConfig;
	
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataCurrentWaypointLocationConfig;

	/** Snapshot sample timestamp. Written by the snapshot system's client apply. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataSnapshotSampleTimeConfig;

	/** Snapshot target rotation. Written by the snapshot system's client apply. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataSnapshotTargetRotationConfig;

	/** Last presented transform when the newest sample arrived. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataSnapshotPrevLocationConfig;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataSnapshotPrevRotationConfig;

	/** Seconds between the two samples currently being interpolated. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataSnapshotIntervalConfig;

	/** Highest sample timestamp already consumed, so a repeated payload is not re-captured. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataSnapshotConsumedTimeConfig;

	bool IsValid() const
	{
		return EntityDataLocationConfig.EntityDataTag.IsValid()
		   && EntityDataRotationConfig.EntityDataTag.IsValid()
		   && EntityDataCurrentWaypointLocationConfig.EntityDataTag.IsValid()
		   && EntityDataSnapshotSampleTimeConfig.EntityDataTag.IsValid()
		   && EntityDataSnapshotTargetRotationConfig.EntityDataTag.IsValid()
		   && EntityDataSnapshotPrevLocationConfig.EntityDataTag.IsValid()
		   && EntityDataSnapshotPrevRotationConfig.EntityDataTag.IsValid()
		   && EntityDataSnapshotIntervalConfig.EntityDataTag.IsValid()
		   && EntityDataSnapshotConsumedTimeConfig.EntityDataTag.IsValid();
	}
};

/**
 * Client-only presentation of replicated crowd rows.
 *
 * The client does not run navigation, movement, or boids: it receives a waypoint, a sample
 * timestamp, and a travel yaw per row. This system turns those sparse samples into a continuous
 * transform by easing from the previous sample's target to the newest one over the gap between the
 * two samples.
 *
 * Timing is entirely local: the snapshot apply stamps when a sample landed on this client, and the
 * server-reported spacing becomes the window length. Neither network latency nor the client frame
 * time enters the alpha, so a sample cannot snap just because it arrived late.
 *
 * It is gated by AvailableOnLocalClient and never runs under authority, so it is the only system
 * writing EntityLocation / EntityRotation on a client. There is no local or standalone mode: where
 * movement runs, this system does not.
 */
USTRUCT(BlueprintType)
struct FLUXPRIME_API FFluxPrimeVisualInterpolationSystem : public FFluxPrimeBaseSystem
{
	GENERATED_BODY()
	
public:
	virtual EFluxPrimeOrderClass GetOrderClass() const override { return EFluxPrimeOrderClass::Interpolation; }

	virtual void ValidateConfiguration(const FFluxPrimeConfigurationView& View,
		TArray<FFluxPrimeConfigDiagnostic>& Out) const override;

	void Initialized(TArray<FFluxPrimeArchetypeDataStore>& dataStores, UWorld* InWorld = nullptr);
	
	virtual void ExecuteSystem(float deltaTime, TArray<FFluxPrimeArchetypeDataStore>& dataStores) override;

	/** Time base shared with the snapshot apply: the client world clock, or a local fallback. */
	double Now() const;

	/**
	 * Marks a client-side compaction/row-swap generation boundary and resets row interpolation
	 * windows so relocated rows snap to their authoritative targets instead of lerping across the map.
	 */
	void NotifyCompaction(TArray<FFluxPrimeArchetypeDataStore>& DataStores);

	/** Resets interpolation windows across every archetype store. */
	void ResetInterpolation(TArray<FFluxPrimeArchetypeDataStore>& DataStores);

	/** Resets interpolation windows for all slots of a single archetype store. */
	void ResetArchetypeInterpolation(FFluxPrimeArchetypeDataStore& DataStore, int32 ArchetypeIndex);

	/** Resets one row's interpolation window so it snaps to its current authoritative target. */
	void ResetRowInterpolation(FFluxPrimeArchetypeDataStore& DataStore, int32 ArchetypeIndex, int32 RowIndex);

	/** Resets swapped/recycled row windows after a compaction swap. */
	void OnRowSwapped(FFluxPrimeArchetypeDataStore& DataStore, int32 ArchetypeIndex, int32 RowA, int32 RowB);

	int32 GetCompactionGeneration() const { return CompactionGeneration; }

	/**
	 * Largest sample gap still treated as continuous.
	 *
	 * Must exceed the slowest LOD refresh gap, or distant rows would snap instead of easing:
	 * the crowd snapshot sends far rows every twentieth tick, so at 30 Hz this needs to be above
	 * ~0.67 s. A larger gap means the row sat idle or was reused by a spawn, where showing the
	 * authoritative sample immediately is the only correct choice.
	 */
	UPROPERTY(EditAnywhere, meta = (ToolTip = "Seconds. A bigger gap between samples snaps instead of interpolating."))
	float MaxSampleGap = 1.5f;

	UPROPERTY(EditAnywhere)
	FVisualInterpolationSystemDataTagConfig DataTagConfig;
	
	TArray<int16> EntityDataLocationID, EntityDataRotationID, EntityDataCurrentWaypointLocationID;
	TArray<int16> EntityDataSnapshotSampleTimeID, EntityDataSnapshotTargetRotationID;
	TArray<int16> EntityDataSnapshotPrevLocationID, EntityDataSnapshotPrevRotationID;
	TArray<int16> EntityDataSnapshotIntervalID, EntityDataSnapshotConsumedTimeID;

private:
	static float YawLerp(const float FromYaw, const float ToYaw, const float Alpha)
	{
		return FromYaw + FRotator::NormalizeAxis(ToYaw - FromYaw) * Alpha;
	}

	void ScrubInactivePoolTail(FFluxPrimeArchetypeDataStore& DataStore, int32 ArchetypeIndex);

	/** Set when a world is supplied. Without one, headless tests drive LocalClock directly. */
	UWorld* World = nullptr;

	/** Fallback clock, advanced by the frame delta. Unused once a world is supplied. */
	double LocalClock = 0.0;

	TArray<uint32> ObservedStoreCompactionGenerations;
	int32 CompactionGeneration = 0;
};
