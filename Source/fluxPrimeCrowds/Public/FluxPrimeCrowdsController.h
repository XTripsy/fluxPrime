// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Framework/Core/FluxPrimeBaseController.h"
#include "FluxPrimeCrowdsController.generated.h"

class UFluxPrimeCrowdsDebugComponent;
class UFluxPrimeModuleConfiguration;

UCLASS(Blueprintable, HideCategories=(Rendering, Replication, Collision, Input, Activation, AssetUserData, Navigation,
		Actor, LOD, Cooking, Transform, Physics, Networking, LevelInstance, HLOD, WorldPartition, DataLayers))
class FLUXPRIMECROWDS_API AFluxPrimeCrowdsController : public AFluxPrimeBaseController
{
	GENERATED_BODY()

private:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Crowds", meta = (AllowPrivateAccess = true))
	TObjectPtr<UFluxPrimeCrowdsManager> CrowdsManager;
	
public:
	AFluxPrimeCrowdsController();
	
protected:
	virtual void BeginPlay() override;
	
	/** Registers the managers that take part in generic payload routing. */
	virtual void CollectManagers(TArray<UFluxPrimeBaseManager*>& Out) const override;
	
public:
	UFUNCTION(BlueprintCallable, BlueprintPure)
	inline UFluxPrimeCrowdsManager* GetCrowdsManager() const
	{
		return CrowdsManager;
	};
};
