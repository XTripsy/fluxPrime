#pragma once

#include "CoreMinimal.h"
#include "Context/FluxPrimeConfigurationResolver.h"
#include "Validation/FluxPrimeValidationService.h"
#include "UObject/StrongObjectPtr.h"

class UManagerConfiguration;
class UFluxPrimeDataStoreIdentity;
class USystemsConfiguration;
class UFluxPrimeDebugConfiguration;
class UFluxPrimeEntityCatalogIdentity;
class UFluxPrimeBaseIdentity;

struct FLUXPRIMEEDITOR_API FFluxPrimeWorkbenchSession : public TSharedFromThis<FFluxPrimeWorkbenchSession>
{
	TWeakObjectPtr<UManagerConfiguration> ManagerConfig;
	TWeakObjectPtr<UFluxPrimeDataStoreIdentity> DataStoreOverride;
	TWeakObjectPtr<USystemsConfiguration> SystemsConfigOverride;
	TWeakObjectPtr<UFluxPrimeDebugConfiguration> DebugConfig;
	TWeakObjectPtr<UFluxPrimeEntityCatalogIdentity> TargetCatalog;
	TArray<TWeakObjectPtr<UFluxPrimeBaseIdentity>> WorkspaceIdentities;
	TWeakObjectPtr<UObject> ActiveInspectedObject;
	TWeakObjectPtr<UFluxPrimeBaseIdentity> ActiveSelectedIdentity;
	FSimpleMulticastDelegate OnSessionChanged;

	UFluxPrimeDataStoreIdentity* ResolveEffectiveDataStore() const;
	USystemsConfiguration* ResolveEffectiveSystemsConfig() const;
	void PopulateFromManagerConfig(UManagerConfiguration* InManagerConfig);
	bool AddAsset(UObject* Asset);
	FFluxPrimeResolvedProfile ResolveContext() const;
	FFluxPrimeValidationReport Validate() const;
private:
	TArray<TStrongObjectPtr<UObject>> RetainedAssets;
};
