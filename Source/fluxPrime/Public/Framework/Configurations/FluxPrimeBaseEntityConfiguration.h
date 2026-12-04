// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "FluxPrimeStateConfiguration.h"
#include "Engine/DataAsset.h"
#include "Framework/Capabilities/FluxPrimeCapabilities.h"
#include "FluxPrimeBaseEntityConfiguration.generated.h"

class UStaticMesh;

UCLASS(Abstract)
class FLUXPRIME_API UFluxPrimeBaseEntityConfiguration : public UPrimaryDataAsset
{
	GENERATED_BODY()
	
public:
	UPROPERTY(EditAnywhere)
	TSoftObjectPtr<UStaticMesh> Mesh;
	
	UPROPERTY(EditAnywhere)
	TObjectPtr<UFluxPrimeStateConfiguration> StateIdentity;
	
	UPROPERTY(EditAnywhere)
	FName Identity;
	
	UPROPERTY(EditAnywhere)
	int32 Size;

	/** NAME_None means the entity is not bound to a domain. Never implies Crowds. */
	virtual FName GetDomainName() const { return NAME_None; }

	/** Shared reference slots; a domain adds its own slots in the override. */
	virtual void GetConfigurationReferences(TArray<FFluxPrimeConfigReference>& Out) const;

	/** Assigns a reference by opaque slot. The caller owns Modify/rollback/dirtying. */
	virtual bool SetConfigurationReference(FName Slot, UObject* Asset, FString& OutError);

	/** Shared state ordering plus domain notify ordering. */
	virtual void GetGlobalTags(FFluxPrimeGlobalTagSnapshot& Out) const;

	/** Whole-configuration and per-role validation; base fields only. */
	virtual void ValidateConfiguration(const FFluxPrimeConfigurationView& View,
		EFluxPrimeValidationPass Pass, TArray<FFluxPrimeConfigDiagnostic>& Out) const;

	/** Ordered ability requests and required capabilities for generic orchestration. */
	virtual void GetConfigurationFacts(FFluxPrimeEntityFacts& Out) const;
};
