#include "Niagara/FluxPrimeCrowdsBallisticMath.h"

bool FluxPrimeBallisticMath::SolveShot(
	const FVector& StartPosition,
	const FRotator& MuzzleRotation,
	const FVector& TargetLocation,
	bool bHasTargetLocation,
	const FFluxPrimeProjectileTrajectoryConfig& Config,
	FFluxPrimeProjectileLaunchSolution& OutSolution)
{
	OutSolution = {};

	// 1. Validate inputs (zero NaN/Inf tolerated)
	if (StartPosition.ContainsNaN() || MuzzleRotation.ContainsNaN())
	{
		return false;
	}
	if (!FMath::IsFinite(Config.StraightSpeed) || !FMath::IsFinite(Config.MaxRange)
		|| !FMath::IsFinite(Config.Gravity) || !FMath::IsFinite(Config.MinFlightTime)
		|| !FMath::IsFinite(Config.MaxFlightTime) || !FMath::IsFinite(Config.MaxLaunchSpeed)
		|| Config.MinFlightTime <= 0.0f || Config.MaxFlightTime < Config.MinFlightTime
		|| Config.MaxLaunchSpeed <= 0.0f)
	{
		return false;
	}

	const FVector HorizontalForward = MakeHorizontalForward(MuzzleRotation);

	// 2. Straight mode (g = 0)
	if (Config.Mode == EFluxPrimeProjectileTrajectoryMode::Straight)
	{
		if (Config.StraightSpeed <= 0.0f || Config.MaxRange <= 0.0f)
		{
			return false;
		}
		OutSolution.StartPosition = StartPosition;
		OutSolution.LaunchVelocity = HorizontalForward * static_cast<double>(Config.StraightSpeed);
		OutSolution.Gravity = 0.0f;
		OutSolution.FlightTime = Config.MaxRange / Config.StraightSpeed;
		return !OutSolution.LaunchVelocity.ContainsNaN() && FMath::IsFinite(OutSolution.FlightTime);
	}

	// 3. BallisticArc mode (Apex-Height solver, g > 0)
	if (Config.Gravity <= 0.0f
		|| !FMath::IsFinite(Config.ArcHeightDistanceRatio) || Config.ArcHeightDistanceRatio < 0.0f
		|| !FMath::IsFinite(Config.MinArcHeight) || !FMath::IsFinite(Config.MaxArcHeight)
		|| Config.MinArcHeight <= 0.0f || Config.MaxArcHeight < Config.MinArcHeight
		|| !FMath::IsFinite(Config.MinHorizontalDistance) || Config.MinHorizontalDistance < 0.0f)
	{
		return false;
	}

	FVector EffectiveTarget = TargetLocation;
	if (!bHasTargetLocation || EffectiveTarget.ContainsNaN())
	{
		if (!Config.bFallbackToForwardWhenNoTarget || Config.MaxRange <= 0.0f)
		{
			return false;
		}
		EffectiveTarget = StartPosition + HorizontalForward * static_cast<double>(Config.MaxRange);
	}

	const FVector Delta = EffectiveTarget - StartPosition;
	const double DistXY = Delta.Size2D();
	if (DistXY < static_cast<double>(Config.MinHorizontalDistance))
	{
		// Avoid shooting straight up onto the shooter's own head (e.g. TargetSystem fallback Target == Location)
		if (!Config.bFallbackToForwardWhenNoTarget || Config.MaxRange <= 0.0f
			|| static_cast<double>(Config.MaxRange) < static_cast<double>(Config.MinHorizontalDistance))
		{
			return false;
		}
		EffectiveTarget = StartPosition + HorizontalForward * static_cast<double>(Config.MaxRange);
	}

	const FVector FinalDelta = EffectiveTarget - StartPosition;
	const double FinalDistXY = FinalDelta.Size2D();
	const double DeltaZ = FinalDelta.Z;
	const double G = static_cast<double>(Config.Gravity);

	// Scale clearance with distance so point-blank arcs stay low and long-range arcs stay readable
	const double DesiredArcHeight = FMath::Clamp(
		FinalDistXY * static_cast<double>(Config.ArcHeightDistanceRatio),
		static_cast<double>(Config.MinArcHeight),
		static_cast<double>(Config.MaxArcHeight));

	// Apex always clears BOTH endpoints (handles uphill DeltaZ > 0 and downhill DeltaZ < 0)
	const double ApexZ = FMath::Max(StartPosition.Z, EffectiveTarget.Z) + FMath::Max(DesiredArcHeight, 1.0);
	const double HeightUp = ApexZ - StartPosition.Z;
	const double HeightDown = ApexZ - EffectiveTarget.Z;

	const double TimeUp = FMath::Sqrt((2.0 * HeightUp) / G);
	const double TimeDown = FMath::Sqrt((2.0 * HeightDown) / G);
	const double RawFlightTime = TimeUp + TimeDown;
	const double FlightTime = FMath::Clamp(
		RawFlightTime,
		static_cast<double>(Config.MinFlightTime),
		static_cast<double>(Config.MaxFlightTime));

	// Recompute V0.XY and V0.Z AFTER clamping T so P(T) still lands on EffectiveTarget
	const double Vx = FinalDelta.X / FlightTime;
	const double Vy = FinalDelta.Y / FlightTime;
	const double Vz = (DeltaZ + 0.5 * G * FlightTime * FlightTime) / FlightTime;
	const FVector LaunchVelocity(Vx, Vy, Vz);

	if (LaunchVelocity.ContainsNaN() || !FMath::IsFinite(FlightTime)
		|| LaunchVelocity.Size() > static_cast<double>(Config.MaxLaunchSpeed))
	{
		return false;
	}

	OutSolution.StartPosition = StartPosition;
	OutSolution.LaunchVelocity = LaunchVelocity;
	OutSolution.Gravity = Config.Gravity;
	OutSolution.FlightTime = static_cast<float>(FlightTime);
	return true;
}
