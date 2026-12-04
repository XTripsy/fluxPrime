#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Tests/FluxPrimePauseTestManager.h"
#include "Framework/Core/FluxPrimePauseWorldSubsystem.h"
#include "Engine/World.h"
#include "GameFramework/WorldSettings.h"
#include "GameFramework/PlayerState.h"
#include "NiagaraComponent.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimePauseDispatchTest, "FluxPrime.Pause.Dispatch",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimePauseDispatchTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	AActor* Owner = World->SpawnActor<AActor>();
	APlayerState* Pauser = World->SpawnActor<APlayerState>();
	UFluxPrimePauseTestManager* Manager = NewObject<UFluxPrimePauseTestManager>(Owner);
	Manager->RegisterComponent();
	FInstancedStruct Storage = FInstancedStruct::Make<FFluxPrimePauseCounterModule>();
	Manager->InstallCounter(Storage, [](FInstancedStruct& Data, float, TArray<FFluxPrimeArchetypeDataStore>&)
	{
		++Data.GetMutable<FFluxPrimePauseCounterModule>().Count;
	});
	Manager->Dispatch();
	TestEqual(TEXT("Running dispatch executes"), Storage.Get<FFluxPrimePauseCounterModule>().Count, 1);
	World->GetWorldSettings()->SetPauserPlayerState(Pauser);
	TestTrue(TEXT("Fixture world is paused"), World->IsPaused());
	Manager->Dispatch();
	Manager->Dispatch();
	TestEqual(TEXT("Direct dispatch cannot bypass world pause"), Storage.Get<FFluxPrimePauseCounterModule>().Count, 1);
	World->GetWorldSettings()->SetPauserPlayerState(nullptr);
	Manager->Dispatch();
	TestEqual(TEXT("Resume dispatch executes once without catch-up"), Storage.Get<FFluxPrimePauseCounterModule>().Count, 2);
	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimePausePresentationTest, "FluxPrime.Pause.Presentation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FFluxPrimePausePresentationTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	UFluxPrimePauseWorldSubsystem* Service = World->GetSubsystem<UFluxPrimePauseWorldSubsystem>();
	if (!TestNotNull(TEXT("World owns pause service"), Service)) { World->DestroyWorld(false); return false; }
	UNiagaraComponent* Effect = NewObject<UNiagaraComponent>(World);
	Effect->SetAutoActivate(false);
	Effect->RegisterComponentWithWorld(World);
	Service->RegisterNiagaraComponent(Effect);
	APlayerState* Pauser = World->SpawnActor<APlayerState>();
	World->GetWorldSettings()->SetPauserPlayerState(Pauser);
	FWorldDelegates::OnWorldTickStart.Broadcast(World, LEVELTICK_All, 0.1f);
	TestTrue(TEXT("World pause freezes registered presentation"), Effect->IsPaused());
	Service->RegisterNiagaraComponent(Effect);
	World->GetWorldSettings()->SetPauserPlayerState(nullptr);
	FWorldDelegates::OnWorldTickStart.Broadcast(World, LEVELTICK_All, 0.1f);
	TestFalse(TEXT("Duplicate registration preserves resume ownership"), Effect->IsPaused());
	Effect->SetPaused(true);
	World->GetWorldSettings()->SetPauserPlayerState(Pauser);
	FWorldDelegates::OnWorldTickStart.Broadcast(World, LEVELTICK_All, 0.1f);
	World->GetWorldSettings()->SetPauserPlayerState(nullptr);
	FWorldDelegates::OnWorldTickStart.Broadcast(World, LEVELTICK_All, 0.1f);
	TestTrue(TEXT("Independent pause survives world resume"), Effect->IsPaused());
	Service->UnregisterNiagaraComponent(Effect);
	Effect->DestroyComponent();
	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimePauseIsolationTest, "FluxPrime.Pause.WorldIsolation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FFluxPrimePauseIsolationTest::RunTest(const FString& Parameters)
{
	UWorld* A = UWorld::CreateWorld(EWorldType::Game, false);
	UWorld* B = UWorld::CreateWorld(EWorldType::Game, false);
	B->GetWorldSettings()->SetPauserPlayerState(B->SpawnActor<APlayerState>());
	UNiagaraComponent* EffectA = NewObject<UNiagaraComponent>(A);
	EffectA->RegisterComponentWithWorld(A);
	A->GetSubsystem<UFluxPrimePauseWorldSubsystem>()->RegisterNiagaraComponent(EffectA);
	FWorldDelegates::OnWorldTickStart.Broadcast(B, LEVELTICK_All, 0.1f);
	TestFalse(TEXT("Another paused world cannot freeze this presentation"), EffectA->IsPaused());
	FWorldDelegates::OnWorldTickStart.Broadcast(A, LEVELTICK_All, 0.1f);
	EffectA->DestroyComponent();
	TestFalse(TEXT("Null world is never paused"), UFluxPrimePauseWorldSubsystem::IsWorldPaused(nullptr));
	TestEqual(TEXT("Null world has zero time"), UFluxPrimePauseWorldSubsystem::GetSimulationTime(nullptr), 0.0f);
	A->DestroyWorld(false);
	B->DestroyWorld(false);
	return true;
}
#endif
