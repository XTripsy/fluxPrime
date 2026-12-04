// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "GameplayTagContainer.h"
#include "Framework/Configurations/FluxPrimeBaseEntityConfiguration.h"
#include "FluxPrimeCrowdsIdentity.generated.h"

class UFluxPrimeAnimationData;

UCLASS(BlueprintType)
class FLUXPRIMECROWDS_API UFluxPrimeCrowdsIdentity : public UFluxPrimeBaseEntityConfiguration
{
	GENERATED_BODY()
	
public:
	UPROPERTY(EditAnywhere)
	TSoftObjectPtr<UFluxPrimeAnimationData> AnimationData;

	virtual FName GetDomainName() const override { return FName(TEXT("Crowds")); }

	virtual void GetConfigurationReferences(TArray<FFluxPrimeConfigReference>& Out) const override;
	virtual bool SetConfigurationReference(FName Slot, UObject* Asset, FString& OutError) override;
	virtual void GetGlobalTags(FFluxPrimeGlobalTagSnapshot& Out) const override;
	virtual void GetConfigurationFacts(FFluxPrimeEntityFacts& Out) const override;
	virtual void ValidateConfiguration(const FFluxPrimeConfigurationView& View,
		EFluxPrimeValidationPass Pass, TArray<FFluxPrimeConfigDiagnostic>& Out) const override;
	
	UPROPERTY(EditAnywhere)
	int32 Speed;
	
	UPROPERTY(EditAnywhere)
	int32 AbilityRange;
	
	UPROPERTY(EditAnywhere)
	float AggroDistance;
	
	UPROPERTY(EditAnywhere)
	FGameplayTag AbilityIdentity;
	
	UPROPERTY(EditAnywhere)
	float Damage;
	
	UPROPERTY(EditAnywhere)
	int32 Health;
	
};
