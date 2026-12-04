// Copyright Epic Games, Inc. All Rights Reserved.

#include "fluxPrimeCrowds.h"
#include "Framework/Systems/StateMachine/FluxPrimeStateMachineRegistry.h"

void FfluxPrimeCrowdsModule::StartupModule()
{
}

void FfluxPrimeCrowdsModule::ShutdownModule()
{
	FFluxPrimeStateMachineRegistry::Get().UnregisterOwner(FName(TEXT("fluxPrimeCrowds")));
}

IMPLEMENT_MODULE(FfluxPrimeCrowdsModule, fluxPrimeCrowds)
