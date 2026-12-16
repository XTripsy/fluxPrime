// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Framework/Core/FluxPrimeBaseWorldSubsystem.h"
#include "StructUtils/InstancedStruct.h"
#include "FluxPrimeWorldSubsystem.generated.h"

class AFluxPrimeController;
class UFluxPrimeManager;

/**
 * Concrete domain-agnostic world subsystem for generic FluxPrime profiles.
 *
 * Caches the world's AFluxPrimeController and its UFluxPrimeManager and exposes
 * Blueprint-callable accessors and action dispatch.
 */
UCLASS()
class FLUXPRIME_API UFluxPrimeWorldSubsystem : public UFluxPrimeBaseWorldSubsystem
{
	GENERATED_BODY()

public:
	/** Returns the world's primary generic AFluxPrimeController, resolving lazily if needed. */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "FluxPrime")
	AFluxPrimeController* GetPrimaryController() const;

	/** Returns the primary UFluxPrimeManager owned by the world's AFluxPrimeController. */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "FluxPrime")
	UFluxPrimeManager* GetPrimaryManager() const;

	/** Dispatches an authoritative action payload to the primary UFluxPrimeManager. */
	UFUNCTION(BlueprintCallable, Category = "FluxPrime")
	void RequestAction(const FInstancedStruct& Payload);

protected:
	virtual void Deinitialize() override;
	virtual void HandleWorldInitializedActors(const UWorld::FActorsInitializedParams& Params) override;

private:
	AFluxPrimeController* ResolveController() const;

	UPROPERTY()
	TWeakObjectPtr<AFluxPrimeController> PrimaryController;

	UPROPERTY()
	TWeakObjectPtr<UFluxPrimeManager> PrimaryManager;
};
