// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "Materials/MaterialLayersFunctions.h"
#include "Framework/Configurations/FluxPrimeModuleConfiguration.h"
#include "Framework/Configurations/FluxPrimeDebugConfiguration.h"
#include "Framework/Configurations/FluxPrimeEntityCatalogConfiguration.h"
#include "Framework/Configurations/FluxPrimeBaseEntityConfiguration.h"
#include "FluxPrimeEditorSettings.generated.h"

class UMaterialInterface;

/**
 * One manager/catalog pair the authoring tools and CI validate against.
 *
 * The pair mirrors what the tested level or Blueprint assigns to
 * UFluxPrimeBaseManager. The debug observer is optional.
 */
USTRUCT(BlueprintType)
struct FLUXPRIMEEDITOR_API FFluxPrimeAuthoringProfile
{
	GENERATED_BODY()

	bool IsEmpty() const
	{
		return ModuleConfiguration.IsNull() && EntityCatalogConfiguration.IsNull() && DebugConfiguration.IsNull();
	}

	UPROPERTY(Config, EditAnywhere, Category = "Profile")
	FName ProfileName;

	UPROPERTY(Config, EditAnywhere, Category = "Profile")
	TSoftObjectPtr<UFluxPrimeModuleConfiguration> ModuleConfiguration;

	UPROPERTY(Config, EditAnywhere, Category = "Profile")
	TSoftObjectPtr<UFluxPrimeEntityCatalogConfiguration> EntityCatalogConfiguration;

	UPROPERTY(Config, EditAnywhere, Category = "Profile")
	TSoftObjectPtr<UFluxPrimeDebugConfiguration> DebugConfiguration;
};

/**
 * Shared authoring profiles stored in Config/DefaultEditor.ini.
 *
 * CI reads RequiredProfiles and fails when a required profile is missing or
 * cannot resolve, including when asset scanning finds no root.
 */
UCLASS(Config = Editor, DefaultConfig, meta = (DisplayName = "FluxPrime Editor"))
class FLUXPRIMEEDITOR_API UFluxPrimeEditorSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UFluxPrimeEditorSettings();

	virtual FName GetCategoryName() const override { return TEXT("Plugins"); }

	const FFluxPrimeAuthoringProfile* FindProfile(FName ProfileName) const;
	FName GetEffectiveDefaultProfileName() const;

	UPROPERTY(Config, EditAnywhere, Category = "Profiles")
	TArray<FFluxPrimeAuthoringProfile> Profiles;

	/** Profiles CI and the explicit profile check must resolve without errors. */
	UPROPERTY(Config, EditAnywhere, Category = "Profiles")
	TArray<FName> RequiredProfiles;

	/** Profile the Workbench selects on first open. Empty selects the first profile. */
	UPROPERTY(Config, EditAnywhere, Category = "Profiles")
	FName DefaultProfile;

	UPROPERTY(Config, EditAnywhere, Category = "Templates")
	TSoftObjectPtr<UFluxPrimeBaseEntityConfiguration> IdentityTemplate;

	UPROPERTY(Config, EditAnywhere, Category = "Templates")
	TSoftObjectPtr<UFluxPrimeStateConfiguration> StateTemplate;

	/** Optional defaults keyed by concrete asset class; factories reject incompatible templates. */
	UPROPERTY(Config, EditAnywhere, Category = "Templates")
	TMap<TSoftClassPtr<UObject>, TSoftObjectPtr<UObject>> AssetTemplates;

	/** Asset root used when scanning for candidate manager/catalog pairs. */
	UPROPERTY(Config, EditAnywhere, Category = "Profiles")
	FString AssetRoot = TEXT("/Game/Systems/fluxPrime");

	/** Default parent material assigned to MI_<Name>_VAT_LOD0 when authoring new VAT bundles. */
	UPROPERTY(Config, EditAnywhere, Category = "VAT")
	TSoftObjectPtr<UMaterialInterface> DefaultVATBaseMaterial;

	/**
	 * Optional project-wide default non-WPO parent material for the farthest LOD when bLastLODDisableWPO is enabled.
	 * Left unset by default to keep /fluxPrime/VAT-BaseMaterial/ strictly at 3 core assets.
	 */
	UPROPERTY(Config, EditAnywhere, Category = "VAT")
	TSoftObjectPtr<UMaterialInterface> DefaultStaticLODBaseMaterial;

	/** Default destination UV channel index for generated StaticMesh lightmap UVs. */
	UPROPERTY(Config, EditAnywhere, Category = "VAT", meta = (ClampMin = "0", ClampMax = "7"))
	int32 DefaultVATLightmapUVIndex = 2;

	/** Whether VAT baking generates lightmap UVs on the target StaticMesh LOD. */
	UPROPERTY(Config, EditAnywhere, Category = "VAT")
	bool bDefaultVATGenerateLightmapUVs = true;

	/** Material parameter association passed to UpdateMaterialInstanceFromDataAsset. */
	UPROPERTY(Config, EditAnywhere, Category = "VAT")
	TEnumAsByte<EMaterialParameterAssociation> DefaultVATParameterAssociation = EMaterialParameterAssociation::LayerParameter;

	/** Places generated TX_* textures and MI_*_VAT in a VAT/ subfolder next to DA_<Name>_VAT. */
	UPROPERTY(Config, EditAnywhere, Category = "VAT")
	bool bDefaultVATUseSubfolder = true;

	/**
	 * Default GlobalParameter texture name used to apply DefaultAlbedoTexture onto generated VAT Material Instances
	 * (matches the default texture parameter name on /fluxPrime/VAT-BaseMaterial/M_BaseBone).
	 */
	UPROPERTY(Config, EditAnywhere, Category = "VAT")
	FName DefaultVATAlbedoParameterName = FName(TEXT("Texture"));

	/** Optional root GameplayTag category filter for the State Machine Graph state tag picker (empty = unfiltered). */
	UPROPERTY(Config, EditAnywhere, Category = "State Machine")
	FString StateTagRootFilter = TEXT("fluxPrime.States");
};
