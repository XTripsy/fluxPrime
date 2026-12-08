// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "FluxPrimeBaseController.generated.h"

class UFluxPrimeBaseManager;
class UFluxPrimeDebugComponent;
class UFluxPrimeNetManager;
struct FInstancedStruct;

UCLASS(Abstract, NotBlueprintable, HideCategories=(Rendering, Replication, Collision, Input, 
			Actor, LOD, Cooking, Transform, Physics, Networking, LevelInstance, HLOD, WorldPartition, DataLayers))
class FLUXPRIME_API AFluxPrimeBaseController : public AActor
{
	GENERATED_BODY()
		
public:
	AFluxPrimeBaseController();

	TObjectPtr<UFluxPrimeNetManager> GetNetManager();
		
protected:
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void PostInitializeComponents() override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** Managers owned by this controller that take part in payload routing. Override and append. */
	virtual void CollectManagers(TArray<UFluxPrimeBaseManager*>& Out) const {}

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Net", meta = (AllowPrivateAccess = true))
	TObjectPtr<UFluxPrimeNetManager> NetManager;
	
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Debug", meta = (AllowPrivateAccess = true))
	TObjectPtr<UFluxPrimeDebugComponent> EntityDebug;

private:
	/** Inbound entry point bound to the net manager's multicast delegate. */
	void RouteInboundPayload(const FInstancedStruct& Payload);

	/** Builds the payload-type routing map on first use, after managers have registered handlers. */
	void EnsurePayloadRoutes();

	TMap<const UScriptStruct*, TArray<TWeakObjectPtr<UFluxPrimeBaseManager>>> PayloadRoutes;

	UPROPERTY(EditAnywhere, Category = "Controller | Net", meta = (AllowPrivateAccess = true))
	bool IsReplicated = false;

	bool bPayloadRoutesBuilt = false;
};
