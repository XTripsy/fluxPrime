// Fill out your copyright notice in the Description page of Project Settings.


#include "Framework/Net/FluxPrimeNetManager.h"
#include "StructUtils/InstancedStruct.h"

UFluxPrimeNetManager::UFluxPrimeNetManager()
{
	SetIsReplicatedByDefault(true);
}

void UFluxPrimeNetManager::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	OnNetManagerActionChange.Unbind();
	
	Super::EndPlay(EndPlayReason);
}

void UFluxPrimeNetManager::MulticastActionChange_Implementation(const FInstancedStruct& payload)
{
	OnNetManagerActionChange.ExecuteIfBound(payload);
}

void UFluxPrimeNetManager::OnActionChange(const FInstancedStruct& payload)
{
	MulticastActionChange(payload);
}
