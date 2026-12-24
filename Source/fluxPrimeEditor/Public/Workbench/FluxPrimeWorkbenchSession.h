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

/** Named configuration slots shown in the Workbench "Workspace Configs" panel. */
enum class EFluxPrimeConfigSlot : uint8
{
	Module,
	DataStore,
	Systems,
	Debug,
	Catalog
};

struct FLUXPRIMEEDITOR_API FFluxPrimeWorkbenchSession : public TSharedFromThis<FFluxPrimeWorkbenchSession>
{
	TWeakObjectPtr<UFluxPrimeModuleConfiguration> ModuleConfig;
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

	/** Effective asset for a Workspace Configs slot (including Module inheritance for DataStore/Systems). */
	UObject* GetEffectiveConfigSlotAsset(EFluxPrimeConfigSlot Slot) const;
	/** Explicitly assigned asset/override for a slot (null when inherited from Module or unset). */
	UObject* GetExplicitConfigSlotAsset(EFluxPrimeConfigSlot Slot) const;
	/** True when DataStore or Systems has no explicit override and is inherited from Module. */
	bool IsConfigSlotInherited(EFluxPrimeConfigSlot Slot) const;
	/** Returns the allowed UClass for a Workspace Configs slot. */
	static UClass* GetAllowedClassForConfigSlot(EFluxPrimeConfigSlot Slot);
	/** Assigns (matching drag-and-drop) or clears (Asset == nullptr) a Workspace Configs slot. */
	bool SetConfigSlotAsset(EFluxPrimeConfigSlot Slot, UObject* Asset);

	void PopulateFromManagerConfig(UFluxPrimeModuleConfiguration* InManagerConfig);
	bool AddAsset(UObject* Asset);
	FFluxPrimeResolvedProfile ResolveContext() const;
	FFluxPrimeValidationReport Validate() const;
private:
	TArray<TStrongObjectPtr<UObject>> RetainedAssets;
};
