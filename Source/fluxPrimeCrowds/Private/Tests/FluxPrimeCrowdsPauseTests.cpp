#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Engine/World.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/WorldSettings.h"
#include "FluxPrimeCrowdsProjectileBatchSubsystem.h"
#include "Niagara/FluxPrimeCrowdsProjectileDamageHandler.h"
#include "Tests/FluxPrimeCrowdsProjectileTestTarget.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimePauseSubmissionTest, "FluxPrime.Pause.Submission",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FFluxPrimePauseSubmissionTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	World->GetWorldSettings()->SetPauserPlayerState(World->SpawnActor<APlayerState>());
	auto* Batch = World->GetSubsystem<UFluxPrimeCrowdsProjectileBatchSubsystem>();
	TestFalse(TEXT("Paused shot rejected"), Batch->SubmitShot({}, {}));
	TestEqual(TEXT("Pause rejects before asset validation"), static_cast<int32>(Batch->GetLastRejection()),
		static_cast<int32>(EFluxPrimeProjectileRejection::Paused));
	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimePauseImpactTest, "FluxPrime.Pause.AcceptedImpact",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FFluxPrimePauseImpactTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	auto* Target = World->SpawnActor<AFluxPrimeCrowdsProjectileTestTarget>();
	auto* Handler = NewObject<UFluxPrimeCrowdsProjectileDamageHandler>();
	Handler->Initialize(World);
	TestTrue(TEXT("Reserve first result"), Handler->ReserveShot(1, 10, 1));
	TestFalse(TEXT("Capacity rejects before publication"), Handler->ReserveShot(2, 10, 1));
	World->GetWorldSettings()->SetPauserPlayerState(World->SpawnActor<APlayerState>());
	FWorldDelegates::OnWorldTickStart.Broadcast(World, LEVELTICK_All, 0.1f);
	FFluxPrimeProjectileParticleData Particle;
	Particle.Position = Target->GetActorLocation();
	Particle.Damage = 17;
	Particle.ShotId = 1;
	Handler->ReceiveProjectileParticles_Implementation({Particle}, nullptr, FVector::ZeroVector);
	Handler->ReceiveProjectileParticles_Implementation({Particle}, nullptr, FVector::ZeroVector);
	TestEqual(TEXT("Paused callback applies no damage"), Target->GetTotalDamage(), 0.0f);
	Target->SetActorLocation(FVector(1000, 0, 0));
	World->GetWorldSettings()->SetPauserPlayerState(nullptr);
	FWorldDelegates::OnWorldTickStart.Broadcast(World, LEVELTICK_All, 0.1f);
	TestEqual(TEXT("Resume applies resolved hit exactly once"), Target->GetTotalDamage(), 17.0f);
	TestTrue(TEXT("Delivered result frees capacity"), Handler->ReserveShot(2, 10, 1));
	World->TimeSeconds = 11;
	TestTrue(TEXT("Expired miss frees capacity"), Handler->ReserveShot(3, 10, 1));
	Handler->Shutdown();
	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimePauseReentryTest, "FluxPrime.Pause.ReentrantResume",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FFluxPrimePauseReentryTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	auto* Target = World->SpawnActor<AFluxPrimeCrowdsProjectileTestTarget>();
	auto* Pauser = World->SpawnActor<APlayerState>();
	auto* Handler = NewObject<UFluxPrimeCrowdsProjectileDamageHandler>();
	Handler->Initialize(World);
	Handler->ReserveShot(1, 10, 2);
	Handler->ReserveShot(2, 10, 2);
	World->GetWorldSettings()->SetPauserPlayerState(Pauser);
	FFluxPrimeProjectileParticleData Particle;
	Particle.Damage = 1;
	Particle.ShotId = 1;
	Handler->ReceiveProjectileParticles_Implementation({Particle}, nullptr, FVector::ZeroVector);
	Particle.ShotId = 2;
	Handler->ReceiveProjectileParticles_Implementation({Particle}, nullptr, FVector::ZeroVector);
	Target->OnTestDamage = [World, Pauser]() { World->GetWorldSettings()->SetPauserPlayerState(Pauser); };
	World->GetWorldSettings()->SetPauserPlayerState(nullptr);
	// No observer tick sampled pause entry.
	FWorldDelegates::OnWorldTickStart.Broadcast(World, LEVELTICK_All, 0.1f);
	TestEqual(TEXT("Unobserved pause drains, but reentrant pause stops at first result"), Target->GetDamageEventCount(), 1);
	Target->OnTestDamage = nullptr;
	World->GetWorldSettings()->SetPauserPlayerState(nullptr);
	FWorldDelegates::OnWorldTickStart.Broadcast(World, LEVELTICK_All, 0.1f);
	TestEqual(TEXT("Remaining result survives reentrant pause"), Target->GetDamageEventCount(), 2);
	Handler->Shutdown();
	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimePauseObservationTest, "FluxPrime.Pause.UnobservedCycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FFluxPrimePauseObservationTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	auto* Target = World->SpawnActor<AFluxPrimeCrowdsProjectileTestTarget>();
	auto* Pauser = World->SpawnActor<APlayerState>();
	auto* Handler = NewObject<UFluxPrimeCrowdsProjectileDamageHandler>();
	Handler->Initialize(World);
	Handler->ReserveShot(1, 10, 1);
	World->GetWorldSettings()->SetPauserPlayerState(Pauser);
	FWorldDelegates::OnWorldTickStart.Broadcast(World, LEVELTICK_All, 0.1f);
	FFluxPrimeProjectileParticleData Particle;
	Particle.Position = Target->GetActorLocation();
	Particle.Damage = 4;
	Particle.ShotId = 1;
	Handler->ReceiveProjectileParticles_Implementation({Particle}, nullptr, FVector::ZeroVector);
	// Resume without an observer tick sampling paused.
	World->GetWorldSettings()->SetPauserPlayerState(nullptr);
	// No observer tick at all: the supported simulation boundary must drain first.
	Handler->FlushPendingDamage();
	TestEqual(TEXT("Pending result survives a short pause cycle"), Target->GetDamageEventCount(), 1);
	Handler->Shutdown();
	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimePauseStaleTargetTest, "FluxPrime.Pause.StaleTarget",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FFluxPrimePauseStaleTargetTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	auto* Target = World->SpawnActor<AFluxPrimeCrowdsProjectileTestTarget>();
	auto* Pauser = World->SpawnActor<APlayerState>();
	auto* Handler = NewObject<UFluxPrimeCrowdsProjectileDamageHandler>();
	Handler->Initialize(World);
	Handler->ReserveShot(1, 10, 1);
	World->GetWorldSettings()->SetPauserPlayerState(Pauser);
	FWorldDelegates::OnWorldTickStart.Broadcast(World, LEVELTICK_All, 0.1f);
	FFluxPrimeProjectileParticleData Particle;
	Particle.Position = Target->GetActorLocation();
	Particle.Damage = 7;
	Particle.ShotId = 1;
	Handler->ReceiveProjectileParticles_Implementation({Particle}, nullptr, FVector::ZeroVector);
	Target->Destroy();
	const uint64 Before = FFluxPrimeCrowdsProjectileDiagnostics::Get().DamageApplications;
	World->GetWorldSettings()->SetPauserPlayerState(nullptr);
	Handler->FlushPendingDamage();
	TestEqual(TEXT("Destroyed target cannot receive deferred damage"), FFluxPrimeCrowdsProjectileDiagnostics::Get().DamageApplications, Before);
	Handler->Shutdown();
	World->DestroyWorld(false);
	return true;
}
#endif
