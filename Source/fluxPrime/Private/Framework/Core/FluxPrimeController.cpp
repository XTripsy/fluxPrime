// Fill out your copyright notice in the Description page of Project Settings.

#include "Framework/Core/FluxPrimeController.h"
#include "fluxPrime.h"

#include "Framework/Core/FluxPrimeDebugComponent.h"
#include "Framework/Core/FluxPrimeManager.h"

AFluxPrimeController::AFluxPrimeController()
{
	PrimaryActorTick.bCanEverTick = false;
	SetMinNetUpdateFrequency(20);

	EntityManager = CreateDefaultSubobject<UFluxPrimeManager>(TEXT("EntityManager"));
}

void AFluxPrimeController::BeginPlay()
{
	Super::BeginPlay();

	if (!EntityManager)
	{
		UE_LOG(LogFluxPrime, Error,
			TEXT("FluxPrime controller %s has no EntityManager; the runtime will not start."),
			*GetName());
		return;
	}

	// Transport binding is generic: the base controller binds the net manager to every manager in
	// CollectManagers and routes inbound payloads by struct type.
	EntityManager->PreLoading();
	if (EntityDebug)
	{
		EntityDebug->BindManager(EntityManager);
	}
}

void AFluxPrimeController::CollectManagers(TArray<UFluxPrimeBaseManager*>& Out) const
{
	if (EntityManager)
	{
		Out.Add(EntityManager);
	}
}
