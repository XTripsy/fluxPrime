#pragma once

#include "CoreMinimal.h"
#include "Niagara/FluxPrimeCrowdsProjectileTypes.h"
#include "NiagaraDataChannelPublic.h"
#include "Niagara/FluxPrimeCrowdsProjectileDiagnostics.h"
#include "Subsystems/WorldSubsystem.h"
#include "Subsystems/SubsystemCollection.h"
#include "FluxPrimeCrowdsProjectileBatchSubsystem.generated.h"

class UFluxPrimeCrowdsProjectileDamageHandler;
class UNiagaraComponent;
struct FFluxPrimeProjectileNDCWriter;

/**
 * Owns one persistent Niagara component for every projectile in the world.
 *
 * Spawning a Niagara system per shot costs a per-instance concurrent tick, a per-instance post tick
 * and a game-thread wait in NiagaraPostActorTick for every live projectile. Submitting shots into a
 * data channel instead keeps a single system instance alive, so those costs stop scaling with the
 * number of projectiles in flight. When analytic simulation is enabled, this subsystem also steps
 * closed-form trajectories and swept hit checks on the CPU; legacy Niagara callback assets remain
 * supported when bUseAnalyticSimulation is false.
 */
UCLASS()
class FLUXPRIMECROWDS_API UFluxPrimeCrowdsProjectileBatchSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	/** Turns a shot into the record the spawn data channel carries (6-arg analytic launch solution). */
	static FFluxPrimeProjectileSpawnRecord MakeSpawnRecord(const FVector& Location, const FRotator& Rotation,
		float Damage, float HeightOffset, int32 ShotId, const FFluxPrimeProjectileLaunchSolution& Solution);

	/** Temporary 5-arg overload forwarding to a default Straight solution until CARD-05 updates tests. */
	static FFluxPrimeProjectileSpawnRecord MakeSpawnRecord(const FVector& Location, const FRotator& Rotation,
		float Damage, float HeightOffset, int32 ShotId);

	/**
	 * Pre-creates, registers, and activates the persistent projectile (and optional muzzle) Niagara
	 * components without publishing any spawn records, eliminating the first-shot compilation hitch.
	 */
	bool PreWarm(const FFluxPrimeProjectileBatchConfig& Config);

	/** Begins a per-frame batch scope so accepted shots buffer and flush in one NDC write call. */
	void BeginFrameBatch();

	/** Flushes all buffered shots from the active frame batch in one NDC write call, rolling back on failure. */
	bool FlushPendingShots();

	/** Returns true only after accepting the shot (publishing immediately outside a frame batch, or queueing inside one). */
	bool SubmitShot(const FFluxPrimeProjectileBatchConfig& Config, const FFluxPrimeProjectileShot& Shot);

	/** Advances all analytic in-flight projectiles by DeltaTime. No-op while paused. */
	void StepInFlightProjectiles(float DeltaTime);

	EFluxPrimeProjectileRejection GetLastRejection() const { return LastRejection; }

	void ShutdownBatch();

	UNiagaraComponent* GetBatchComponent() const { return BatchComponent; }
	UNiagaraComponent* GetMuzzleComponent() const { return MuzzleComponent; }
	int32 GetPendingShotCount() const { return PendingRecords.Num(); }
	int32 GetInFlightShotCount() const { return InFlightProjectiles.Num(); }
	int32 GetPendingInFlightCount() const { return PendingInFlightProjectiles.Num(); }
	const FFluxPrimeInFlightProjectile* GetInFlightShotData(int32 Index) const
	{
		return InFlightProjectiles.IsValidIndex(Index) ? &InFlightProjectiles[Index] : nullptr;
	}
	bool IsFrameBatchActive() const { return FrameBatchDepth > 0; }

#if WITH_DEV_AUTOMATION_TESTS
	void SetForceNextWriteFailureForTests(bool bShouldFail) { bForceNextWriteFailureForTests = bShouldFail; }
#endif

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	virtual TStatId GetStatId() const override;
	virtual bool IsTickable() const override;
	virtual bool IsTickableWhenPaused() const override { return false; }
	virtual void Tick(float DeltaTime) override { StepInFlightProjectiles(DeltaTime); }

private:
	bool EnsureBatchComponent(const FFluxPrimeProjectileBatchConfig& Config, EFluxPrimeProjectileRejection& OutRejection);
	bool PublishSpawnRecords(const UNiagaraDataChannelAsset* Channel, TConstArrayView<FFluxPrimeProjectileSpawnRecord> Records);
	void CancelPendingShots(EFluxPrimeProjectileRejection Reason);

	UPROPERTY()
	TObjectPtr<UNiagaraComponent> BatchComponent = nullptr;

	UPROPERTY()
	TObjectPtr<UNiagaraComponent> MuzzleComponent = nullptr;

	UPROPERTY()
	TObjectPtr<UFluxPrimeCrowdsProjectileDamageHandler> DamageHandler = nullptr;

	UPROPERTY()
	TObjectPtr<UNiagaraDataChannelAsset> ActiveChannel = nullptr;

	TSharedPtr<FFluxPrimeProjectileNDCWriter> BatchWriter;
	TArray<FFluxPrimeProjectileSpawnRecord> PendingRecords;
	TArray<FFluxPrimeInFlightProjectile> InFlightProjectiles;
	TArray<FFluxPrimeInFlightProjectile> PendingInFlightProjectiles;
	EFluxPrimeProjectileRejection LastRejection = EFluxPrimeProjectileRejection::None;
	int32 NextShotId = 0;
	int32 FrameBatchDepth = 0;
	bool bActiveChannelSchemaValid = false;
	bool bActiveVisibleToGPU = false;
	bool bActiveAnalyticSimulation = true;
	bool bShuttingDown = false;
#if WITH_DEV_AUTOMATION_TESTS
	bool bForceNextWriteFailureForTests = false;
#endif
};
