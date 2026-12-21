#pragma once

#include "CoreMinimal.h"
#include "fluxPrime.h"
#include "GameplayTagContainer.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperFloat.h"
#include "Framework/Systems/FluxPrimeBaseSystem.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Generics/Data/FluxPrimeMeshOrientationConfig.h"
#include "FluxPrimeMovementSystem.generated.h"

USTRUCT(BlueprintType)
struct FLUXPRIME_API FMovementSystemDataTagConfig
{
	GENERATED_BODY()
	
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataLocationConfig;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataRotationConfig;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataAccelerationConfig;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataVelocityConfig;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataCurrentWaypointConfig;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataMaxSpeedConfig;

	bool IsValid() const
	{
		return EntityDataLocationConfig.EntityDataTag.IsValid() 
		   && EntityDataRotationConfig.EntityDataTag.IsValid() 
		   && EntityDataAccelerationConfig.EntityDataTag.IsValid() 
		   && EntityDataVelocityConfig.EntityDataTag.IsValid() 
		   && EntityDataCurrentWaypointConfig.EntityDataTag.IsValid() 
		   && EntityDataMaxSpeedConfig.EntityDataTag.IsValid();
	}
};

/**
* Limits crowd avoidance to a fraction of the steering velocity.
*
* Separation is authored per crowd and can exceed an entity's max speed (the shipped
* configuration uses 500 while the slower archetype moves at 75-225 cm/s). Applying that
* force unclamped lets avoidance reverse path following, which pushes agents off the
* navmesh and through walls. Keeping avoidance proportional to the desired velocity means
* the agent always keeps a steering component toward its waypoint.
*/
inline FVector ClampAvoidanceVelocity(const FVector& desiredVelocity, const FVector& avoidanceVelocity, const float avoidanceWeight)
{
	const float MaxAvoidance = desiredVelocity.Size() * FMath::Max(avoidanceWeight, 0.0f);
	return avoidanceVelocity.GetClampedToMaxSize(MaxAvoidance);
}

/**
 * Caps separation for an agent that is holding position, where there is no desired
 * velocity to scale against. Uses max speed so a dead agent (max speed 0) stays put.
 */
inline FVector ClampHoldAvoidanceVelocity(const FVector& avoidanceVelocity, const float maxSpeed, const float avoidanceWeight)
{
	const float MaxAvoidance = FMath::Max(maxSpeed, 0.0f) * FMath::Max(avoidanceWeight, 0.0f);
	return avoidanceVelocity.GetClampedToMaxSize(MaxAvoidance);
}

USTRUCT(BlueprintType)
struct FLUXPRIME_API FFluxPrimeMovementSystem : public FFluxPrimeBaseSystem
{
	GENERATED_BODY()
	
public:
	virtual EFluxPrimeOrderClass GetOrderClass() const override { return EFluxPrimeOrderClass::Prerequisite; }

	void Initialized(TArray<FFluxPrimeArchetypeDataStore>& dataStores)
	{
		IsAllDataValid = true;

		int32 countData = dataStores.Num();
		EntityDataLocationID.Init(0, countData);
		EntityDataRotationID.Init(0, countData);
		EntityDataAccelerationID.Init(0, countData);
		EntityDataVelocityID.Init(0, countData);
		EntityDataCurrentWaypointID.Init(0, countData);
		EntityDataMaxSpeedID.Init(0, countData);
		
		int32 indexDataId = 0;
		for (auto& dataStore : dataStores)
		{
			TryInitializedData(dataStore, DataTagConfig.EntityDataLocationConfig, EntityDataLocationID[indexDataId]);
			TryInitializedData(dataStore, DataTagConfig.EntityDataRotationConfig, EntityDataRotationID[indexDataId]);
			TryInitializedData(dataStore, DataTagConfig.EntityDataAccelerationConfig, EntityDataAccelerationID[indexDataId]);
			TryInitializedData(dataStore, DataTagConfig.EntityDataVelocityConfig, EntityDataVelocityID[indexDataId]);
			TryInitializedData(dataStore, DataTagConfig.EntityDataCurrentWaypointConfig, EntityDataCurrentWaypointID[indexDataId]);
			TryInitializedData(dataStore, DataTagConfig.EntityDataMaxSpeedConfig, EntityDataMaxSpeedID[indexDataId]);
			indexDataId++;
		}
	}
	
	virtual void ExecuteSystem(float deltaTime, TArray<FFluxPrimeArchetypeDataStore>& dataStores) override
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(FluxPrime_Movement_Systems);
		
		if (!IsAllDataValid)
		{
			UE_LOG(LogFluxPrime, Verbose, TEXT("MOVEMENT SYSTEM :: data invalid; system skipped"));
			return;
		}

		if (!FMath::IsFinite(deltaTime) || deltaTime < 0.0f)
		{
			return;
		}

		const float safeOverspeedDrag = FMath::IsFinite(OverspeedDrag) ? FMath::Max(OverspeedDrag, 0.0f) : 0.0f;
		const float overspeedDecayFactor = (safeOverspeedDrag > 0.0f && deltaTime > 0.0f)
			? FMath::Exp(-safeOverspeedDrag * deltaTime)
			: 1.0f;
		const float overspeedBlendAlpha = 1.0f - overspeedDecayFactor;
		const float overspeedStepScale = safeOverspeedDrag > KINDA_SMALL_NUMBER
			? overspeedBlendAlpha / safeOverspeedDrag : deltaTime;
		const float safeMaxVelocitySpeed = FMath::IsFinite(MaxVelocitySpeed) ? FMath::Max(MaxVelocitySpeed, 0.0f) : 0.0f;
		const float steeringAlpha = FMath::Clamp(SteeringResponsiveness * deltaTime, 0.0f, 1.0f);

		int16 indexDataID = 0;
		for (auto& dataStore : dataStores)
		{
			FVector* entityDataLocation = reinterpret_cast<FVector*>(dataStore.GetRawBufferData(EntityDataLocationID[indexDataID]));
			FRotator* entityDataRotation = reinterpret_cast<FRotator*>(dataStore.GetRawBufferData(EntityDataRotationID[indexDataID]));
			FVector* entityDataAcceleration = reinterpret_cast<FVector*>(dataStore.GetRawBufferData(EntityDataAccelerationID[indexDataID]));
			FVector* entityDataVelocity = reinterpret_cast<FVector*>(dataStore.GetRawBufferData(EntityDataVelocityID[indexDataID]));
			FVector* entityDataCurrentWaypoint = reinterpret_cast<FVector*>(dataStore.GetRawBufferData(EntityDataCurrentWaypointID[indexDataID]));
			FFluxPrimeWrapperFloat* entityDataMaxSpeed = reinterpret_cast<FFluxPrimeWrapperFloat*>(dataStore.GetRawBufferData(EntityDataMaxSpeedID[indexDataID]));
			
			check(entityDataLocation);
			check(entityDataRotation);
			check(entityDataAcceleration);
			check(entityDataVelocity);
			check(entityDataCurrentWaypoint);
			check(entityDataMaxSpeed);
			
			for (int32 i = 0; i < dataStore.GetActiveEntityCount(); ++i)
			{
				const float maxSpeed = FMath::IsFinite(entityDataMaxSpeed[i].ValueFloat)
					? FMath::Max(entityDataMaxSpeed[i].ValueFloat, 0.0f)
					: 0.0f;
				const float normalMaxSpeed = maxSpeed * FMath::Max(VelocityOverspeedFactor, 0.0f);
				const float effectiveMaxSpeedCap = FMath::Max(safeMaxVelocitySpeed, normalMaxSpeed);

				FVector currentLocation = entityDataLocation[i];
				currentLocation.Z = 0.0f;
				FVector currentTarget = entityDataCurrentWaypoint[i];
				currentTarget.Z = 0.0f;

				FVector dir = currentTarget - currentLocation;
				dir.Z = 0;
				dir.Normalize();

				if (!dir.IsNearlyZero())
				{
					float targetYaw = MeshOrientation->ToMeshYaw(dir.Rotation().Yaw);
					float deltaYaw = FMath::FindDeltaAngleDegrees(entityDataRotation[i].Yaw, targetYaw);
					entityDataRotation[i].Yaw += FMath::Clamp(deltaYaw, -360 * deltaTime, 360 * deltaTime);
					float angleError = FMath::Abs(FMath::FindDeltaAngleDegrees(entityDataRotation[i].Yaw, targetYaw));
					
					float moveFactor = FMath::GetMappedRangeValueClamped(FVector2D(SlowdownAngleDegrees, 0.f), FVector2D(MinMoveFactor, 1.0f), angleError);
					FVector desiredVelocity = dir * maxSpeed * moveFactor;
					FVector avoidanceVelocity = ClampAvoidanceVelocity(desiredVelocity, entityDataAcceleration[i], AvoidanceWeight);
					FVector finalDesiredVelocity = desiredVelocity + avoidanceVelocity;
					
					entityDataLocation[i] += UpdateMovingVelocity(entityDataVelocity[i], finalDesiredVelocity, maxSpeed,
						normalMaxSpeed, effectiveMaxSpeedCap, deltaTime, overspeedStepScale, overspeedDecayFactor, steeringAlpha);
				}
				else
				{
					// No path to follow: keep boids separation alive as a small positional push.
					const FVector holdVelocity = ClampHoldAvoidanceVelocity(
						entityDataAcceleration[i], maxSpeed, HoldAvoidanceWeight);

					entityDataLocation[i].X += holdVelocity.X * deltaTime;
					entityDataLocation[i].Y += holdVelocity.Y * deltaTime;
					// A hold has no destination: interpolation must not steer back toward the pre-push position.
					entityDataCurrentWaypoint[i] = entityDataLocation[i];

					UpdateHoldVelocity(entityDataLocation[i], entityDataCurrentWaypoint[i], entityDataVelocity[i],
						maxSpeed, normalMaxSpeed, effectiveMaxSpeedCap, overspeedStepScale, overspeedDecayFactor);
				}

				entityDataAcceleration[i] = FVector::ZeroVector;
			}
			
			indexDataID++;
		}
	}

	UPROPERTY(EditAnywhere)
	FMovementSystemDataTagConfig DataTagConfig;

	UPROPERTY(EditAnywhere, Category = "Movement", meta = (ClampMin = "0"))
	float SteeringResponsiveness = 8.0f;
	UPROPERTY(EditAnywhere, Category = "Movement", meta = (ClampMin = "0.001", Units = "Degrees"))
	float SlowdownAngleDegrees = 120.0f;
	UPROPERTY(EditAnywhere, Category = "Movement", meta = (ClampMin = "0", ClampMax = "1"))
	float MinMoveFactor = 0.25f;
	UPROPERTY(EditAnywhere, Category = "Movement", meta = (ClampMin = "0"))
	float VelocityOverspeedFactor = 1.2f;
	/** Hard planar ceiling for overspeed impulses to minimize single-frame tunneling. */
	UPROPERTY(EditAnywhere, Category = "Movement", meta = (ClampMin = "0", Units = "cm/s"))
	float MaxVelocitySpeed = 1600.0f;
	/** Exponential recovery rate (1/s) applied when planar velocity exceeds normal locomotion speed. */
	UPROPERTY(EditAnywhere, Category = "Movement", meta = (ClampMin = "0"))
	float OverspeedDrag = 16.0f;
	/**
	 * Upper bound on avoidance relative to the desired steering velocity. Separation can be
	 * authored higher than max speed, so this keeps the waypoint direction authoritative.
	 */
	UPROPERTY(EditAnywhere, Category = "Movement", meta = (ClampMin = "0"))
	float AvoidanceWeight = 0.5f;
	/**
	 * Cap on boids separation while the agent has no path to follow, as a fraction of max speed.
	 * Used by ability state and any other agent that is standing still.
	 */
	UPROPERTY(EditAnywhere, Category = "Movement", meta = (ClampMin = "0"))
	float HoldAvoidanceWeight = 0.5f;

	const FFluxPrimeMeshOrientationConfig* MeshOrientation = &FFluxPrimeMeshOrientationConfig::Default();

	TArray<int16> EntityDataLocationID, EntityDataRotationID, EntityDataAccelerationID, EntityDataVelocityID, EntityDataCurrentWaypointID, EntityDataMaxSpeedID;

private:
	/**
	 * Blends planar velocity toward steering target while moving. When velocity exceeds
	 * normal locomotion speed (e.g. an external impulse), preserves momentum up to
	 * MaxVelocitySpeed and decays smoothly via OverspeedDrag instead of hard-clamping.
	 */
	FVector UpdateMovingVelocity(FVector& Velocity, const FVector& FinalDesiredVelocity,
		const float MaxSpeed, const float NormalMaxSpeed, const float MaxCapSpeed,
		const float DeltaTime, const float StepScale, const float DecayFactor, const float SteeringAlpha) const
	{
		if (MaxSpeed <= 0.0f || Velocity.ContainsNaN())
		{
			Velocity = FVector::ZeroVector;
			return FVector::ZeroVector;
		}

		const double NormalMaxSq = static_cast<double>(FMath::Square(NormalMaxSpeed));
		if (Velocity.SizeSquared2D() > NormalMaxSq)
		{
			Velocity = Velocity.GetClampedToMaxSize2D(static_cast<double>(MaxCapSpeed));
			Velocity.Z = 0.0;
			const FVector Target = FVector(FinalDesiredVelocity.X, FinalDesiredVelocity.Y, 0.0)
				.GetClampedToMaxSize2D(NormalMaxSpeed);
			const FVector Excess = Velocity - Target;
			Velocity = Target + Excess * DecayFactor;
			return Target * DeltaTime + Excess * StepScale;
		}

		Velocity += (FinalDesiredVelocity - Velocity) * SteeringAlpha;
		Velocity = Velocity.GetClampedToMaxSize(NormalMaxSpeed);
		return Velocity * DeltaTime;
	}

	/**
	 * Integrates and decays overspeed impulses while holding position (dir nearly zero), advancing
	 * CurrentWaypoint XY so held entities do not snap back. Stale walking velocity (<= NormalMaxSpeed)
	 * and dead rows (MaxSpeed <= 0) clear to zero without sliding.
	 */
	void UpdateHoldVelocity(FVector& Location, FVector& CurrentWaypoint, FVector& Velocity,
		const float MaxSpeed, const float NormalMaxSpeed, const float MaxCapSpeed,
		const float StepScale, const float DecayFactor) const
	{
		if (MaxSpeed <= 0.0f || Velocity.ContainsNaN())
		{
			Velocity = FVector::ZeroVector;
			return;
		}

		constexpr double HoldStopSpeedSq = 25.0;
		const double HoldOverspeedThresholdSq = FMath::Max(
			HoldStopSpeedSq,
			static_cast<double>(FMath::Square(NormalMaxSpeed)));

		if (Velocity.SizeSquared2D() <= HoldOverspeedThresholdSq)
		{
			Velocity = FVector::ZeroVector;
			return;
		}

		Velocity.Z = 0.0;
		Velocity = Velocity.GetClampedToMaxSize2D(static_cast<double>(MaxCapSpeed));

		const FVector Offset2D(Velocity.X * StepScale, Velocity.Y * StepScale, 0.0);
		Location += Offset2D;
		CurrentWaypoint += Offset2D;

		Velocity *= DecayFactor;
		if (Velocity.SizeSquared2D() < HoldStopSpeedSq)
		{
			Velocity = FVector::ZeroVector;
		}
	}
};
