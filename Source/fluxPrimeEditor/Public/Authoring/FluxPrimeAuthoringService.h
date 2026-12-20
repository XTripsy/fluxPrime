#pragma once

#include "CoreMinimal.h"
#include "Context/FluxPrimeConfigurationResolver.h"
#include "Validation/FluxPrimeValidationService.h"

class UFluxPrimeBaseEntityConfiguration;
class UFluxPrimeStateConfiguration;
class UFluxPrimeAnimationData;
class UMaterialInstanceConstant;
class UMaterialInterface;
class UTexture2D;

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

	static bool ValidateDestinationPackages(TConstArrayView<FString> Packages, FString& OutError);
	static UTexture2D* CreatePlaceholderVATTexture(const FString& FolderPath, const FString& AssetName,
		TArray<UObject*>& CreatedAssets);
	static UMaterialInstanceConstant* CreateVATMaterialInstance(const FString& FolderPath, const FString& AssetName,
		UMaterialInterface* BaseMaterial, TArray<UObject*>& CreatedAssets);
	static void RollbackCreatedAssets(TArray<UObject*>& CreatedAssets, TArray<FString>& OutRemainingPaths,
		FString& InOutError, const TCHAR* DefaultError);
};
