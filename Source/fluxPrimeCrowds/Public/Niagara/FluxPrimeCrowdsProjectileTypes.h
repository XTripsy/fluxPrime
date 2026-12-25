#pragma once

#include "CoreMinimal.h"
#include "Engine/EngineTypes.h"
#include "FluxPrimeCrowdsProjectileTypes.generated.h"

class UNiagaraDataChannelAsset;
class UNiagaraSystem;

UENUM(BlueprintType)
enum class EFluxPrimeProjectileTrajectoryMode : uint8
{
	/** Linear flight with Gravity = 0 and FlightTime = MaxRange / StraightSpeed. */
	Straight,

	/** Inverted-U analytic parabola solved from muzzle, target snapshot, Gravity, and Apex Height. */
	BallisticArc
};

/** Tuning parameters for analytic projectile trajectory solving. */
USTRUCT(BlueprintType)
struct FLUXPRIMECROWDS_API FFluxPrimeProjectileTrajectoryConfig
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Projectile|Trajectory")
	EFluxPrimeProjectileTrajectoryMode Mode = EFluxPrimeProjectileTrajectoryMode::Straight;

	// --- Straight mode (Gravity = 0) ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Projectile|Trajectory|Straight", meta = (ClampMin = "1.0", Units = "cm/s"))
	float StraightSpeed = 2000.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Projectile|Trajectory|Straight", meta = (ClampMin = "1.0", Units = "cm"))
	float MaxRange = 2500.0f;

	// --- BallisticArc mode (Apex-Height solver) ---
	/** Downward positive acceleration magnitude (cm/s^2). Ignored (treated as 0) in Straight mode. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Projectile|Trajectory|Ballistic", meta = (ClampMin = "0.0"))
	float Gravity = 1800.0f;

	/** Arc clearance above max(Start.Z, Target.Z) as a fraction of horizontal distance. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Projectile|Trajectory|Ballistic", meta = (ClampMin = "0.0"))
	float ArcHeightDistanceRatio = 0.25f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Projectile|Trajectory|Ballistic", meta = (ClampMin = "1.0", Units = "cm"))
	float MinArcHeight = 150.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Projectile|Trajectory|Ballistic", meta = (ClampMin = "1.0", Units = "cm"))
	float MaxArcHeight = 800.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Projectile|Trajectory|Ballistic", meta = (ClampMin = "0.01", Units = "s"))
	float MinFlightTime = 0.25f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Projectile|Trajectory|Ballistic", meta = (ClampMin = "0.01", Units = "s"))
	float MaxFlightTime = 3.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Projectile|Trajectory|Ballistic", meta = (ClampMin = "1.0", Units = "cm/s"))
	float MaxLaunchSpeed = 5000.0f;

	/** Minimum horizontal distance (cm) required for BallisticArc to avoid vertical self-shots. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Projectile|Trajectory|Ballistic", meta = (ClampMin = "0.0", Units = "cm"))
	float MinHorizontalDistance = 10.0f;

	// --- Analytic hit detection ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Projectile|Collision", meta = (ClampMin = "0.1", Units = "cm"))
	float HitRadius = 25.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Projectile|Collision")
	TEnumAsByte<ECollisionChannel> CollisionChannel = ECC_Pawn;

	/** When true, BallisticArc shots without a valid target or below MinHorizontalDistance fall back to aiming horizontally forward at MaxRange instead of rejecting. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Projectile|Trajectory|Ballistic")
	bool bFallbackToForwardWhenNoTarget = false;
};

/** Solved closed-form launch state consumed by both NDC writer and CPU in-flight array. */
USTRUCT(BlueprintType)
struct FLUXPRIMECROWDS_API FFluxPrimeProjectileLaunchSolution
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Projectile")
	FVector StartPosition = FVector::ZeroVector;

	UPROPERTY(BlueprintReadOnly, Category = "Projectile")
	FVector LaunchVelocity = FVector::ZeroVector;

	/** Downward-positive acceleration magnitude (cm/s^2). Always 0 for Straight mode. */
	UPROPERTY(BlueprintReadOnly, Category = "Projectile")
	float Gravity = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "Projectile")
	float FlightTime = 0.0f;
};

/** Flat, value-copied runtime projectile state. Zero link to shooter SoA row index. */
struct FLUXPRIMECROWDS_API FFluxPrimeInFlightProjectile
{
	FVector StartPosition = FVector::ZeroVector;
	FVector LaunchVelocity = FVector::ZeroVector;
	float Gravity = 0.0f;
	float FlightTime = 0.0f;
	float ElapsedTime = 0.0f;
	float HitRadius = 25.0f;
	float Damage = 0.0f;
	int32 ShotId = INDEX_NONE;
	TEnumAsByte<ECollisionChannel> CollisionChannel = ECC_Pawn;
	uint64 ImpactVFXListenerId = 0;
	bool bImpactVFXOnExpiry = false;
};

/** One projectile sample handed from Niagara to game code after the simulation tick. */
USTRUCT(BlueprintType)
struct FLUXPRIMECROWDS_API FFluxPrimeProjectileParticleData
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Projectile")
	FVector Position = FVector::ZeroVector;

	UPROPERTY(BlueprintReadOnly, Category = "Projectile")
	FVector Velocity = FVector::ZeroVector;

	UPROPERTY(BlueprintReadOnly, Category = "Projectile")
	float Size = 0.0f;

	/** Damage owned by the shot that produced this particle. */
	UPROPERTY(BlueprintReadOnly, Category = "Projectile")
	float Damage = 0.0f;

	/** Identifies the shot that produced this particle, so concurrent shots stay distinguishable. */
	UPROPERTY(BlueprintReadOnly, Category = "Projectile")
	int32 ShotId = INDEX_NONE;
};

/** A single shot published into the spawn data channel. */
USTRUCT(BlueprintType)
struct FLUXPRIMECROWDS_API FFluxPrimeProjectileSpawnRecord
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Projectile")
	FVector Position = FVector::ZeroVector;

	/** Horizontal Yaw-only unit forward vector so muzzle VFX stays level regardless of launch pitch. */
	UPROPERTY(BlueprintReadOnly, Category = "Projectile")
	FVector Direction = FVector::ForwardVector;

	/** Roll-preserving horizontal orientation (Pitch = 0) so muzzle local vectors never tilt upward. */
	UPROPERTY(BlueprintReadOnly, Category = "Projectile")
	FQuat Orientation = FQuat::Identity;

	UPROPERTY(BlueprintReadOnly, Category = "Projectile")
	float Damage = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "Projectile")
	int32 ShotId = INDEX_NONE;

	UPROPERTY(BlueprintReadOnly, Category = "Projectile")
	FVector LaunchVelocity = FVector::ZeroVector;

	/** Downward-positive gravity magnitude (cm/s^2). 0 = straight line. */
	UPROPERTY(BlueprintReadOnly, Category = "Projectile")
	float Gravity = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "Projectile")
	float FlightTime = 0.0f;
};

/** A projectile fired by the ability, before it is turned into a spawn record. */
USTRUCT(BlueprintType)
struct FLUXPRIMECROWDS_API FFluxPrimeProjectileShot
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category = "Projectile")
	FVector Location = FVector::ZeroVector;

	UPROPERTY(BlueprintReadWrite, Category = "Projectile")
	FRotator Rotation = FRotator::ZeroRotator;

	UPROPERTY(BlueprintReadWrite, Category = "Projectile")
	float Damage = 0.0f;

	/** Lifts the shot off the muzzle to match the legacy spawn height. */
	UPROPERTY(BlueprintReadWrite, Category = "Projectile")
	float HeightOffset = 0.0f;

	UPROPERTY(BlueprintReadWrite, Category = "Projectile")
	FVector TargetLocation = FVector::ZeroVector;

	UPROPERTY(BlueprintReadWrite, Category = "Projectile")
	bool bHasTargetLocation = false;

	UPROPERTY(BlueprintReadWrite, Category = "Projectile")
	FFluxPrimeProjectileTrajectoryConfig Trajectory;
};

/** One landing marker published to the cosmetic warning channel. */
struct FFluxPrimeProjectileWarningRecord
{
	FVector Position = FVector::ZeroVector;
	float Radius = 0.0f;
	float FlightTime = 0.0f;
	FVector Normal = FVector::UpVector;
};

/** Everything the batch subsystem needs to own a persistent projectile system. */
USTRUCT(BlueprintType)
struct FLUXPRIMECROWDS_API FFluxPrimeProjectileBatchConfig
{
	GENERATED_BODY()

	/** Maximum accepted shots awaiting collision or expiry, including deferred pause results. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Projectile", meta = (ClampMin = "1"))
	int32 MaxInFlightShots = 16384;

	/** Must exceed the Niagara maximum lifetime plus export delivery latency, in game seconds. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Projectile", meta = (ClampMin = "0.1"))
	float ReservationLifetimeSeconds = 60.0f;

	/** The single persistent system that renders every projectile. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Projectile")
	TObjectPtr<UNiagaraSystem> System = nullptr;

	/** Optional separate persistent muzzle consumer of the same channel. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Projectile")
	TObjectPtr<UNiagaraSystem> MuzzleSystem = nullptr;

	/** Channel the persistent system reads spawn records from. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Projectile")
	TObjectPtr<UNiagaraDataChannelAsset> SpawnChannel = nullptr;

	/** Enables CPU analytic flight and swept hits (Option B). Set false only for legacy Niagara export assets. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Projectile")
	bool bUseAnalyticSimulation = true;

	/** Set true only if the Niagara projectile emitter runs on GPUComputeSim and needs GPU-visible NDC writes. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Projectile")
	bool bVisibleToGPU = false;

	UPROPERTY(EditAnywhere, Category = "Projectile|Landing Warning")
	bool bSpawnLandingWarning = false;

	UPROPERTY(EditAnywhere, Category = "Projectile|Landing Warning")
	TObjectPtr<UNiagaraSystem> WarningVFXSystem = nullptr;

	UPROPERTY(EditAnywhere, Category = "Projectile|Landing Warning")
	TObjectPtr<UNiagaraDataChannelAsset> WarningVFXDataChannel = nullptr;

	/** Radius in cm. Zero uses the analytic sweep radius. */
	UPROPERTY(EditAnywhere, Category = "Projectile|Landing Warning", meta = (ClampMin = "0.0", Units = "cm"))
	float WarningRadius = 0.0f;

	UPROPERTY(EditAnywhere, Category = "Projectile|Landing Warning", meta = (ClampMin = "0.0", Units = "cm"))
	float WarningHeightOffset = 2.0f;

	UPROPERTY(EditAnywhere, Category = "Projectile|Landing Warning")
	bool bSnapWarningToGround = false;

	/** Defaults to Carnifall's GroundHeight trace channel. */
	UPROPERTY(EditAnywhere, Category = "Projectile|Landing Warning")
	TEnumAsByte<ECollisionChannel> WarningGroundTraceChannel = ECC_GameTraceChannel1;

	/** Runtime presentation settings resolved by the ability at initialization. */
	uint64 ImpactVFXListenerId = 0;
	bool bImpactVFXOnExpiry = false;
};
