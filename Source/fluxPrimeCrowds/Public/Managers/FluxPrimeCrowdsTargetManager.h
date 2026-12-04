// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "FluxPrimeCrowdsTargetManager.generated.h"

class APlayerState;

UCLASS(ClassGroup=(Custom), meta=(BlueprintSpawnableComponent))
class FLUXPRIMECROWDS_API UFluxPrimeCrowdsTargetManager : public UActorComponent
{
	GENERATED_BODY()

private:
	UPROPERTY(EditAnywhere, Category = "Priority Target", meta = (AllowPrivateAccess = true))
	uint16 PriorityTarget = 0;

	/** Resolves the player state from the owning pawn's controller, or nullptr when unavailable. */
	APlayerState* GetOwningPlayerState() const;
	
protected:
	UFUNCTION(Server, Reliable, BlueprintCallable)
	void ServerActionChange(const FInstancedStruct& payload);
	
public:
	UFluxPrimeCrowdsTargetManager();
	const uint16 GetPriorityTarget();
	UFUNCTION(BlueprintCallable)
	void UpdatePriorityTarget(int32 newPriorityTarget);
};
