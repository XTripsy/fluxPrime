// Copyright Epic Games, Inc. All Rights Reserved.

#include "fluxPrimeCrowds.h"
#include "Framework/Systems/Debug/FluxPrimeDebugSystemRegistry.h"
#include "Framework/Systems/StateMachine/FluxPrimeStateMachineRegistry.h"

void FfluxPrimeCrowdsModule::StartupModule()
{
}

void FfluxPrimeCrowdsModule::ShutdownModule()
{
	FFluxPrimeStateMachineRegistry::Get().UnregisterOwner(FName(TEXT("fluxPrimeCrowds")));
#if !UE_BUILD_SHIPPING
	FFluxPrimeDebugSystemRegistry::Get().UnregisterOwner(FName(TEXT("fluxPrimeCrowds")));
#endif
}

IMPLEMENT_MODULE(FfluxPrimeCrowdsModule, fluxPrimeCrowds)
