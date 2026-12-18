#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "FluxPrimeCrowdsProjectileBatchSubsystem.h"
#include "Niagara/FluxPrimeCrowdsProjectileDamageHandler.h"
#include "Niagara/FluxPrimeCrowdsProjectileTypes.h"
#include "Systems/Ability/FluxPrimeCrowdsProjectileAbility.h"
#include "Systems/FluxPrimeCrowdsAbilitySystem.h"
#include "Tests/FluxPrimeCrowdsProjectileTestTarget.h"

#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperBool.h"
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

UNiagaraDataChannelAsset* MakeProjectileTestChannel(bool bWrongSchema = false, bool bIslands = false)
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
	Channel->GetLayoutInfo();
	return Asset;
}

UNiagaraSystem* LoadProjectileBatchTestSystem()
{
	return LoadObject<UNiagaraSystem>(nullptr, TEXT("/Game/N_DummyDead.N_DummyDead"));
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
	const FFluxPrimeProjectileSpawnRecord Record = UFluxPrimeCrowdsProjectileBatchSubsystem::MakeSpawnRecord(
		FVector(100.0, 200.0, 0.0), FRotator(0.0, 90.0, 0.0), 42.0f, 75.0f, 3);

	TestTrue(TEXT("Spawn position applies the trace height offset on top of the muzzle location"),
		Record.Position.Equals(FVector(100.0, 200.0, 75.0), 0.01));
	TestTrue(TEXT("Spawn direction follows the shot rotation"),
		Record.Direction.Equals(FVector(0.0, 1.0, 0.0), 0.001));
	TestEqual(TEXT("Spawn record carries the shot damage"), Record.Damage, 42.0f);
	TestEqual(TEXT("Spawn record carries the shot id"), Record.ShotId, 3);
	const FRotator RolledRotation(21, 53, 87);
	const auto Rolled = UFluxPrimeCrowdsProjectileBatchSubsystem::MakeSpawnRecord(FVector::ZeroVector, RolledRotation, 42, 75, 3);
	TestTrue(TEXT("Muzzle local up retains roll"), Rolled.Orientation.RotateVector(FVector::UpVector).Equals(RolledRotation.RotateVector(FVector::UpVector), 0.0001));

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
	const auto Before = FFluxPrimeCrowdsProjectileDiagnostics::Get();
	TestFalse(TEXT("Missing channel rejects the shot"), Subsystem->SubmitShot(Config, {}));
	TestNull(TEXT("Missing channel creates no component"), Subsystem->GetBatchComponent());
	TestEqual(TEXT("Missing channel reason"), Subsystem->GetLastRejection(), EFluxPrimeProjectileRejection::MissingChannel);
	Config.SpawnChannel = NewObject<UNiagaraDataChannelAsset>();
	TestFalse(TEXT("Empty channel asset rejects the shot"), Subsystem->SubmitShot(Config, {}));
	Config.SpawnChannel = MakeProjectileTestChannel(true);
	TestFalse(TEXT("Vector Position is not a position schema"), Subsystem->SubmitShot(Config, {}));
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
	TestEqual(TEXT("Submitted includes all attempts"), After.Submitted - Before.Submitted, uint64(56));
	TestEqual(TEXT("Accepted only counts published shots"), After.Accepted - Before.Accepted, uint64(50));
	TestEqual(TEXT("Fallback counts all six rejections"), After.Fallback - Before.Fallback, uint64(6));
	TestEqual(TEXT("Immediate write attempts"), After.Writes - Before.Writes, uint64(50));
	TestEqual(TEXT("Published is not consumed"), After.Published - Before.Published, uint64(50));
	for (const auto Reason : {EFluxPrimeProjectileRejection::MissingChannel, EFluxPrimeProjectileRejection::InvalidChannel,
		EFluxPrimeProjectileRejection::InvalidSchema, EFluxPrimeProjectileRejection::NonGlobalChannel})
	{
		const uint8 Index = static_cast<uint8>(Reason);
		TestEqual(FFluxPrimeCrowdsProjectileDiagnostics::ReasonName(Reason), After.Rejections[Index] - Before.Rejections[Index], uint64(1));
	}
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
				if (TestTrue(TEXT("Compiled CPU schema matches"), Position && Direction && Damage && ShotId && Orientation))
				{
					for (uint32 Index = 0; Index < Buffer->GetNumInstances(); ++Index)
					{
						TestEqual(TEXT("Position X survives publication"), *Buffer->GetInstancePtrFloat(Position->GetFloatComponentStart(), Index), 1000.0f + Index * 10.0f);
						TestEqual(TEXT("Position Z includes height offset"), *Buffer->GetInstancePtrFloat(Position->GetFloatComponentStart() + 2, Index), 375.0f);
						const FRotator ExpectedRotation(21.0, Index * 3.0, 87.0);
						const FVector ExpectedDirection = ExpectedRotation.Vector();
						const uint32 Q = Orientation->GetFloatComponentStart();
						const FQuat ActualOrientation(*Buffer->GetInstancePtrFloat(Q, Index), *Buffer->GetInstancePtrFloat(Q + 1, Index),
							*Buffer->GetInstancePtrFloat(Q + 2, Index), *Buffer->GetInstancePtrFloat(Q + 3, Index));
						TestTrue(TEXT("Full quaternion survives NDC publication"), ActualOrientation.Equals(ExpectedRotation.Quaternion(), 0.0001));
						TestTrue(TEXT("Direction survives publication"), FMath::IsNearlyEqual(*Buffer->GetInstancePtrFloat(Direction->GetFloatComponentStart(), Index), float(ExpectedDirection.X), 0.0001f));
						TestEqual(TEXT("Damage survives publication"), *Buffer->GetInstancePtrFloat(Damage->GetFloatComponentStart(), Index), 10.0f);
						TestEqual(TEXT("Rejected shots do not consume IDs"), *Buffer->GetInstancePtrInt32(ShotId->GetInt32ComponentStart(), Index), int32(Index));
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
				if (TestTrue(TEXT("Compiled CPU schema matches for multi-batch"), Position && Direction && Damage && ShotId && Orientation))
				{
					const int32 BaseShotId = *Buffer->GetInstancePtrInt32(ShotId->GetInt32ComponentStart(), 0);
					for (uint32 Index = 0; Index < Buffer->GetNumInstances(); ++Index)
					{
						TestEqual(TEXT("Batched Position X"), *Buffer->GetInstancePtrFloat(Position->GetFloatComponentStart(), Index), 100.0f + Index * 20.0f);
						TestEqual(TEXT("Batched Position Z with offset"), *Buffer->GetInstancePtrFloat(Position->GetFloatComponentStart() + 2, Index), 125.0f);
						const FRotator ExpectedRot(15.0, Index * 5.0, 45.0);
						const FVector ExpectedDir = ExpectedRot.Vector();
						TestTrue(TEXT("Batched Direction X"), FMath::IsNearlyEqual(*Buffer->GetInstancePtrFloat(Direction->GetFloatComponentStart(), Index), float(ExpectedDir.X), 0.0001f));
						const uint32 Q = Orientation->GetFloatComponentStart();
						const FQuat ActualQuat(*Buffer->GetInstancePtrFloat(Q, Index), *Buffer->GetInstancePtrFloat(Q + 1, Index),
							*Buffer->GetInstancePtrFloat(Q + 2, Index), *Buffer->GetInstancePtrFloat(Q + 3, Index));
						TestTrue(TEXT("Batched Orientation"), ActualQuat.Equals(ExpectedRot.Quaternion(), 0.0001));
						TestEqual(TEXT("Batched Damage"), *Buffer->GetInstancePtrFloat(Damage->GetFloatComponentStart(), Index), 10.0f + Index);
						TestEqual(TEXT("Batched sequential ShotId"), *Buffer->GetInstancePtrInt32(ShotId->GetInt32ComponentStart(), Index), BaseShotId + int32(Index));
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
#endif
