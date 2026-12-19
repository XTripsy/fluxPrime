#pragma once

#include "CoreMinimal.h"
#include "Niagara/FluxPrimeCrowdsProjectileTypes.h"

namespace FluxPrimeBallisticMath
{
	/** Evaluates P(t) = P0 + V0*t + (0, 0, -0.5*g*t^2) for g >= 0. */
	FORCEINLINE FVector EvaluatePosition(const FVector& StartPosition, const FVector& LaunchVelocity,
		float Gravity, float TimeSeconds)
	{
		const double T = static_cast<double>(TimeSeconds);
		return StartPosition + LaunchVelocity * T + FVector(0.0, 0.0, -0.5 * static_cast<double>(Gravity) * T * T);
	}

	/** Evaluates V(t) = V0 + (0, 0, -g*t) for g >= 0. */
	FORCEINLINE FVector EvaluateVelocity(const FVector& LaunchVelocity, float Gravity, float TimeSeconds)
	{
		return LaunchVelocity + FVector(0.0, 0.0, -static_cast<double>(Gravity) * static_cast<double>(TimeSeconds));
	}

	/** Returns horizontal unit vector derived from Rotation.Yaw (Z forced to 0) for muzzle & Straight-mode safety. */
	FORCEINLINE FVector MakeHorizontalForward(const FRotator& Rotation)
	{
		const FRotator YawOnly(0.0, Rotation.Yaw, 0.0);
		return YawOnly.Vector().GetSafeNormal2D(UE_SMALL_NUMBER, FVector::ForwardVector);
	}

	/** Returns Roll-preserving horizontal quaternion (Pitch forced to 0) so muzzle VFX never tilts upward. */
	FORCEINLINE FQuat MakeHorizontalOrientation(const FRotator& Rotation)
	{
		return FRotator(0.0, Rotation.Yaw, Rotation.Roll).Quaternion();
	}

	/**
	 * Solves launch velocity, gravity, and flight time for either Straight or BallisticArc mode.
	 * Returns false on NaN/Inf inputs, non-positive tuning values, BallisticArc missing target
	 * (unless bFallbackToForwardWhenNoTarget is true), d_xy < MinHorizontalDistance, or |V0| > MaxLaunchSpeed.
	 */
	FLUXPRIMECROWDS_API bool SolveShot(
		const FVector& StartPosition,
		const FRotator& MuzzleRotation,
		const FVector& TargetLocation,
		bool bHasTargetLocation,
		const FFluxPrimeProjectileTrajectoryConfig& Config,
		FFluxPrimeProjectileLaunchSolution& OutSolution);
}
