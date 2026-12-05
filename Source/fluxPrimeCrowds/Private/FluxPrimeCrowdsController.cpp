// Fill out your copyright notice in the Description page of Project Settings.


#include "FluxPrimeCrowdsController.h"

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
	
	// Transport binding is generic: the base controller binds the net manager to every manager in
	// CollectManagers and routes inbound payloads by struct type.
	CrowdsManager->PreLoading();
	EntityDebug->BindManager(CrowdsManager);
}

void AFluxPrimeCrowdsController::CollectManagers(TArray<UFluxPrimeBaseManager*>& Out) const
{
	if (CrowdsManager) Out.Add(CrowdsManager);
}
