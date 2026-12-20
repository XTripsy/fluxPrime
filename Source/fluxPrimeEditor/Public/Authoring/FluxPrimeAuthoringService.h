#pragma once

#include "CoreMinimal.h"
#include "Context/FluxPrimeConfigurationResolver.h"
#include "Validation/FluxPrimeValidationService.h"

class UAnimSequence;
class UFluxPrimeBaseEntityConfiguration;
class UFluxPrimeStateConfiguration;
class UFluxPrimeAnimationData;
class UMaterialInstanceConstant;
class UMaterialInterface;
class USkeletalMesh;
class UStaticMesh;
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

	/** Optional source SkeletalMesh wired to DA_<Name>_VAT (and auto-converted to SM_<Name> when StaticMesh is unset). */
	TSoftObjectPtr<USkeletalMesh> SkeletalMesh;
	/** Optional explicit StaticMesh override; when unset and SkeletalMesh is provided, SM_<Name> is auto-generated in PackagePath/. */
	TSoftObjectPtr<UStaticMesh> StaticMesh;
	/** Mirrors all SkeletalMesh LODs and ScreenSizes into auto-generated SM_<Name> and populates DA_<Name>_VAT->LODSettings. */
	bool bMirrorSkeletalMeshLODs = true;
	/** Disables WPO on the farthest LOD (creates MI_<Name>_VAT_LOD<last>_NoWPO with no BoneWeight texture). */
	bool bLastLODDisableWPO = false;
	/** Optional parent material for the non-WPO farthest LOD; falls back to UFluxPrimeEditorSettings::DefaultStaticLODBaseMaterial. */
	TSoftObjectPtr<UMaterialInterface> StaticLODBaseMaterial;
	/** Optional albedo texture applied to MI_<Name>_VAT_LOD0 and propagated to all newly created LOD MIs (including _NoWPO). */
	TSoftObjectPtr<UTexture2D> DefaultAlbedoTexture;
	/** Optional animation sequences added to DA_<Name>_VAT->AnimSequences. */
	TArray<TSoftObjectPtr<UAnimSequence>> AnimSequences;
	/** When true and AnimSequences is non-empty, automatically executes BuildAndBakeLODs after creating & wiring the draft. */
	bool bAutoBakeVAT = false;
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
