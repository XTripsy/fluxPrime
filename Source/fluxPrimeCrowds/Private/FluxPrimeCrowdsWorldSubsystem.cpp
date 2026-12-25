// Fill out your copyright notice in the Description page of Project Settings.


#include "FluxPrimeCrowdsWorldSubsystem.h"
#include "fluxPrime.h"

#include "FluxPrimeCrowdsController.h"
#include "Framework/Core/FluxPrimePauseWorldSubsystem.h"
#include "Managers/FluxPrimeCrowdsManager.h"

void UFluxPrimeCrowdsWorldSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	PostActorTickHandle = FWorldDelegates::OnWorldPostActorTick.AddUObject(this, &ThisClass::HandleWorldPostActorTick);
}

void UFluxPrimeCrowdsWorldSubsystem::Deinitialize()
{
	FWorldDelegates::OnWorldPostActorTick.Remove(PostActorTickHandle);
	PostActorTickHandle.Reset();
	if (UFluxPrimeCrowdsManager* Manager = GetCrowdsManager(); IsValid(Manager))
	{
		Manager->ClearPendingDeathEvents();
	}
	OnCrowdDeathsBatch.Clear();
	OnCrowdDamageReceived.Clear();
	Super::Deinitialize();
}

void UFluxPrimeCrowdsWorldSubsystem::BroadcastCrowdDamageReceived(const FFluxPrimeCrowdsDamageEvent& Event)
{
	const UWorld* World = GetWorld();
	if (!IsValid(World) || World->bIsTearingDown || World->GetNetMode() == NM_Client
		|| Event.ActualHealthLost <= 0 || !OnCrowdDamageReceived.IsBound()) return;

	OnCrowdDamageReceived.Broadcast(Event);
}

UFluxPrimeCrowdsDeathEventChannel* UFluxPrimeCrowdsWorldSubsystem::GetDeathEventChannel() const
{
	const UFluxPrimeCrowdsManager* Manager = GetCrowdsManager();
	return IsValid(Manager) ? Manager->GetDeathEventChannel() : nullptr;
}

AFluxPrimeCrowdsController* UFluxPrimeCrowdsWorldSubsystem::GetCrowdsController() const
{
	return Cast<AFluxPrimeCrowdsController>(GetBaseController());
}

UFluxPrimeCrowdsManager* UFluxPrimeCrowdsWorldSubsystem::GetCrowdsManager() const
{
	const AFluxPrimeCrowdsController* ResolvedController = CrowdsController.IsValid() ? CrowdsController.Get() : GetCrowdsController();
	return IsValid(ResolvedController) ? ResolvedController->GetCrowdsManager() : nullptr;
}

void UFluxPrimeCrowdsWorldSubsystem::HandleWorldPostActorTick(UWorld* World, ELevelTick, float)
{
	if (!IsValid(World) || World != GetWorld() || World->bIsTearingDown || World->GetNetMode() == NM_Client
		|| World->IsPaused() || UFluxPrimePauseWorldSubsystem::IsWorldPaused(World)) return;

	if (UFluxPrimeCrowdsManager* Manager = GetCrowdsManager(); IsValid(Manager))
	{
		Manager->FlushPendingDeathEvents(World);
	}
}

void UFluxPrimeCrowdsWorldSubsystem::HandleWorldInitializedActors(const UWorld::FActorsInitializedParams& Params)
{
	Super::HandleWorldInitializedActors(Params);
	
	CrowdsController = Cast<AFluxPrimeCrowdsController>(GetBaseController());
}

void UFluxPrimeCrowdsWorldSubsystem::RequestAction(const FInstancedStruct& payload)
{
	AFluxPrimeCrowdsController* CrowdsControllerPtr = CrowdsController.IsValid() ? CrowdsController.Get() : GetCrowdsController();
	if (!CrowdsControllerPtr)
	{
		const UWorld* World = GetWorld();
		UE_LOG(LogFluxPrime, Warning, TEXT("Cannot dispatch action: crowds controller is not available in world %s"),
			World ? *World->GetName() : TEXT("unknown"));
		return;
	}
	
	UFluxPrimeCrowdsManager* manager = CrowdsControllerPtr->GetCrowdsManager();
	if (!manager) return;
	
	manager->RequestAction(payload);
}

TMap<FUniqueNetIdRepl, int32> UFluxPrimeCrowdsWorldSubsystem::GetPlayerKillsData() const
{
	AFluxPrimeCrowdsController* CrowdsControllerPtr = GetCrowdsController();
	if (!CrowdsControllerPtr)
	{
		UE_LOG(LogFluxPrime, Warning, TEXT("Cannot read player kills: crowds controller is not available."));
		return {};
	}

	UFluxPrimeCrowdsManager* Manager = CrowdsControllerPtr->GetCrowdsManager();
	if (!Manager)
	{
		UE_LOG(LogFluxPrime, Warning, TEXT("Cannot read player kills: crowds manager is not initialized on controller %s."),
			*CrowdsControllerPtr->GetName());
		return {};
	}

	return Manager->GetPlayerKillsData();
}
