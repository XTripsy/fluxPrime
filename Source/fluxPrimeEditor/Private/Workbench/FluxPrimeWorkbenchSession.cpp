#include "Workbench/FluxPrimeWorkbenchSession.h"

#include "Domains/Crowds/Configurations/ManagerConfiguration.h"
#include "Domains/Crowds/Configurations/SystemsConfiguration.h"
#include "Domains/Crowds/Modules/FluxPrimeCrowdsSystemsModule.h"
#include "Framework/Core/FluxPrimeBaseDataModule.h"
#include "Framework/Data/FluxPrimeDataStoreIdentity.h"
#include "Framework/Data/FluxPrimeBaseIdentity.h"
#include "Framework/Data/FluxPrimeEntityCatalogIdentity.h"
#include "Framework/Data/FluxPrimeStateIdentity.h"
#include "Framework/Configurations/FluxPrimeDebugConfiguration.h"
#include "Generics/Data/FluxPrimeAnimationIdentity.h"

UFluxPrimeDataStoreIdentity* FFluxPrimeWorkbenchSession::ResolveEffectiveDataStore() const
{
	if (DataStoreOverride.IsValid()) return DataStoreOverride.Get();
	const UManagerConfiguration* Manager = ManagerConfig.Get();
	if (!Manager) return nullptr;
	const UFluxPrimeDataStoreIdentity* Result = nullptr;
	for (const FInstancedStruct& Fragment : Manager->ModuleFragments)
	{
		if (const auto* Module = Fragment.GetPtr<FFluxPrimeBaseDataModule>())
		{
			Result = Module->GetDataStoreIdentity();
		}
	}
	return const_cast<UFluxPrimeDataStoreIdentity*>(Result);
}

USystemsConfiguration* FFluxPrimeWorkbenchSession::ResolveEffectiveSystemsConfig() const
{
	if (SystemsConfigOverride.IsValid()) return SystemsConfigOverride.Get();
	const UManagerConfiguration* Manager = ManagerConfig.Get();
	if (!Manager) return nullptr;
	const USystemsConfiguration* Result = nullptr;
	for (const FInstancedStruct& Fragment : Manager->ModuleFragments)
	{
		if (const auto* Module = Fragment.GetPtr<FFluxPrimeCrowdsSystemsModule>())
		{
			Result = Module->GetSystemsConfiguration();
		}
	}
	return const_cast<USystemsConfiguration*>(Result);
}

FFluxPrimeResolvedProfile FFluxPrimeWorkbenchSession::ResolveContext() const
{
	FFluxPrimeResolvedProfile Context;
	Context.ManagerConfiguration = ManagerConfig.Get();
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
	TStrongObjectPtr<UFluxPrimeEntityCatalogIdentity> Candidate(NewObject<UFluxPrimeEntityCatalogIdentity>(GetTransientPackage()));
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
	if (auto* Manager = Cast<UManagerConfiguration>(Asset)) ManagerConfig = Manager;
	else if (auto* Data = Cast<UFluxPrimeDataStoreIdentity>(Asset)) DataStoreOverride = Data;
	else if (auto* Systems = Cast<USystemsConfiguration>(Asset)) SystemsConfigOverride = Systems;
	else if (auto* Debug = Cast<UFluxPrimeDebugConfiguration>(Asset)) DebugConfig = Debug;
	else if (auto* Catalog = Cast<UFluxPrimeEntityCatalogIdentity>(Asset))
	{
		TargetCatalog = Catalog;
		for (const auto& Entry : Catalog->ArchetypeEntityCatalog)
		{
			if (Entry.EntityIdentity) WorkspaceIdentities.AddUnique(Entry.EntityIdentity.Get());
		}
	}
	else if (auto* Identity = Cast<UFluxPrimeBaseIdentity>(Asset))
	{
		WorkspaceIdentities.AddUnique(Identity);
		ActiveSelectedIdentity = Identity;
	}
	else if (!Asset->IsA<UFluxPrimeStateIdentity>() && !Asset->IsA<UFluxPrimeAnimationData>()) return false;
	if (!RetainedAssets.ContainsByPredicate([Asset](const auto& Retained) { return Retained.Get() == Asset; }))
		RetainedAssets.Emplace(Asset);
	ActiveInspectedObject = Asset;
	OnSessionChanged.Broadcast();
	return true;
}

void FFluxPrimeWorkbenchSession::PopulateFromManagerConfig(UManagerConfiguration* InManagerConfig)
{
	if (InManagerConfig) { AddAsset(InManagerConfig); return; }
	ManagerConfig.Reset();
	OnSessionChanged.Broadcast();
}
