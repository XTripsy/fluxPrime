// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "Framework/Configurations/FluxPrimeModuleConfiguration.h"
#include "Framework/Configurations/FluxPrimeDebugConfiguration.h"
#include "Framework/Configurations/FluxPrimeEntityCatalogConfiguration.h"
#include "Framework/Configurations/FluxPrimeBaseEntityConfiguration.h"
#include "FluxPrimeEditorSettings.generated.h"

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

	UPROPERTY(Config, EditAnywhere, Category = "Profile")
	FName ProfileName;

	UPROPERTY(Config, EditAnywhere, Category = "Profile")
	TSoftObjectPtr<UFluxPrimeModuleConfiguration> ModuleConfiguration;

	UPROPERTY(Config, EditAnywhere, Category = "Profile")
	TSoftObjectPtr<UFluxPrimeEntityCatalogConfiguration> EntityCatalogConfiguration;

	UPROPERTY(Config, EditAnywhere, Category = "Profile")
	TSoftObjectPtr<UFluxPrimeDebugConfiguration> DebugConfiguration;

	bool IsEmpty() const
	{
		return ModuleConfiguration.IsNull() && EntityCatalogConfiguration.IsNull() && DebugConfiguration.IsNull();
	}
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

	virtual FName GetCategoryName() const override { return TEXT("Plugins"); }

	const FFluxPrimeAuthoringProfile* FindProfile(FName ProfileName) const;
	FName GetEffectiveDefaultProfileName() const;
};
