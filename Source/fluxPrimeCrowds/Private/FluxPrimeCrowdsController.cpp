// Fill out your copyright notice in the Description page of Project Settings.


#include "FluxPrimeCrowdsController.h"

#include "fluxPrime.h"
#include "Framework/Core/FluxPrimeDebugComponent.h"
#include "Managers/FluxPrimeCrowdsManager.h"

AFluxPrimeCrowdsController::AFluxPrimeCrowdsController()
{
	PrimaryActorTick.bCanEverTick = false;
	SetMinNetUpdateFrequency(20);
	
	CrowdsManager = CreateDefaultSubobject<UFluxPrimeCrowdsManager>(TEXT("CrowdsManager"));
}

void AFluxPrimeCrowdsController::BeginPlay()
{
	Super::BeginPlay();
	
	if (!CrowdsManager)
	{
		UE_LOG(LogFluxPrime, Error, TEXT("Crowds controller %s has no crowds manager; the domain will not run."), *GetName());
		return;
	}
	
	// Transport binding is generic: the base controller binds the net manager to every manager in
	// CollectManagers and routes inbound payloads by struct type.
	CrowdsManager->PreLoading();
	if (EntityDebug) EntityDebug->BindManager(CrowdsManager);
}

void AFluxPrimeCrowdsController::CollectManagers(TArray<UFluxPrimeBaseManager*>& Out) const
{
	if (CrowdsManager) Out.Add(CrowdsManager);
}

void AFluxPrimeCrowdsController::MulticastDeathVFX_Implementation(const FFluxPrimeCrowdsDeathVFXBatchPayload& Payload)
{
	if (GetNetMode() == NM_Client && CrowdsManager)
	{
		CrowdsManager->HandleDeathVFX(Payload);
	}
}
