// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Data/FluxPrimeCrowdsPayloadData.h"
#include "Framework/Core/FluxPrimeBaseController.h"
#include "FluxPrimeCrowdsController.generated.h"

class UFluxPrimeCrowdsManager;

UCLASS(Blueprintable, HideCategories=(Rendering, Replication, Collision, Input, Activation, AssetUserData, Navigation,
		Actor, LOD, Cooking, Transform, Physics, Networking, LevelInstance, HLOD, WorldPartition, DataLayers))
class FLUXPRIMECROWDS_API AFluxPrimeCrowdsController : public AFluxPrimeBaseController
{
	GENERATED_BODY()

public:
	AFluxPrimeCrowdsController();

	UFUNCTION(NetMulticast, Reliable)
	void MulticastDeathVFX(const FFluxPrimeCrowdsDeathVFXBatchPayload& Payload);

	UFUNCTION(BlueprintCallable, BlueprintPure)
	inline UFluxPrimeCrowdsManager* GetCrowdsManager() const
	{
		return CrowdsManager;
	}

protected:
	virtual void BeginPlay() override;
	void CollectManagers(TArray<UFluxPrimeBaseManager*>& Out) const override;

private:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Crowds", meta = (AllowPrivateAccess = true))
	TObjectPtr<UFluxPrimeCrowdsManager> CrowdsManager;
};
