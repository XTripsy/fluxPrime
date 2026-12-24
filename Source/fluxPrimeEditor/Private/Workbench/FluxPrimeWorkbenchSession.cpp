#include "Workbench/FluxPrimeWorkbenchSession.h"

#include "Framework/Configurations/FluxPrimeModuleConfiguration.h"
#include "Framework/Configurations/FluxPrimeSystemsConfiguration.h"
#include "Framework/Core/FluxPrimeBaseDataModule.h"
#include "Framework/Core/FluxPrimeBaseModule.h"
#include "Framework/Configurations/FluxPrimeDataStoreConfiguration.h"
#include "Framework/Configurations/FluxPrimeBaseEntityConfiguration.h"
#include "Framework/Configurations/FluxPrimeEntityCatalogConfiguration.h"
#include "Framework/Configurations/FluxPrimeStateConfiguration.h"
#include "Framework/Configurations/FluxPrimeDebugConfiguration.h"
#include "Generics/Data/FluxPrimeAnimationIdentity.h"

UFluxPrimeDataStoreConfiguration* FFluxPrimeWorkbenchSession::ResolveEffectiveDataStore() const
{
	if (DataStoreOverride.IsValid()) return DataStoreOverride.Get();
	const UFluxPrimeModuleConfiguration* Manager = ModuleConfig.Get();
	if (!Manager) return nullptr;
	const UFluxPrimeDataStoreConfiguration* Result = nullptr;
	for (const FInstancedStruct& Fragment : Manager->ModuleFragments)
	{
		if (const auto* Module = Fragment.GetPtr<FFluxPrimeBaseDataModule>())
		{
			Result = Module->GetDataStoreIdentity();
		}
	}
	return const_cast<UFluxPrimeDataStoreConfiguration*>(Result);
}

UFluxPrimeSystemsConfiguration* FFluxPrimeWorkbenchSession::ResolveEffectiveSystemsConfig() const
{
	if (SystemsConfigOverride.IsValid()) return SystemsConfigOverride.Get();
	const UFluxPrimeModuleConfiguration* Manager = ModuleConfig.Get();
	if (!Manager) return nullptr;
	const UFluxPrimeSystemsConfiguration* Result = nullptr;
	for (const FInstancedStruct& Fragment : Manager->ModuleFragments)
	{
		if (const auto* Module = Fragment.GetPtr<FFluxPrimeBaseModule>())
		{
			if (const UFluxPrimeSystemsConfiguration* Systems = Module->GetSystemsConfiguration())
			{
				Result = Systems;
			}
		}
	}
	return const_cast<UFluxPrimeSystemsConfiguration*>(Result);
}

FFluxPrimeResolvedProfile FFluxPrimeWorkbenchSession::ResolveContext() const
{
	FFluxPrimeResolvedProfile Context;
	Context.ManagerConfiguration = ModuleConfig.Get();
	Context.EntityCatalog = TargetCatalog.Get();
	Context.DataStoreIdentity = ResolveEffectiveDataStore();
	Context.SystemsConfiguration = ResolveEffectiveSystemsConfig();
	Context.DebugConfiguration = DebugConfig.Get();
	if (Context.ManagerConfiguration) FFluxPrimeConfigurationResolver::ResolveModuleFragments(Context);
	return Context;
}

FFluxPrimeValidationReport FFluxPrimeWorkbenchSession::Validate() const
{
	FFluxPrimeResolvedProfile Context = ResolveContext();
	TStrongObjectPtr<UFluxPrimeEntityCatalogConfiguration> Candidate(NewObject<UFluxPrimeEntityCatalogConfiguration>(GetTransientPackage()));
	if (TargetCatalog.IsValid()) Candidate->ArchetypeEntityCatalog = TargetCatalog->ArchetypeEntityCatalog;
	for (const auto& Identity : WorkspaceIdentities)
	{
		if (!Identity.IsValid() || Candidate->ArchetypeEntityCatalog.ContainsByPredicate(
			[Identity](const FFluxPrimeArchetypeEntityCatalog& Entry) { return Entry.EntityIdentity == Identity.Get(); })) continue;
		FFluxPrimeArchetypeEntityCatalog Entry;
		Entry.EntityIdentity = Identity.Get();
		Entry.TotalEntityOnPool = 1;
		Candidate->ArchetypeEntityCatalog.Add(Entry);
	}
	Context.EntityCatalog = Candidate.Get();
	auto Report = FFluxPrimeValidationService::Validate(Context);
	for (auto& Diagnostic : Report.Diagnostics)
	{
		if (Diagnostic.Asset.Get() == Candidate.Get()) Diagnostic.Asset = TargetCatalog.Get();
	}
	return Report;
}

bool FFluxPrimeWorkbenchSession::AddAsset(UObject* Asset)
{
	if (!Asset) return false;
	if (auto* Manager = Cast<UFluxPrimeModuleConfiguration>(Asset)) ModuleConfig = Manager;
	else if (auto* Data = Cast<UFluxPrimeDataStoreConfiguration>(Asset)) DataStoreOverride = Data;
	else if (auto* Systems = Cast<UFluxPrimeSystemsConfiguration>(Asset)) SystemsConfigOverride = Systems;
	else if (auto* Debug = Cast<UFluxPrimeDebugConfiguration>(Asset)) DebugConfig = Debug;
	else if (auto* Catalog = Cast<UFluxPrimeEntityCatalogConfiguration>(Asset))
	{
		TargetCatalog = Catalog;
		for (const auto& Entry : Catalog->ArchetypeEntityCatalog)
		{
			if (Entry.EntityIdentity) WorkspaceIdentities.AddUnique(Entry.EntityIdentity.Get());
		}
	}
	else if (auto* Identity = Cast<UFluxPrimeBaseEntityConfiguration>(Asset))
	{
		WorkspaceIdentities.AddUnique(Identity);
		ActiveSelectedIdentity = Identity;
	}
	else if (!Asset->IsA<UFluxPrimeStateConfiguration>() && !Asset->IsA<UFluxPrimeAnimationData>()) return false;
	if (!RetainedAssets.ContainsByPredicate([Asset](const auto& Retained) { return Retained.Get() == Asset; }))
		RetainedAssets.Emplace(Asset);
	ActiveInspectedObject = Asset;
	OnSessionChanged.Broadcast();
	return true;
}

void FFluxPrimeWorkbenchSession::PopulateFromManagerConfig(UFluxPrimeModuleConfiguration* InManagerConfig)
{
	if (InManagerConfig) { AddAsset(InManagerConfig); return; }
	ModuleConfig.Reset();
	OnSessionChanged.Broadcast();
}

UClass* FFluxPrimeWorkbenchSession::GetAllowedClassForConfigSlot(const EFluxPrimeConfigSlot Slot)
{
	switch (Slot)
	{
	case EFluxPrimeConfigSlot::Module:    return UFluxPrimeModuleConfiguration::StaticClass();
	case EFluxPrimeConfigSlot::DataStore: return UFluxPrimeDataStoreConfiguration::StaticClass();
	case EFluxPrimeConfigSlot::Systems:   return UFluxPrimeSystemsConfiguration::StaticClass();
	case EFluxPrimeConfigSlot::Debug:     return UFluxPrimeDebugConfiguration::StaticClass();
	case EFluxPrimeConfigSlot::Catalog:   return UFluxPrimeEntityCatalogConfiguration::StaticClass();
	default:                              return nullptr;
	}
}

UObject* FFluxPrimeWorkbenchSession::GetEffectiveConfigSlotAsset(const EFluxPrimeConfigSlot Slot) const
{
	switch (Slot)
	{
	case EFluxPrimeConfigSlot::Module:    return ModuleConfig.Get();
	case EFluxPrimeConfigSlot::DataStore: return ResolveEffectiveDataStore();
	case EFluxPrimeConfigSlot::Systems:   return ResolveEffectiveSystemsConfig();
	case EFluxPrimeConfigSlot::Debug:     return DebugConfig.Get();
	case EFluxPrimeConfigSlot::Catalog:   return TargetCatalog.Get();
	default:                              return nullptr;
	}
}

UObject* FFluxPrimeWorkbenchSession::GetExplicitConfigSlotAsset(const EFluxPrimeConfigSlot Slot) const
{
	switch (Slot)
	{
	case EFluxPrimeConfigSlot::Module:    return ModuleConfig.Get();
	case EFluxPrimeConfigSlot::DataStore: return DataStoreOverride.Get();
	case EFluxPrimeConfigSlot::Systems:   return SystemsConfigOverride.Get();
	case EFluxPrimeConfigSlot::Debug:     return DebugConfig.Get();
	case EFluxPrimeConfigSlot::Catalog:   return TargetCatalog.Get();
	default:                              return nullptr;
	}
}

bool FFluxPrimeWorkbenchSession::IsConfigSlotInherited(const EFluxPrimeConfigSlot Slot) const
{
	return GetExplicitConfigSlotAsset(Slot) == nullptr && GetEffectiveConfigSlotAsset(Slot) != nullptr;
}

bool FFluxPrimeWorkbenchSession::SetConfigSlotAsset(const EFluxPrimeConfigSlot Slot, UObject* Asset)
{
	if (Asset)
	{
		const UClass* AllowedClass = GetAllowedClassForConfigSlot(Slot);
		if (!AllowedClass || !Asset->IsA(AllowedClass))
		{
			return false;
		}
		return AddAsset(Asset);
	}

	switch (Slot)
	{
	case EFluxPrimeConfigSlot::Module:    ModuleConfig.Reset(); break;
	case EFluxPrimeConfigSlot::DataStore: DataStoreOverride.Reset(); break;
	case EFluxPrimeConfigSlot::Systems:   SystemsConfigOverride.Reset(); break;
	case EFluxPrimeConfigSlot::Debug:     DebugConfig.Reset(); break;
	case EFluxPrimeConfigSlot::Catalog:   TargetCatalog.Reset(); break;
	default:                              return false;
	}

	OnSessionChanged.Broadcast();
	return true;
}
