#pragma once

#include "CoreMinimal.h"
#include "fluxPrime.h"
#include "Generics/Systems/Ability/FluxPrimeBaseAbility.h"
#include "Niagara/FluxPrimeCrowdsProjectileDiagnostics.h"
#include "FluxPrimeCrowdsProjectileBatchSubsystem.h"
#include "FluxPrimeCrowdsVFXSubsystem.h"
#include "Niagara/FluxPrimeCrowdsProjectileTypes.h"
#include "Engine/World.h"
#include "Framework/Core/FluxPrimePauseWorldSubsystem.h"
#include "FluxPrimeCrowdsProjectileAbility.generated.h"

USTRUCT(BlueprintType)
struct FLUXPRIMECROWDS_API FFluxPrimeCrowdsProjectileAbilitySystemsContext
{
	GENERATED_BODY()
	
	UPROPERTY()
	TObjectPtr<UWorld> world;
};

USTRUCT(BlueprintType)
struct FLUXPRIMECROWDS_API FFluxPrimeCrowdsProjectileAbility : public FFluxPrimeBaseAbility
{
	GENERATED_BODY()

public:
	void InitializedProjectileAbilitySystems(FFluxPrimeCrowdsProjectileAbilitySystemsContext context)
	{
		check(context.world);

		World = context.world;
		ImpactVFXListenerId = 0;

		if (bUseBatchedProjectiles && IsValid(World))
		{
			if (bUseAnalyticSimulation)
			{
				if (auto* VFX = World->GetSubsystem<UFluxPrimeCrowdsVFXSubsystem>())
				{
					ImpactVFXListenerId = VFX->PreWarmAbilityVFX(ImpactVFXSystem, ImpactVFXDataChannel,
						EFluxPrimeCrowdsAbilityVFX::ProjectileImpact, MaxImpactVFXPerTick);
				}
			}
			if (UFluxPrimeCrowdsProjectileBatchSubsystem* Batch = World->GetSubsystem<UFluxPrimeCrowdsProjectileBatchSubsystem>())
			{
				Batch->PreWarm(BuildBatchConfig());
			}
		}
	}

	virtual void Execute(FVector location, FRotator rotation, float damage) override
	{
		if (UFluxPrimePauseWorldSubsystem::IsWorldPaused(World)) return;
		if (!TrySubmitBatchedShot(location, rotation, FVector::ZeroVector, false, damage))
		{
			UE_LOG(LogFluxPrime, Verbose, TEXT("PROJECTILE ABILITY :: FAIL TRY BATCHED SHOT"));
		}
	}

	/** Executes a projectile shot with an optional target snapshot for analytic ballistic arcs. */
	bool ExecuteWithTarget(const FVector& Location, const FRotator& Rotation,
		const FVector& TargetLocation, bool bHasTargetLocation, float Damage)
	{
		if (UFluxPrimePauseWorldSubsystem::IsWorldPaused(World)) return false;
		const bool bSubmitted = TrySubmitBatchedShot(Location, Rotation, TargetLocation, bHasTargetLocation, Damage);
		if (!bSubmitted)
		{
			UE_LOG(LogFluxPrime, Verbose, TEXT("PROJECTILE ABILITY :: FAIL TRY BATCHED SHOT"));
		}
		return bSubmitted;
	}

	/** Persistent system that renders every projectile at once. Required when bUseBatchedProjectiles is on. */
	UPROPERTY(EditAnywhere, Category = "Projectile|Batched")
	TObjectPtr<UNiagaraSystem> BatchedProjectileSystem = nullptr;

	/** Optional persistent CPU NDC muzzle system. Leave empty when muzzle emitters are in BatchedProjectileSystem. */
	UPROPERTY(EditAnywhere, Category = "Projectile|Batched")
	TObjectPtr<UNiagaraSystem> MuzzleFlashSystem = nullptr;

	/** Channel the batched system reads its spawn records from. Required when bUseBatchedProjectiles is on. */
	UPROPERTY(EditAnywhere, Category = "Projectile|Batched")
	TObjectPtr<UNiagaraDataChannelAsset> ProjectileSpawnChannel = nullptr;

	/**
	 * Routes shots through the shared projectile system instead of spawning one Niagara system per shot.
	 * A shot rejected by the batch is dropped; this ability owns no per-shot fallback path.
	 */
	UPROPERTY(EditAnywhere, Category = "Projectile|Batched")
	bool bUseBatchedProjectiles = true;

	/** Enables CPU analytic flight and swept hits (Option B). Set false only for legacy Niagara export assets. */
	UPROPERTY(EditAnywhere, Category = "Projectile|Batched")
	bool bUseAnalyticSimulation = true;

	/** Set true only if BatchedProjectileSystem runs on GPUComputeSim and needs GPU-visible NDC writes. */
	UPROPERTY(EditAnywhere, Category = "Projectile|Batched")
	bool bVisibleToGPU = false;

	UPROPERTY(EditAnywhere, Category = "Projectile|Batched", meta = (ClampMin = "1"))
	int32 MaxInFlightShots = 16384;

	/** Set above the asset's maximum lifetime plus callback latency. */
	UPROPERTY(EditAnywhere, Category = "Projectile|Batched", meta = (ClampMin = "0.1"))
	float ReservationLifetimeSeconds = 60.0f;

	/** Analytic trajectory parameters. Defaults to Straight; flip Mode to BallisticArc for parabolic arcs. */
	UPROPERTY(EditAnywhere, Category = "Projectile|Trajectory")
	FFluxPrimeProjectileTrajectoryConfig Trajectory;

	/** Show a landing marker for accepted analytic ballistic shots. */
	UPROPERTY(EditAnywhere, Category = "Projectile|Landing Warning")
	bool bSpawnLandingWarning = false;

	UPROPERTY(EditAnywhere, Category = "Projectile|Landing Warning", meta = (EditCondition = "bSpawnLandingWarning"))
	TObjectPtr<UNiagaraSystem> WarningVFXSystem = nullptr;

	UPROPERTY(EditAnywhere, Category = "Projectile|Landing Warning", meta = (EditCondition = "bSpawnLandingWarning"))
	TObjectPtr<UNiagaraDataChannelAsset> WarningVFXDataChannel = nullptr;

	/** Radius in cm. Zero uses the analytic sweep radius. */
	UPROPERTY(EditAnywhere, Category = "Projectile|Landing Warning", meta = (EditCondition = "bSpawnLandingWarning", ClampMin = "0.0", Units = "cm"))
	float WarningRadius = 0.0f;

	/** Lift above the warning surface along its normal. */
	UPROPERTY(EditAnywhere, Category = "Projectile|Landing Warning", meta = (EditCondition = "bSpawnLandingWarning", ClampMin = "0.0", Units = "cm"))
	float WarningHeightOffset = 2.0f;

	UPROPERTY(EditAnywhere, Category = "Projectile|Landing Warning", meta = (EditCondition = "bSpawnLandingWarning"))
	bool bSnapWarningToGround = false;

	/** Defaults to Carnifall's GroundHeight trace channel. Use a channel that ignores props. */
	UPROPERTY(EditAnywhere, Category = "Projectile|Landing Warning", meta = (EditCondition = "bSpawnLandingWarning && bSnapWarningToGround"))
	TEnumAsByte<ECollisionChannel> WarningGroundTraceChannel = ECC_GameTraceChannel1;

	UPROPERTY(EditAnywhere, Category = "Projectile|Impact VFX")
	TObjectPtr<UNiagaraSystem> ImpactVFXSystem = nullptr;
	UPROPERTY(EditAnywhere, Category = "Projectile|Impact VFX")
	TObjectPtr<UNiagaraDataChannelAsset> ImpactVFXDataChannel = nullptr;
	UPROPERTY(EditAnywhere, Category = "Projectile|Impact VFX", meta = (ClampMin = "1"))
	int32 MaxImpactVFXPerTick = 256;
	UPROPERTY(EditAnywhere, Category = "Projectile|Impact VFX")
	bool bImpactVFXOnExpiry = false;

private:
	FFluxPrimeProjectileBatchConfig BuildBatchConfig() const
	{
		FFluxPrimeProjectileBatchConfig Config;
		Config.System = BatchedProjectileSystem;
		Config.MuzzleSystem = MuzzleFlashSystem;
		Config.SpawnChannel = ProjectileSpawnChannel;
		Config.MaxInFlightShots = MaxInFlightShots;
		Config.ReservationLifetimeSeconds = ReservationLifetimeSeconds;
		Config.bUseAnalyticSimulation = bUseAnalyticSimulation;
		Config.bVisibleToGPU = bVisibleToGPU;
		Config.bSpawnLandingWarning = bSpawnLandingWarning && Trajectory.Mode == EFluxPrimeProjectileTrajectoryMode::BallisticArc;
		Config.WarningVFXSystem = WarningVFXSystem;
		Config.WarningVFXDataChannel = WarningVFXDataChannel;
		Config.WarningRadius = WarningRadius;
		Config.WarningHeightOffset = WarningHeightOffset;
		Config.bSnapWarningToGround = bSnapWarningToGround;
		Config.WarningGroundTraceChannel = WarningGroundTraceChannel;
		Config.ImpactVFXListenerId = ImpactVFXListenerId;
		Config.bImpactVFXOnExpiry = bImpactVFXOnExpiry;
		return Config;
	}

	/**
	 * Publishes the shot into the shared system. Returns false when batching is off, unconfigured, or the batch
	 * rejects the shot, so the caller can keep diagnostics without spawning a per-shot effect.
	 */
	bool TrySubmitBatchedShot(const FVector& location, const FRotator& rotation,
		const FVector& targetLocation, bool bHasTargetLocation, float damage)
	{
		if (!bUseBatchedProjectiles || !IsValid(World))
		{
			FFluxPrimeCrowdsProjectileDiagnostics::RecordResult(!bUseBatchedProjectiles
				? EFluxPrimeProjectileRejection::Disabled : EFluxPrimeProjectileRejection::InvalidWorld);
			return false;
		}

		UFluxPrimeCrowdsProjectileBatchSubsystem* Batch = World->GetSubsystem<UFluxPrimeCrowdsProjectileBatchSubsystem>();
		if (Batch == nullptr)
		{
			FFluxPrimeCrowdsProjectileDiagnostics::RecordResult(EFluxPrimeProjectileRejection::MissingSubsystem);
			return false;
		}

		FFluxPrimeProjectileShot Shot;
		Shot.Location = location;
		Shot.Rotation = rotation;
		Shot.Damage = damage;
		Shot.HeightOffset = TraceHeightOffset;
		Shot.TargetLocation = targetLocation;
		Shot.bHasTargetLocation = bHasTargetLocation;
		Shot.Trajectory = Trajectory;

		if (!Batch->SubmitShot(BuildBatchConfig(), Shot))
		{
			// Terminal rejection must not bypass pause/admission.
			return Batch->GetLastRejection() == EFluxPrimeProjectileRejection::Paused
				|| Batch->GetLastRejection() == EFluxPrimeProjectileRejection::CapacityExceeded;
		}

		return true;
	}

	UPROPERTY()
	TObjectPtr<UWorld> World;

	UPROPERTY(EditAnywhere, Category = "Projectile", meta = (Units = "cm"))
	float TraceHeightOffset = 75.0f;
	uint64 ImpactVFXListenerId = 0;
};
