// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "FluxPrimeStateConfiguration.h"
#include "Engine/DataAsset.h"
#include "Framework/Capabilities/FluxPrimeBlueprintCapabilities.h"
#include "Framework/Capabilities/FluxPrimeCapabilities.h"
#include "Framework/Data/FluxPrimeRangeTypes.h"
#include "FluxPrimeBaseEntityConfiguration.generated.h"

class UStaticMesh;

UCLASS(Abstract, BlueprintType)
class FLUXPRIME_API UFluxPrimeBaseEntityConfiguration : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	/** NAME_None means the entity is not bound to a domain. Never implies Crowds. */
	UFUNCTION(BlueprintPure, Category = "FluxPrime|Configuration", meta = (ToolTip = "Returns the owning domain name for this entity configuration, or None if domain-neutral."))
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

	/** Blueprint wrapper for GetConfigurationReferences. */
	UFUNCTION(BlueprintPure, Category = "FluxPrime|Configuration", meta = (DisplayName = "Get Configuration References", ToolTip = "Returns the declared asset reference slots (such as Mesh, State, and Animation) for this entity configuration."))
	TArray<FFluxPrimeBPConfigReference> GetConfigurationReferencesBP() const;

	/** Blueprint wrapper for SetConfigurationReference. Mutates the shared DataAsset directly. */
	UFUNCTION(BlueprintCallable, Category = "FluxPrime|Configuration", meta = (DisplayName = "Set Configuration Reference", ToolTip = "Assigns an asset to a named configuration reference slot. Warning: mutating a DataAsset changes the shared asset directly; in editor builds, Modify() and MarkPackageDirty() are applied when the assignment succeeds."))
	bool SetConfigurationReferenceBP(FName Slot, UObject* Asset, FString& OutError);

	/** Blueprint wrapper for GetGlobalTags. */
	UFUNCTION(BlueprintPure, Category = "FluxPrime|Configuration", meta = (DisplayName = "Get Global Tags", ToolTip = "Returns the ordered state and animation notify tags referenced by this entity configuration."))
	FFluxPrimeBPGlobalTagSnapshot GetGlobalTagsBP() const;

	/** Blueprint wrapper for ValidateConfiguration. Returns true when no Error diagnostics are emitted. */
	UFUNCTION(BlueprintCallable, Category = "FluxPrime|Configuration", meta = (DisplayName = "Validate Configuration", ToolTip = "Validates this entity configuration for the given pass and outputs diagnostics. Returns true when no Error-severity diagnostics are reported."))
	bool ValidateConfigurationBP(const FFluxPrimeBPConfigurationView& View,
		EFluxPrimeBPValidationPass Pass, TArray<FFluxPrimeBPConfigDiagnostic>& OutDiagnostics) const;

	/** Blueprint wrapper for GetConfigurationFacts. */
	UFUNCTION(BlueprintPure, Category = "FluxPrime|Configuration", meta = (DisplayName = "Get Configuration Facts", ToolTip = "Returns ordered ability requests and required capabilities declared by this entity configuration."))
	FFluxPrimeBPEntityFacts GetConfigurationFactsBP() const;

#if WITH_EDITOR
	virtual void PostEditChangeProperty(struct FPropertyChangedEvent& PropertyChangedEvent) override;
	virtual EDataValidationResult IsDataValid(class FDataValidationContext& Context) const override;
#endif

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Configuration")
	TSoftObjectPtr<UStaticMesh> Mesh;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Configuration")
	TObjectPtr<UFluxPrimeStateConfiguration> StateIdentity;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Configuration")
	FName Identity;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Configuration", meta = (ClampMin = "1", ClampMax = "32767", UIMin = "1", UIMax = "32767"))
	FFluxPrimeIntRange Size = FFluxPrimeIntRange(5, 5);
};
