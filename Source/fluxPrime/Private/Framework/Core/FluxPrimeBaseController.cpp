// Fill out your copyright notice in the Description page of Project Settings.


#include "Framework/Core/FluxPrimeBaseController.h"

#include "Engine/World.h"
#include "Framework/Core/FluxPrimeBaseManager.h"
#include "Framework/Core/FluxPrimeDebugComponent.h"
#include "Framework/Net/FluxPrimeNetManager.h"
#include "StructUtils/InstancedStruct.h"

AFluxPrimeBaseController::AFluxPrimeBaseController()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;
	bAlwaysRelevant = true;
	SetMinNetUpdateFrequency(20);
		
	USceneComponent* sceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("RootComponent"));
	RootComponent = sceneRoot;
		
	NetManager = CreateDefaultSubobject<UFluxPrimeNetManager>(TEXT("NetManager"));
	EntityDebug = CreateDefaultSubobject<UFluxPrimeDebugComponent>(TEXT("EntityDebug"));
}

void AFluxPrimeBaseController::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	SetActorLocation(FVector::ZeroVector);
}

void AFluxPrimeBaseController::PostInitializeComponents()
{
	Super::PostInitializeComponents();
	SetReplicates(IsReplicated);
}

void AFluxPrimeBaseController::BeginPlay()
{
	Super::BeginPlay();

	// A non-replicated controller or standalone session has no remote transport to bind, and
	// calling a multicast RPC would warn or serialize unused snapshots. Managers keep working
	// locally; DispatchPayload simply stays unbound.
	if (!IsReplicated || !NetManager || GetNetMode() == NM_Standalone) return;

	if (HasAuthority())
	{
		TArray<UFluxPrimeBaseManager*> Managers;
		CollectManagers(Managers);

		for (UFluxPrimeBaseManager* Manager : Managers)
		{
			if (!Manager) continue;
			Manager->OutboundPayload.BindUObject(NetManager, &UFluxPrimeNetManager::OnActionChange);
		}
	}
	else
	{
		NetManager->OnNetManagerActionChange.BindUObject(this, &AFluxPrimeBaseController::RouteInboundPayload);
	}
}

void AFluxPrimeBaseController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (NetManager)
	{
		NetManager->OnNetManagerActionChange.Unbind();
	}

	TArray<UFluxPrimeBaseManager*> Managers;
	CollectManagers(Managers);
	for (UFluxPrimeBaseManager* Manager : Managers)
	{
		if (Manager) Manager->OutboundPayload.Unbind();
	}

	PayloadRoutes.Reset();
	bPayloadRoutesBuilt = false;

	Super::EndPlay(EndPlayReason);
}

void AFluxPrimeBaseController::EnsurePayloadRoutes()
{
	if (bPayloadRoutesBuilt) return;
	bPayloadRoutesBuilt = true;
	PayloadRoutes.Reset();

	TArray<UFluxPrimeBaseManager*> Managers;
	CollectManagers(Managers);

	for (UFluxPrimeBaseManager* Manager : Managers)
	{
		if (!Manager) continue;

		TArray<const UScriptStruct*> Types;
		Manager->GetConsumedPayloadStructs(Types);

		for (const UScriptStruct* Type : Types)
		{
			if (!Type) continue;
			PayloadRoutes.FindOrAdd(Type).Add(Manager);
		}
	}
}

void AFluxPrimeBaseController::RouteInboundPayload(const FInstancedStruct& Payload)
{
	if (!Payload.IsValid()) return;

	// Built lazily because managers register their handlers during PreLoading, which runs after
	// this controller's BeginPlay.
	EnsurePayloadRoutes();

	const TArray<TWeakObjectPtr<UFluxPrimeBaseManager>>* Managers =
		PayloadRoutes.Find(Payload.GetScriptStruct());
	if (!Managers) return;

	for (const TWeakObjectPtr<UFluxPrimeBaseManager>& Manager : *Managers)
	{
		if (UFluxPrimeBaseManager* Resolved = Manager.Get())
		{
			Resolved->OnNetPayload(Payload);
		}
	}
}

TObjectPtr<UFluxPrimeNetManager> AFluxPrimeBaseController::GetNetManager()
{
	return (IsReplicated)? NetManager : nullptr;
}
