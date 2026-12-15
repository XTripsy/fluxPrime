// Fill out your copyright notice in the Description page of Project Settings.


#include "Framework/Core/FluxPrimeBaseManager.h"
#include "Engine/World.h"
#include "Framework/Core/FluxPrimePauseWorldSubsystem.h"
#include "Templates/UnrealTemplate.h"

UFluxPrimeBaseManager::UFluxPrimeBaseManager()
{
	PrimaryComponentTick.bCanEverTick = true;
}

void UFluxPrimeBaseManager::BeginPlay()
{
	Super::BeginPlay();
}

void UFluxPrimeBaseManager::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	OutboundPayload.Unbind();

	Super::EndPlay(EndPlayReason);
}

void UFluxPrimeBaseManager::RegisterPayloadHandler(const UScriptStruct* PayloadType,
	FFluxPrimePayloadHandler Handler)
{
	if (!PayloadType || !Handler) return;

	PayloadHandlers.Add(PayloadType, MoveTemp(Handler));
}

void UFluxPrimeBaseManager::GetConsumedPayloadStructs(TArray<const UScriptStruct*>& Out) const
{
	Out.Reset();
	Out.Reserve(PayloadHandlers.Num());
	for (const TPair<const UScriptStruct*, FFluxPrimePayloadHandler>& Pair : PayloadHandlers)
	{
		Out.Add(Pair.Key);
	}
}

void UFluxPrimeBaseManager::OnNetPayload(const FInstancedStruct& Payload)
{
	if (!Payload.IsValid()) return;

	if (const FFluxPrimePayloadHandler* Handler = PayloadHandlers.Find(Payload.GetScriptStruct()))
	{
		(*Handler)(Payload);
	}
}

void UFluxPrimeBaseManager::InitializedModule(uint32 count)
{
	ModuleExecutors.Reset();
	ModuleExecutors.Reserve(count);
}

void UFluxPrimeBaseManager::ExecuteModules(float deltaTime, TArray<FFluxPrimeArchetypeDataStore>& dataStores)
{
	if (UWorld* World = GetWorld())
	{
		if (auto* Pause = World->GetSubsystem<UFluxPrimePauseWorldSubsystem>()) Pause->DrainPendingWork();
		if (World->IsPaused()) return;
	}

	if (!ModuleExecutors.IsEmpty())
	{
		TGuardValue<bool> ExecutingGuard(bIsExecutingModules, true);
		for (auto& pair : ModuleExecutors)
		{
			if (pair.Execute && pair.Data)
			{
				pair.Execute(*pair.Data, deltaTime, dataStores);
			}
		}
	}
}
