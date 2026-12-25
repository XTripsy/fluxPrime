#include "Misc/AutomationTest.h"
#include <limits>

#if WITH_DEV_AUTOMATION_TESTS
#include "FluxPrimeCrowdsProjectileBatchSubsystem.h"
#include "FluxPrimeCrowdsVFXSubsystem.h"
#include "Niagara/FluxPrimeCrowdsBallisticMath.h"
#include "Niagara/FluxPrimeCrowdsProjectileDamageHandler.h"
#include "Niagara/FluxPrimeCrowdsProjectileTypes.h"
#include "Systems/Ability/FluxPrimeCrowdsProjectileAbility.h"
#include "Systems/FluxPrimeCrowdsAbilitySystem.h"
#include "Tests/FluxPrimeCrowdsProjectileTestTarget.h"

#include "Components/BoxComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/WorldSettings.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperBool.h"
#include "Misc/App.h"
#include "Misc/ScopeExit.h"
#include "NativeGameplayTags.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"
#include "NiagaraDataChannel.h"
#include "NiagaraDataChannel_Global.h"
#include "NiagaraDataChannel_Islands.h"
#include "NiagaraDataChannelCommon.h"
#include "NiagaraDataChannelHandler.h"
#include "UObject/UnrealType.h"
#include "UObject/UObjectIterator.h"

namespace
{
UWorld* FindProjectileBatchEditorWorld()
{
	for (const FWorldContext& Context : GEngine->GetWorldContexts())
	{
		if (Context.WorldType == EWorldType::Editor && Context.World() != nullptr)
		{
			return Context.World();
		}
	}
	return nullptr;
}

int32 CountProjectileBatchComponents(UWorld* World, UNiagaraSystem* Asset)
{
	int32 Count = 0;
	for (TObjectIterator<UNiagaraComponent> It; It; ++It)
	{
		if (!IsValid(*It))
		{
			continue;
		}

		if (It->GetWorld() == World && It->GetAsset() == Asset)
		{
			++Count;
		}
	}
	return Count;
}

UNiagaraDataChannelAsset* MakeProjectileTestChannel(bool bWrongSchema = false, bool bIslands = false, bool bLegacyFiveVar = false)
{
	UNiagaraDataChannelAsset* Asset = NewObject<UNiagaraDataChannelAsset>();
	UNiagaraDataChannel* Channel = bIslands
		? static_cast<UNiagaraDataChannel*>(NewObject<UNiagaraDataChannel_Islands>(Asset))
		: NewObject<UNiagaraDataChannel_Global>(Asset);
	FindFieldChecked<FObjectPropertyBase>(Asset->GetClass(), TEXT("DataChannel"))->SetObjectPropertyValue_InContainer(Asset, Channel);
	FArrayProperty* Property = FindFieldChecked<FArrayProperty>(UNiagaraDataChannel::StaticClass(), TEXT("ChannelVariables"));
	TArray<FNiagaraDataChannelVariable>& Variables = *Property->ContainerPtrToValuePtr<TArray<FNiagaraDataChannelVariable>>(Channel);
	const auto AddVariable = [&Variables](FName Name, const FNiagaraTypeDefinition& Type)
	{
		FNiagaraDataChannelVariable& Variable = Variables.AddDefaulted_GetRef();
		Variable.SetName(Name);
		Variable.SetType(FNiagaraDataChannelVariable::ToDataChannelType(Type));
	};
	AddVariable(TEXT("Position"), bWrongSchema ? FNiagaraTypeDefinition::GetVec3Def() : FNiagaraTypeDefinition::GetPositionDef());
	AddVariable(TEXT("Direction"), FNiagaraTypeDefinition::GetVec3Def());
	AddVariable(TEXT("Orientation"), FNiagaraTypeDefinition::GetQuatDef());
	AddVariable(TEXT("Damage"), FNiagaraTypeDefinition::GetFloatDef());
	AddVariable(TEXT("ShotId"), FNiagaraTypeDefinition::GetIntDef());
	if (!bLegacyFiveVar)
	{
		AddVariable(TEXT("LaunchVelocity"), FNiagaraTypeDefinition::GetVec3Def());
		AddVariable(TEXT("Gravity"), FNiagaraTypeDefinition::GetFloatDef());
		AddVariable(TEXT("FlightTime"), FNiagaraTypeDefinition::GetFloatDef());
	}
	Channel->GetLayoutInfo();
	return Asset;
}

UNiagaraSystem* LoadProjectileBatchTestSystem()
{
	return LoadObject<UNiagaraSystem>(nullptr, TEXT("/Game/N_DummyDead.N_DummyDead"));
}

UNiagaraDataChannelAsset* MakeWarningTestChannel(bool bIncludeNormal = true, bool bWrongPosition = false)
{
	UNiagaraDataChannelAsset* Asset = NewObject<UNiagaraDataChannelAsset>();
	UNiagaraDataChannel* Channel = NewObject<UNiagaraDataChannel_Global>(Asset);
	FindFieldChecked<FObjectPropertyBase>(Asset->GetClass(), TEXT("DataChannel"))->SetObjectPropertyValue_InContainer(Asset, Channel);
	FArrayProperty* Property = FindFieldChecked<FArrayProperty>(UNiagaraDataChannel::StaticClass(), TEXT("ChannelVariables"));
	auto& Variables = *Property->ContainerPtrToValuePtr<TArray<FNiagaraDataChannelVariable>>(Channel);
	const auto Add = [&Variables](FName Name, const FNiagaraTypeDefinition& Type)
	{
		FNiagaraDataChannelVariable& Variable = Variables.AddDefaulted_GetRef();
		Variable.SetName(Name);
		Variable.SetType(FNiagaraDataChannelVariable::ToDataChannelType(Type));
	};
	Add(TEXT("Position"), bWrongPosition ? FNiagaraTypeDefinition::GetVec3Def() : FNiagaraTypeDefinition::GetPositionDef());
	Add(TEXT("Radius"), FNiagaraTypeDefinition::GetFloatDef());
	Add(TEXT("FlightTime"), FNiagaraTypeDefinition::GetFloatDef());
	if (bIncludeNormal) Add(TEXT("Normal"), FNiagaraTypeDefinition::GetVec3Def());
	return Asset;
}

UNiagaraDataChannelAsset* MakeAbilityVFXTestChannel(bool bImpact)
{
	UNiagaraDataChannelAsset* Asset = NewObject<UNiagaraDataChannelAsset>();
	auto* Channel = NewObject<UNiagaraDataChannel_Global>(Asset);
	FindFieldChecked<FObjectPropertyBase>(Asset->GetClass(), TEXT("DataChannel"))->SetObjectPropertyValue_InContainer(Asset, Channel);
	FindFieldChecked<FBoolProperty>(Channel->GetClass(), TEXT("bKeepPreviousFrameData"))->SetPropertyValue_InContainer(Channel, false);
	FindFieldChecked<FBoolProperty>(Channel->GetClass(), TEXT("bEnforceTickGroupReadWriteOrder"))->SetPropertyValue_InContainer(Channel, true);
	FindFieldChecked<FByteProperty>(Channel->GetClass(), TEXT("FinalWriteTickGroup"))->SetPropertyValue_InContainer(Channel, TG_PostUpdateWork);
	auto& Variables = *FindFieldChecked<FArrayProperty>(Channel->GetClass(), TEXT("ChannelVariables"))
		->ContainerPtrToValuePtr<TArray<FNiagaraDataChannelVariable>>(Channel);
	const auto Add = [&Variables](FName Name, const FNiagaraTypeDefinition& Type)
	{
		auto& Variable = Variables.AddDefaulted_GetRef();
		Variable.SetName(Name);
		Variable.SetType(FNiagaraDataChannelVariable::ToDataChannelType(Type));
	};
	Add(TEXT("Position"), FNiagaraTypeDefinition::GetPositionDef());
	Add(bImpact ? TEXT("Normal") : TEXT("Direction"), FNiagaraTypeDefinition::GetVec3Def());
	if (bImpact) Add(TEXT("HitType"), FNiagaraTypeDefinition::GetIntDef());
	return Asset;
}

void AddAbilityTestBlockingBox(AActor* Actor, const FVector& Center, const FVector& Extent, ECollisionChannel ObjectType)
{
	auto* Box = NewObject<UBoxComponent>(Actor);
	Actor->SetRootComponent(Box);
	Box->SetBoxExtent(Extent);
	Box->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	Box->SetCollisionObjectType(ObjectType);
	Box->SetCollisionResponseToAllChannels(ECR_Ignore);
	Box->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
	Box->SetWorldLocation(Center);
	Box->RegisterComponent();
}

FFluxPrimeProjectileBatchConfig MakeWarningTestConfig(UNiagaraSystem* ProjectileSystem)
{
	FFluxPrimeProjectileBatchConfig Config;
	Config.System = ProjectileSystem;
	Config.SpawnChannel = MakeProjectileTestChannel();
	Config.bSpawnLandingWarning = true;
	Config.WarningVFXSystem = NewObject<UNiagaraSystem>();
	Config.WarningVFXDataChannel = MakeWarningTestChannel();
	return Config;
}

FFluxPrimeProjectileShot MakeWarningTestShot()
{
	FFluxPrimeProjectileShot Shot;
	Shot.Location = FVector(12000.0, 12000.0, 100.0);
	Shot.HeightOffset = 75.0f;
	Shot.TargetLocation = Shot.Location + FVector(1200.0, 0.0, 50.0);
	Shot.bHasTargetLocation = true;
	Shot.Trajectory.Mode = EFluxPrimeProjectileTrajectoryMode::BallisticArc;
	Shot.Trajectory.MaxFlightTime = 0.85f;
	Shot.Trajectory.HitRadius = 37.0f;
	return Shot;
}

FFluxPrimeProjectileParticleData MakeProjectileTestParticle(const FVector& Position, float Damage, int32 ShotId)
{
	FFluxPrimeProjectileParticleData Particle;
	Particle.Position = Position;
	Particle.Velocity = FVector::ZeroVector;
	Particle.Size = 1.0f;
	Particle.Damage = Damage;
	Particle.ShotId = ShotId;
	return Particle;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeProjectileSpawnRecordTest, "FluxPrime.Medium.ProjectileBatch.SpawnRecord",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeProjectileSpawnRecordTest::RunTest(const FString& Parameters)
{
	FFluxPrimeProjectileTrajectoryConfig ArcConfig;
	ArcConfig.Mode = EFluxPrimeProjectileTrajectoryMode::BallisticArc;

	const FVector Start = FVector(100.0, 200.0, 75.0);
	const FVector Target = FVector(100.0, 1200.0, 375.0);
	FFluxPrimeProjectileLaunchSolution Solution;
	TestTrue(TEXT("Ballistic solution succeeds"),
		FluxPrimeBallisticMath::SolveShot(Start, FRotator(35.0, 90.0, 0.0), Target, true, ArcConfig, Solution));

	const FFluxPrimeProjectileSpawnRecord Record = UFluxPrimeCrowdsProjectileBatchSubsystem::MakeSpawnRecord(
		FVector(100.0, 200.0, 0.0), FRotator(35.0, 90.0, 0.0), 42.0f, 75.0f, 3, Solution);

	TestTrue(TEXT("Spawn position applies the trace height offset on top of the muzzle location"),
		Record.Position.Equals(FVector(100.0, 200.0, 75.0), 0.01));
	TestTrue(TEXT("Spawn direction stays horizontal (Yaw-only) despite pitched muzzle"),
		Record.Direction.Equals(FVector(0.0, 1.0, 0.0), 0.001));
	TestEqual(TEXT("Spawn record carries the shot damage"), Record.Damage, 42.0f);
	TestEqual(TEXT("Spawn record carries the shot id"), Record.ShotId, 3);
	TestTrue(TEXT("Spawn record carries solved LaunchVelocity"), Record.LaunchVelocity.Equals(Solution.LaunchVelocity, 0.01));
	TestEqual(TEXT("Spawn record carries solved Gravity"), Record.Gravity, Solution.Gravity);
	TestEqual(TEXT("Spawn record carries solved FlightTime"), Record.FlightTime, Solution.FlightTime);

	const FRotator RolledRotation(21.0, 53.0, 87.0);
	const FFluxPrimeProjectileSpawnRecord Rolled = UFluxPrimeCrowdsProjectileBatchSubsystem::MakeSpawnRecord(
		FVector::ZeroVector, RolledRotation, 42.0f, 75.0f, 3, Solution);
	const FRotator ExpectedHorizontal(0.0, 53.0, 87.0);
	TestTrue(TEXT("Muzzle orientation zeros pitch while retaining yaw and roll"),
		Rolled.Orientation.Equals(ExpectedHorizontal.Quaternion(), 0.0001));
	TestTrue(TEXT("Muzzle local up retains roll on horizontal frame"),
		Rolled.Orientation.RotateVector(FVector::UpVector).Equals(ExpectedHorizontal.RotateVector(FVector::UpVector), 0.0001));
	TestTrue(TEXT("Rolled muzzle direction remains horizontal"), FMath::IsNearlyZero(Rolled.Direction.Z, 0.0001));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeProjectileSingleComponentTest, "FluxPrime.Medium.ProjectileBatch.SingleComponent",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeProjectileSingleComponentTest::RunTest(const FString& Parameters)
{
	UWorld* World = FindProjectileBatchEditorWorld();
	if (World == nullptr)
	{
		AddError(TEXT("No editor world available for the projectile batch test."));
		return false;
	}

	UNiagaraSystem* BatchSystem = LoadProjectileBatchTestSystem();
	if (BatchSystem == nullptr)
	{
		AddError(TEXT("Unable to load /Game/N_DummyDead for the projectile batch test."));
		return false;
	}

	UFluxPrimeCrowdsProjectileBatchSubsystem* Subsystem = NewObject<UFluxPrimeCrowdsProjectileBatchSubsystem>(World);
	if (Subsystem == nullptr)
	{
		AddError(TEXT("Projectile batch subsystem was not created for the editor world."));
		return false;
	}

	Subsystem->ShutdownBatch();
	const int32 ComponentsBefore = CountProjectileBatchComponents(World, BatchSystem);

	FFluxPrimeProjectileBatchConfig Config;
	Config.System = BatchSystem;
	TestFalse(TEXT("bVisibleToGPU defaults to false"), Config.bVisibleToGPU);
	const auto Before = FFluxPrimeCrowdsProjectileDiagnostics::Get();
	TestFalse(TEXT("Missing channel rejects the shot"), Subsystem->SubmitShot(Config, {}));
	TestNull(TEXT("Missing channel creates no component"), Subsystem->GetBatchComponent());
	TestEqual(TEXT("Missing channel reason"), Subsystem->GetLastRejection(), EFluxPrimeProjectileRejection::MissingChannel);
	Config.SpawnChannel = NewObject<UNiagaraDataChannelAsset>();
	TestFalse(TEXT("Empty channel asset rejects the shot"), Subsystem->SubmitShot(Config, {}));
	Config.SpawnChannel = MakeProjectileTestChannel(true);
	TestFalse(TEXT("Vector Position is not a position schema"), Subsystem->SubmitShot(Config, {}));
	Config.SpawnChannel = MakeProjectileTestChannel(false, false, true);
	TestFalse(TEXT("Legacy 5-var NDC is rejected by 8-var schema"), Subsystem->SubmitShot(Config, {}));
	TestEqual(TEXT("Legacy 5-var NDC reports InvalidSchema"), Subsystem->GetLastRejection(), EFluxPrimeProjectileRejection::InvalidSchema);
	Config.SpawnChannel = MakeProjectileTestChannel(false, true);
	TestFalse(TEXT("Island channels cannot serve the origin batch"), Subsystem->SubmitShot(Config, {}));
	TestNull(TEXT("Invalid channels create no component"), Subsystem->GetBatchComponent());
	Config.SpawnChannel = MakeProjectileTestChannel();

	for (int32 Index = 0; Index < 50; ++Index)
	{
		FFluxPrimeProjectileShot Shot;
		Shot.Location = FVector(1000.0 + Index * 10.0, 2000.0, 300.0);
		Shot.Rotation = FRotator(21.0, Index * 3.0, 87.0);
		Shot.Damage = 10.0f;
		Shot.HeightOffset = 75.0f;
		TestTrue(TEXT("Valid global channel accepts shot"), Subsystem->SubmitShot(Config, Shot));
	}

	TestEqual(TEXT("Fifty shots share exactly one persistent Niagara component"),
		CountProjectileBatchComponents(World, BatchSystem) - ComponentsBefore, 1);
	TestNotNull(TEXT("The batch subsystem exposes the persistent component"), Subsystem->GetBatchComponent());

	UNiagaraComponent* OriginalComponent = Subsystem->GetBatchComponent();

	FFluxPrimeProjectileBatchConfig Incompatible = Config;
	Incompatible.SpawnChannel = MakeProjectileTestChannel();
	TestFalse(TEXT("Changing channels rejects rather than killing in-flight shots"), Subsystem->SubmitShot(Incompatible, {}));
	Incompatible = Config;
	Incompatible.System = NewObject<UNiagaraSystem>();
	TestFalse(TEXT("Changing systems rejects rather than killing in-flight shots"), Subsystem->SubmitShot(Incompatible, {}));
	TestEqual(TEXT("Rejected configuration preserves component identity"), Subsystem->GetBatchComponent(), OriginalComponent);
	const auto After = FFluxPrimeCrowdsProjectileDiagnostics::Get();
	TestEqual(TEXT("Submitted includes all attempts"), After.Submitted - Before.Submitted, uint64(57));
	TestEqual(TEXT("Accepted only counts published shots"), After.Accepted - Before.Accepted, uint64(50));
	TestEqual(TEXT("Fallback counts all seven rejections"), After.Fallback - Before.Fallback, uint64(7));
	TestEqual(TEXT("Immediate write attempts"), After.Writes - Before.Writes, uint64(50));
	TestEqual(TEXT("Published is not consumed"), After.Published - Before.Published, uint64(50));
	for (const auto Reason : {EFluxPrimeProjectileRejection::MissingChannel, EFluxPrimeProjectileRejection::InvalidChannel,
		EFluxPrimeProjectileRejection::NonGlobalChannel})
	{
		const uint8 Index = static_cast<uint8>(Reason);
		TestEqual(FFluxPrimeCrowdsProjectileDiagnostics::ReasonName(Reason), After.Rejections[Index] - Before.Rejections[Index], uint64(1));
	}
	TestEqual(TEXT("InvalidSchema counted both wrong-type and legacy 5-var NDCs"),
		After.Rejections[static_cast<uint8>(EFluxPrimeProjectileRejection::InvalidSchema)]
		- Before.Rejections[static_cast<uint8>(EFluxPrimeProjectileRejection::InvalidSchema)], uint64(2));
	TestEqual(TEXT("Config conflict reason"), Subsystem->GetLastRejection(), EFluxPrimeProjectileRejection::ConfigurationConflict);

	UNiagaraDataChannelHandler* ChannelHandler = UNiagaraDataChannelLibrary::GetNiagaraDataChannel(World, Config.SpawnChannel);
	if (TestNotNull(TEXT("Real global channel handler exists"), ChannelHandler))
	{
		FNiagaraDataChannelDataPtr Data = ChannelHandler->FindData(FNiagaraDataChannelSearchParameters(), ENiagaraResourceAccess::ReadOnly);
		if (TestTrue(TEXT("Global channel data exists"), Data.IsValid()))
		{
			Data->ConsumePublishRequests(ChannelHandler, TG_PostUpdateWork);
			FNiagaraDataBufferRef Buffer = Data->GetCPUData(false);
			if (TestTrue(TEXT("CPU publication buffer exists"), Buffer != nullptr))
			{
				TestEqual(TEXT("All fifty shots published to Niagara CPU"), Buffer->GetNumInstances(), uint32(50));
				const FNiagaraDataSetCompiledData& Layout = Config.SpawnChannel->Get()->GetLayoutInfo()->GetDataSetCompiledData();
				const auto* Position = Layout.FindVariableLayoutInfo({FNiagaraTypeDefinition::GetPositionDef(), TEXT("Position")});
				const auto* Direction = Layout.FindVariableLayoutInfo({FNiagaraTypeDefinition::GetVec3Def(), TEXT("Direction")});
				const auto* Damage = Layout.FindVariableLayoutInfo({FNiagaraTypeDefinition::GetFloatDef(), TEXT("Damage")});
				const auto* ShotId = Layout.FindVariableLayoutInfo({FNiagaraTypeDefinition::GetIntDef(), TEXT("ShotId")});
				const auto* Orientation = Layout.FindVariableLayoutInfo({FNiagaraTypeDefinition::GetQuatDef(), TEXT("Orientation")});
				const auto* LaunchVelocity = Layout.FindVariableLayoutInfo({FNiagaraTypeDefinition::GetVec3Def(), TEXT("LaunchVelocity")});
				const auto* Gravity = Layout.FindVariableLayoutInfo({FNiagaraTypeDefinition::GetFloatDef(), TEXT("Gravity")});
				const auto* FlightTime = Layout.FindVariableLayoutInfo({FNiagaraTypeDefinition::GetFloatDef(), TEXT("FlightTime")});
				if (TestTrue(TEXT("Compiled 8-var CPU schema matches"),
					Position && Direction && Damage && ShotId && Orientation && LaunchVelocity && Gravity && FlightTime))
				{
					const FFluxPrimeProjectileTrajectoryConfig DefaultTrajectory;
					const float ExpectedFlightTime = DefaultTrajectory.MaxRange / DefaultTrajectory.StraightSpeed;
					for (uint32 Index = 0; Index < Buffer->GetNumInstances(); ++Index)
					{
						TestEqual(TEXT("Position X survives publication"), *Buffer->GetInstancePtrFloat(Position->GetFloatComponentStart(), Index), 1000.0f + Index * 10.0f);
						TestEqual(TEXT("Position Z includes height offset"), *Buffer->GetInstancePtrFloat(Position->GetFloatComponentStart() + 2, Index), 375.0f);
						const FRotator InputRotation(21.0, Index * 3.0, 87.0);
						const FVector ExpectedDirection = FluxPrimeBallisticMath::MakeHorizontalForward(InputRotation);
						const FQuat ExpectedOrientation = FluxPrimeBallisticMath::MakeHorizontalOrientation(InputRotation);
						const FVector ExpectedVelocity = ExpectedDirection * static_cast<double>(DefaultTrajectory.StraightSpeed);
						const uint32 Q = Orientation->GetFloatComponentStart();
						const FQuat ActualOrientation(*Buffer->GetInstancePtrFloat(Q, Index), *Buffer->GetInstancePtrFloat(Q + 1, Index),
							*Buffer->GetInstancePtrFloat(Q + 2, Index), *Buffer->GetInstancePtrFloat(Q + 3, Index));
						TestTrue(TEXT("Horizontal quaternion survives NDC publication"), ActualOrientation.Equals(ExpectedOrientation, 0.0001));
						const uint32 D = Direction->GetFloatComponentStart();
						const FVector ActualDirection(*Buffer->GetInstancePtrFloat(D, Index), *Buffer->GetInstancePtrFloat(D + 1, Index),
							*Buffer->GetInstancePtrFloat(D + 2, Index));
						TestTrue(TEXT("Horizontal Direction survives publication"), ActualDirection.Equals(ExpectedDirection, 0.0001));
						TestEqual(TEXT("Damage survives publication"), *Buffer->GetInstancePtrFloat(Damage->GetFloatComponentStart(), Index), 10.0f);
						TestEqual(TEXT("Rejected shots do not consume IDs"), *Buffer->GetInstancePtrInt32(ShotId->GetInt32ComponentStart(), Index), int32(Index));
						const uint32 V = LaunchVelocity->GetFloatComponentStart();
						const FVector ActualVelocity(*Buffer->GetInstancePtrFloat(V, Index), *Buffer->GetInstancePtrFloat(V + 1, Index),
							*Buffer->GetInstancePtrFloat(V + 2, Index));
						TestTrue(TEXT("LaunchVelocity survives publication"), ActualVelocity.Equals(ExpectedVelocity, 0.01));
						TestEqual(TEXT("Straight Gravity is 0"), *Buffer->GetInstancePtrFloat(Gravity->GetFloatComponentStart(), Index), 0.0f);
						TestTrue(TEXT("Straight FlightTime survives publication"),
							FMath::IsNearlyEqual(*Buffer->GetInstancePtrFloat(FlightTime->GetFloatComponentStart(), Index), ExpectedFlightTime, 0.0001f));
					}
				}
			}
		}
	}

	Subsystem->ShutdownBatch();
	TestEqual(TEXT("Shutdown releases the persistent component"),
		CountProjectileBatchComponents(World, BatchSystem) - ComponentsBefore, 0);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeProjectilePerParticleDamageTest, "FluxPrime.Medium.ProjectileBatch.PerParticleDamage",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeProjectilePerParticleDamageTest::RunTest(const FString& Parameters)
{
	UWorld* World = FindProjectileBatchEditorWorld();
	if (World == nullptr)
	{
		AddError(TEXT("No editor world available for the per-particle damage test."));
		return false;
	}

	const FVector TargetLocation(120000.0, 120000.0, 0.0);
	FActorSpawnParameters SpawnParameters;
	SpawnParameters.ObjectFlags |= RF_Transient;
	SpawnParameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	AFluxPrimeCrowdsProjectileTestTarget* Target = World->SpawnActor<AFluxPrimeCrowdsProjectileTestTarget>(
		TargetLocation, FRotator::ZeroRotator, SpawnParameters);
	if (Target == nullptr)
	{
		AddError(TEXT("Unable to spawn the projectile damage test target."));
		return false;
	}

	UFluxPrimeCrowdsProjectileDamageHandler* Handler = NewObject<UFluxPrimeCrowdsProjectileDamageHandler>();
	Handler->Initialize(World);

	TArray<FFluxPrimeProjectileParticleData> Particles;
	Particles.Add(MakeProjectileTestParticle(TargetLocation, 10.0f, 1));
	Particles.Add(MakeProjectileTestParticle(TargetLocation, 25.0f, 2));
	Particles.Add(MakeProjectileTestParticle(TargetLocation + FVector(100000.0, 0.0, 0.0), 100.0f, 3));

	const auto BeforeDamage = FFluxPrimeCrowdsProjectileDiagnostics::Get();
	IFluxPrimeCrowdsProjectileCallbackHandler::Execute_ReceiveProjectileParticles(
		Handler, Particles, nullptr, FVector::ZeroVector);
	TestEqual(TEXT("All exported samples observed"), FFluxPrimeCrowdsProjectileDiagnostics::Get().ExportedSamples - BeforeDamage.ExportedSamples, uint64(3));
	TestEqual(TEXT("Damage observations match actual target events"), FFluxPrimeCrowdsProjectileDiagnostics::Get().DamageApplications - BeforeDamage.DamageApplications, uint64(2));

	TestEqual(TEXT("Each particle applies its own damage value"), Target->GetTotalDamage(), 35.0f);
	TestEqual(TEXT("Only particles that sweep into the target apply damage"), Target->GetDamageEventCount(), 2);

	Target->Destroy();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeProjectileLegacyPathTest, "FluxPrime.Medium.ProjectileBatch.LegacyPath",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeProjectileLegacyPathTest::RunTest(const FString& Parameters)
{
	UWorld* World = FindProjectileBatchEditorWorld();
	if (World == nullptr)
	{
		AddError(TEXT("No editor world available for the projectile legacy path test."));
		return false;
	}

	UNiagaraSystem* PerShotSystem = LoadProjectileBatchTestSystem();
	if (PerShotSystem == nullptr)
	{
		AddError(TEXT("Unable to load /Game/N_DummyDead for the projectile legacy path test."));
		return false;
	}

	FFluxPrimeCrowdsProjectileAbilitySystemsContext Context;
	Context.world = World;

	FFluxPrimeCrowdsProjectileAbility Ability;
	Ability.InitializedProjectileAbilitySystems(Context);
	FObjectPropertyBase* LegacySystemProperty = FindFProperty<FObjectPropertyBase>(
		FFluxPrimeCrowdsProjectileAbility::StaticStruct(), TEXT("NiagaraSystem"));
	TestNull(TEXT("NDC-only ability has no legacy per-shot system property"), LegacySystemProperty);

	TSet<UNiagaraComponent*> ExistingComponents;
	for (TObjectIterator<UNiagaraComponent> It; It; ++It)
	{
		ExistingComponents.Add(*It);
	}
	const int32 ComponentsBefore = CountProjectileBatchComponents(World, PerShotSystem);

	Ability.Execute(FVector(3000.0, 4000.0, 500.0), FRotator::ZeroRotator, 5.0f);
	TestEqual(TEXT("Disabled batching does not spawn a legacy effect"),
		CountProjectileBatchComponents(World, PerShotSystem) - ComponentsBefore, 0);

	// NDC-only configuration rejects incomplete batches without spawning a per-shot effect.
	Ability.bUseBatchedProjectiles = true;
	Ability.BatchedProjectileSystem = nullptr;
	Ability.ProjectileSpawnChannel = nullptr;

	Ability.Execute(FVector(3000.0, 4000.0, 500.0), FRotator::ZeroRotator, 5.0f);
	TestEqual(TEXT("An unconfigured batch does not spawn a legacy effect"),
		CountProjectileBatchComponents(World, PerShotSystem) - ComponentsBefore, 0);

	UFluxPrimeCrowdsProjectileBatchSubsystem* Batch = World->GetSubsystem<UFluxPrimeCrowdsProjectileBatchSubsystem>();
	Batch->ShutdownBatch();
	Ability.BatchedProjectileSystem = PerShotSystem;
	Ability.ProjectileSpawnChannel = MakeProjectileTestChannel();
	Ability.MuzzleFlashSystem = LoadObject<UNiagaraSystem>(nullptr,
		TEXT("/Game/ART/VFX/RangedCannon/Niagara/NDC_Cannonball_Muzzle.NDC_Cannonball_Muzzle"));
	if (!TestNotNull(TEXT("Production muzzle system exists"), Ability.MuzzleFlashSystem.Get())) return false;
	const int32 MuzzlesBefore = CountProjectileBatchComponents(World, Ability.MuzzleFlashSystem);
	const int32 BeforeAccepted = CountProjectileBatchComponents(World, PerShotSystem);
	Ability.Execute(FVector(3000.0, 4000.0, 500.0), FRotator(20, 30, 45), 5.0f);
	TestEqual(TEXT("Accepted shot creates one persistent projectile component"),
		CountProjectileBatchComponents(World, PerShotSystem) - BeforeAccepted, 1);
	UNiagaraComponent* PersistentProjectile = Batch->GetBatchComponent();
	PersistentProjectile->DeactivateImmediate();
	TestTrue(TEXT("Consumer completes before next shot"), PersistentProjectile->IsComplete());
	for (int32 Index = 0; Index < 10; ++Index)
	{
		Ability.Execute(FVector(3000, 4000, 500), FRotator(20, 30, 45), 5);
	}
	TestEqual(TEXT("Completed consumer is reused"), Batch->GetBatchComponent(), PersistentProjectile);
	if (FApp::CanEverRender())
	{
		TestFalse(TEXT("Next shot reactivates completed consumer"), PersistentProjectile->IsComplete());
	}
	else
	{
		AddInfo(TEXT("Niagara activation is disabled by UE under NullRHI; component reuse is verified, visual reactivation requires a rendering run."));
	}
	TestEqual(TEXT("Configured muzzle has exactly one persistent consumer across shots"),
		CountProjectileBatchComponents(World, Ability.MuzzleFlashSystem) - MuzzlesBefore, 1);
	Batch->ShutdownBatch();
	TestEqual(TEXT("Shutdown releases the muzzle consumer"),
		CountProjectileBatchComponents(World, Ability.MuzzleFlashSystem) - MuzzlesBefore, 0);

	for (TObjectIterator<UNiagaraComponent> It; It; ++It)
	{
		if (!ExistingComponents.Contains(*It) && It->GetWorld() == World && It->GetAsset() == PerShotSystem)
		{
			It->DestroyComponent();
		}
	}

	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeProjectileGraphDiagnosticsTest, "FluxPrime.Medium.ProjectileBatch.GraphDiagnostics",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeProjectileGraphDiagnosticsTest::RunTest(const FString& Parameters)
{
	const auto Before = FFluxPrimeCrowdsProjectileDiagnostics::GetGraphCounts();
	FFluxPrimeCrowdsProjectileDiagnostics::RecordGraphCounts(3, 2, 1);
	const auto After = FFluxPrimeCrowdsProjectileDiagnostics::GetGraphCounts();
	TestEqual(TEXT("Consumed is independently observed"), After.Consumed - Before.Consumed, uint64(3));
	TestEqual(TEXT("Ball spawns are independently observed"), After.Balls - Before.Balls, uint64(2));
	TestEqual(TEXT("Muzzle bursts are independently observed"), After.Muzzles - Before.Muzzles, uint64(1));
	FFluxPrimeCrowdsProjectileDiagnostics::RecordGraphCounts(0, 0, 0);
	TestEqual(TEXT("Zero observations do not invent delivery"), FFluxPrimeCrowdsProjectileDiagnostics::GetGraphCounts().Consumed, After.Consumed);
	return true;
}

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_ProjBatchTestLocation, "FluxPrime.Tests.ProjectileBatch.Location");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_ProjBatchTestRotation, "FluxPrime.Tests.ProjectileBatch.Rotation");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_ProjBatchTestRequest, "FluxPrime.Tests.ProjectileBatch.RequestAbility");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_ProjBatchTestAlive, "FluxPrime.Tests.ProjectileBatch.Alive");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_ProjBatchTestAbility, "FluxPrime.Tests.ProjectileBatch.Ability");

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeProjectilePreWarmTest, "FluxPrime.Medium.ProjectileBatch.PreWarm",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeProjectilePreWarmTest::RunTest(const FString& Parameters)
{
	UWorld* World = FindProjectileBatchEditorWorld();
	if (!TestNotNull(TEXT("Editor world available"), World)) return false;

	UNiagaraSystem* BatchSystem = LoadProjectileBatchTestSystem();
	if (!TestNotNull(TEXT("Batch Niagara system available"), BatchSystem)) return false;

	UNiagaraSystem* MuzzleSystem = LoadObject<UNiagaraSystem>(nullptr,
		TEXT("/Game/ART/VFX/RangedCannon/Niagara/NDC_Cannonball_Muzzle.NDC_Cannonball_Muzzle"));
	if (!TestNotNull(TEXT("Muzzle Niagara system available"), MuzzleSystem)) return false;

	UFluxPrimeCrowdsProjectileBatchSubsystem* Subsystem = World->GetSubsystem<UFluxPrimeCrowdsProjectileBatchSubsystem>();
	if (!TestNotNull(TEXT("World projectile batch subsystem available"), Subsystem)) return false;

	Subsystem->ShutdownBatch();
	const int32 BatchComponentsBefore = CountProjectileBatchComponents(World, BatchSystem);
	const int32 MuzzleComponentsBefore = CountProjectileBatchComponents(World, MuzzleSystem);
	const auto DiagBefore = FFluxPrimeCrowdsProjectileDiagnostics::Get();

	// Invalid configs must fail pre-warm cleanly with 0 components and 0 diagnostics.
	FFluxPrimeProjectileBatchConfig InvalidConfig;
	TestFalse(TEXT("Missing system fails PreWarm"), Subsystem->PreWarm(InvalidConfig));
	InvalidConfig.System = BatchSystem;
	TestFalse(TEXT("Missing channel fails PreWarm"), Subsystem->PreWarm(InvalidConfig));
	InvalidConfig.SpawnChannel = NewObject<UNiagaraDataChannelAsset>();
	TestFalse(TEXT("Empty channel fails PreWarm"), Subsystem->PreWarm(InvalidConfig));
	InvalidConfig.SpawnChannel = MakeProjectileTestChannel(false, true);
	TestFalse(TEXT("Islands channel fails PreWarm"), Subsystem->PreWarm(InvalidConfig));
	InvalidConfig.SpawnChannel = MakeProjectileTestChannel(true, false);
	TestFalse(TEXT("Wrong schema fails PreWarm"), Subsystem->PreWarm(InvalidConfig));
	InvalidConfig.SpawnChannel = MakeProjectileTestChannel(false, false, true);
	TestFalse(TEXT("Legacy 5-var schema fails PreWarm"), Subsystem->PreWarm(InvalidConfig));
	TestNull(TEXT("Invalid PreWarm leaves no batch component"), Subsystem->GetBatchComponent());
	TestNull(TEXT("Invalid PreWarm leaves no muzzle component"), Subsystem->GetMuzzleComponent());

	// Valid config pre-warms both batch and muzzle persistent RF_Transient components with 0 writes.
	FFluxPrimeProjectileBatchConfig ValidConfig;
	ValidConfig.System = BatchSystem;
	ValidConfig.MuzzleSystem = MuzzleSystem;
	ValidConfig.SpawnChannel = MakeProjectileTestChannel();

	TestTrue(TEXT("Valid config PreWarm succeeds"), Subsystem->PreWarm(ValidConfig));
	TestEqual(TEXT("PreWarm creates exactly one batch component"),
		CountProjectileBatchComponents(World, BatchSystem) - BatchComponentsBefore, 1);
	TestEqual(TEXT("PreWarm creates exactly one muzzle component"),
		CountProjectileBatchComponents(World, MuzzleSystem) - MuzzleComponentsBefore, 1);

	UNiagaraComponent* PreWarmedBatch = Subsystem->GetBatchComponent();
	UNiagaraComponent* PreWarmedMuzzle = Subsystem->GetMuzzleComponent();
	if (TestNotNull(TEXT("Pre-warmed batch component exists"), PreWarmedBatch))
	{
		TestTrue(TEXT("Batch component is RF_Transient"), PreWarmedBatch->HasAnyFlags(RF_Transient));
		TestTrue(TEXT("Batch component is registered"), PreWarmedBatch->IsRegistered());
		TestTrue(TEXT("Batch component remains anchored at origin"),
			PreWarmedBatch->GetComponentLocation().Equals(FVector::ZeroVector, 0.001));
	}
	if (TestNotNull(TEXT("Pre-warmed muzzle component exists"), PreWarmedMuzzle))
	{
		TestTrue(TEXT("Muzzle component is RF_Transient"), PreWarmedMuzzle->HasAnyFlags(RF_Transient));
		TestTrue(TEXT("Muzzle component is registered"), PreWarmedMuzzle->IsRegistered());
	}

	// Pre-warm must write 0 NDC records and not increment submission diagnostics.
	const auto DiagAfterPreWarm = FFluxPrimeCrowdsProjectileDiagnostics::Get();
	TestEqual(TEXT("PreWarm records 0 submissions"), DiagAfterPreWarm.Submitted - DiagBefore.Submitted, uint64(0));
	TestEqual(TEXT("PreWarm records 0 writes"), DiagAfterPreWarm.Writes - DiagBefore.Writes, uint64(0));
	TestEqual(TEXT("PreWarm publishes 0 records"), DiagAfterPreWarm.Published - DiagBefore.Published, uint64(0));
	TestEqual(TEXT("PreWarm leaves 0 elements in NDC"),
		UNiagaraDataChannelLibrary::GetDataChannelElementCount(World, ValidConfig.SpawnChannel, FNiagaraDataChannelSearchParameters(), false), 0);

	// Idempotent repeat PreWarm reuses components; conflicting config is rejected without destroying them.
	TestTrue(TEXT("Repeated PreWarm is idempotent"), Subsystem->PreWarm(ValidConfig));
	TestEqual(TEXT("Repeated PreWarm reuses batch component"), Subsystem->GetBatchComponent(), PreWarmedBatch);
	TestEqual(TEXT("Repeated PreWarm reuses muzzle component"), Subsystem->GetMuzzleComponent(), PreWarmedMuzzle);

	FFluxPrimeProjectileBatchConfig ConflictConfig = ValidConfig;
	ConflictConfig.SpawnChannel = MakeProjectileTestChannel();
	TestFalse(TEXT("Conflicting channel fails PreWarm"), Subsystem->PreWarm(ConflictConfig));
	TestEqual(TEXT("Conflict preserves pre-warmed batch component"), Subsystem->GetBatchComponent(), PreWarmedBatch);

	// Subsequent shot reuses the pre-warmed component without recreating it.
	FFluxPrimeProjectileShot Shot;
	Shot.Location = FVector(100.0, 200.0, 300.0);
	Shot.Rotation = FRotator(0.0, 45.0, 0.0);
	Shot.Damage = 15.0f;
	Shot.HeightOffset = 75.0f;
	TestTrue(TEXT("First shot after PreWarm succeeds"), Subsystem->SubmitShot(ValidConfig, Shot));
	TestEqual(TEXT("First shot reuses pre-warmed batch component"), Subsystem->GetBatchComponent(), PreWarmedBatch);
	TestEqual(TEXT("First shot reuses pre-warmed muzzle component"), Subsystem->GetMuzzleComponent(), PreWarmedMuzzle);

	// Shutdown cleans up both components.
	Subsystem->ShutdownBatch();
	TestEqual(TEXT("Shutdown destroys batch component"),
		CountProjectileBatchComponents(World, BatchSystem) - BatchComponentsBefore, 0);
	TestEqual(TEXT("Shutdown destroys muzzle component"),
		CountProjectileBatchComponents(World, MuzzleSystem) - MuzzleComponentsBefore, 0);

	// Ability initialization pre-warms only when bUseBatchedProjectiles is enabled.
	FFluxPrimeCrowdsProjectileAbilitySystemsContext Context;
	Context.world = World;
	FFluxPrimeCrowdsProjectileAbility DisabledAbility;
	DisabledAbility.bUseBatchedProjectiles = false;
	DisabledAbility.BatchedProjectileSystem = BatchSystem;
	DisabledAbility.ProjectileSpawnChannel = MakeProjectileTestChannel();
	DisabledAbility.InitializedProjectileAbilitySystems(Context);
	TestNull(TEXT("Disabled batched ability skips PreWarm"), Subsystem->GetBatchComponent());

	FFluxPrimeCrowdsProjectileAbility EnabledAbility;
	EnabledAbility.bUseBatchedProjectiles = true;
	EnabledAbility.BatchedProjectileSystem = BatchSystem;
	EnabledAbility.MuzzleFlashSystem = MuzzleSystem;
	EnabledAbility.ProjectileSpawnChannel = MakeProjectileTestChannel();
	EnabledAbility.InitializedProjectileAbilitySystems(Context);
	TestNotNull(TEXT("Enabled batched ability pre-warms batch component on init"), Subsystem->GetBatchComponent());
	TestNotNull(TEXT("Enabled batched ability pre-warms muzzle component on init"), Subsystem->GetMuzzleComponent());

	Subsystem->ShutdownBatch();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeProjectileFrameBatchAndRollbackTest, "FluxPrime.Medium.ProjectileBatch.FrameBatchAndRollback",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeProjectileFrameBatchAndRollbackTest::RunTest(const FString& Parameters)
{
	UWorld* World = FindProjectileBatchEditorWorld();
	if (!TestNotNull(TEXT("Editor world available"), World)) return false;

	UNiagaraSystem* BatchSystem = LoadProjectileBatchTestSystem();
	if (!TestNotNull(TEXT("Batch Niagara system available"), BatchSystem)) return false;

	UFluxPrimeCrowdsProjectileBatchSubsystem* Subsystem = World->GetSubsystem<UFluxPrimeCrowdsProjectileBatchSubsystem>();
	if (!TestNotNull(TEXT("World projectile batch subsystem available"), Subsystem)) return false;

	Subsystem->ShutdownBatch();

	FFluxPrimeProjectileBatchConfig Config;
	Config.System = BatchSystem;
	Config.SpawnChannel = MakeProjectileTestChannel();
	Config.MaxInFlightShots = 64;
	Config.ReservationLifetimeSeconds = 60.0f;

	// 1. Empty batch performs 0 NDC writes.
	const auto BeforeEmpty = FFluxPrimeCrowdsProjectileDiagnostics::Get();
	Subsystem->BeginFrameBatch();
	TestTrue(TEXT("Frame batch reports active"), Subsystem->IsFrameBatchActive());
	TestTrue(TEXT("Empty frame batch flushes cleanly"), Subsystem->FlushPendingShots());
	TestFalse(TEXT("Frame batch reports inactive after flush"), Subsystem->IsFrameBatchActive());
	const auto AfterEmpty = FFluxPrimeCrowdsProjectileDiagnostics::Get();
	TestEqual(TEXT("Empty batch performs 0 writes"), AfterEmpty.Writes - BeforeEmpty.Writes, uint64(0));
	TestEqual(TEXT("Empty batch publishes 0 records"), AfterEmpty.Published - BeforeEmpty.Published, uint64(0));

	// 2. Single-record batch flushes in 1 NDC write and preserves exact payload.
	const auto BeforeSingle = FFluxPrimeCrowdsProjectileDiagnostics::Get();
	Subsystem->BeginFrameBatch();
	FFluxPrimeProjectileShot SingleShot;
	SingleShot.Location = FVector(500.0, 600.0, 100.0);
	SingleShot.Rotation = FRotator(10.0, 90.0, 30.0);
	SingleShot.Damage = 33.0f;
	SingleShot.HeightOffset = 75.0f;
	TestTrue(TEXT("Single batched shot accepted"), Subsystem->SubmitShot(Config, SingleShot));
	TestEqual(TEXT("Single shot buffered before flush"), Subsystem->GetPendingShotCount(), 1);
	TestEqual(TEXT("No NDC write occurs before flush"),
		FFluxPrimeCrowdsProjectileDiagnostics::Get().Writes - BeforeSingle.Writes, uint64(0));
	TestTrue(TEXT("Single-record batch flushes cleanly"), Subsystem->FlushPendingShots());
	TestEqual(TEXT("Pending buffer empty after single flush"), Subsystem->GetPendingShotCount(), 0);
	const auto AfterSingle = FFluxPrimeCrowdsProjectileDiagnostics::Get();
	TestEqual(TEXT("Single-record batch executes 1 NDC write"), AfterSingle.Writes - BeforeSingle.Writes, uint64(1));
	TestEqual(TEXT("Single-record batch publishes 1 record"), AfterSingle.Published - BeforeSingle.Published, uint64(1));
	TestEqual(TEXT("Single-record batch records 1 accepted shot"), AfterSingle.Accepted - BeforeSingle.Accepted, uint64(1));

	// 3. Multi-record batch (25 shots) flushes in exactly 1 NDC write call with intact payload values.
	Subsystem->ShutdownBatch();
	Config.SpawnChannel = MakeProjectileTestChannel();
	const auto BeforeMulti = FFluxPrimeCrowdsProjectileDiagnostics::Get();
	constexpr int32 MultiCount = 25;
	Subsystem->BeginFrameBatch();
	for (int32 Index = 0; Index < MultiCount; ++Index)
	{
		FFluxPrimeProjectileShot Shot;
		Shot.Location = FVector(100.0 + Index * 20.0, 200.0, 50.0);
		Shot.Rotation = FRotator(15.0, Index * 5.0, 45.0);
		Shot.Damage = 10.0f + Index;
		Shot.HeightOffset = 75.0f;
		TestTrue(TEXT("Multi-batch shot queued"), Subsystem->SubmitShot(Config, Shot));
	}
	TestEqual(TEXT("All 25 shots buffered before flush"), Subsystem->GetPendingShotCount(), MultiCount);
	TestEqual(TEXT("Zero NDC writes before multi-batch flush"),
		FFluxPrimeCrowdsProjectileDiagnostics::Get().Writes - BeforeMulti.Writes, uint64(0));
	TestTrue(TEXT("Multi-record batch flushes cleanly"), Subsystem->FlushPendingShots());
	TestEqual(TEXT("Pending buffer empty after multi flush"), Subsystem->GetPendingShotCount(), 0);

	const auto AfterMulti = FFluxPrimeCrowdsProjectileDiagnostics::Get();
	TestEqual(TEXT("25 batched shots perform exactly 1 NDC write call"), AfterMulti.Writes - BeforeMulti.Writes, uint64(1));
	TestEqual(TEXT("25 batched shots publish 25 records"), AfterMulti.Published - BeforeMulti.Published, uint64(MultiCount));
	TestEqual(TEXT("25 batched shots record 25 accepted"), AfterMulti.Accepted - BeforeMulti.Accepted, uint64(MultiCount));

	UNiagaraDataChannelHandler* ChannelHandler = UNiagaraDataChannelLibrary::GetNiagaraDataChannel(World, Config.SpawnChannel);
	if (TestNotNull(TEXT("Global channel handler exists for multi-batch"), ChannelHandler))
	{
		FNiagaraDataChannelDataPtr Data = ChannelHandler->FindData(FNiagaraDataChannelSearchParameters(), ENiagaraResourceAccess::ReadOnly);
		if (TestTrue(TEXT("Global channel data exists for multi-batch"), Data.IsValid()))
		{
			Data->ConsumePublishRequests(ChannelHandler, TG_PostUpdateWork);
			FNiagaraDataBufferRef Buffer = Data->GetCPUData(false);
			if (TestTrue(TEXT("CPU buffer exists for multi-batch"), Buffer != nullptr))
			{
				TestEqual(TEXT("CPU buffer received all 25 records"), Buffer->GetNumInstances(), uint32(MultiCount));
				const FNiagaraDataSetCompiledData& Layout = Config.SpawnChannel->Get()->GetLayoutInfo()->GetDataSetCompiledData();
				const auto* Position = Layout.FindVariableLayoutInfo({FNiagaraTypeDefinition::GetPositionDef(), TEXT("Position")});
				const auto* Direction = Layout.FindVariableLayoutInfo({FNiagaraTypeDefinition::GetVec3Def(), TEXT("Direction")});
				const auto* Damage = Layout.FindVariableLayoutInfo({FNiagaraTypeDefinition::GetFloatDef(), TEXT("Damage")});
				const auto* ShotId = Layout.FindVariableLayoutInfo({FNiagaraTypeDefinition::GetIntDef(), TEXT("ShotId")});
				const auto* Orientation = Layout.FindVariableLayoutInfo({FNiagaraTypeDefinition::GetQuatDef(), TEXT("Orientation")});
				const auto* LaunchVelocity = Layout.FindVariableLayoutInfo({FNiagaraTypeDefinition::GetVec3Def(), TEXT("LaunchVelocity")});
				const auto* Gravity = Layout.FindVariableLayoutInfo({FNiagaraTypeDefinition::GetFloatDef(), TEXT("Gravity")});
				const auto* FlightTime = Layout.FindVariableLayoutInfo({FNiagaraTypeDefinition::GetFloatDef(), TEXT("FlightTime")});
				if (TestTrue(TEXT("Compiled 8-var CPU schema matches for multi-batch"),
					Position && Direction && Damage && ShotId && Orientation && LaunchVelocity && Gravity && FlightTime))
				{
					const FFluxPrimeProjectileTrajectoryConfig DefaultTrajectory;
					const float ExpectedFlightTime = DefaultTrajectory.MaxRange / DefaultTrajectory.StraightSpeed;
					const int32 BaseShotId = *Buffer->GetInstancePtrInt32(ShotId->GetInt32ComponentStart(), 0);
					for (uint32 Index = 0; Index < Buffer->GetNumInstances(); ++Index)
					{
						TestEqual(TEXT("Batched Position X"), *Buffer->GetInstancePtrFloat(Position->GetFloatComponentStart(), Index), 100.0f + Index * 20.0f);
						TestEqual(TEXT("Batched Position Z with offset"), *Buffer->GetInstancePtrFloat(Position->GetFloatComponentStart() + 2, Index), 125.0f);
						const FRotator InputRot(15.0, Index * 5.0, 45.0);
						const FVector ExpectedDir = FluxPrimeBallisticMath::MakeHorizontalForward(InputRot);
						const FQuat ExpectedQuat = FluxPrimeBallisticMath::MakeHorizontalOrientation(InputRot);
						const FVector ExpectedVel = ExpectedDir * static_cast<double>(DefaultTrajectory.StraightSpeed);
						TestTrue(TEXT("Batched Horizontal Direction X"), FMath::IsNearlyEqual(*Buffer->GetInstancePtrFloat(Direction->GetFloatComponentStart(), Index), float(ExpectedDir.X), 0.0001f));
						TestTrue(TEXT("Batched Horizontal Direction Z == 0"), FMath::IsNearlyZero(*Buffer->GetInstancePtrFloat(Direction->GetFloatComponentStart() + 2, Index), 0.0001f));
						const uint32 Q = Orientation->GetFloatComponentStart();
						const FQuat ActualQuat(*Buffer->GetInstancePtrFloat(Q, Index), *Buffer->GetInstancePtrFloat(Q + 1, Index),
							*Buffer->GetInstancePtrFloat(Q + 2, Index), *Buffer->GetInstancePtrFloat(Q + 3, Index));
						TestTrue(TEXT("Batched Horizontal Orientation"), ActualQuat.Equals(ExpectedQuat, 0.0001));
						TestEqual(TEXT("Batched Damage"), *Buffer->GetInstancePtrFloat(Damage->GetFloatComponentStart(), Index), 10.0f + Index);
						TestEqual(TEXT("Batched sequential ShotId"), *Buffer->GetInstancePtrInt32(ShotId->GetInt32ComponentStart(), Index), BaseShotId + int32(Index));
						const uint32 V = LaunchVelocity->GetFloatComponentStart();
						const FVector ActualVel(*Buffer->GetInstancePtrFloat(V, Index), *Buffer->GetInstancePtrFloat(V + 1, Index),
							*Buffer->GetInstancePtrFloat(V + 2, Index));
						TestTrue(TEXT("Batched LaunchVelocity"), ActualVel.Equals(ExpectedVel, 0.01));
						TestEqual(TEXT("Batched Straight Gravity"), *Buffer->GetInstancePtrFloat(Gravity->GetFloatComponentStart(), Index), 0.0f);
						TestTrue(TEXT("Batched Straight FlightTime"),
							FMath::IsNearlyEqual(*Buffer->GetInstancePtrFloat(FlightTime->GetFloatComponentStart(), Index), ExpectedFlightTime, 0.0001f));
					}
				}
			}
		}
	}

	// 4. Write-failure rollback cancels ALL reserved ShotIds so full capacity is immediately reclaimed.
	Subsystem->ShutdownBatch();
	Config.SpawnChannel = MakeProjectileTestChannel();
	Config.MaxInFlightShots = 4;

	const auto BeforeFail = FFluxPrimeCrowdsProjectileDiagnostics::Get();
	Subsystem->BeginFrameBatch();
	for (int32 Index = 0; Index < 4; ++Index)
	{
		FFluxPrimeProjectileShot Shot;
		Shot.Location = FVector(10.0 * Index, 0.0, 0.0);
		Shot.Damage = 5.0f;
		TestTrue(TEXT("Shot reserved up to MaxInFlightShots"), Subsystem->SubmitShot(Config, Shot));
	}
	// 5th shot must hit CapacityExceeded, proving all 4 slots are currently reserved in DamageHandler.
	TestFalse(TEXT("5th shot exceeds MaxInFlightShots=4"), Subsystem->SubmitShot(Config, {}));
	TestEqual(TEXT("Capacity limit rejection recorded"), Subsystem->GetLastRejection(), EFluxPrimeProjectileRejection::CapacityExceeded);

	Subsystem->SetForceNextWriteFailureForTests(true);
	TestFalse(TEXT("Forced write failure returns false on FlushPendingShots"), Subsystem->FlushPendingShots());
	TestEqual(TEXT("Write failure sets WriterUnavailable"), Subsystem->GetLastRejection(), EFluxPrimeProjectileRejection::WriterUnavailable);
	TestEqual(TEXT("Write failure clears PendingRecords"), Subsystem->GetPendingShotCount(), 0);

	const auto AfterFail = FFluxPrimeCrowdsProjectileDiagnostics::Get();
	const uint8 WriterUnavailableIdx = static_cast<uint8>(EFluxPrimeProjectileRejection::WriterUnavailable);
	TestEqual(TEXT("Failed batch attempted 1 NDC write"), AfterFail.Writes - BeforeFail.Writes, uint64(1));
	TestEqual(TEXT("Failed batch published 0 records"), AfterFail.Published - BeforeFail.Published, uint64(0));
	TestEqual(TEXT("Failed batch accepted 0 shots"), AfterFail.Accepted - BeforeFail.Accepted, uint64(0));
	TestEqual(TEXT("Failed batch recorded WriterUnavailable for all 4 shots"),
		AfterFail.Rejections[WriterUnavailableIdx] - BeforeFail.Rejections[WriterUnavailableIdx], uint64(4));

	// Immediately reserving 4 fresh shots with MaxInFlightShots=4 succeeds only if all 4 failed ShotIds were cancelled.
	const auto BeforeRecovery = FFluxPrimeCrowdsProjectileDiagnostics::Get();
	Subsystem->BeginFrameBatch();
	for (int32 Index = 0; Index < 4; ++Index)
	{
		FFluxPrimeProjectileShot Shot;
		Shot.Location = FVector(100.0 * Index, 0.0, 0.0);
		Shot.Damage = 8.0f;
		TestTrue(TEXT("Rolled-back capacity allows fresh reservation"), Subsystem->SubmitShot(Config, Shot));
	}
	TestTrue(TEXT("Recovery batch flushes cleanly"), Subsystem->FlushPendingShots());
	const auto AfterRecovery = FFluxPrimeCrowdsProjectileDiagnostics::Get();
	TestEqual(TEXT("Recovery batch executes 1 NDC write"), AfterRecovery.Writes - BeforeRecovery.Writes, uint64(1));
	TestEqual(TEXT("Recovery batch publishes all 4 shots"), AfterRecovery.Published - BeforeRecovery.Published, uint64(4));

	// 5. End-to-end FFluxPrimeCrowdsAbilitySystem::ExecuteSystem flushes multiple entity shots in 1 NDC write.
	Subsystem->ShutdownBatch();
	UNiagaraDataChannelAsset* AbilityChannel = MakeProjectileTestChannel();

	TArray<FFluxPrimeArchetypeDataStore> Stores;
	Stores.SetNum(1);
	FFluxPrimeArchetypeDataStore& Store = Stores[0];
	constexpr int32 EntityCount = 5;
	Store.SetTotalEntityCount(EntityCount);
	Store.SetActiveEntityCount(EntityCount);
	Store.AddBuffer(TAG_ProjBatchTestLocation, TBaseStructure<FVector>::Get(), sizeof(FVector), EntityCount);
	Store.AddBuffer(TAG_ProjBatchTestRotation, TBaseStructure<FRotator>::Get(), sizeof(FRotator), EntityCount);
	Store.AddBuffer(TAG_ProjBatchTestRequest, FFluxPrimeWrapperBool::StaticStruct(), sizeof(FFluxPrimeWrapperBool), EntityCount);
	Store.AddBuffer(TAG_ProjBatchTestAlive, FFluxPrimeWrapperBool::StaticStruct(), sizeof(FFluxPrimeWrapperBool), EntityCount);

	auto* Locations = reinterpret_cast<FVector*>(Store.GetRawBufferData(Store.GetDataID(TAG_ProjBatchTestLocation)));
	auto* Rotations = reinterpret_cast<FRotator*>(Store.GetRawBufferData(Store.GetDataID(TAG_ProjBatchTestRotation)));
	auto* Requests = reinterpret_cast<FFluxPrimeWrapperBool*>(Store.GetRawBufferData(Store.GetDataID(TAG_ProjBatchTestRequest)));
	auto* Alive = reinterpret_cast<FFluxPrimeWrapperBool*>(Store.GetRawBufferData(Store.GetDataID(TAG_ProjBatchTestAlive)));
	for (int32 Index = 0; Index < EntityCount; ++Index)
	{
		Locations[Index] = FVector(Index * 50.0, 10.0, 20.0);
		Rotations[Index] = FRotator(0.0, Index * 15.0, 0.0);
		Requests[Index].ValueBool = true;
		Alive[Index].ValueBool = true;
	}

	FFluxPrimeCrowdsProjectileAbility ProjectileAbility;
	ProjectileAbility.Identity = TAG_ProjBatchTestAbility;
	ProjectileAbility.bUseBatchedProjectiles = true;
	ProjectileAbility.BatchedProjectileSystem = BatchSystem;
	ProjectileAbility.ProjectileSpawnChannel = AbilityChannel;

	struct FTestProjectileAbilitySystem : public FFluxPrimeCrowdsAbilitySystem
	{
		void AddAbilityFragment(FInstancedStruct&& Fragment)
		{
			AbilityFragments.Add(MoveTemp(Fragment));
		}
	};

	FTestProjectileAbilitySystem AbilitySystem;
	AbilitySystem.DataTagConfig.EntityDataLocationConfig.EntityDataTag = TAG_ProjBatchTestLocation;
	AbilitySystem.DataTagConfig.EntityDataLocationConfig.ExpectedStructType = TBaseStructure<FVector>::Get();
	AbilitySystem.DataTagConfig.EntityDataRotationConfig.EntityDataTag = TAG_ProjBatchTestRotation;
	AbilitySystem.DataTagConfig.EntityDataRotationConfig.ExpectedStructType = TBaseStructure<FRotator>::Get();
	AbilitySystem.DataTagConfig.EntityDataRequestAbilityConfig.EntityDataTag = TAG_ProjBatchTestRequest;
	AbilitySystem.DataTagConfig.EntityDataRequestAbilityConfig.ExpectedStructType = FFluxPrimeWrapperBool::StaticStruct();
	AbilitySystem.DataTagConfig.EntityDataConditionAliveConfig.EntityDataTag = TAG_ProjBatchTestAlive;
	AbilitySystem.DataTagConfig.EntityDataConditionAliveConfig.ExpectedStructType = FFluxPrimeWrapperBool::StaticStruct();
	AbilitySystem.AddAbilityFragment(FInstancedStruct::Make(ProjectileAbility));

	TArray<FGameplayTag> CatalogIdentities = { TAG_ProjBatchTestAbility };
	FFluxPrimeCrowdsAbilitySystemsContext AbilityContext;
	AbilityContext.world = World;
	AbilityContext.catalogAbilityFragmentIdentity = &CatalogIdentities;
	AbilityContext.dataStores = &Stores;
	AbilityContext.damageMapping = { 25.0f };

	AbilitySystem.Initialized(AbilityContext);
	TestNotNull(TEXT("AbilitySystem::Initialized pre-warmed projectile batch component"), Subsystem->GetBatchComponent());

	const auto BeforeAbilityTick = FFluxPrimeCrowdsProjectileDiagnostics::Get();
	AbilitySystem.ExecuteSystem(0.016f, Stores);
	const auto AfterAbilityTick = FFluxPrimeCrowdsProjectileDiagnostics::Get();
	TestFalse(TEXT("AbilitySystem leaves frame batch closed"), Subsystem->IsFrameBatchActive());
	TestEqual(TEXT("AbilitySystem leaves 0 pending shots"), Subsystem->GetPendingShotCount(), 0);
	TestEqual(TEXT("AbilitySystem flushes all 5 entity shots in 1 NDC write"),
		AfterAbilityTick.Writes - BeforeAbilityTick.Writes, uint64(1));
	TestEqual(TEXT("AbilitySystem publishes all 5 entity shots"),
		AfterAbilityTick.Published - BeforeAbilityTick.Published, uint64(EntityCount));
	TestEqual(TEXT("AbilitySystem accepts all 5 entity shots"),
		AfterAbilityTick.Accepted - BeforeAbilityTick.Accepted, uint64(EntityCount));

	Subsystem->ShutdownBatch();
	return true;
}

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_ProjBatchTestTargetLocation, "FluxPrime.Tests.ProjectileBatch.TargetLocation");

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeProjectileBallisticStraightTest, "FluxPrime.Medium.ProjectileBatch.BallisticMath.Straight",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeProjectileBallisticStraightTest::RunTest(const FString& Parameters)
{
	FFluxPrimeProjectileTrajectoryConfig Config;
	Config.Mode = EFluxPrimeProjectileTrajectoryMode::Straight;
	Config.StraightSpeed = 2000.0f;
	Config.MaxRange = 2500.0f;

	const FVector Start(100.0, 200.0, 300.0);
	const FRotator PitchedRotation(35.0, 90.0, 15.0);
	FFluxPrimeProjectileLaunchSolution Solution;

	TestTrue(TEXT("Straight solve succeeds without target"),
		FluxPrimeBallisticMath::SolveShot(Start, PitchedRotation, FVector::ZeroVector, false, Config, Solution));
	TestEqual(TEXT("Straight Gravity is 0"), Solution.Gravity, 0.0f);
	TestTrue(TEXT("Straight FlightTime equals MaxRange / StraightSpeed"),
		FMath::IsNearlyEqual(Solution.FlightTime, 1.25f, 0.0001f));
	TestTrue(TEXT("Straight speed equals StraightSpeed"),
		FMath::IsNearlyEqual(Solution.LaunchVelocity.Size(), 2000.0, 0.01));
	TestTrue(TEXT("Straight LaunchVelocity is horizontal"),
		Solution.LaunchVelocity.Equals(FVector(0.0, 2000.0, 0.0), 0.01));

	for (const float T : {0.0f, 0.5f, 1.25f})
	{
		const FVector Pos = FluxPrimeBallisticMath::EvaluatePosition(Solution.StartPosition, Solution.LaunchVelocity, Solution.Gravity, T);
		const FVector Expected = Start + Solution.LaunchVelocity * static_cast<double>(T);
		TestTrue(TEXT("Straight EvaluatePosition matches linear P0 + V0*t"), Pos.Equals(Expected, 0.01));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeProjectileBallisticLevelUphillDownhillTest, "FluxPrime.Medium.ProjectileBatch.BallisticMath.LevelUphillDownhill",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeProjectileBallisticLevelUphillDownhillTest::RunTest(const FString& Parameters)
{
	FFluxPrimeProjectileTrajectoryConfig Config;
	Config.Mode = EFluxPrimeProjectileTrajectoryMode::BallisticArc;

	const FVector Start(0.0, 0.0, 200.0);
	for (const double DeltaZ : {0.0, 400.0, -400.0})
	{
		const FVector Target(1200.0, 0.0, Start.Z + DeltaZ);
		FFluxPrimeProjectileLaunchSolution Solution;
		TestTrue(TEXT("Arc solve succeeds for level/uphill/downhill"),
			FluxPrimeBallisticMath::SolveShot(Start, FRotator::ZeroRotator, Target, true, Config, Solution));

		const FVector P0 = FluxPrimeBallisticMath::EvaluatePosition(Solution.StartPosition, Solution.LaunchVelocity, Solution.Gravity, 0.0f);
		const FVector PEnd = FluxPrimeBallisticMath::EvaluatePosition(Solution.StartPosition, Solution.LaunchVelocity, Solution.Gravity, Solution.FlightTime);
		TestTrue(TEXT("P(0) equals Start"), P0.Equals(Start, 0.01));
		TestTrue(TEXT("P(FlightTime) lands on Target"), PEnd.Equals(Target, 0.1));

		const float TimeToApex = static_cast<float>(Solution.LaunchVelocity.Z / static_cast<double>(Solution.Gravity));
		TestTrue(TEXT("Apex occurs strictly inside flight"), TimeToApex > 0.0f && TimeToApex < Solution.FlightTime);
		const FVector ApexPos = FluxPrimeBallisticMath::EvaluatePosition(Solution.StartPosition, Solution.LaunchVelocity, Solution.Gravity, TimeToApex);
		const FVector ApexVel = FluxPrimeBallisticMath::EvaluateVelocity(Solution.LaunchVelocity, Solution.Gravity, TimeToApex);
		TestTrue(TEXT("Vertical velocity is zero at apex"), FMath::IsNearlyZero(ApexVel.Z, 0.1));

		const double ExpectedApexZ = FMath::Max(Start.Z, Target.Z) + 300.0; // 1200 * 0.25 = 300 cm
		TestTrue(TEXT("Apex clears max(Start.Z, Target.Z) by desired height"),
			FMath::IsNearlyEqual(ApexPos.Z, ExpectedApexZ, 0.2));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeProjectileBallisticClampsTest, "FluxPrime.Medium.ProjectileBatch.BallisticMath.Clamps",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeProjectileBallisticClampsTest::RunTest(const FString& Parameters)
{
	const FVector Start(0.0, 0.0, 100.0);

	// 1. Point-blank clamps arc height to MinArcHeight.
	{
		FFluxPrimeProjectileTrajectoryConfig Config;
		Config.Mode = EFluxPrimeProjectileTrajectoryMode::BallisticArc;
		const FVector Target(100.0, 0.0, 100.0);
		FFluxPrimeProjectileLaunchSolution Solution;
		TestTrue(TEXT("Point-blank arc solves"), FluxPrimeBallisticMath::SolveShot(Start, FRotator::ZeroRotator, Target, true, Config, Solution));
		const float ApexT = static_cast<float>(Solution.LaunchVelocity.Z / static_cast<double>(Solution.Gravity));
		const FVector Apex = FluxPrimeBallisticMath::EvaluatePosition(Solution.StartPosition, Solution.LaunchVelocity, Solution.Gravity, ApexT);
		TestTrue(TEXT("Point-blank apex uses MinArcHeight (150 cm)"), FMath::IsNearlyEqual(Apex.Z, Start.Z + Config.MinArcHeight, 0.5));
		const FVector EndPos = FluxPrimeBallisticMath::EvaluatePosition(Solution.StartPosition, Solution.LaunchVelocity, Solution.Gravity, Solution.FlightTime);
		TestTrue(TEXT("Point-blank arc lands on Target"), EndPos.Equals(Target, 0.1));
	}

	// 2. Very long range caps arc height at MaxArcHeight.
	{
		FFluxPrimeProjectileTrajectoryConfig Config;
		Config.Mode = EFluxPrimeProjectileTrajectoryMode::BallisticArc;
		Config.MaxLaunchSpeed = 20000.0f;
		const FVector Target(10000.0, 0.0, 100.0);
		FFluxPrimeProjectileLaunchSolution Solution;
		TestTrue(TEXT("Long-range arc solves"), FluxPrimeBallisticMath::SolveShot(Start, FRotator::ZeroRotator, Target, true, Config, Solution));
		const float ApexT = static_cast<float>(Solution.LaunchVelocity.Z / static_cast<double>(Solution.Gravity));
		const FVector Apex = FluxPrimeBallisticMath::EvaluatePosition(Solution.StartPosition, Solution.LaunchVelocity, Solution.Gravity, ApexT);
		TestTrue(TEXT("Long-range apex caps at MaxArcHeight (800 cm)"), FMath::IsNearlyEqual(Apex.Z, Start.Z + Config.MaxArcHeight, 0.5));
		const FVector EndPos = FluxPrimeBallisticMath::EvaluatePosition(Solution.StartPosition, Solution.LaunchVelocity, Solution.Gravity, Solution.FlightTime);
		TestTrue(TEXT("Long-range arc lands on Target"), EndPos.Equals(Target, 0.5));
	}

	// 3. Clamped MinFlightTime still recomputes V0.Z so P(T) lands on Target.
	{
		FFluxPrimeProjectileTrajectoryConfig Config;
		Config.Mode = EFluxPrimeProjectileTrajectoryMode::BallisticArc;
		Config.MinFlightTime = 2.0f;
		Config.MaxFlightTime = 4.0f;
		const FVector Target(600.0, 0.0, 250.0);
		FFluxPrimeProjectileLaunchSolution Solution;
		TestTrue(TEXT("MinFlightTime-clamped arc solves"), FluxPrimeBallisticMath::SolveShot(Start, FRotator::ZeroRotator, Target, true, Config, Solution));
		TestTrue(TEXT("FlightTime clamped to MinFlightTime"), FMath::IsNearlyEqual(Solution.FlightTime, 2.0f, 0.0001f));
		const FVector EndPos = FluxPrimeBallisticMath::EvaluatePosition(Solution.StartPosition, Solution.LaunchVelocity, Solution.Gravity, Solution.FlightTime);
		TestTrue(TEXT("MinFlightTime clamp preserves exact landing via V0.Z recompute"), EndPos.Equals(Target, 0.1));
	}

	// 4. Clamped MaxFlightTime still recomputes V0.Z so P(T) lands on Target.
	{
		FFluxPrimeProjectileTrajectoryConfig Config;
		Config.Mode = EFluxPrimeProjectileTrajectoryMode::BallisticArc;
		Config.MinFlightTime = 0.2f;
		Config.MaxFlightTime = 0.8f;
		Config.MaxLaunchSpeed = 10000.0f;
		const FVector Target(1200.0, 0.0, 300.0);
		FFluxPrimeProjectileLaunchSolution Solution;
		TestTrue(TEXT("MaxFlightTime-clamped arc solves"), FluxPrimeBallisticMath::SolveShot(Start, FRotator::ZeroRotator, Target, true, Config, Solution));
		TestTrue(TEXT("FlightTime clamped to MaxFlightTime"), FMath::IsNearlyEqual(Solution.FlightTime, 0.8f, 0.0001f));
		const FVector EndPos = FluxPrimeBallisticMath::EvaluatePosition(Solution.StartPosition, Solution.LaunchVelocity, Solution.Gravity, Solution.FlightTime);
		TestTrue(TEXT("MaxFlightTime clamp preserves exact landing via V0.Z recompute"), EndPos.Equals(Target, 0.1));
	}

	// 5. Extreme speed rejected via MaxLaunchSpeed.
	{
		FFluxPrimeProjectileTrajectoryConfig Config;
		Config.Mode = EFluxPrimeProjectileTrajectoryMode::BallisticArc;
		Config.MaxLaunchSpeed = 500.0f;
		const FVector Target(5000.0, 0.0, 100.0);
		FFluxPrimeProjectileLaunchSolution Solution;
		TestFalse(TEXT("Speed above MaxLaunchSpeed is rejected"),
			FluxPrimeBallisticMath::SolveShot(Start, FRotator::ZeroRotator, Target, true, Config, Solution));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeProjectileBallisticEdgeGuardsTest, "FluxPrime.Medium.ProjectileBatch.BallisticMath.EdgeGuards",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeProjectileBallisticEdgeGuardsTest::RunTest(const FString& Parameters)
{
	FFluxPrimeProjectileTrajectoryConfig Config;
	Config.Mode = EFluxPrimeProjectileTrajectoryMode::BallisticArc;
	const FVector Start(100.0, 200.0, 300.0);
	const FRotator Facing(15.0, 90.0, 0.0);
	FFluxPrimeProjectileLaunchSolution Solution;

	// Start == Target rejects by default (prevents vertical self-shot).
	TestFalse(TEXT("Start == Target rejects when fallback is disabled"),
		FluxPrimeBallisticMath::SolveShot(Start, Facing, Start, true, Config, Solution));
	TestFalse(TEXT("Missing target rejects when fallback is disabled"),
		FluxPrimeBallisticMath::SolveShot(Start, Facing, FVector::ZeroVector, false, Config, Solution));

	// Forward fallback aims horizontally forward at MaxRange.
	Config.bFallbackToForwardWhenNoTarget = true;
	Config.MaxRange = 1200.0f;
	const FVector ExpectedFallbackTarget = Start + FVector(0.0, 1200.0, 0.0);
	TestTrue(TEXT("Missing target succeeds with forward fallback"),
		FluxPrimeBallisticMath::SolveShot(Start, Facing, FVector::ZeroVector, false, Config, Solution));
	TestTrue(TEXT("Missing-target fallback lands forward at MaxRange"),
		FluxPrimeBallisticMath::EvaluatePosition(Solution.StartPosition, Solution.LaunchVelocity, Solution.Gravity, Solution.FlightTime)
			.Equals(ExpectedFallbackTarget, 0.1));
	TestTrue(TEXT("Start == Target succeeds with forward fallback"),
		FluxPrimeBallisticMath::SolveShot(Start, Facing, Start, true, Config, Solution));
	TestTrue(TEXT("Self-target fallback lands forward at MaxRange"),
		FluxPrimeBallisticMath::EvaluatePosition(Solution.StartPosition, Solution.LaunchVelocity, Solution.Gravity, Solution.FlightTime)
			.Equals(ExpectedFallbackTarget, 0.1));

	// NaN / Inf / invalid tuning guards.
	Config.bFallbackToForwardWhenNoTarget = false;
	const double NaN = std::numeric_limits<double>::quiet_NaN();
	const float Inf = std::numeric_limits<float>::infinity();
	TestFalse(TEXT("NaN StartPosition rejects"),
		FluxPrimeBallisticMath::SolveShot(FVector(NaN, 0.0, 0.0), Facing, FVector(1000.0, 0.0, 0.0), true, Config, Solution));
	TestFalse(TEXT("NaN TargetLocation rejects"),
		FluxPrimeBallisticMath::SolveShot(Start, Facing, FVector(NaN, 0.0, 0.0), true, Config, Solution));
	TestFalse(TEXT("NaN MuzzleRotation rejects"),
		FluxPrimeBallisticMath::SolveShot(Start, FRotator(NaN, 0.0, 0.0), FVector(1000.0, 0.0, 0.0), true, Config, Solution));

	FFluxPrimeProjectileTrajectoryConfig BadConfig = Config;
	BadConfig.Gravity = 0.0f;
	TestFalse(TEXT("Zero Gravity rejects in BallisticArc"),
		FluxPrimeBallisticMath::SolveShot(Start, Facing, FVector(1000.0, 200.0, 300.0), true, BadConfig, Solution));

	BadConfig = Config;
	BadConfig.MaxLaunchSpeed = Inf;
	TestFalse(TEXT("Infinite MaxLaunchSpeed rejects"),
		FluxPrimeBallisticMath::SolveShot(Start, Facing, FVector(1000.0, 200.0, 300.0), true, BadConfig, Solution));

	BadConfig = Config;
	BadConfig.MinFlightTime = 2.0f;
	BadConfig.MaxFlightTime = 1.0f;
	TestFalse(TEXT("MaxFlightTime < MinFlightTime rejects"),
		FluxPrimeBallisticMath::SolveShot(Start, Facing, FVector(1000.0, 200.0, 300.0), true, BadConfig, Solution));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeProjectileHorizontalMuzzleInvariantTest, "FluxPrime.Medium.ProjectileBatch.HorizontalMuzzleInvariant",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeProjectileHorizontalMuzzleInvariantTest::RunTest(const FString& Parameters)
{
	UWorld* World = FindProjectileBatchEditorWorld();
	if (!TestNotNull(TEXT("Editor world available"), World)) return false;

	UNiagaraSystem* BatchSystem = LoadProjectileBatchTestSystem();
	if (!TestNotNull(TEXT("Batch Niagara system available"), BatchSystem)) return false;

	UFluxPrimeCrowdsProjectileBatchSubsystem* Subsystem = World->GetSubsystem<UFluxPrimeCrowdsProjectileBatchSubsystem>();
	if (!TestNotNull(TEXT("Batch subsystem available"), Subsystem)) return false;

	Subsystem->ShutdownBatch();

	FFluxPrimeProjectileBatchConfig Config;
	Config.System = BatchSystem;
	Config.SpawnChannel = MakeProjectileTestChannel();

	FFluxPrimeProjectileShot Shot;
	Shot.Location = FVector(0.0, 0.0, 100.0);
	Shot.HeightOffset = 75.0f;
	Shot.Rotation = FRotator(45.0, 60.0, 25.0);
	Shot.Damage = 30.0f;
	Shot.bHasTargetLocation = true;
	Shot.TargetLocation = FVector(400.0, 700.0, 775.0); // steep +600 cm uphill
	Shot.Trajectory.Mode = EFluxPrimeProjectileTrajectoryMode::BallisticArc;

	TestTrue(TEXT("Steep uphill ballistic shot accepted"), Subsystem->SubmitShot(Config, Shot));

	UNiagaraDataChannelHandler* ChannelHandler = UNiagaraDataChannelLibrary::GetNiagaraDataChannel(World, Config.SpawnChannel);
	if (TestNotNull(TEXT("Global channel handler exists"), ChannelHandler))
	{
		FNiagaraDataChannelDataPtr Data = ChannelHandler->FindData(FNiagaraDataChannelSearchParameters(), ENiagaraResourceAccess::ReadOnly);
		if (TestTrue(TEXT("Global channel data exists"), Data.IsValid()))
		{
			Data->ConsumePublishRequests(ChannelHandler, TG_PostUpdateWork);
			FNiagaraDataBufferRef Buffer = Data->GetCPUData(false);
			if (TestTrue(TEXT("CPU buffer exists"), Buffer != nullptr && Buffer->GetNumInstances() == 1))
			{
				const FNiagaraDataSetCompiledData& Layout = Config.SpawnChannel->Get()->GetLayoutInfo()->GetDataSetCompiledData();
				const auto* Direction = Layout.FindVariableLayoutInfo({FNiagaraTypeDefinition::GetVec3Def(), TEXT("Direction")});
				const auto* Orientation = Layout.FindVariableLayoutInfo({FNiagaraTypeDefinition::GetQuatDef(), TEXT("Orientation")});
				const auto* LaunchVelocity = Layout.FindVariableLayoutInfo({FNiagaraTypeDefinition::GetVec3Def(), TEXT("LaunchVelocity")});
				const auto* Gravity = Layout.FindVariableLayoutInfo({FNiagaraTypeDefinition::GetFloatDef(), TEXT("Gravity")});
				const auto* FlightTime = Layout.FindVariableLayoutInfo({FNiagaraTypeDefinition::GetFloatDef(), TEXT("FlightTime")});

				if (TestTrue(TEXT("All ballistic & muzzle NDC vars exist"),
					Direction && Orientation && LaunchVelocity && Gravity && FlightTime))
				{
					const uint32 D = Direction->GetFloatComponentStart();
					const FVector ActualDir(*Buffer->GetInstancePtrFloat(D, 0), *Buffer->GetInstancePtrFloat(D + 1, 0),
						*Buffer->GetInstancePtrFloat(D + 2, 0));
					TestTrue(TEXT("Muzzle Direction Z stays 0 on steep uphill shot"), FMath::IsNearlyZero(ActualDir.Z, 0.0001));
					TestTrue(TEXT("Muzzle Direction matches horizontal forward"),
						ActualDir.Equals(FluxPrimeBallisticMath::MakeHorizontalForward(Shot.Rotation), 0.0001));

					const uint32 Q = Orientation->GetFloatComponentStart();
					const FQuat ActualQuat(*Buffer->GetInstancePtrFloat(Q, 0), *Buffer->GetInstancePtrFloat(Q + 1, 0),
						*Buffer->GetInstancePtrFloat(Q + 2, 0), *Buffer->GetInstancePtrFloat(Q + 3, 0));
					const FRotator ActualRot = ActualQuat.Rotator();
					TestTrue(TEXT("Muzzle Orientation pitch stays 0"), FMath::IsNearlyZero(ActualRot.Pitch, 0.01));
					TestTrue(TEXT("Muzzle Orientation preserves yaw and roll"),
						ActualQuat.Equals(FluxPrimeBallisticMath::MakeHorizontalOrientation(Shot.Rotation), 0.0001));

					const uint32 V = LaunchVelocity->GetFloatComponentStart();
					const float Vz = *Buffer->GetInstancePtrFloat(V + 2, 0);
					TestTrue(TEXT("Ballistic LaunchVelocity pitches strongly upward"), Vz > 500.0f);
					TestEqual(TEXT("Ballistic Gravity published"), *Buffer->GetInstancePtrFloat(Gravity->GetFloatComponentStart(), 0), Shot.Trajectory.Gravity);
					TestTrue(TEXT("Ballistic FlightTime positive"), *Buffer->GetInstancePtrFloat(FlightTime->GetFloatComponentStart(), 0) > 0.0f);
				}
			}
		}
	}

	Subsystem->ShutdownBatch();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeProjectileAnalyticSweepExpiryAndSwapPopTest, "FluxPrime.Medium.ProjectileBatch.AnalyticSweepExpiryAndSwapPop",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeProjectileAnalyticSweepExpiryAndSwapPopTest::RunTest(const FString& Parameters)
{
	UWorld* World = FindProjectileBatchEditorWorld();
	if (!TestNotNull(TEXT("Editor world available"), World)) return false;

	UNiagaraSystem* BatchSystem = LoadProjectileBatchTestSystem();
	if (!TestNotNull(TEXT("Batch Niagara system available"), BatchSystem)) return false;

	UFluxPrimeCrowdsProjectileBatchSubsystem* Subsystem = World->GetSubsystem<UFluxPrimeCrowdsProjectileBatchSubsystem>();
	if (!TestNotNull(TEXT("Batch subsystem available"), Subsystem)) return false;

	Subsystem->ShutdownBatch();

	FFluxPrimeProjectileBatchConfig Config;
	Config.System = BatchSystem;
	Config.SpawnChannel = MakeProjectileTestChannel();
	Config.bUseAnalyticSimulation = true;

	// 1. Mid-arc ballistic hit on target applies damage once and removes shot via swap-and-pop.
	const FVector ArcStart(150000.0, 150000.0, 100.0);
	const FVector ArcTarget(151200.0, 150000.0, 100.0);
	FFluxPrimeProjectileTrajectoryConfig ArcTrajectory;
	ArcTrajectory.Mode = EFluxPrimeProjectileTrajectoryMode::BallisticArc;

	FFluxPrimeProjectileLaunchSolution ArcSolution;
	TestTrue(TEXT("Mid-arc solution succeeds"),
		FluxPrimeBallisticMath::SolveShot(ArcStart, FRotator::ZeroRotator, ArcTarget, true, ArcTrajectory, ArcSolution));
	const FVector MidArcPos = FluxPrimeBallisticMath::EvaluatePosition(
		ArcSolution.StartPosition, ArcSolution.LaunchVelocity, ArcSolution.Gravity, ArcSolution.FlightTime * 0.5f);

	FActorSpawnParameters SpawnParams;
	SpawnParams.ObjectFlags |= RF_Transient;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	AFluxPrimeCrowdsProjectileTestTarget* ArcHitTarget = World->SpawnActor<AFluxPrimeCrowdsProjectileTestTarget>(
		MidArcPos, FRotator::ZeroRotator, SpawnParams);
	if (!TestNotNull(TEXT("Mid-arc test target spawned"), ArcHitTarget)) return false;

	FFluxPrimeProjectileShot ArcShot;
	ArcShot.Location = ArcStart;
	ArcShot.HeightOffset = 0.0f;
	ArcShot.Rotation = FRotator::ZeroRotator;
	ArcShot.Damage = 37.0f;
	ArcShot.bHasTargetLocation = true;
	ArcShot.TargetLocation = ArcTarget;
	ArcShot.Trajectory = ArcTrajectory;

	TestTrue(TEXT("Mid-arc ballistic shot submitted"), Subsystem->SubmitShot(Config, ArcShot));
	TestEqual(TEXT("One analytic shot in flight"), Subsystem->GetInFlightShotCount(), 1);

	const int32 Steps = 20;
	const float StepDt = (ArcSolution.FlightTime * 0.7f) / static_cast<float>(Steps);
	for (int32 Step = 0; Step < Steps; ++Step)
	{
		Subsystem->StepInFlightProjectiles(StepDt);
	}
	TestEqual(TEXT("Mid-arc target took exact damage once"), ArcHitTarget->GetTotalDamage(), 37.0f);
	TestEqual(TEXT("Mid-arc target received exactly one damage event"), ArcHitTarget->GetDamageEventCount(), 1);
	TestEqual(TEXT("Hit projectile removed from InFlightProjectiles"), Subsystem->GetInFlightShotCount(), 0);

	// 2. Simultaneous expiry + hit + miss in one step exercises reverse swap-and-pop without skipping neighbors.
	const FVector StraightOrigin(160000.0, 160000.0, 100.0);
	AFluxPrimeCrowdsProjectileTestTarget* StraightHitTarget = World->SpawnActor<AFluxPrimeCrowdsProjectileTestTarget>(
		StraightOrigin + FVector(300.0, 0.0, 0.0), FRotator::ZeroRotator, SpawnParams);
	if (!TestNotNull(TEXT("Straight test target spawned"), StraightHitTarget))
	{
		ArcHitTarget->Destroy();
		return false;
	}

	// Shot A: misses and expires quickly (T = 0.1 s).
	FFluxPrimeProjectileShot ShotA;
	ShotA.Location = StraightOrigin + FVector(0.0, 1000.0, 0.0);
	ShotA.Rotation = FRotator::ZeroRotator;
	ShotA.Damage = 10.0f;
	ShotA.Trajectory.Mode = EFluxPrimeProjectileTrajectoryMode::Straight;
	ShotA.Trajectory.StraightSpeed = 1000.0f;
	ShotA.Trajectory.MaxRange = 100.0f;

	// Shot B: hits StraightHitTarget at X=+300 during 0.5 s step.
	FFluxPrimeProjectileShot ShotB;
	ShotB.Location = StraightOrigin;
	ShotB.Rotation = FRotator::ZeroRotator;
	ShotB.Damage = 22.0f;
	ShotB.Trajectory.Mode = EFluxPrimeProjectileTrajectoryMode::Straight;
	ShotB.Trajectory.StraightSpeed = 1000.0f;
	ShotB.Trajectory.MaxRange = 2000.0f;

	// Shot C: misses and expires quickly (T = 0.1 s), placed after Shot B to test swap-pop into B's neighbor.
	FFluxPrimeProjectileShot ShotC = ShotA;
	ShotC.Location = StraightOrigin + FVector(0.0, 2000.0, 0.0);

	// Shot D: survives 0.5 s step (T = 2.0 s, misses).
	FFluxPrimeProjectileShot ShotD = ShotA;
	ShotD.Location = StraightOrigin + FVector(0.0, 3000.0, 0.0);
	ShotD.Trajectory.MaxRange = 2000.0f;

	TestTrue(TEXT("Shot A submitted"), Subsystem->SubmitShot(Config, ShotA));
	TestTrue(TEXT("Shot B submitted"), Subsystem->SubmitShot(Config, ShotB));
	TestTrue(TEXT("Shot C submitted"), Subsystem->SubmitShot(Config, ShotC));
	TestTrue(TEXT("Shot D submitted"), Subsystem->SubmitShot(Config, ShotD));
	TestEqual(TEXT("Four shots in flight before step"), Subsystem->GetInFlightShotCount(), 4);

	Subsystem->StepInFlightProjectiles(0.5f);
	TestEqual(TEXT("Shot B hit target even with adjacent expiries"), StraightHitTarget->GetTotalDamage(), 22.0f);
	TestEqual(TEXT("Shot B hit once"), StraightHitTarget->GetDamageEventCount(), 1);
	TestEqual(TEXT("Only Shot D survives 0.5s step"), Subsystem->GetInFlightShotCount(), 1);
	if (const FFluxPrimeInFlightProjectile* Survivor = Subsystem->GetInFlightShotData(0))
	{
		TestTrue(TEXT("Surviving shot is Shot D"), Survivor->StartPosition.Equals(ShotD.Location, 0.1));
		TestTrue(TEXT("Surviving shot advanced ElapsedTime to 0.5s"), FMath::IsNearlyEqual(Survivor->ElapsedTime, 0.5f, 0.001f));
	}

	// Expire Shot D.
	Subsystem->StepInFlightProjectiles(2.0f);
	TestEqual(TEXT("All shots expired cleanly"), Subsystem->GetInFlightShotCount(), 0);

	StraightHitTarget->Destroy();
	ArcHitTarget->Destroy();
	Subsystem->ShutdownBatch();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeProjectileAnalyticCapacityAndRollbackTest, "FluxPrime.Medium.ProjectileBatch.AnalyticCapacityAndRollback",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeProjectileAnalyticCapacityAndRollbackTest::RunTest(const FString& Parameters)
{
	UWorld* World = FindProjectileBatchEditorWorld();
	if (!TestNotNull(TEXT("Editor world available"), World)) return false;

	UNiagaraSystem* BatchSystem = LoadProjectileBatchTestSystem();
	if (!TestNotNull(TEXT("Batch Niagara system available"), BatchSystem)) return false;

	UFluxPrimeCrowdsProjectileBatchSubsystem* Subsystem = World->GetSubsystem<UFluxPrimeCrowdsProjectileBatchSubsystem>();
	if (!TestNotNull(TEXT("Batch subsystem available"), Subsystem)) return false;

	Subsystem->ShutdownBatch();

	FFluxPrimeProjectileBatchConfig Config;
	Config.System = BatchSystem;
	Config.SpawnChannel = MakeProjectileTestChannel();
	Config.bUseAnalyticSimulation = true;
	Config.MaxInFlightShots = 4;

	FFluxPrimeProjectileShot Shot;
	Shot.Location = FVector(0.0, 0.0, 100.0);
	Shot.Damage = 12.0f;

	// 2 immediate in-flight shots.
	TestTrue(TEXT("Immediate shot 1 accepted"), Subsystem->SubmitShot(Config, Shot));
	TestTrue(TEXT("Immediate shot 2 accepted"), Subsystem->SubmitShot(Config, Shot));
	TestEqual(TEXT("2 shots in flight"), Subsystem->GetInFlightShotCount(), 2);
	TestEqual(TEXT("0 shots pending"), Subsystem->GetPendingInFlightCount(), 0);

	// 2 batched pending shots fill MaxInFlightShots = 4.
	Subsystem->BeginFrameBatch();
	TestTrue(TEXT("Pending shot 3 accepted"), Subsystem->SubmitShot(Config, Shot));
	TestTrue(TEXT("Pending shot 4 accepted"), Subsystem->SubmitShot(Config, Shot));
	TestEqual(TEXT("2 shots pending in-flight"), Subsystem->GetPendingInFlightCount(), 2);
	TestFalse(TEXT("5th shot rejected across InFlight + Pending"), Subsystem->SubmitShot(Config, Shot));
	TestEqual(TEXT("Rejection reason is CapacityExceeded"), Subsystem->GetLastRejection(), EFluxPrimeProjectileRejection::CapacityExceeded);

	// Forced NDC write failure cancels pending in-flight entries without disturbing live shots.
	Subsystem->SetForceNextWriteFailureForTests(true);
	TestFalse(TEXT("Forced write failure fails FlushPendingShots"), Subsystem->FlushPendingShots());
	TestEqual(TEXT("Pending in-flight cleared on write failure"), Subsystem->GetPendingInFlightCount(), 0);
	TestEqual(TEXT("Live in-flight count preserved"), Subsystem->GetInFlightShotCount(), 2);

	// Reclaimed pending capacity accepts 2 fresh shots and commits them to InFlightProjectiles on flush.
	Subsystem->BeginFrameBatch();
	TestTrue(TEXT("Fresh shot 3 accepted after rollback"), Subsystem->SubmitShot(Config, Shot));
	TestTrue(TEXT("Fresh shot 4 accepted after rollback"), Subsystem->SubmitShot(Config, Shot));
	TestTrue(TEXT("Recovery flush succeeds"), Subsystem->FlushPendingShots());
	TestEqual(TEXT("Pending in-flight empty after flush"), Subsystem->GetPendingInFlightCount(), 0);
	TestEqual(TEXT("All 4 shots now live in-flight"), Subsystem->GetInFlightShotCount(), 4);

	Subsystem->ShutdownBatch();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeProjectileAnalyticPauseFreezeTest, "FluxPrime.Medium.ProjectileBatch.AnalyticPauseFreeze",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeProjectileAnalyticPauseFreezeTest::RunTest(const FString& Parameters)
{
	UNiagaraSystem* BatchSystem = LoadProjectileBatchTestSystem();
	if (!TestNotNull(TEXT("Batch Niagara system available"), BatchSystem)) return false;

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("Isolated game world created"), World)) return false;

	UFluxPrimeCrowdsProjectileBatchSubsystem* Subsystem = World->GetSubsystem<UFluxPrimeCrowdsProjectileBatchSubsystem>();
	if (!TestNotNull(TEXT("Batch subsystem available on game world"), Subsystem))
	{
		World->DestroyWorld(false);
		return false;
	}

	APlayerState* Pauser = World->SpawnActor<APlayerState>();
	const FVector Origin(5000.0, 5000.0, 100.0);
	AFluxPrimeCrowdsProjectileTestTarget* Target = World->SpawnActor<AFluxPrimeCrowdsProjectileTestTarget>(
		Origin + FVector(300.0, 0.0, 0.0), FRotator::ZeroRotator);
	if (!TestNotNull(TEXT("Pause freeze target spawned"), Target))
	{
		World->DestroyWorld(false);
		return false;
	}

	FFluxPrimeProjectileBatchConfig Config;
	Config.System = BatchSystem;
	Config.SpawnChannel = MakeProjectileTestChannel();
	Config.bUseAnalyticSimulation = true;

	FFluxPrimeProjectileShot Shot;
	Shot.Location = Origin;
	Shot.Rotation = FRotator::ZeroRotator;
	Shot.Damage = 19.0f;
	Shot.Trajectory.Mode = EFluxPrimeProjectileTrajectoryMode::Straight;
	Shot.Trajectory.StraightSpeed = 1000.0f;
	Shot.Trajectory.MaxRange = 2000.0f;

	TestTrue(TEXT("Shot accepted while unpaused"), Subsystem->SubmitShot(Config, Shot));
	TestEqual(TEXT("1 shot in flight"), Subsystem->GetInFlightShotCount(), 1);

	// Pause world and verify ElapsedTime freezes and zero sweeps/damage occur.
	World->GetWorldSettings()->SetPauserPlayerState(Pauser);
	TestFalse(TEXT("IsTickableWhenPaused is false"), Subsystem->IsTickableWhenPaused());
	Subsystem->StepInFlightProjectiles(0.5f);
	Subsystem->StepInFlightProjectiles(0.5f);
	if (const FFluxPrimeInFlightProjectile* Frozen = Subsystem->GetInFlightShotData(0))
	{
		TestEqual(TEXT("ElapsedTime frozen at 0 while paused"), Frozen->ElapsedTime, 0.0f);
	}
	TestEqual(TEXT("Zero damage while paused"), Target->GetDamageEventCount(), 0);
	TestEqual(TEXT("Shot remains in flight while paused"), Subsystem->GetInFlightShotCount(), 1);

	// Unpause and verify smooth resume and hit delivery.
	World->GetWorldSettings()->SetPauserPlayerState(nullptr);
	Subsystem->StepInFlightProjectiles(0.5f);
	TestEqual(TEXT("Target receives exact damage after unpause"), Target->GetTotalDamage(), 19.0f);
	TestEqual(TEXT("Target hit once after unpause"), Target->GetDamageEventCount(), 1);
	TestEqual(TEXT("Shot removed after post-resume impact"), Subsystem->GetInFlightShotCount(), 0);

	Subsystem->ShutdownBatch();
	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeProjectileShooterCompactionIsolationTest, "FluxPrime.Medium.ProjectileBatch.ShooterCompactionIsolation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeProjectileShooterCompactionIsolationTest::RunTest(const FString& Parameters)
{
	UWorld* World = FindProjectileBatchEditorWorld();
	if (!TestNotNull(TEXT("Editor world available"), World)) return false;

	UNiagaraSystem* BatchSystem = LoadProjectileBatchTestSystem();
	if (!TestNotNull(TEXT("Batch Niagara system available"), BatchSystem)) return false;

	UFluxPrimeCrowdsProjectileBatchSubsystem* Subsystem = World->GetSubsystem<UFluxPrimeCrowdsProjectileBatchSubsystem>();
	if (!TestNotNull(TEXT("Batch subsystem available"), Subsystem)) return false;

	Subsystem->ShutdownBatch();

	TArray<FFluxPrimeArchetypeDataStore> Stores;
	Stores.SetNum(1);
	FFluxPrimeArchetypeDataStore& Store = Stores[0];
	Store.SetTotalEntityCount(2);
	Store.SetActiveEntityCount(2);
	Store.AddBuffer(TAG_ProjBatchTestLocation, TBaseStructure<FVector>::Get(), sizeof(FVector), 2);
	Store.AddBuffer(TAG_ProjBatchTestRotation, TBaseStructure<FRotator>::Get(), sizeof(FRotator), 2);
	Store.AddBuffer(TAG_ProjBatchTestTargetLocation, TBaseStructure<FVector>::Get(), sizeof(FVector), 2);
	Store.AddBuffer(TAG_ProjBatchTestRequest, FFluxPrimeWrapperBool::StaticStruct(), sizeof(FFluxPrimeWrapperBool), 2);
	Store.AddBuffer(TAG_ProjBatchTestAlive, FFluxPrimeWrapperBool::StaticStruct(), sizeof(FFluxPrimeWrapperBool), 2);

	auto* Locations = reinterpret_cast<FVector*>(Store.GetRawBufferData(Store.GetDataID(TAG_ProjBatchTestLocation)));
	auto* Rotations = reinterpret_cast<FRotator*>(Store.GetRawBufferData(Store.GetDataID(TAG_ProjBatchTestRotation)));
	auto* Targets = reinterpret_cast<FVector*>(Store.GetRawBufferData(Store.GetDataID(TAG_ProjBatchTestTargetLocation)));
	auto* Requests = reinterpret_cast<FFluxPrimeWrapperBool*>(Store.GetRawBufferData(Store.GetDataID(TAG_ProjBatchTestRequest)));
	auto* Alive = reinterpret_cast<FFluxPrimeWrapperBool*>(Store.GetRawBufferData(Store.GetDataID(TAG_ProjBatchTestAlive)));

	const FVector ShooterPos(170000.0, 170000.0, 100.0);
	const FVector TargetPos(171000.0, 170000.0, 175.0);
	Locations[0] = ShooterPos;
	Rotations[0] = FRotator::ZeroRotator;
	Targets[0] = TargetPos;
	Requests[0].ValueBool = true;
	Alive[0].ValueBool = true;
	Alive[1].ValueBool = false;

	FFluxPrimeCrowdsProjectileAbility ProjectileAbility;
	ProjectileAbility.Identity = TAG_ProjBatchTestAbility;
	ProjectileAbility.bUseBatchedProjectiles = true;
	ProjectileAbility.bUseAnalyticSimulation = true;
	ProjectileAbility.BatchedProjectileSystem = BatchSystem;
	ProjectileAbility.ProjectileSpawnChannel = MakeProjectileTestChannel();
	ProjectileAbility.Trajectory.Mode = EFluxPrimeProjectileTrajectoryMode::BallisticArc;

	struct FCompactionTestAbilitySystem : public FFluxPrimeCrowdsAbilitySystem
	{
		void AddAbilityFragment(FInstancedStruct&& Fragment) { AbilityFragments.Add(MoveTemp(Fragment)); }
	};

	FCompactionTestAbilitySystem AbilitySystem;
	AbilitySystem.DataTagConfig.EntityDataLocationConfig.EntityDataTag = TAG_ProjBatchTestLocation;
	AbilitySystem.DataTagConfig.EntityDataLocationConfig.ExpectedStructType = TBaseStructure<FVector>::Get();
	AbilitySystem.DataTagConfig.EntityDataRotationConfig.EntityDataTag = TAG_ProjBatchTestRotation;
	AbilitySystem.DataTagConfig.EntityDataRotationConfig.ExpectedStructType = TBaseStructure<FRotator>::Get();
	AbilitySystem.DataTagConfig.EntityDataRequestAbilityConfig.EntityDataTag = TAG_ProjBatchTestRequest;
	AbilitySystem.DataTagConfig.EntityDataRequestAbilityConfig.ExpectedStructType = FFluxPrimeWrapperBool::StaticStruct();
	AbilitySystem.DataTagConfig.EntityDataConditionAliveConfig.EntityDataTag = TAG_ProjBatchTestAlive;
	AbilitySystem.DataTagConfig.EntityDataConditionAliveConfig.ExpectedStructType = FFluxPrimeWrapperBool::StaticStruct();
	AbilitySystem.DataTagConfig.EntityDataTargetLocationConfig.EntityDataTag = TAG_ProjBatchTestTargetLocation;
	AbilitySystem.AddAbilityFragment(FInstancedStruct::Make(ProjectileAbility));

	TArray<FGameplayTag> CatalogIdentities = { TAG_ProjBatchTestAbility };
	FFluxPrimeCrowdsAbilitySystemsContext AbilityContext;
	AbilityContext.world = World;
	AbilityContext.catalogAbilityFragmentIdentity = &CatalogIdentities;
	AbilityContext.dataStores = &Stores;
	AbilityContext.damageMapping = { 44.0f };

	AbilitySystem.Initialized(AbilityContext);
	AbilitySystem.ExecuteSystem(0.016f, Stores);
	if (!TestEqual(TEXT("One ballistic shot queued and flushed"), Subsystem->GetInFlightShotCount(), 1))
	{
		Subsystem->ShutdownBatch();
		return false;
	}

	const FFluxPrimeInFlightProjectile SnapshotBefore = *Subsystem->GetInFlightShotData(0);

	// Simulate shooter death, compaction swap, and row recycling with different data.
	Locations[0] = FVector(-99999.0, -99999.0, -99999.0);
	Targets[0] = FVector::ZeroVector;
	Alive[0].ValueBool = false;
	Store.SetActiveEntityCount(0);
	Stores.Empty();

	const FFluxPrimeInFlightProjectile* AfterMutation = Subsystem->GetInFlightShotData(0);
	if (TestNotNull(TEXT("In-flight projectile survives store mutation/destruction"), AfterMutation))
	{
		TestTrue(TEXT("StartPosition unchanged"), AfterMutation->StartPosition.Equals(SnapshotBefore.StartPosition, 0.001));
		TestTrue(TEXT("LaunchVelocity unchanged"), AfterMutation->LaunchVelocity.Equals(SnapshotBefore.LaunchVelocity, 0.001));
		TestEqual(TEXT("Damage unchanged"), AfterMutation->Damage, 44.0f);
		TestEqual(TEXT("ShotId unchanged"), AfterMutation->ShotId, SnapshotBefore.ShotId);
	}

	FActorSpawnParameters SpawnParams;
	SpawnParams.ObjectFlags |= RF_Transient;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AFluxPrimeCrowdsProjectileTestTarget* TargetActor = World->SpawnActor<AFluxPrimeCrowdsProjectileTestTarget>(
		TargetPos, FRotator::ZeroRotator, SpawnParams);
	if (TestNotNull(TEXT("Landing target spawned"), TargetActor))
	{
		const int32 Steps = 30;
		const float StepDt = (SnapshotBefore.FlightTime + 0.05f) / static_cast<float>(Steps);
		for (int32 Step = 0; Step < Steps; ++Step)
		{
			Subsystem->StepInFlightProjectiles(StepDt);
		}
		TestEqual(TEXT("Detached projectile still delivers exact damage at target"), TargetActor->GetTotalDamage(), 44.0f);
		TargetActor->Destroy();
	}

	Subsystem->ShutdownBatch();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeProjectileAbilitySystemOptionalTargetTest, "FluxPrime.Medium.ProjectileBatch.AbilitySystemOptionalTarget",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeProjectileAbilitySystemOptionalTargetTest::RunTest(const FString& Parameters)
{
	UWorld* World = FindProjectileBatchEditorWorld();
	if (!TestNotNull(TEXT("Editor world available"), World)) return false;

	UNiagaraSystem* BatchSystem = LoadProjectileBatchTestSystem();
	if (!TestNotNull(TEXT("Batch Niagara system available"), BatchSystem)) return false;

	UFluxPrimeCrowdsProjectileBatchSubsystem* Subsystem = World->GetSubsystem<UFluxPrimeCrowdsProjectileBatchSubsystem>();
	if (!TestNotNull(TEXT("Batch subsystem available"), Subsystem)) return false;

	struct FOptionalTargetAbilitySystem : public FFluxPrimeCrowdsAbilitySystem
	{
		void AddAbilityFragment(FInstancedStruct&& Fragment) { AbilityFragments.Add(MoveTemp(Fragment)); }
	};

	const auto RunScenario = [&](bool bBindTargetTag, EFluxPrimeProjectileTrajectoryMode Mode, FVector TargetLoc)
	{
		Subsystem->ShutdownBatch();

		TArray<FFluxPrimeArchetypeDataStore> Stores;
		Stores.SetNum(1);
		FFluxPrimeArchetypeDataStore& Store = Stores[0];
		Store.SetTotalEntityCount(1);
		Store.SetActiveEntityCount(1);
		Store.AddBuffer(TAG_ProjBatchTestLocation, TBaseStructure<FVector>::Get(), sizeof(FVector), 1);
		Store.AddBuffer(TAG_ProjBatchTestRotation, TBaseStructure<FRotator>::Get(), sizeof(FRotator), 1);
		Store.AddBuffer(TAG_ProjBatchTestRequest, FFluxPrimeWrapperBool::StaticStruct(), sizeof(FFluxPrimeWrapperBool), 1);
		Store.AddBuffer(TAG_ProjBatchTestAlive, FFluxPrimeWrapperBool::StaticStruct(), sizeof(FFluxPrimeWrapperBool), 1);
		if (bBindTargetTag)
		{
			Store.AddBuffer(TAG_ProjBatchTestTargetLocation, TBaseStructure<FVector>::Get(), sizeof(FVector), 1);
			auto* TargetBuf = reinterpret_cast<FVector*>(Store.GetRawBufferData(Store.GetDataID(TAG_ProjBatchTestTargetLocation)));
			TargetBuf[0] = TargetLoc;
		}

		auto* Loc = reinterpret_cast<FVector*>(Store.GetRawBufferData(Store.GetDataID(TAG_ProjBatchTestLocation)));
		auto* Rot = reinterpret_cast<FRotator*>(Store.GetRawBufferData(Store.GetDataID(TAG_ProjBatchTestRotation)));
		auto* Req = reinterpret_cast<FFluxPrimeWrapperBool*>(Store.GetRawBufferData(Store.GetDataID(TAG_ProjBatchTestRequest)));
		auto* Alive = reinterpret_cast<FFluxPrimeWrapperBool*>(Store.GetRawBufferData(Store.GetDataID(TAG_ProjBatchTestAlive)));
		Loc[0] = FVector(100.0, 200.0, 50.0);
		Rot[0] = FRotator::ZeroRotator;
		Req[0].ValueBool = true;
		Alive[0].ValueBool = true;

		FFluxPrimeCrowdsProjectileAbility ProjectileAbility;
		ProjectileAbility.Identity = TAG_ProjBatchTestAbility;
		ProjectileAbility.bUseBatchedProjectiles = true;
		ProjectileAbility.bUseAnalyticSimulation = true;
		ProjectileAbility.BatchedProjectileSystem = BatchSystem;
		ProjectileAbility.ProjectileSpawnChannel = MakeProjectileTestChannel();
		ProjectileAbility.Trajectory.Mode = Mode;

		FOptionalTargetAbilitySystem AbilitySystem;
		AbilitySystem.DataTagConfig.EntityDataLocationConfig.EntityDataTag = TAG_ProjBatchTestLocation;
		AbilitySystem.DataTagConfig.EntityDataLocationConfig.ExpectedStructType = TBaseStructure<FVector>::Get();
		AbilitySystem.DataTagConfig.EntityDataRotationConfig.EntityDataTag = TAG_ProjBatchTestRotation;
		AbilitySystem.DataTagConfig.EntityDataRotationConfig.ExpectedStructType = TBaseStructure<FRotator>::Get();
		AbilitySystem.DataTagConfig.EntityDataRequestAbilityConfig.EntityDataTag = TAG_ProjBatchTestRequest;
		AbilitySystem.DataTagConfig.EntityDataRequestAbilityConfig.ExpectedStructType = FFluxPrimeWrapperBool::StaticStruct();
		AbilitySystem.DataTagConfig.EntityDataConditionAliveConfig.EntityDataTag = TAG_ProjBatchTestAlive;
		AbilitySystem.DataTagConfig.EntityDataConditionAliveConfig.ExpectedStructType = FFluxPrimeWrapperBool::StaticStruct();
		if (bBindTargetTag)
		{
			AbilitySystem.DataTagConfig.EntityDataTargetLocationConfig.EntityDataTag = TAG_ProjBatchTestTargetLocation;
		}
		TestTrue(TEXT("DataTagConfig::IsValid succeeds with or without optional target tag"), AbilitySystem.DataTagConfig.IsValid());
		AbilitySystem.AddAbilityFragment(FInstancedStruct::Make(ProjectileAbility));

		TArray<FGameplayTag> CatalogIdentities = { TAG_ProjBatchTestAbility };
		FFluxPrimeCrowdsAbilitySystemsContext Context;
		Context.world = World;
		Context.catalogAbilityFragmentIdentity = &CatalogIdentities;
		Context.dataStores = &Stores;
		Context.damageMapping = { 21.0f };

		AbilitySystem.Initialized(Context);
		TestTrue(TEXT("AbilitySystem stays valid when optional target tag is unbound or bound"), AbilitySystem.IsAllDataValid);
		AbilitySystem.ExecuteSystem(0.016f, Stores);
	};

	// 1. Unbound target + Straight mode works cleanly with g = 0.
	RunScenario(false, EFluxPrimeProjectileTrajectoryMode::Straight, FVector::ZeroVector);
	TestEqual(TEXT("Unbound Straight fires 1 shot"), Subsystem->GetInFlightShotCount(), 1);
	if (const FFluxPrimeInFlightProjectile* StraightShot = Subsystem->GetInFlightShotData(0))
	{
		TestEqual(TEXT("Unbound Straight Gravity is 0"), StraightShot->Gravity, 0.0f);
	}

	// 2. Unbound target + BallisticArc rejects cleanly instead of aiming at (0,0,0).
	RunScenario(false, EFluxPrimeProjectileTrajectoryMode::BallisticArc, FVector::ZeroVector);
	TestEqual(TEXT("Unbound BallisticArc rejects cleanly"), Subsystem->GetInFlightShotCount(), 0);

	// 3. Bound target + BallisticArc solves parabolic arc landing on snapshot target.
	const FVector TargetLoc(1300.0, 200.0, 325.0);
	RunScenario(true, EFluxPrimeProjectileTrajectoryMode::BallisticArc, TargetLoc);
	TestEqual(TEXT("Bound BallisticArc fires 1 shot"), Subsystem->GetInFlightShotCount(), 1);
	if (const FFluxPrimeInFlightProjectile* ArcShot = Subsystem->GetInFlightShotData(0))
	{
		TestTrue(TEXT("Bound BallisticArc uses positive Gravity"), ArcShot->Gravity > 0.0f);
		const FVector Landing = FluxPrimeBallisticMath::EvaluatePosition(
			ArcShot->StartPosition, ArcShot->LaunchVelocity, ArcShot->Gravity, ArcShot->FlightTime);
		TestTrue(TEXT("Bound BallisticArc lands on snapshot TargetLocation"), Landing.Equals(TargetLoc, 0.2));
	}

	Subsystem->ShutdownBatch();
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeProjectileWarningTest, "FluxPrime.Medium.ProjectileBatch.LandingWarning.BatchingAndRollback",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeProjectileWarningTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("Isolated warning world"), World)) return false;
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	auto* Batch = World->GetSubsystem<UFluxPrimeCrowdsProjectileBatchSubsystem>();
	UNiagaraSystem* System = LoadProjectileBatchTestSystem();
	if (!TestNotNull(TEXT("Batch subsystem"), Batch) || !TestNotNull(TEXT("Projectile system"), System)) return false;

	Batch->bEnableWarningWriterForTests = true;
	const FFluxPrimeProjectileBatchConfig Config = MakeWarningTestConfig(System);
	const FFluxPrimeProjectileShot Arc = MakeWarningTestShot();
	FFluxPrimeProjectileShot Straight = Arc;
	Straight.Trajectory.Mode = EFluxPrimeProjectileTrajectoryMode::Straight;
	FFluxPrimeProjectileShot Fallback = Arc;
	Fallback.bHasTargetLocation = false;
	Fallback.Trajectory.bFallbackToForwardWhenNoTarget = true;
	FFluxPrimeProjectileBatchConfig Override = Config;
	Override.WarningRadius = 80.0f;
	const auto Before = FFluxPrimeCrowdsProjectileDiagnostics::Get();
	const uint64 Frame = GFrameCounter;

	Batch->BeginFrameBatch();
	Batch->BeginFrameBatch();
	TestTrue(TEXT("Arc staged"), Batch->SubmitShot(Config, Arc));
	TestTrue(TEXT("Straight shot staged"), Batch->SubmitShot(Config, Straight));
	TestTrue(TEXT("Inner scope flush succeeds"), Batch->FlushPendingShots());
	TestEqual(TEXT("Only the arc stages a warning"), Batch->PendingWarnings.Num(), 1);
	TestEqual(TEXT("Inner scope commits no warning"), Batch->CommittedWarnings.Num(), 0);
	TestTrue(TEXT("Outer scope commits"), Batch->FlushPendingShots());
	TestTrue(TEXT("Direct fallback arc commits"), Batch->SubmitShot(Override, Fallback));
	TestEqual(TEXT("Scoped and direct arcs share a warning batch"), Batch->CommittedWarnings.Num(), 2);
	TestEqual(TEXT("Zero writes before world tick"), FFluxPrimeCrowdsProjectileDiagnostics::Get().WarningWriteAttempts, Before.WarningWriteAttempts);
	Batch->Tick(0.0f);
	TestEqual(TEXT("One warning write for both arcs"), FFluxPrimeCrowdsProjectileDiagnostics::Get().WarningWriteAttempts - Before.WarningWriteAttempts, uint64(1));
	TestEqual(TEXT("Two published warning rows"), FFluxPrimeCrowdsProjectileDiagnostics::Get().WarningPublished - Before.WarningPublished, uint64(2));

	auto* Handler = UNiagaraDataChannelLibrary::GetNiagaraDataChannel(World, Config.WarningVFXDataChannel);
	if (!TestNotNull(TEXT("Warning channel handler"), Handler)) return false;
	const auto Data = Handler->FindData(FNiagaraDataChannelSearchParameters(), ENiagaraResourceAccess::ReadOnly);
	if (!TestTrue(TEXT("Warning channel data"), Data.IsValid())) return false;
	Data->ConsumePublishRequests(Handler, TG_PostUpdateWork);
	const auto Buffer = Data->GetCPUData(false);
	if (!TestTrue(TEXT("Two warning rows in CPU data"), Buffer && Buffer->GetNumInstances() == 2)) return false;
	const auto& Layout = Config.WarningVFXDataChannel->Get()->GetLayoutInfo()->GetDataSetCompiledData();
	const auto* Position = Layout.FindVariableLayoutInfo({FNiagaraTypeDefinition::GetPositionDef(), TEXT("Position")});
	const auto* Radius = Layout.FindVariableLayoutInfo({FNiagaraTypeDefinition::GetFloatDef(), TEXT("Radius")});
	const auto* FlightTime = Layout.FindVariableLayoutInfo({FNiagaraTypeDefinition::GetFloatDef(), TEXT("FlightTime")});
	const auto* Normal = Layout.FindVariableLayoutInfo({FNiagaraTypeDefinition::GetVec3Def(), TEXT("Normal")});
	if (!TestTrue(TEXT("Four typed warning fields"), Position && Radius && FlightTime && Normal)) return false;
	const FVector Expected[] = {
		Arc.TargetLocation + FVector::UpVector * Config.WarningHeightOffset,
		Fallback.Location + FVector(Fallback.Trajectory.MaxRange, 0.0, Fallback.HeightOffset + Override.WarningHeightOffset)
	};
	for (uint32 Index = 0; Index < UE_ARRAY_COUNT(Expected); ++Index)
	{
		const uint32 X = Position->GetFloatComponentStart();
		const FVector Actual(*Buffer->GetInstancePtrFloat(X, Index), *Buffer->GetInstancePtrFloat(X + 1, Index),
			*Buffer->GetInstancePtrFloat(X + 2, Index));
		TestTrue(TEXT("Warning position matches solved arc endpoint plus visual offset"), Actual.Equals(Expected[Index], 0.1));
		TestEqual(TEXT("Warning radius uses fallback or positive override"),
			*Buffer->GetInstancePtrFloat(Radius->GetFloatComponentStart(), Index), Index == 0 ? Arc.Trajectory.HitRadius : Override.WarningRadius);
		TestEqual(TEXT("Warning lifetime uses exact clamped flight time"),
			*Buffer->GetInstancePtrFloat(FlightTime->GetFloatComponentStart(), Index), Arc.Trajectory.MaxFlightTime);
		TestEqual(TEXT("Unsnapped normal points up"), *Buffer->GetInstancePtrFloat(Normal->GetFloatComponentStart() + 2, Index), 1.0f);
	}

	TestTrue(TEXT("Late direct arc accepted"), Batch->SubmitShot(Config, Arc));
	Batch->FlushPendingShots(Frame);
	TestEqual(TEXT("Second flush in the same frame keeps the late warning"), Batch->CommittedWarnings.Num(), 1);
	TestEqual(TEXT("No second write the same frame"), FFluxPrimeCrowdsProjectileDiagnostics::Get().WarningWriteAttempts - Before.WarningWriteAttempts, uint64(1));
	APlayerState* Pauser = World->SpawnActor<APlayerState>();
	if (!TestNotNull(TEXT("Warning test pauser"), Pauser)) return false;
	Batch->BeginFrameBatch();
	TestTrue(TEXT("Second scoped arc staged before pause"), Batch->SubmitShot(Config, Arc));
	World->GetWorldSettings()->SetPauserPlayerState(Pauser);
	TestFalse(TEXT("Pause aborts uncommitted shot batch"), Batch->FlushPendingShots());
	TestEqual(TEXT("Pause clears staged warning"), Batch->PendingWarnings.Num(), 0);
	Batch->FlushPendingShots(Frame + 1);
	TestEqual(TEXT("Pause holds committed warning"), Batch->CommittedWarnings.Num(), 1);
	World->GetWorldSettings()->SetPauserPlayerState(nullptr);
	Batch->FlushPendingShots(Frame + 1);
	TestEqual(TEXT("Resume publishes the late warning once"), FFluxPrimeCrowdsProjectileDiagnostics::Get().WarningPublished - Before.WarningPublished, uint64(3));

	const int32 BeforeRollback = Batch->GetInFlightShotCount();
	Batch->BeginFrameBatch();
	TestTrue(TEXT("Rollback arc staged"), Batch->SubmitShot(Config, Arc));
	Batch->SetForceNextWriteFailureForTests(true);
	TestFalse(TEXT("Projectile writer failure rolls back"), Batch->FlushPendingShots());
	TestEqual(TEXT("Failed projectile write clears staged warnings"), Batch->PendingWarnings.Num(), 0);
	Batch->FlushPendingShots(Frame + 2);
	TestEqual(TEXT("Failed projectile write queues no warning write"), FFluxPrimeCrowdsProjectileDiagnostics::Get().WarningWriteAttempts - Before.WarningWriteAttempts, uint64(2));
	TestEqual(TEXT("Failed projectile write admits no shot"), Batch->GetInFlightShotCount(), BeforeRollback);

	TestTrue(TEXT("Arc admitted before warning writer failure"), Batch->SubmitShot(Config, Arc));
	Batch->bForceNextWarningWriteFailureForTests = true;
	Batch->FlushPendingShots(Frame + 2);
	TestEqual(TEXT("Warning writer failure is diagnosed"), FFluxPrimeCrowdsProjectileDiagnostics::Get().WarningWriteFailures - Before.WarningWriteFailures, uint64(1));
	TestEqual(TEXT("Warning writer failure drops cosmetic records"), Batch->CommittedWarnings.Num(), 0);
	TestEqual(TEXT("Warning writer failure preserves accepted analytic shot"), Batch->GetInFlightShotCount(), BeforeRollback + 1);
	Batch->ShutdownBatch();
	TestNull(TEXT("Shutdown clears active warning channel"), Batch->WarningChannel.Get());

	FFluxPrimeCrowdsProjectileAbility Ability;
	Ability.BatchedProjectileSystem = System;
	Ability.ProjectileSpawnChannel = MakeProjectileTestChannel();
	Ability.bSpawnLandingWarning = true;
	Ability.WarningVFXSystem = Config.WarningVFXSystem;
	Ability.WarningVFXDataChannel = MakeWarningTestChannel();
	Ability.WarningRadius = 65.0f;
	Ability.Trajectory = Arc.Trajectory;
	FFluxPrimeCrowdsProjectileAbilitySystemsContext Context;
	Context.world = World;
	Ability.InitializedProjectileAbilitySystems(Context);
	TestTrue(TEXT("Ability forwards an enabled arc to the warning batch"), Ability.ExecuteWithTarget(
		Arc.Location, Arc.Rotation, Arc.TargetLocation, true, 15.0f));
	if (!TestEqual(TEXT("Ability queues one landing warning"), Batch->CommittedWarnings.Num(), 1)) return false;
	TestEqual(TEXT("Ability forwards authored warning radius"), Batch->CommittedWarnings[0].Radius, Ability.WarningRadius);
	const auto* InFlight = Batch->GetInFlightShotData(0);
	if (!TestNotNull(TEXT("Ability launches an analytic arc"), InFlight)) return false;
	const FVector Intercept = FluxPrimeBallisticMath::EvaluatePosition(InFlight->StartPosition, InFlight->LaunchVelocity,
		InFlight->Gravity, InFlight->FlightTime * 0.5f);
	auto* Blocker = World->SpawnActor<AFluxPrimeCrowdsProjectileTestTarget>(Intercept, FRotator::ZeroRotator);
	if (!TestNotNull(TEXT("Early-hit blocker"), Blocker)) return false;
	for (int32 Step = 0; Step < 12; ++Step) Batch->StepInFlightProjectiles(0.05f);
	TestEqual(TEXT("Early hit removes the gameplay shot"), Batch->GetInFlightShotCount(), 0);
	if (!TestEqual(TEXT("Early hit retains one landing warning"), Batch->CommittedWarnings.Num(), 1)) return false;
	TestEqual(TEXT("Early hit retains the original warning lifetime"), Batch->CommittedWarnings[0].FlightTime, Arc.Trajectory.MaxFlightTime);
	const auto BeforeInterceptWarning = FFluxPrimeCrowdsProjectileDiagnostics::Get();
	Batch->FlushPendingShots(Frame + 3);
	TestEqual(TEXT("Early hit leaves the original marker publishable"),
		FFluxPrimeCrowdsProjectileDiagnostics::Get().WarningPublished - BeforeInterceptWarning.WarningPublished, uint64(1));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeProjectileWarningHeadlessTest, "FluxPrime.Medium.ProjectileBatch.LandingWarning.EligibilityAndSchema",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeProjectileWarningHeadlessTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("Isolated warning world"), World)) return false;
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	auto* Batch = World->GetSubsystem<UFluxPrimeCrowdsProjectileBatchSubsystem>();
	UNiagaraSystem* System = LoadProjectileBatchTestSystem();
	if (!TestNotNull(TEXT("Batch subsystem"), Batch) || !TestNotNull(TEXT("Projectile system"), System)) return false;

	FFluxPrimeProjectileBatchConfig Config = MakeWarningTestConfig(System);
	const FFluxPrimeProjectileShot Arc = MakeWarningTestShot();
	if (!FApp::CanEverRender())
	{
		const auto Before = FFluxPrimeCrowdsProjectileDiagnostics::Get();
		TestTrue(TEXT("Headless projectile prewarm succeeds"), Batch->PreWarm(Config));
		TestTrue(TEXT("Headless arc still accepted"), Batch->SubmitShot(Config, Arc));
		Batch->Tick(0.0f);
		TestNull(TEXT("Headless prewarm and submit create no warning component"), Batch->WarningComponent.Get());
		TestNull(TEXT("Headless path activates no warning channel"), Batch->WarningChannel.Get());
		TestEqual(TEXT("Headless path performs zero warning writes"), FFluxPrimeCrowdsProjectileDiagnostics::Get().WarningWriteAttempts, Before.WarningWriteAttempts);
		Batch->ShutdownBatch();
	}

	Batch->bEnableWarningWriterForTests = true;
#if WITH_EDITOR
	{
		TGuardValue<TEnumAsByte<EWorldType::Type>> WorldTypeGuard(World->WorldType, EWorldType::PIE);
		World->SetPlayInEditorInitialNetMode(NM_DedicatedServer);
		TestEqual(TEXT("Dedicated PIE net mode"), World->GetNetMode(), NM_DedicatedServer);
		TestFalse(TEXT("Dedicated world disallows warning publication even with the test writer"), Batch->CanQueueLandingWarnings());
		TestTrue(TEXT("Dedicated projectile prewarm succeeds"), Batch->PreWarm(Config));
		FFluxPrimeProjectileLaunchSolution DedicatedSolution;
		TestTrue(TEXT("Dedicated test arc solves"), FluxPrimeBallisticMath::SolveShot(
			Arc.Location, Arc.Rotation, Arc.TargetLocation, Arc.bHasTargetLocation, Arc.Trajectory, DedicatedSolution));
		Batch->QueueLandingWarning(Config, Arc, DedicatedSolution, Batch->CommittedWarnings);
		TestNull(TEXT("Dedicated world creates no warning listener"), Batch->WarningComponent.Get());
		TestEqual(TEXT("Dedicated world queues no warning"), Batch->CommittedWarnings.Num(), 0);
	}
	Batch->ShutdownBatch();
#endif
	Config.WarningVFXDataChannel = MakeWarningTestChannel(true, true);
	TestTrue(TEXT("Wrong channel position type leaves projectile accepted"), Batch->SubmitShot(Config, Arc));
	TestNull(TEXT("Wrong position type rejects warning channel"), Batch->WarningChannel.Get());
	Config.WarningVFXDataChannel = MakeWarningTestChannel(false);
	Config.bSnapWarningToGround = true;
	TestTrue(TEXT("Missing Normal with snap enabled leaves projectile accepted"), Batch->SubmitShot(Config, Arc));
	TestNull(TEXT("Snap requires Normal"), Batch->WarningChannel.Get());
	Config.bSnapWarningToGround = false;
	Config.bSpawnLandingWarning = false;
	TestTrue(TEXT("Opted-out arc accepted"), Batch->SubmitShot(Config, Arc));
	TestEqual(TEXT("Invalid and disabled warnings queue no records"), Batch->CommittedWarnings.Num(), 0);
	Config.bSpawnLandingWarning = true;
	FFluxPrimeProjectileShot Rejected = Arc;
	Rejected.bHasTargetLocation = false;
	TestFalse(TEXT("Unsolvable arc rejected"), Batch->SubmitShot(Config, Rejected));
	TestEqual(TEXT("Unsolvable arc queues no record"), Batch->CommittedWarnings.Num(), 0);
	TestTrue(TEXT("Three-field flat warning schema accepts arcs"), Batch->SubmitShot(Config, Arc));
	const auto BeforeFlat = FFluxPrimeCrowdsProjectileDiagnostics::Get();
	Batch->Tick(0.0f);
	TestEqual(TEXT("Flat warning publishes one row"), FFluxPrimeCrowdsProjectileDiagnostics::Get().WarningPublished - BeforeFlat.WarningPublished, uint64(1));

	Batch->ShutdownBatch();
	Config.bUseAnalyticSimulation = false;
	TestTrue(TEXT("Legacy projectile path accepts the shot"), Batch->SubmitShot(Config, Arc));
	TestNull(TEXT("Legacy arc activates no warning channel"), Batch->WarningChannel.Get());
	TestEqual(TEXT("Legacy arc queues no warning"), Batch->CommittedWarnings.Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeProjectileWarningGroundSnapTest, "FluxPrime.Medium.ProjectileBatch.LandingWarning.GroundSnap",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeProjectileWarningGroundSnapTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("Isolated ground trace world"), World)) return false;
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	auto* Batch = World->GetSubsystem<UFluxPrimeCrowdsProjectileBatchSubsystem>();
	if (!TestNotNull(TEXT("Batch subsystem"), Batch)) return false;

	FFluxPrimeProjectileBatchConfig Config;
	Config.bSnapWarningToGround = true;
	const FFluxPrimeProjectileShot Arc = MakeWarningTestShot();
	FFluxPrimeProjectileLaunchSolution Solution;
	if (!TestTrue(TEXT("Ground trace arc solves"), FluxPrimeBallisticMath::SolveShot(
		Arc.Location, Arc.Rotation, Arc.TargetLocation, true, Arc.Trajectory, Solution))) return false;

	const auto SpawnBox = [&](double Height, ECollisionChannel ObjectType, ECollisionResponse Response)
	{
		AActor* Actor = World->SpawnActor<AActor>();
		UBoxComponent* Box = NewObject<UBoxComponent>(Actor);
		Actor->SetRootComponent(Box);
		Box->SetBoxExtent(FVector(100.0, 100.0, 10.0));
		Box->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		Box->SetCollisionObjectType(ObjectType);
		Box->SetCollisionResponseToAllChannels(ECR_Ignore);
		Box->SetCollisionResponseToChannel(Config.WarningGroundTraceChannel, Response);
		Box->SetWorldLocation(Arc.TargetLocation - FVector::UpVector * Height);
		Box->RegisterComponent();
		return Box;
	};
	SpawnBox(30.0, ECC_Pawn, ECR_Block);
	SpawnBox(55.0, ECC_WorldStatic, ECR_Ignore);
	FFluxPrimeProjectileWarningRecord Record;
	TestFalse(TEXT("Pawn and ignored prop alone yield no warning"), Batch->MakeLandingWarning(Config, Arc, Solution, Record));
	UBoxComponent* Ground = SpawnBox(100.0, ECC_WorldStatic, ECR_Block);
	TestTrue(TEXT("GroundHeight finds floor beneath pawn and prop"), Batch->MakeLandingWarning(Config, Arc, Solution, Record));
	const FVector FlatExpected = Arc.TargetLocation - FVector::UpVector * (90.0 - Config.WarningHeightOffset);
	TestTrue(TEXT("Flat snapped position includes visual offset"), Record.Position.Equals(FlatExpected, 0.15));
	const FRotator Slope(25.0, 0.0, 0.0);
	Ground->SetWorldRotation(Slope);
	TestTrue(TEXT("Warning snaps to sloped floor"), Batch->MakeLandingWarning(Config, Arc, Solution, Record));
	const FVector ExpectedNormal = Slope.RotateVector(FVector::UpVector);
	TestTrue(TEXT("Slope supplies normalized ground normal"), Record.Normal.Equals(ExpectedNormal, 0.01));
	const FVector SurfacePoint = Record.Position - Record.Normal * Config.WarningHeightOffset;
	TestTrue(TEXT("Slope position retains the solved XY after removing normal offset"), FVector::DistSquared2D(SurfacePoint, Arc.TargetLocation) < 0.01);
	TestEqual(TEXT("Ground snap preserves the solved lifetime"), Record.FlightTime, Solution.FlightTime);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeProjectileImpactVFXTest, "FluxPrime.Medium.ProjectileBatch.ImpactVFX",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeProjectileImpactVFXTest::RunTest(const FString& Parameters)
{
	using EHitType = EFluxPrimeCrowdsProjectileHitType;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("Isolated impact world"), World)) return false;
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	auto* Batch = World->GetSubsystem<UFluxPrimeCrowdsProjectileBatchSubsystem>();
	auto* VFX = World->GetSubsystem<UFluxPrimeCrowdsVFXSubsystem>();
	if (!TestNotNull(TEXT("Projectile batch subsystem"), Batch) || !TestNotNull(TEXT("Ability VFX subsystem"), VFX)) return false;

	FFluxPrimeCrowdsProjectileAbility Ability;
	Ability.BatchedProjectileSystem = NewObject<UNiagaraSystem>();
	Ability.ProjectileSpawnChannel = MakeProjectileTestChannel();
	Ability.ImpactVFXSystem = NewObject<UNiagaraSystem>();
	Ability.ImpactVFXDataChannel = MakeAbilityVFXTestChannel(true);
	Ability.Trajectory.StraightSpeed = 1000.0f;
	Ability.Trajectory.MaxRange = 250.0f;
	Ability.Trajectory.HitRadius = 5.0f;
	Ability.MaxImpactVFXPerTick = 8;
	FFluxPrimeCrowdsProjectileAbilitySystemsContext Context;
	Context.world = World;

	TArray<FFluxPrimeCrowdsAbilityVFXRecord> Rows;
	int32 WriteAttempts = 0;
	bool bFailWrite = false;
	VFX->AbilityVFXTestWriter = [&](const UNiagaraDataChannelAsset* Channel, TConstArrayView<FFluxPrimeCrowdsAbilityVFXRecord> BatchRows)
	{
		TestTrue(TEXT("Only the impact channel is written"), Channel == Ability.ImpactVFXDataChannel);
		Rows.Append(BatchRows.GetData(), BatchRows.Num());
		++WriteAttempts;
		return !bFailWrite;
	};
	Ability.InitializedProjectileAbilitySystems(Context);
	TestEqual(TEXT("Impact listener pre-warms once"), VFX->GetListenerCount(), 1);
	TestEqual(TEXT("Pre-warm writes no seed rows"), WriteAttempts, 0);

	const FVector Origin(16000.0, 16000.0, 100.0);
	const double Lane = 1000.0;
	const FVector ContactOrigin = Origin + FVector(0.0, 2 * Lane, 0.0);
	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	auto* Pawn = World->SpawnActor<APawn>(FVector::ZeroVector, FRotator::ZeroRotator, SpawnParams);
	auto* Ground = World->SpawnActor<AActor>();
	auto* Target = World->SpawnActor<AFluxPrimeCrowdsProjectileTestTarget>(
		ContactOrigin + FVector(150.0, 0.0, 0.0), FRotator::ZeroRotator, SpawnParams);
	auto* Overlap = World->SpawnActor<AActor>();
	if (!TestTrue(TEXT("Impact collision fixtures spawned"), Pawn && Ground && Target && Overlap)) return false;
	AddAbilityTestBlockingBox(Pawn, Origin + FVector(150.0, 0.0, 0.0), FVector(20.0), ECC_Pawn);
	AddAbilityTestBlockingBox(Ground, Origin + FVector(150.0, Lane, -100.0), FVector(100.0, 100.0, 10.0), ECC_WorldStatic);
	const FVector OverlapStart = Origin + FVector(3.0, 3 * Lane, 0.0);
	AddAbilityTestBlockingBox(Overlap, OverlapStart - FVector(3.0, 0.0, 0.0), FVector(15.0), ECC_WorldStatic);

	const FVector MuzzleOffset = FVector::UpVector * 75.0;
	const auto Fire = [&](const FVector& Start)
	{
		// The ability adds its authored muzzle height before solving the shot.
		return Ability.ExecuteWithTarget(Start - MuzzleOffset, FRotator::ZeroRotator, FVector::ZeroVector, false, 19.0f);
	};
	const FVector ExpiryOffStart = Origin + FVector(0.0, 4 * Lane, 0.0);
	const FVector ExpiryOnStart = Origin + FVector(0.0, 5 * Lane, 0.0);
	TestTrue(TEXT("Pawn lane launches"), Fire(Origin));
	Ability.Trajectory.Mode = EFluxPrimeProjectileTrajectoryMode::BallisticArc;
	TestTrue(TEXT("Ground lane launches an arc into the floor"), Ability.ExecuteWithTarget(
		Origin + FVector(0.0, Lane, 0.0) - MuzzleOffset, FRotator::ZeroRotator,
		Origin + FVector(160.0, Lane, -100.0), true, 19.0f));
	Ability.Trajectory.Mode = EFluxPrimeProjectileTrajectoryMode::Straight;
	TestTrue(TEXT("World blocker lane launches"), Fire(ContactOrigin));
	TestTrue(TEXT("Initial penetration lane launches"), Fire(OverlapStart));
	TestTrue(TEXT("Default expiry lane launches"), Fire(ExpiryOffStart));
	Ability.bImpactVFXOnExpiry = true;
	TestTrue(TEXT("Opt-in expiry lane launches"), Fire(ExpiryOnStart));

	Batch->BeginFrameBatch();
	TestTrue(TEXT("Rejected launch first stages"), Fire(Origin + FVector(0.0, 6 * Lane, 0.0)));
	Batch->SetForceNextWriteFailureForTests(true);
	TestFalse(TEXT("Launch publication fails and rolls back"), Batch->FlushPendingShots());
	TestEqual(TEXT("Only accepted projectiles enter flight"), Batch->GetInFlightShotCount(), 6);

	FHitResult ContactHits[4];
	for (int32 Index = 0; Index < UE_ARRAY_COUNT(ContactHits); ++Index)
	{
		const auto* Shot = Batch->GetInFlightShotData(Index);
		if (!TestNotNull(TEXT("Accepted shot for contact fixture"), Shot)) return false;
		const FVector End = FluxPrimeBallisticMath::EvaluatePosition(
			Shot->StartPosition, Shot->LaunchVelocity, Shot->Gravity, Shot->FlightTime);
		const FCollisionQueryParams Query(SCENE_QUERY_STAT(FluxPrimeImpactVFXContactFixture), false);
		if (!TestTrue(FString::Printf(TEXT("Lane %d supplies an engine contact"), Index),
			World->SweepSingleByChannel(ContactHits[Index], Shot->StartPosition, End, FQuat::Identity,
				Shot->CollisionChannel, FCollisionShape::MakeSphere(Shot->HitRadius), Query))) return false;
		TestEqual(TEXT("Only the initial overlap lane starts penetrating"), bool(ContactHits[Index].bStartPenetrating), Index == 3);
	}

	Target->OnTestDamage = [&]()
	{
		TestEqual(TEXT("The hit projectile is removed before the damage callback"), Batch->GetInFlightShotCount(), 2);
		Batch->StepInFlightProjectiles(1.0f);
		TestEqual(TEXT("The damage callback cannot step the batch again"), Batch->GetInFlightShotCount(), 2);
	};
	// The tick reaches the end of every flight, including the shots whose sweep hits a blocker.
	Batch->StepInFlightProjectiles(1.0f);
	Batch->StepInFlightProjectiles(1.0f);
	Target->OnTestDamage = nullptr;
	TestEqual(TEXT("All accepted shots resolved"), Batch->GetInFlightShotCount(), 0);
	TestEqual(TEXT("World blocker gets one damage event"), Target->GetDamageEventCount(), 1);
	TestEqual(TEXT("Resolution only queues records"), WriteAttempts, 0);
	VFX->OnWorldPreActorTick(World, LEVELTICK_All, 0.0f);
	VFX->OnWorldPreActorTick(World, LEVELTICK_All, 0.0f);
	TestEqual(TEXT("One write for all impacts and no replay"), WriteAttempts, 1);
	if (!TestEqual(TEXT("Four contacts and one opted-in expiry"), Rows.Num(), 5)) return false;
	const auto CheckRow = [&](int32 LaneIndex, EHitType Type, const FVector& Position, const FVector& Normal)
	{
		const auto* Row = Rows.FindByPredicate([&](const FFluxPrimeCrowdsAbilityVFXRecord& Record)
		{
			return FMath::Abs(Record.Position.Y - (Origin.Y + LaneIndex * Lane)) < 1.0;
		});
		if (!TestNotNull(TEXT("Expected lane has a terminal record"), Row)) return;
		TestEqual(TEXT("Impact classification"), static_cast<int32>(Row->HitType), static_cast<int32>(Type));
		TestTrue(FString::Printf(TEXT("Lane %d uses the swept ImpactPoint or analytic expiry endpoint"), LaneIndex),
			Row->Position.Equals(Position, 0.1));
		TestTrue(TEXT("Impact normal or fallback is normalized"), Row->Axis.Equals(Normal, 0.01));
	};
	CheckRow(0, EHitType::Pawn, ContactHits[0].ImpactPoint, -FVector::ForwardVector);
	CheckRow(1, EHitType::Ground, ContactHits[1].ImpactPoint, FVector::UpVector);
	CheckRow(2, EHitType::OtherBlocking, ContactHits[2].ImpactPoint, -FVector::ForwardVector);
	CheckRow(3, EHitType::OtherBlocking, ContactHits[3].ImpactPoint, FVector::UpVector);
	CheckRow(5, EHitType::Expiry, ExpiryOnStart + FVector(250.0, 0.0, 0.0), FVector::UpVector);

	auto* Handler = UNiagaraDataChannelLibrary::GetNiagaraDataChannel(World, Ability.ImpactVFXDataChannel);
	if (!TestNotNull(TEXT("Real impact NDC handler"), Handler)) return false;
	const auto Data = Handler->FindData(FNiagaraDataChannelSearchParameters(), ENiagaraResourceAccess::ReadOnly);
	if (!TestTrue(TEXT("Real impact channel data"), Data.IsValid())) return false;
	Data->ConsumePublishRequests(Handler, TG_PostUpdateWork);
	const auto Buffer = Data->GetCPUData(false);
	if (!TestTrue(TEXT("Five impact rows published to the actual current CPU buffer"), Buffer && Buffer->GetNumInstances() == 5)) return false;
	const auto Layout = Ability.ImpactVFXDataChannel->Get()->GetLayoutInfo();
	const auto* HitType = Layout->GetDataSetCompiledData().FindVariableLayoutInfo({FNiagaraTypeDefinition::GetIntDef(), TEXT("HitType")});
	if (!TestNotNull(TEXT("Impact buffer has the integer classification field"), HitType)) return false;
	for (int32 Index = 0; Index < Rows.Num(); ++Index)
	{
		TestEqual(TEXT("Impact classification reached the CPU buffer"),
			*Buffer->GetInstancePtrInt32(HitType->GetInt32ComponentStart(), Index), static_cast<int32>(Rows[Index].HitType));
	}

	bFailWrite = true;
	TestTrue(TEXT("Second world blocker shot accepted"), Fire(ContactOrigin));
	Batch->StepInFlightProjectiles(1.0f);
	VFX->OnWorldPreActorTick(World, LEVELTICK_All, 0.0f);
	VFX->OnWorldPreActorTick(World, LEVELTICK_All, 0.0f);
	TestEqual(TEXT("Failed cosmetic batch attempted once"), WriteAttempts, 2);
	TestEqual(TEXT("Previously published rows unaffected by failure"), VFX->GetPublishCount(), uint64(5));
	TestEqual(TEXT("Damage retained after cosmetic write failure"), Target->GetTotalDamage(), 38.0f);
	TestEqual(TEXT("Exactly two accepted shots damaged the blocker"), Target->GetDamageEventCount(), 2);

	Ability.bImpactVFXOnExpiry = false;
	TestTrue(TEXT("Earlier entry staged for reset test"), Fire(ExpiryOffStart));
	TestTrue(TEXT("Later blocker hit staged for reset test"), Fire(ContactOrigin));
	Target->OnTestDamage = [&]()
	{
		Batch->ShutdownBatch();
		TestTrue(TEXT("Callback can rebuild the batch and accept its own shot"), Fire(ExpiryOffStart));
	};
	Batch->StepInFlightProjectiles(1.0f);
	Target->OnTestDamage = nullptr;
	if (const auto* Replacement = Batch->GetInFlightShotData(0))
	{
		TestEqual(TEXT("Reset aborts the old step before processing the new batch"), Replacement->ElapsedTime, 0.0f);
	}
	TestEqual(TEXT("Only the replacement shot survives"), Batch->GetInFlightShotCount(), 1);
	VFX->OnWorldPreActorTick(World, LEVELTICK_All, 0.0f);
	TestEqual(TEXT("A reset does not publish stale terminal data"), WriteAttempts, 2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeCrowdsAbilityVFXTest, "FluxPrime.Crowds.AbilityVFX.MeleeAndListenerLifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeCrowdsAbilityVFXTest::RunTest(const FString& Parameters)
{
	using EKind = EFluxPrimeCrowdsAbilityVFX;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("Isolated melee world"), World)) return false;
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	auto* VFX = World->GetSubsystem<UFluxPrimeCrowdsVFXSubsystem>();
	if (!TestNotNull(TEXT("VFX subsystem"), VFX)) return false;
	auto* System = NewObject<UNiagaraSystem>();
	auto* MeleeChannel = MakeAbilityVFXTestChannel(false);
	auto* ImpactChannel = MakeAbilityVFXTestChannel(true);
	if (!FApp::CanEverRender())
	{
		TestEqual(TEXT("Headless production melee listener suppressed"), VFX->PreWarmAbilityVFX(System, MeleeChannel, EKind::MeleeExecution, 2), uint64(0));
		TestEqual(TEXT("Headless production impact listener suppressed"), VFX->PreWarmAbilityVFX(System, ImpactChannel, EKind::ProjectileImpact, 2), uint64(0));
		TestEqual(TEXT("Headless production has no listeners"), VFX->GetListenerCount(), 0);
		TestEqual(TEXT("Headless production has no writes"), VFX->GetPublishCount(), uint64(0));
	}

	int32 WriteAttempts = 0;
	TArray<FFluxPrimeCrowdsAbilityVFXRecord> Rows;
	VFX->AbilityVFXTestWriter = [&](const UNiagaraDataChannelAsset* Channel, TConstArrayView<FFluxPrimeCrowdsAbilityVFXRecord> BatchRows)
	{
		TestTrue(TEXT("Melee uses its dedicated channel"), Channel == MeleeChannel);
		Rows.Append(BatchRows.GetData(), BatchRows.Num());
		++WriteAttempts;
		return true;
	};
#if WITH_EDITOR
	{
		TGuardValue<TEnumAsByte<EWorldType::Type>> WorldTypeGuard(World->WorldType, EWorldType::PIE);
		for (const ENetMode Mode : {NM_DedicatedServer, NM_Client})
		{
			World->SetPlayInEditorInitialNetMode(Mode);
			TestEqual(TEXT("Configured PIE net mode takes effect"), World->GetNetMode(), Mode);
			TestEqual(TEXT("Non-rendering net role cannot pre-warm melee"), VFX->PreWarmAbilityVFX(System, MeleeChannel, EKind::MeleeExecution, 2), uint64(0));
			TestEqual(TEXT("Non-rendering net role cannot pre-warm impact"), VFX->PreWarmAbilityVFX(System, ImpactChannel, EKind::ProjectileImpact, 2), uint64(0));
			VFX->OnWorldPreActorTick(World, LEVELTICK_All, 0.0f);
		}
		World->SetPlayInEditorInitialNetMode(NM_Standalone);
	}
#endif
	TestEqual(TEXT("Suppressed roles make no listener entries"), VFX->GetListenerCount(), 0);
	TestEqual(TEXT("Suppressed roles make no writes"), WriteAttempts, 0);

	const uint64 ListenerId = VFX->PreWarmAbilityVFX(System, MeleeChannel, EKind::MeleeExecution, 2);
	if (!TestTrue(TEXT("Melee pre-warm creates a listener ID"), ListenerId != 0)) return false;
	TestEqual(TEXT("Identical channel, system and kind reuse the listener"),
		VFX->PreWarmAbilityVFX(System, MeleeChannel, EKind::MeleeExecution, 4), ListenerId);
	AddExpectedError(TEXT("already bound to another event or system"), EAutomationExpectedErrorFlags::Contains, 2);
	TestEqual(TEXT("Same asset with different system is rejected"),
		VFX->PreWarmAbilityVFX(NewObject<UNiagaraSystem>(), MeleeChannel, EKind::MeleeExecution, 2), uint64(0));
	TestEqual(TEXT("Same asset with a different event kind is rejected"),
		VFX->PreWarmAbilityVFX(System, MeleeChannel, EKind::ProjectileImpact, 2), uint64(0));
	TestFalse(TEXT("Existing generic listener cannot alias the melee channel"), VFX->PreWarmListener(System, MeleeChannel, TEXT("Position")));
	TestEqual(TEXT("Aliasing adds no listeners"), VFX->GetListenerCount(), 1);
	TestEqual(TEXT("Pre-warming injects no records"), WriteAttempts, 0);

	FFluxPrimeCrowdsMeleeAbility Melee;
	Melee.MeleeVFXSystem = System;
	Melee.MeleeVFXDataChannel = MeleeChannel;
	Melee.MeleeVFXForwardOffset = 30.0f;
	Melee.MaxMeleeVFXPerTick = 2;
	FFluxPrimeCrowdsMeleeAbilitySystemsContext Context;
	Context.world = World;
	Melee.InitializedMeleeAbilitySystems(Context);
	FFluxPrimeCrowdsMeleeAbility SameListener = Melee;
	SameListener.InitializedMeleeAbilitySystems(Context);
	TestEqual(TEXT("Both fragments share one listener"), VFX->GetListenerCount(), 1);

	const FVector Origin(17000.0, 17000.0, 100.0);
	auto* Target = World->SpawnActor<AFluxPrimeCrowdsProjectileTestTarget>(Origin + FVector(120.0, 0.0, Melee.TraceHeightOffset), {});
	if (!TestNotNull(TEXT("Melee test target"), Target)) return false;
	Melee.Execute(Origin, FRotator::ZeroRotator, 10.0f);
	SameListener.Execute(Origin, FRotator(0.0, 90.0, 0.0), 10.0f);
	Melee.Execute(Origin, FRotator::ZeroRotator, 10.0f);
	TestEqual(TEXT("Melee cap does not affect either damage event"), Target->GetDamageEventCount(), 2);
	TestFalse(TEXT("Reject non-finite position"), VFX->QueueAbilityVFX(ListenerId, EKind::MeleeExecution,
		{FVector(std::numeric_limits<double>::infinity(), 0.0, 0.0), FVector::ForwardVector}));
	TestFalse(TEXT("Reject non-finite direction"), VFX->QueueAbilityVFX(ListenerId, EKind::MeleeExecution,
		{Origin, FVector(0.0, std::numeric_limits<double>::infinity(), 0.0)}));
	VFX->OnWorldPreActorTick(World, LEVELTICK_All, 0.0f);
	TestEqual(TEXT("Hit and miss share one write"), WriteAttempts, 1);
	TestEqual(TEXT("Both melee rows reach the real CPU writer"), VFX->GetPublishCount(), uint64(2));
	if (!TestEqual(TEXT("Burst cap leaves two rows"), Rows.Num(), 2)) return false;
	const FVector TraceStart = Origin + FVector::UpVector * Melee.TraceHeightOffset;
	TestTrue(TEXT("Hit row uses execution origin and forward"), Rows[0].Position.Equals(TraceStart + FVector(30.0, 0.0, 0.0))
		&& Rows[0].Axis.Equals(FVector::ForwardVector));
	TestTrue(TEXT("Miss row uses its own travel direction"), Rows[1].Position.Equals(TraceStart + FVector(0.0, 30.0, 0.0))
		&& Rows[1].Axis.Equals(FVector::RightVector));

	Melee.Execute(Origin, FRotator(0.0, 90.0, 0.0), 10.0f);
	auto* Pauser = World->SpawnActor<APlayerState>();
	if (!TestNotNull(TEXT("Pause test player state"), Pauser)) return false;
	World->GetWorldSettings()->SetPauserPlayerState(Pauser);
	VFX->OnWorldTickStart(World, LEVELTICK_PauseTick, 0.0f);
	TestFalse(TEXT("New cosmetics suppressed during pause"),
		VFX->QueueAbilityVFX(ListenerId, EKind::MeleeExecution, {Origin, FVector::ForwardVector}));
	World->GetWorldSettings()->SetPauserPlayerState(nullptr);
	VFX->OnWorldPreActorTick(World, LEVELTICK_All, 0.0f);
	TestEqual(TEXT("Rows queued before pause are discarded"), WriteAttempts, 1);

	Melee.Execute(Origin, FRotator(0.0, 90.0, 0.0), 10.0f);
	VFX->ShutdownListeners();
	VFX->OnWorldPreActorTick(World, LEVELTICK_All, 0.0f);
	TestEqual(TEXT("Listener teardown discards queued rows"), WriteAttempts, 1);
	TestEqual(TEXT("Listener teardown removes both queues and identity"), VFX->GetListenerCount(), 0);
	TestNotEqual(TEXT("Recreated listener cannot reuse a stale ID"),
		VFX->PreWarmAbilityVFX(System, MeleeChannel, EKind::MeleeExecution, 2), ListenerId);
	TestFalse(TEXT("Old ability ID cannot queue on a replacement listener"),
		VFX->QueueAbilityVFX(ListenerId, EKind::MeleeExecution, {Origin, FVector::ForwardVector}));
	return true;
}

#endif
