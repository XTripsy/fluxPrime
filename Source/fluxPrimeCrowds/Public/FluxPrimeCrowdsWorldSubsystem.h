// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Data/FluxPrimeCrowdsDeathEventChannel.h"
#include "Framework/Core/FluxPrimeBaseWorldSubsystem.h"
#include "GameFramework/OnlineReplStructs.h"
#include "StructUtils/InstancedStruct.h"
#include "Subsystems/WorldSubsystem.h"
#include "FluxPrimeCrowdsWorldSubsystem.generated.h"

class AFluxPrimeCrowdsController;
class UFluxPrimeCrowdsManager;

struct FLUXPRIMECROWDS_API FFluxPrimeCrowdsDamageEvent
{
	int32 ActualHealthLost = 0;
	FUniqueNetIdRepl InstigatorId;
};

DECLARE_MULTICAST_DELEGATE_OneParam(
	FOnFluxPrimeCrowdDamageReceived, const FFluxPrimeCrowdsDamageEvent&);

UCLASS()
class FLUXPRIMECROWDS_API UFluxPrimeCrowdsWorldSubsystem : public UFluxPrimeBaseWorldSubsystem
{
	GENERATED_BODY()
	
public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	UFUNCTION(BlueprintCallable)
	void RequestAction(const FInstancedStruct& payload);
	
	/**
	 * Blueprint-facing copy of the kill map. Native callers that query this often should use
	 * UFluxPrimeCrowdsManager::GetPlayerKillsData(), which returns a const reference.
	 */
	UFUNCTION(BlueprintCallable)
	TMap<FUniqueNetIdRepl, int32> GetPlayerKillsData() const;

	UFluxPrimeCrowdsDeathEventChannel* GetDeathEventChannel() const;
	void BroadcastCrowdDamageReceived(const FFluxPrimeCrowdsDamageEvent& Event);

	/** Authority-only batch from this world. Copy any records needed after the callback. */
	FOnFluxPrimeCrowdDeathBatchNative OnCrowdDeathsBatch;

	/** Authority-only notification for a hit that removed HP in this world. */
	FOnFluxPrimeCrowdDamageReceived OnCrowdDamageReceived;

protected:
	virtual void HandleWorldInitializedActors(const UWorld::FActorsInitializedParams& Params) override;

private:
	AFluxPrimeCrowdsController* GetCrowdsController() const;
	UFluxPrimeCrowdsManager* GetCrowdsManager() const;
	void HandleWorldPostActorTick(UWorld* World, ELevelTick TickType, float DeltaSeconds);

	UPROPERTY()
	TWeakObjectPtr<AFluxPrimeCrowdsController> CrowdsController;

	FDelegateHandle PostActorTickHandle;
};
