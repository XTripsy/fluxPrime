// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Framework/Configurations/FluxPrimeBaseEntityConfiguration.h"
#include "FluxPrimeEntityConfiguration.generated.h"

class UFluxPrimeAnimationData;

/**
 * Concrete domain-neutral entity configuration for Tier-1/Tier-2 fluxPrime profiles.
 * Subclass UFluxPrimeBaseEntityConfiguration (or this class) only when domain-specific
 * per-archetype fields are required.
 */
UCLASS(BlueprintType)
class FLUXPRIME_API UFluxPrimeEntityConfiguration : public UFluxPrimeBaseEntityConfiguration
{
	GENERATED_BODY()

public:
	virtual FName GetDomainName() const override { return NAME_None; }
	virtual void GetConfigurationReferences(TArray<FFluxPrimeConfigReference>& Out) const override;
	virtual bool SetConfigurationReference(FName Slot, UObject* Asset, FString& OutError) override;
	virtual void GetGlobalTags(FFluxPrimeGlobalTagSnapshot& Out) const override;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Animation")
	TSoftObjectPtr<UFluxPrimeAnimationData> AnimationData;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Attributes")
	float BaseSpeed = 300.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Attributes")
	int32 BaseHealth = 100;
};
