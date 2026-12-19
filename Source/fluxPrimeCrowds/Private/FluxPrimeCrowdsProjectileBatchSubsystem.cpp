#include "FluxPrimeCrowdsProjectileBatchSubsystem.h"

#include "Niagara/FluxPrimeCrowdsBallisticMath.h"
#include "Niagara/FluxPrimeCrowdsProjectileDamageHandler.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "NiagaraComponent.h"
#include "Framework/Core/FluxPrimePauseWorldSubsystem.h"
#include "NiagaraDataChannel.h"
#include "NiagaraDataChannelAccessor.h"
#include "NiagaraDataChannel_Global.h"
#include "NiagaraSystem.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "ProfilingDebugging/CountersTrace.h"

TRACE_DECLARE_INT_COUNTER(FluxProjectileBatchComponents, TEXT("FluxPrime/Projectile/LivePersistentComponents"));

struct FFluxPrimeProjectileNDCWriter : public FNDCWriterBase
{
	NDCVarWriter(FNiagaraPosition, Position);
	NDCVarWriter(FVector, Direction);
	NDCVarWriter(double, Damage);
	NDCVarWriter(int32, ShotId);
	NDCVarWriter(FQuat, Orientation);
	NDCVarWriter(FVector, LaunchVelocity);
	NDCVarWriter(double, Gravity);
	NDCVarWriter(double, FlightTime);
};

namespace FluxPrimeProjectileBatchLocal
{
	static const FName PositionVarName(TEXT("Position"));
	static const FName DirectionVarName(TEXT("Direction"));
	static const FName OrientationVarName(TEXT("Orientation"));
	static const FName DamageVarName(TEXT("Damage"));
	static const FName ShotIdVarName(TEXT("ShotId"));
	static const FName LaunchVelocityVarName(TEXT("LaunchVelocity"));
	static const FName GravityVarName(TEXT("Gravity"));
	static const FName FlightTimeVarName(TEXT("FlightTime"));
	static const FName CallbackParameterName(TEXT("User.ProjectileCallback"));

	bool HasSpawnSchema(const UNiagaraDataChannelAsset* Asset)
	{
		const UNiagaraDataChannel* Channel = IsValid(Asset) ? Asset->Get() : nullptr;
		// A component at the origin cannot consume records published into arbitrary islands.
		if (!IsValid(Channel) || !Channel->IsA<UNiagaraDataChannel_Global>())
		{
			return false;
		}

		const FNiagaraVariableBase Required[] = {
			{FNiagaraTypeDefinition::GetPositionDef(), PositionVarName},
			{FNiagaraDataChannelVariable::ToDataChannelType(FNiagaraTypeDefinition::GetVec3Def()), DirectionVarName},
			{FNiagaraDataChannelVariable::ToDataChannelType(FNiagaraTypeDefinition::GetFloatDef()), DamageVarName},
			{FNiagaraDataChannelVariable::ToDataChannelType(FNiagaraTypeDefinition::GetQuatDef()), OrientationVarName},
			{FNiagaraTypeDefinition::GetIntDef(), ShotIdVarName},
			{FNiagaraDataChannelVariable::ToDataChannelType(FNiagaraTypeDefinition::GetVec3Def()), LaunchVelocityVarName},
			{FNiagaraDataChannelVariable::ToDataChannelType(FNiagaraTypeDefinition::GetFloatDef()), GravityVarName},
			{FNiagaraDataChannelVariable::ToDataChannelType(FNiagaraTypeDefinition::GetFloatDef()), FlightTimeVarName}
		};
		for (const FNiagaraVariableBase& Expected : Required)
		{
			int32 Matches = 0;
			for (const FNiagaraDataChannelVariable& Variable : Channel->GetVariables())
			{
				if (Variable.GetName() == Expected.GetName())
				{
					if (Variable.GetType() != Expected.GetType())
					{
						return false;
					}
					++Matches;
				}
			}
			if (Matches != 1)
			{
				return false;
			}
		}
		return true;
	}
}

FFluxPrimeProjectileSpawnRecord UFluxPrimeCrowdsProjectileBatchSubsystem::MakeSpawnRecord(const FVector& Location,
	const FRotator& Rotation, float Damage, float HeightOffset, int32 ShotId,
	const FFluxPrimeProjectileLaunchSolution& Solution)
{
	FFluxPrimeProjectileSpawnRecord Record;
	Record.Position = Location + FVector::UpVector * HeightOffset;
	Record.Direction = FluxPrimeBallisticMath::MakeHorizontalForward(Rotation);
	Record.Orientation = FluxPrimeBallisticMath::MakeHorizontalOrientation(Rotation);
	Record.Damage = Damage;
	Record.ShotId = ShotId;
	Record.LaunchVelocity = Solution.LaunchVelocity;
	Record.Gravity = Solution.Gravity;
	Record.FlightTime = Solution.FlightTime;
	return Record;
}

FFluxPrimeProjectileSpawnRecord UFluxPrimeCrowdsProjectileBatchSubsystem::MakeSpawnRecord(const FVector& Location,
	const FRotator& Rotation, float Damage, float HeightOffset, int32 ShotId)
{
	FFluxPrimeProjectileLaunchSolution DefaultSolution;
	const FVector StartPosition = Location + FVector::UpVector * HeightOffset;
	const FFluxPrimeProjectileTrajectoryConfig DefaultConfig;
	FluxPrimeBallisticMath::SolveShot(StartPosition, Rotation, FVector::ZeroVector, false, DefaultConfig, DefaultSolution);
	return MakeSpawnRecord(Location, Rotation, Damage, HeightOffset, ShotId, DefaultSolution);
}

bool UFluxPrimeCrowdsProjectileBatchSubsystem::PreWarm(const FFluxPrimeProjectileBatchConfig& Config)
{
	check(IsInGameThread());
	UWorld* World = GetWorld();
	if (bShuttingDown || !IsValid(World) || World->bIsTearingDown || IsEngineExitRequested())
	{
		return false;
	}
	if (!IsValid(Config.System) || !IsValid(Config.SpawnChannel) || !IsValid(Config.SpawnChannel->Get()))
	{
		return false;
	}
	if (!Config.SpawnChannel->Get()->IsA<UNiagaraDataChannel_Global>())
	{
		return false;
	}

	UNiagaraSystem* SeparateMuzzle = Config.MuzzleSystem != Config.System ? Config.MuzzleSystem.Get() : nullptr;
	if (IsValid(BatchComponent) && (BatchComponent->GetAsset() != Config.System || ActiveChannel != Config.SpawnChannel
		|| (IsValid(MuzzleComponent) ? MuzzleComponent->GetAsset() : nullptr) != SeparateMuzzle
		|| Config.bVisibleToGPU != bActiveVisibleToGPU
		|| Config.bUseAnalyticSimulation != bActiveAnalyticSimulation))
	{
		return false;
	}

	EFluxPrimeProjectileRejection Rejection = EFluxPrimeProjectileRejection::None;
	return EnsureBatchComponent(Config, Rejection) && (Config.bUseAnalyticSimulation || IsValid(DamageHandler));
}

void UFluxPrimeCrowdsProjectileBatchSubsystem::BeginFrameBatch()
{
	check(IsInGameThread());
	if (FrameBatchDepth == 0)
	{
		if (UWorld* World = GetWorld(); IsValid(World) && !World->bIsTearingDown && !IsEngineExitRequested())
		{
			if (auto* Pause = World->GetSubsystem<UFluxPrimePauseWorldSubsystem>())
			{
				Pause->DrainPendingWork();
			}
		}
	}
	++FrameBatchDepth;
}

bool UFluxPrimeCrowdsProjectileBatchSubsystem::FlushPendingShots()
{
	check(IsInGameThread());
	if (FrameBatchDepth > 0)
	{
		--FrameBatchDepth;
	}
	if (FrameBatchDepth > 0)
	{
		return true;
	}
	if (PendingRecords.IsEmpty())
	{
		return true;
	}

	UWorld* World = GetWorld();
	if (bShuttingDown || !IsValid(World) || World->bIsTearingDown || IsEngineExitRequested())
	{
		CancelPendingShots(EFluxPrimeProjectileRejection::InvalidWorld);
		return false;
	}
	if (World->IsPaused())
	{
		CancelPendingShots(EFluxPrimeProjectileRejection::Paused);
		return false;
	}
	if (!IsValid(ActiveChannel) || (!bActiveAnalyticSimulation && !IsValid(DamageHandler)))
	{
		CancelPendingShots(EFluxPrimeProjectileRejection::WriterUnavailable);
		return false;
	}

	if (!PublishSpawnRecords(ActiveChannel, PendingRecords))
	{
		CancelPendingShots(EFluxPrimeProjectileRejection::WriterUnavailable);
		return false;
	}

	LastRejection = EFluxPrimeProjectileRejection::None;
	for (int32 Index = 0; Index < PendingRecords.Num(); ++Index)
	{
		FFluxPrimeCrowdsProjectileDiagnostics::RecordResult(EFluxPrimeProjectileRejection::None);
	}
	if (bActiveAnalyticSimulation)
	{
		if (!PendingInFlightProjectiles.IsEmpty())
		{
			InFlightProjectiles.Reserve(InFlightProjectiles.Num() + PendingInFlightProjectiles.Num());
			InFlightProjectiles.Append(PendingInFlightProjectiles);
			PendingInFlightProjectiles.Reset();
		}
	}
	else if (IsValid(DamageHandler))
	{
		DamageHandler->Initialize(World);
	}
	PendingRecords.Reset();
	return true;
}

bool UFluxPrimeCrowdsProjectileBatchSubsystem::SubmitShot(const FFluxPrimeProjectileBatchConfig& Config,
	const FFluxPrimeProjectileShot& Shot)
{
	check(IsInGameThread());
	TRACE_CPUPROFILER_EVENT_SCOPE(FluxPrime_Projectile_Submit);
	const auto Reject = [this](EFluxPrimeProjectileRejection Reason)
	{
		LastRejection = Reason;
		FFluxPrimeCrowdsProjectileDiagnostics::RecordResult(Reason);
		return false;
	};
	UWorld* World = GetWorld();
	if (bShuttingDown || !IsValid(World) || World->bIsTearingDown || IsEngineExitRequested()) return Reject(EFluxPrimeProjectileRejection::InvalidWorld);
	if (Shot.Location.ContainsNaN() || Shot.Rotation.ContainsNaN() || !FMath::IsFinite(Shot.Damage) || !FMath::IsFinite(Shot.HeightOffset)) return Reject(EFluxPrimeProjectileRejection::InvalidWorld);
	if (FrameBatchDepth == 0)
	{
		if (auto* Pause = World->GetSubsystem<UFluxPrimePauseWorldSubsystem>()) Pause->DrainPendingWork();
	}
	if (World->IsPaused()) return Reject(EFluxPrimeProjectileRejection::Paused);
	if (!IsValid(Config.System)) return Reject(EFluxPrimeProjectileRejection::MissingSystem);
	if (!IsValid(Config.SpawnChannel)) return Reject(EFluxPrimeProjectileRejection::MissingChannel);
	if (!IsValid(Config.SpawnChannel->Get())) return Reject(EFluxPrimeProjectileRejection::InvalidChannel);
	if (!Config.SpawnChannel->Get()->IsA<UNiagaraDataChannel_Global>()) return Reject(EFluxPrimeProjectileRejection::NonGlobalChannel);

	UNiagaraSystem* SeparateMuzzle = Config.MuzzleSystem != Config.System ? Config.MuzzleSystem.Get() : nullptr;
	if (IsValid(BatchComponent) && (BatchComponent->GetAsset() != Config.System || ActiveChannel != Config.SpawnChannel
		|| (IsValid(MuzzleComponent) ? MuzzleComponent->GetAsset() : nullptr) != SeparateMuzzle
		|| Config.bVisibleToGPU != bActiveVisibleToGPU
		|| Config.bUseAnalyticSimulation != bActiveAnalyticSimulation))
	{
		return Reject(EFluxPrimeProjectileRejection::ConfigurationConflict);
	}

	EFluxPrimeProjectileRejection EnsureRejection = EFluxPrimeProjectileRejection::None;
	if (!EnsureBatchComponent(Config, EnsureRejection) || (!Config.bUseAnalyticSimulation && !IsValid(DamageHandler)))
	{
		return Reject(EnsureRejection != EFluxPrimeProjectileRejection::None
			? EnsureRejection
			: EFluxPrimeProjectileRejection::ComponentUnavailable);
	}

	const FVector StartPosition = Shot.Location + FVector::UpVector * Shot.HeightOffset;
	FFluxPrimeProjectileLaunchSolution Solution;
	if (!FluxPrimeBallisticMath::SolveShot(StartPosition, Shot.Rotation, Shot.TargetLocation,
		Shot.bHasTargetLocation, Shot.Trajectory, Solution))
	{
		return Reject(EFluxPrimeProjectileRejection::InvalidWorld);
	}

	const int32 ReservedShotId = NextShotId;
	if (Config.bUseAnalyticSimulation)
	{
		if (Config.MaxInFlightShots <= 0
			|| InFlightProjectiles.Num() + PendingInFlightProjectiles.Num() >= Config.MaxInFlightShots)
		{
			return Reject(EFluxPrimeProjectileRejection::CapacityExceeded);
		}
	}
	else if (!DamageHandler->ReserveShot(ReservedShotId, Config.ReservationLifetimeSeconds, Config.MaxInFlightShots))
	{
		NextShotId = NextShotId == MAX_int32 ? 0 : NextShotId + 1;
		return Reject(EFluxPrimeProjectileRejection::CapacityExceeded);
	}

	const FFluxPrimeProjectileSpawnRecord Record = MakeSpawnRecord(
		Shot.Location, Shot.Rotation, Shot.Damage, Shot.HeightOffset, ReservedShotId, Solution);

	auto BuildInFlight = [&]() -> FFluxPrimeInFlightProjectile
	{
		FFluxPrimeInFlightProjectile Projectile;
		Projectile.StartPosition = Solution.StartPosition;
		Projectile.LaunchVelocity = Solution.LaunchVelocity;
		Projectile.Gravity = Solution.Gravity;
		Projectile.FlightTime = Solution.FlightTime;
		Projectile.ElapsedTime = 0.0f;
		Projectile.HitRadius = FMath::IsFinite(Shot.Trajectory.HitRadius)
			? FMath::Max(Shot.Trajectory.HitRadius, 0.1f)
			: 25.0f;
		Projectile.Damage = Shot.Damage;
		Projectile.ShotId = ReservedShotId;
		Projectile.CollisionChannel = Shot.Trajectory.CollisionChannel;
		return Projectile;
	};

	if (FrameBatchDepth > 0)
	{
		PendingRecords.Add(Record);
		if (Config.bUseAnalyticSimulation)
		{
			PendingInFlightProjectiles.Add(BuildInFlight());
		}
		NextShotId = NextShotId == MAX_int32 ? 0 : NextShotId + 1;
		return true;
	}

	if (!PublishSpawnRecords(Config.SpawnChannel, MakeArrayView(&Record, 1)))
	{
		if (!Config.bUseAnalyticSimulation && IsValid(DamageHandler))
		{
			DamageHandler->CancelShot(ReservedShotId);
		}
		return Reject(EFluxPrimeProjectileRejection::WriterUnavailable);
	}
	if (Config.bUseAnalyticSimulation)
	{
		InFlightProjectiles.Add(BuildInFlight());
	}
	else if (IsValid(DamageHandler))
	{
		DamageHandler->Initialize(World);
	}
	LastRejection = EFluxPrimeProjectileRejection::None;
	FFluxPrimeCrowdsProjectileDiagnostics::RecordResult(LastRejection);
	NextShotId = NextShotId == MAX_int32 ? 0 : NextShotId + 1;
	return true;
}

void UFluxPrimeCrowdsProjectileBatchSubsystem::StepInFlightProjectiles(float DeltaTime)
{
	check(IsInGameThread());
	UWorld* World = GetWorld();
	if (bShuttingDown || DeltaTime <= 0.0f || !FMath::IsFinite(DeltaTime)
		|| !IsValid(World) || World->bIsTearingDown || IsEngineExitRequested()
		|| UFluxPrimePauseWorldSubsystem::IsWorldPaused(World))
	{
		return;
	}

	if (InFlightProjectiles.IsEmpty())
	{
		return;
	}

	TRACE_CPUPROFILER_EVENT_SCOPE(FluxPrime_Projectile_StepAnalytic);

	const bool bApplyHits = (World->GetNetMode() != NM_Client);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(FluxPrimeAnalyticProjectileSweep), false);
	FHitResult Hit;

	for (int32 Index = InFlightProjectiles.Num() - 1; Index >= 0; --Index)
	{
		FFluxPrimeInFlightProjectile& Proj = InFlightProjectiles[Index];
		const FVector PrevPos = FluxPrimeBallisticMath::EvaluatePosition(
			Proj.StartPosition, Proj.LaunchVelocity, Proj.Gravity, Proj.ElapsedTime);
		const float NextTime = FMath::Min(Proj.ElapsedTime + DeltaTime, Proj.FlightTime);
		const FVector NextPos = FluxPrimeBallisticMath::EvaluatePosition(
			Proj.StartPosition, Proj.LaunchVelocity, Proj.Gravity, NextTime);
		Proj.ElapsedTime = NextTime;

		if (bApplyHits)
		{
			const float SweepRadius = FMath::Max(Proj.HitRadius, 0.1f);
			const bool bHit = World->SweepSingleByChannel(
				Hit,
				PrevPos,
				NextPos,
				FQuat::Identity,
				Proj.CollisionChannel,
				FCollisionShape::MakeSphere(SweepRadius),
				Params);

			if (bHit)
			{
				if (AActor* HitActor = Hit.GetActor(); IsValid(HitActor))
				{
					FFluxPrimeCrowdsProjectileDiagnostics::RecordDamage();
					UGameplayStatics::ApplyDamage(HitActor, Proj.Damage, nullptr, nullptr, nullptr);
				}
				if (bShuttingDown || !IsValid(World) || !InFlightProjectiles.IsValidIndex(Index))
				{
					return;
				}
				InFlightProjectiles.RemoveAtSwap(Index, EAllowShrinking::No);
				continue;
			}
		}

		if (NextTime >= Proj.FlightTime)
		{
			InFlightProjectiles.RemoveAtSwap(Index, EAllowShrinking::No);
		}
	}
}

void UFluxPrimeCrowdsProjectileBatchSubsystem::ShutdownBatch()
{
	check(IsInGameThread());
	if (IsValid(DamageHandler))
	{
		for (const FFluxPrimeProjectileSpawnRecord& Record : PendingRecords)
		{
			DamageHandler->CancelShot(Record.ShotId);
		}
	}
	PendingRecords.Reset();
	PendingInFlightProjectiles.Reset();
	InFlightProjectiles.Reset();
	FrameBatchDepth = 0;

	if (auto* Pause = GetWorld() ? GetWorld()->GetSubsystem<UFluxPrimePauseWorldSubsystem>() : nullptr)
	{
		Pause->UnregisterNiagaraComponent(BatchComponent);
		Pause->UnregisterNiagaraComponent(MuzzleComponent);
	}
	if (IsValid(BatchComponent))
	{
		TRACE_COUNTER_DECREMENT(FluxProjectileBatchComponents);
		BatchComponent->DestroyComponent();
	}
	if (IsValid(MuzzleComponent))
	{
		TRACE_COUNTER_DECREMENT(FluxProjectileBatchComponents);
		MuzzleComponent->DestroyComponent();
	}
	MuzzleComponent = nullptr;
	BatchComponent = nullptr;
	if (DamageHandler) DamageHandler->Shutdown();
	DamageHandler = nullptr;
	ActiveChannel = nullptr;
	bActiveChannelSchemaValid = false;
	bActiveVisibleToGPU = false;
	bActiveAnalyticSimulation = true;
	BatchWriter.Reset();
}

void UFluxPrimeCrowdsProjectileBatchSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Collection.InitializeDependency<UFluxPrimePauseWorldSubsystem>();
	Super::Initialize(Collection);
}

void UFluxPrimeCrowdsProjectileBatchSubsystem::Deinitialize()
{
	bShuttingDown = true;
	ShutdownBatch();
	Super::Deinitialize();
}

TStatId UFluxPrimeCrowdsProjectileBatchSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UFluxPrimeCrowdsProjectileBatchSubsystem, STATGROUP_Tickables);
}

bool UFluxPrimeCrowdsProjectileBatchSubsystem::IsTickable() const
{
	return !IsTemplate() && !bShuttingDown && !InFlightProjectiles.IsEmpty()
		&& IsValid(GetWorld()) && !GetWorld()->bIsTearingDown;
}

bool UFluxPrimeCrowdsProjectileBatchSubsystem::EnsureBatchComponent(const FFluxPrimeProjectileBatchConfig& Config,
	EFluxPrimeProjectileRejection& OutRejection)
{
	OutRejection = EFluxPrimeProjectileRejection::None;

	if (ActiveChannel != Config.SpawnChannel || !bActiveChannelSchemaValid)
	{
		if (!FluxPrimeProjectileBatchLocal::HasSpawnSchema(Config.SpawnChannel))
		{
			OutRejection = EFluxPrimeProjectileRejection::InvalidSchema;
			return false;
		}
		bActiveChannelSchemaValid = true;
	}

	if (IsValid(BatchComponent) && BatchComponent->IsRegistered()
		&& (!IsValid(MuzzleComponent) || MuzzleComponent->IsRegistered()))
	{
		// Completed instances cannot consume another record. Never reset a running instance's live particles.
		if (BatchComponent->IsComplete())
		{
			if (auto* Pause = GetWorld()->GetSubsystem<UFluxPrimePauseWorldSubsystem>()) Pause->RegisterNiagaraComponent(BatchComponent);
			BatchComponent->Activate(true);
		}
		if (IsValid(MuzzleComponent) && MuzzleComponent->IsComplete())
		{
			if (auto* Pause = GetWorld()->GetSubsystem<UFluxPrimePauseWorldSubsystem>()) Pause->RegisterNiagaraComponent(MuzzleComponent);
			MuzzleComponent->Activate(true);
		}
		return true;
	}

	// An unregistered or half-torn component cannot be reused; rebuild it from scratch.
	if (IsValid(BatchComponent) || IsValid(MuzzleComponent))
	{
		const int32 PreservedBatchDepth = FrameBatchDepth;
		ShutdownBatch();
		FrameBatchDepth = PreservedBatchDepth;
		bActiveChannelSchemaValid = true;
	}

	UWorld* World = GetWorld();
	BatchComponent = NewObject<UNiagaraComponent>(World, NAME_None, RF_Transient);
	TRACE_COUNTER_INCREMENT(FluxProjectileBatchComponents);
	BatchComponent->SetAsset(Config.System);
	BatchComponent->SetAutoDestroy(false);
	BatchComponent->SetAutoActivate(false);
	BatchComponent->RegisterComponentWithWorld(World);
	if (!BatchComponent->IsRegistered())
	{
		ShutdownBatch();
		OutRejection = EFluxPrimeProjectileRejection::ComponentUnavailable;
		return false;
	}

	ActiveChannel = Config.SpawnChannel;
	bActiveChannelSchemaValid = true;
	bActiveVisibleToGPU = Config.bVisibleToGPU;
	bActiveAnalyticSimulation = Config.bUseAnalyticSimulation;
	if (!Config.bUseAnalyticSimulation)
	{
		DamageHandler = NewObject<UFluxPrimeCrowdsProjectileDamageHandler>(this);
		DamageHandler->Initialize(World);
		BatchComponent->SetVariableObject(FluxPrimeProjectileBatchLocal::CallbackParameterName, DamageHandler);
	}
	if (auto* Pause = World->GetSubsystem<UFluxPrimePauseWorldSubsystem>()) Pause->RegisterNiagaraComponent(BatchComponent);
	BatchComponent->Activate(true);
	if (IsValid(Config.MuzzleSystem) && Config.MuzzleSystem != Config.System)
	{
		MuzzleComponent = NewObject<UNiagaraComponent>(World, NAME_None, RF_Transient);
		TRACE_COUNTER_INCREMENT(FluxProjectileBatchComponents);
		MuzzleComponent->SetAsset(Config.MuzzleSystem);
		MuzzleComponent->SetAutoDestroy(false);
		MuzzleComponent->SetAutoActivate(false);
		MuzzleComponent->RegisterComponentWithWorld(World);
		if (!MuzzleComponent->IsRegistered())
		{
			ShutdownBatch();
			OutRejection = EFluxPrimeProjectileRejection::ComponentUnavailable;
			return false;
		}
		if (auto* Pause = World->GetSubsystem<UFluxPrimePauseWorldSubsystem>()) Pause->RegisterNiagaraComponent(MuzzleComponent);
		MuzzleComponent->Activate(true);
	}
	return true;
}

bool UFluxPrimeCrowdsProjectileBatchSubsystem::PublishSpawnRecords(const UNiagaraDataChannelAsset* Channel,
	TConstArrayView<FFluxPrimeProjectileSpawnRecord> Records)
{
	if (Records.IsEmpty())
	{
		return true;
	}

	TRACE_CPUPROFILER_EVENT_SCOPE(FluxPrime_Projectile_NDCWrite);
	FFluxPrimeCrowdsProjectileDiagnostics::RecordWrite(false);

#if WITH_DEV_AUTOMATION_TESTS
	if (bForceNextWriteFailureForTests)
	{
		bForceNextWriteFailureForTests = false;
		return false;
	}
#endif

	if (!IsValid(Channel) || !IsValid(Channel->Get()))
	{
		return false;
	}

	if (!BatchWriter.IsValid())
	{
		BatchWriter = MakeShared<FFluxPrimeProjectileNDCWriter>();
		BatchWriter->DebugSource = TEXT("FluxPrimeProjectileBatch");
	}

	FNDCScopedWriter<FFluxPrimeProjectileNDCWriter> ScopedWriter(*BatchWriter);
	const FNiagaraDataChannelSearchParameters SearchParameters(Records[0].Position);
	if (!ScopedWriter->BeginWrite(GetWorld(), Channel->Get(), SearchParameters, Records.Num(), false, true, bActiveVisibleToGPU))
	{
		return false;
	}

	for (int32 Index = 0; Index < Records.Num(); ++Index)
	{
		const FFluxPrimeProjectileSpawnRecord& Record = Records[Index];
		ScopedWriter->WritePosition(Index, Record.Position);
		ScopedWriter->WriteDirection(Index, Record.Direction);
		ScopedWriter->WriteDamage(Index, static_cast<double>(Record.Damage));
		ScopedWriter->WriteShotId(Index, Record.ShotId);
		ScopedWriter->WriteOrientation(Index, Record.Orientation);
		ScopedWriter->WriteLaunchVelocity(Index, Record.LaunchVelocity);
		ScopedWriter->WriteGravity(Index, static_cast<double>(Record.Gravity));
		ScopedWriter->WriteFlightTime(Index, static_cast<double>(Record.FlightTime));
		FFluxPrimeCrowdsProjectileDiagnostics::RecordWrite(true);
	}
	return true;
}

void UFluxPrimeCrowdsProjectileBatchSubsystem::CancelPendingShots(EFluxPrimeProjectileRejection Reason)
{
	LastRejection = Reason;
	for (const FFluxPrimeProjectileSpawnRecord& Record : PendingRecords)
	{
		if (!bActiveAnalyticSimulation && IsValid(DamageHandler))
		{
			DamageHandler->CancelShot(Record.ShotId);
		}
		FFluxPrimeCrowdsProjectileDiagnostics::RecordResult(Reason);
	}
	PendingRecords.Reset();
	PendingInFlightProjectiles.Reset();
}
