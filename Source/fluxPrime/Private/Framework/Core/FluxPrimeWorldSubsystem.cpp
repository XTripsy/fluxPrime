// Fill out your copyright notice in the Description page of Project Settings.

#include "Framework/Core/FluxPrimeWorldSubsystem.h"
#include "fluxPrime.h"

#include "Engine/World.h"
#include "EngineUtils.h"
#include "Framework/Core/FluxPrimeController.h"
#include "Framework/Core/FluxPrimeManager.h"

AFluxPrimeController* UFluxPrimeWorldSubsystem::GetPrimaryController() const
{
	return ResolveController();
}

UFluxPrimeManager* UFluxPrimeWorldSubsystem::GetPrimaryManager() const
{
	if (PrimaryManager.IsValid())
	{
		return PrimaryManager.Get();
	}

	if (AFluxPrimeController* ResolvedController = ResolveController())
	{
		return ResolvedController->GetEntityManager();
	}

	return nullptr;
}

void UFluxPrimeWorldSubsystem::RequestAction(const FInstancedStruct& Payload)
{
	AFluxPrimeController* ResolvedController = ResolveController();
	if (!ResolvedController)
	{
		const UWorld* World = GetWorld();
		UE_LOG(LogFluxPrime, Warning,
			TEXT("Cannot dispatch action: AFluxPrimeController is not available in world %s."),
			World ? *World->GetName() : TEXT("unknown"));
		return;
	}

	PrimaryController = ResolvedController;

	UFluxPrimeManager* Manager = ResolvedController->GetEntityManager();
	PrimaryManager = Manager;
	if (!Manager)
	{
		return;
	}

	Manager->RequestAction(Payload);
}

void UFluxPrimeWorldSubsystem::Deinitialize()
{
	PrimaryController.Reset();
	PrimaryManager.Reset();

	Super::Deinitialize();
}

void UFluxPrimeWorldSubsystem::HandleWorldInitializedActors(const UWorld::FActorsInitializedParams& Params)
{
	if (Params.World != GetWorld())
	{
		return;
	}

	Super::HandleWorldInitializedActors(Params);

	AFluxPrimeController* ResolvedController = ResolveController();
	PrimaryController = ResolvedController;
	PrimaryManager = ResolvedController ? ResolvedController->GetEntityManager() : nullptr;
}

AFluxPrimeController* UFluxPrimeWorldSubsystem::ResolveController() const
{
	if (PrimaryController.IsValid())
	{
		return PrimaryController.Get();
	}

	if (AFluxPrimeController* BaseAsGeneric = Cast<AFluxPrimeController>(GetBaseController()))
	{
		return BaseAsGeneric;
	}

	UWorld* World = GetWorld();
	if (!World)
	{
		return nullptr;
	}

	for (TActorIterator<AFluxPrimeController> It(World); It; ++It)
	{
		return *It;
	}

	return nullptr;
}
