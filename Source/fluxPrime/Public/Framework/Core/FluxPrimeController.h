// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Framework/Core/FluxPrimeBaseController.h"
#include "FluxPrimeController.generated.h"

class UFluxPrimeManager;

/**
 * Concrete domain-agnostic runtime controller actor.
 *
 * Owns a UFluxPrimeManager component, registers it for generic payload routing
 * via CollectManagers, kicks off PreLoading during BeginPlay, and binds the
 * optional debug component to the manager.
 */
UCLASS(Blueprintable, HideCategories=(Rendering, Replication, Collision, Input, Activation, AssetUserData, Navigation,
		Actor, LOD, Cooking, Transform, Physics, Networking, LevelInstance, HLOD, WorldPartition, DataLayers))
class FLUXPRIME_API AFluxPrimeController : public AFluxPrimeBaseController
{
	GENERATED_BODY()

public:
	AFluxPrimeController();

	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "FluxPrime")
	UFluxPrimeManager* GetEntityManager() const
	{
		return EntityManager;
	}

protected:
	virtual void BeginPlay() override;

	/** Registers the managers that take part in generic payload routing. */
	virtual void CollectManagers(TArray<UFluxPrimeBaseManager*>& Out) const override;

private:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "FluxPrime", meta = (AllowPrivateAccess = true))
	TObjectPtr<UFluxPrimeManager> EntityManager;
};
