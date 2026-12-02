#pragma once

#include "CoreMinimal.h"
#include "Context/FluxPrimeConfigurationResolver.h"
#include "Validation/FluxPrimeValidationService.h"
#include "UObject/StrongObjectPtr.h"

class UFluxPrimeModuleConfiguration;
class UFluxPrimeDataStoreConfiguration;
class UFluxPrimeSystemsConfiguration;
class UFluxPrimeDebugConfiguration;
class UFluxPrimeEntityCatalogConfiguration;
class UFluxPrimeBaseEntityConfiguration;

struct FLUXPRIMEEDITOR_API FFluxPrimeWorkbenchSession : public TSharedFromThis<FFluxPrimeWorkbenchSession>
{
	TWeakObjectPtr<UFluxPrimeModuleConfiguration> ManagerConfig;
	TWeakObjectPtr<UFluxPrimeDataStoreConfiguration> DataStoreOverride;
	TWeakObjectPtr<UFluxPrimeSystemsConfiguration> SystemsConfigOverride;
	TWeakObjectPtr<UFluxPrimeDebugConfiguration> DebugConfig;
	TWeakObjectPtr<UFluxPrimeEntityCatalogConfiguration> TargetCatalog;
	TArray<TWeakObjectPtr<UFluxPrimeBaseEntityConfiguration>> WorkspaceIdentities;
	TWeakObjectPtr<UObject> ActiveInspectedObject;
	TWeakObjectPtr<UFluxPrimeBaseEntityConfiguration> ActiveSelectedIdentity;
	FSimpleMulticastDelegate OnSessionChanged;

	UFluxPrimeDataStoreConfiguration* ResolveEffectiveDataStore() const;
	UFluxPrimeSystemsConfiguration* ResolveEffectiveSystemsConfig() const;
	void PopulateFromManagerConfig(UFluxPrimeModuleConfiguration* InManagerConfig);
	bool AddAsset(UObject* Asset);
	FFluxPrimeResolvedProfile ResolveContext() const;
	FFluxPrimeValidationReport Validate() const;
private:
	TArray<TStrongObjectPtr<UObject>> RetainedAssets;
};
