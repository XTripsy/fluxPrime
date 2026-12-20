#pragma once

#include "CoreMinimal.h"
#include "Context/FluxPrimeConfigurationResolver.h"
#include "Validation/FluxPrimeValidationService.h"

class UFluxPrimeBaseEntityConfiguration;
class UFluxPrimeStateConfiguration;
class UFluxPrimeAnimationData;
class UMaterialInterface;

struct FLUXPRIMEEDITOR_API FFluxPrimeDraftRequest
{
	FString PackagePath;
	FString Name;
	bool bCreateVAT = false;
	bool bUseVATSubfolder = true;
	TSoftObjectPtr<UMaterialInterface> VATBaseMaterialOverride;
	TSoftObjectPtr<UFluxPrimeBaseEntityConfiguration> IdentityTemplate;
	TSoftObjectPtr<UFluxPrimeStateConfiguration> StateTemplate;
	TSoftObjectPtr<UFluxPrimeAnimationData> Animation;
};

struct FLUXPRIMEEDITOR_API FFluxPrimeVATBundleRequest
{
	FString PackagePath;
	FString Name;
	bool bUseVATSubfolder = true;
	/** Optional override; falls back to UFluxPrimeEditorSettings::DefaultVATBaseMaterial when null. */
	TSoftObjectPtr<UMaterialInterface> BaseMaterialOverride;
};

struct FLUXPRIMEEDITOR_API FFluxPrimeAuthoringResult
{
	bool bSucceeded = false;
	FString Error;
	TArray<FString> Warnings;
	TArray<UObject*> CreatedAssets;
	TArray<FString> RemainingPaths;
	FFluxPrimeValidationReport Validation;
};

class FLUXPRIMEEDITOR_API FFluxPrimeAuthoringService
{
public:
	static FFluxPrimeAuthoringResult CreateDraft(const FFluxPrimeDraftRequest& Request);
	static FFluxPrimeAuthoringResult CreateVATBundle(const FFluxPrimeVATBundleRequest& Request);
	static FFluxPrimeAuthoringResult Register(const FFluxPrimeResolvedProfile& Context,
		UFluxPrimeBaseEntityConfiguration* Identity, int32 PoolCapacity);
};
