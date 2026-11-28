// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "FluxPrimeBaseController.generated.h"

class UFluxPrimeDebugComponent;
class UFluxPrimeNetManager;

UCLASS(Abstract, NotBlueprintable, HideCategories=(Rendering, Replication, Collision, Input, 
			Actor, LOD, Cooking, Transform, Physics, Networking, LevelInstance, HLOD, WorldPartition, DataLayers))
class FLUXPRIME_API AFluxPrimeBaseController : public AActor
{
	GENERATED_BODY()
		
private:
	UPROPERTY(EditAnywhere, Category = "Controller | Net", meta = (AllowPrivateAccess = true))
	bool IsReplicated;
		
protected:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Net", meta = (AllowPrivateAccess = true))
	TObjectPtr<UFluxPrimeNetManager> NetManager;
	
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Debug", meta = (AllowPrivateAccess = true))
	TObjectPtr<UFluxPrimeDebugComponent> EntityDebug;
	
public:
	AFluxPrimeBaseController();
		
protected:
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void PostInitializeComponents() override;
		
public:
	TObjectPtr<UFluxPrimeNetManager> GetNetManager();
};
