// Copyright Epic Games, Inc. All Rights Reserved.

#include "Context/FluxPrimeConfigurationResolver.h"

#include "Framework/Configurations/FluxPrimeModuleConfiguration.h"
#include "Framework/Configurations/FluxPrimeSystemsConfiguration.h"
#include "Domains/Crowds/Managers/FluxPrimeCrowdsManager.h"
#include "Domains/Crowds/Modules/FluxPrimeCrowdsDataModule.h"
#include "Domains/Crowds/Modules/FluxPrimeCrowdsSpawnerModule.h"
#include "Domains/Crowds/Modules/FluxPrimeCrowdsSystemsModule.h"
#include "Framework/Configurations/FluxPrimeDataStoreConfiguration.h"
#include "Framework/Configurations/FluxPrimeEntityCatalogConfiguration.h"
#include "Settings/FluxPrimeEditorSettings.h"
#include "StructUtils/InstancedStruct.h"

namespace
{
	/** Resolves fragments from an already loaded manager configuration. */
	void ResolveLoadedManager(FFluxPrimeResolvedProfile& Out)
	{
		if (!Out.ManagerConfiguration)
		{
			return;
		}

		if (Out.ManagerConfiguration->ModuleFragments.IsEmpty())
		{
			Out.AddDiagnostic(EFluxPrimeDiagnosticSeverity::Error, TEXT("Context.Modules.Empty"),
				TEXT("The manager configuration has no module fragments."),
				EFluxPrimeValidationRole::Any, Out.ManagerConfiguration.Get(),
				TEXT("ModuleFragments"),
				TEXT("Add a FFluxPrimeCrowdsDataModule before the systems module, plus a spawner module."));
			return;
		}

		FFluxPrimeConfigurationResolver::ResolveModuleFragments(Out);

		if (Out.DataModuleIndex != INDEX_NONE &&
			Out.ManagerConfiguration->ModuleFragments.IsValidIndex(Out.DataModuleIndex))
		{
			const FFluxPrimeCrowdsDataModule* DataModule =
				Out.ManagerConfiguration->ModuleFragments[Out.DataModuleIndex].GetPtr<FFluxPrimeCrowdsDataModule>();
			if (DataModule && DataModule->GetDataStoreIdentity())
			{
				Out.DataStoreIdentity = const_cast<UFluxPrimeDataStoreConfiguration*>(DataModule->GetDataStoreIdentity());
			}
			else
			{
				Out.AddDiagnostic(EFluxPrimeDiagnosticSeverity::Error, TEXT("Context.DataStore.Missing"),
					TEXT("The crowds data module has no DataStoreIdentity, so no buffers can be registered."),
					EFluxPrimeValidationRole::Any, Out.ManagerConfiguration.Get(),
					TEXT("ModuleFragments[Data].DataStoreIdentity"),
					TEXT("Assign the datastore identity that declares the tag schema for this manager."));
			}
		}

		if (Out.SystemsModuleIndex != INDEX_NONE &&
			Out.ManagerConfiguration->ModuleFragments.IsValidIndex(Out.SystemsModuleIndex))
		{
			const FFluxPrimeCrowdsSystemsModule* SystemsModule =
				Out.ManagerConfiguration->ModuleFragments[Out.SystemsModuleIndex].GetPtr<FFluxPrimeCrowdsSystemsModule>();
			if (SystemsModule && SystemsModule->GetSystemsConfiguration())
			{
				Out.SystemsConfiguration = const_cast<UFluxPrimeSystemsConfiguration*>(SystemsModule->GetSystemsConfiguration());
			}
			else
			{
				Out.AddDiagnostic(EFluxPrimeDiagnosticSeverity::Error, TEXT("Context.SystemsConfiguration.Missing"),
					TEXT("The crowds systems module has no SystemsConfiguration, so no system can be registered."),
					EFluxPrimeValidationRole::Any, Out.ManagerConfiguration.Get(),
					TEXT("ModuleFragments[Systems].SystemsConfiguration"),
					TEXT("Assign the systems configuration that declares the system fragments."));
			}
		}
	}
}

bool FFluxPrimeResolvedProfile::HasErrors() const
{
	return Diagnostics.ContainsByPredicate([](const FFluxPrimeDiagnostic& Diagnostic)
	{
		return Diagnostic.IsError();
	});
}

bool FFluxPrimeResolvedProfile::HasWarnings() const
{
	return Diagnostics.ContainsByPredicate([](const FFluxPrimeDiagnostic& Diagnostic)
	{
		return Diagnostic.IsWarning();
	});
}

int32 FFluxPrimeResolvedProfile::CountErrors() const
{
	int32 Count = 0;
	for (const FFluxPrimeDiagnostic& Diagnostic : Diagnostics)
	{
		if (Diagnostic.IsError()) ++Count;
	}
	return Count;
}

bool FFluxPrimeResolvedProfile::IsComplete() const
{
	return ManagerConfiguration && EntityCatalog && DataStoreIdentity && SystemsConfiguration &&
		DataModuleIndex != INDEX_NONE && SystemsModuleIndex != INDEX_NONE && !HasErrors();
}

void FFluxPrimeResolvedProfile::AddDiagnostic(FFluxPrimeDiagnostic Diagnostic)
{
	Diagnostics.Add(MoveTemp(Diagnostic));
}

void FFluxPrimeResolvedProfile::AddDiagnostic(const EFluxPrimeDiagnosticSeverity Severity, const FName Code,
	const FString& Message, const EFluxPrimeValidationRole Role, const UObject* Asset, const FString& Field,
	const FString& Correction)
{
	Diagnostics.Add(FluxPrimeEditor::MakeDiagnostic(Severity, Code, Message, Role, Asset, Field, Correction));
}

void FFluxPrimeConfigurationResolver::ResolveModuleFragments(FFluxPrimeResolvedProfile& Out)
{
	Out.DataModuleIndex = INDEX_NONE;
	Out.SystemsModuleIndex = INDEX_NONE;
	Out.SpawnerModuleIndex = INDEX_NONE;

	if (!Out.ManagerConfiguration)
	{
		return;
	}

	const TArray<FInstancedStruct>& Fragments = Out.ManagerConfiguration->ModuleFragments;
	int32 DataModuleCount = 0;
	int32 SystemsModuleCount = 0;
	int32 SpawnerModuleCount = 0;

	for (int32 Index = 0; Index < Fragments.Num(); ++Index)
	{
		const FInstancedStruct& Fragment = Fragments[Index];
		const FString Field = FString::Printf(TEXT("ModuleFragments[%d]"), Index);

		if (!Fragment.IsValid())
		{
			Out.AddDiagnostic(EFluxPrimeDiagnosticSeverity::Error, TEXT("Context.ModuleFragments.Invalid"),
				FString::Printf(TEXT("Module fragment %d is empty or has no script struct."), Index),
				EFluxPrimeValidationRole::Any, Out.ManagerConfiguration.Get(), Field,
				TEXT("Remove the empty entry or assign a concrete module struct."));
			continue;
		}

		if (Fragment.GetPtr<FFluxPrimeCrowdsDataModule>())
		{
			++DataModuleCount;
			if (Out.DataModuleIndex == INDEX_NONE) Out.DataModuleIndex = Index;
			continue;
		}

		if (Fragment.GetPtr<FFluxPrimeCrowdsSystemsModule>())
		{
			++SystemsModuleCount;
			if (Out.SystemsModuleIndex == INDEX_NONE) Out.SystemsModuleIndex = Index;
			continue;
		}

		if (Fragment.GetPtr<FFluxPrimeCrowdsSpawnerModule>())
		{
			++SpawnerModuleCount;
			if (Out.SpawnerModuleIndex == INDEX_NONE) Out.SpawnerModuleIndex = Index;
		}
	}

	if (DataModuleCount == 0)
	{
		Out.AddDiagnostic(EFluxPrimeDiagnosticSeverity::Error, TEXT("Context.DataModule.Missing"),
			TEXT("No FFluxPrimeCrowdsDataModule is configured; no buffers are registered."),
			EFluxPrimeValidationRole::Any, Out.ManagerConfiguration.Get(), TEXT("ModuleFragments"),
			TEXT("Add a FFluxPrimeCrowdsDataModule before the systems module."));
	}
	else if (DataModuleCount > 1)
	{
		Out.AddDiagnostic(EFluxPrimeDiagnosticSeverity::Error, TEXT("Context.DataModule.Ambiguous"),
			FString::Printf(TEXT("%d data modules are configured; the runtime keeps the last one and the context is ambiguous."),
				DataModuleCount),
			EFluxPrimeValidationRole::Any, Out.ManagerConfiguration.Get(), TEXT("ModuleFragments"),
			TEXT("Keep exactly one FFluxPrimeCrowdsDataModule."));
	}

	if (SystemsModuleCount == 0)
	{
		Out.AddDiagnostic(EFluxPrimeDiagnosticSeverity::Error, TEXT("Context.SystemsModule.Missing"),
			TEXT("No FFluxPrimeCrowdsSystemsModule is configured; no system runs."),
			EFluxPrimeValidationRole::Any, Out.ManagerConfiguration.Get(), TEXT("ModuleFragments"),
			TEXT("Add a FFluxPrimeCrowdsSystemsModule after the data module."));
	}
	else if (SystemsModuleCount > 1)
	{
		Out.AddDiagnostic(EFluxPrimeDiagnosticSeverity::Error, TEXT("Context.SystemsModule.Ambiguous"),
			FString::Printf(TEXT("%d systems modules are configured; the runtime keeps the last one and the context is ambiguous."),
				SystemsModuleCount),
			EFluxPrimeValidationRole::Any, Out.ManagerConfiguration.Get(), TEXT("ModuleFragments"),
			TEXT("Keep exactly one FFluxPrimeCrowdsSystemsModule."));
	}

	if (SpawnerModuleCount == 0)
	{
		Out.AddDiagnostic(EFluxPrimeDiagnosticSeverity::Warning, TEXT("Context.SpawnerModule.Missing"),
			TEXT("No FFluxPrimeCrowdsSpawnerModule is configured; nothing can spawn crowds."),
			EFluxPrimeValidationRole::Any, Out.ManagerConfiguration.Get(), TEXT("ModuleFragments"),
			TEXT("Add a FFluxPrimeCrowdsSpawnerModule when this manager spawns entities."));
	}

	if (Out.DataModuleIndex != INDEX_NONE && Out.SystemsModuleIndex != INDEX_NONE &&
		Out.SystemsModuleIndex < Out.DataModuleIndex)
	{
		Out.AddDiagnostic(EFluxPrimeDiagnosticSeverity::Error, TEXT("Context.ModuleOrder"),
			FString::Printf(TEXT("The systems module (index %d) is ordered before the data module (index %d); ")
				TEXT("systems initialize against empty data stores and stay invalid."),
				Out.SystemsModuleIndex, Out.DataModuleIndex),
			EFluxPrimeValidationRole::Any, Out.ManagerConfiguration.Get(),
			FString::Printf(TEXT("ModuleFragments[%d]"), Out.SystemsModuleIndex),
			TEXT("Move the systems module after the data module."));
	}
}

FFluxPrimeResolvedProfile FFluxPrimeConfigurationResolver::ResolveObjects(UFluxPrimeModuleConfiguration* Manager,
	UFluxPrimeEntityCatalogConfiguration* Catalog, UFluxPrimeDebugConfiguration* Debug, const FName ProfileName)
{
	FFluxPrimeResolvedProfile Out;
	Out.ProfileName = ProfileName;
	Out.ManagerConfiguration = Manager;
	Out.EntityCatalog = Catalog;
	Out.DebugConfiguration = Debug;

	if (!Manager)
	{
		Out.AddDiagnostic(EFluxPrimeDiagnosticSeverity::Error, TEXT("Context.Manager.Missing"),
			TEXT("The profile has no manager configuration."),
			EFluxPrimeValidationRole::Any, nullptr, TEXT("ManagerConfiguration"),
			TEXT("Assign a UManagerConfiguration to the profile."));
	}

	if (!Catalog)
	{
		Out.AddDiagnostic(EFluxPrimeDiagnosticSeverity::Error, TEXT("Context.Catalog.Missing"),
			TEXT("The profile has no entity catalog."),
			EFluxPrimeValidationRole::Any, nullptr, TEXT("EntityCatalog"),
			TEXT("Assign a UFluxPrimeEntityCatalogIdentity to the profile."));
	}

	ResolveLoadedManager(Out);
	return Out;
}

FFluxPrimeResolvedProfile FFluxPrimeConfigurationResolver::ResolveProfile(const FFluxPrimeAuthoringProfile& Profile)
{
	FFluxPrimeResolvedProfile Out;
	Out.ProfileName = Profile.ProfileName;

	UFluxPrimeModuleConfiguration* Manager = nullptr;
	UFluxPrimeEntityCatalogConfiguration* Catalog = nullptr;
	UFluxPrimeDebugConfiguration* Debug = nullptr;

	if (Profile.ManagerConfiguration.IsNull())
	{
		Out.AddDiagnostic(EFluxPrimeDiagnosticSeverity::Error, TEXT("Context.Manager.Missing"),
			TEXT("The profile has no manager configuration."),
			EFluxPrimeValidationRole::Any, nullptr, TEXT("ManagerConfiguration"),
			TEXT("Assign a UManagerConfiguration to the profile."));
	}
	else
	{
		Manager = Profile.ManagerConfiguration.LoadSynchronous();
		if (!Manager)
		{
			Out.AddDiagnostic(EFluxPrimeDiagnosticSeverity::Error, TEXT("Context.Manager.Unloadable"),
				FString::Printf(TEXT("Manager configuration '%s' cannot be loaded."),
					*Profile.ManagerConfiguration.ToString()),
				EFluxPrimeValidationRole::Any, nullptr, TEXT("ManagerConfiguration"),
				TEXT("Fix the soft reference or restore the asset."));
		}
	}

	if (Profile.EntityCatalog.IsNull())
	{
		Out.AddDiagnostic(EFluxPrimeDiagnosticSeverity::Error, TEXT("Context.Catalog.Missing"),
			TEXT("The profile has no entity catalog."),
			EFluxPrimeValidationRole::Any, nullptr, TEXT("EntityCatalog"),
			TEXT("Assign a UFluxPrimeEntityCatalogIdentity to the profile."));
	}
	else
	{
		Catalog = Profile.EntityCatalog.LoadSynchronous();
		if (!Catalog)
		{
			Out.AddDiagnostic(EFluxPrimeDiagnosticSeverity::Error, TEXT("Context.Catalog.Unloadable"),
				FString::Printf(TEXT("Entity catalog '%s' cannot be loaded."), *Profile.EntityCatalog.ToString()),
				EFluxPrimeValidationRole::Any, nullptr, TEXT("EntityCatalog"),
				TEXT("Fix the soft reference or restore the asset."));
		}
	}

	// The observer is optional: an incomplete optional context is not validated.
	if (!Profile.DebugConfiguration.IsNull())
	{
		Debug = Profile.DebugConfiguration.LoadSynchronous();
		if (!Debug)
		{
			Out.AddDiagnostic(EFluxPrimeDiagnosticSeverity::Warning, TEXT("Context.Debug.Unloadable"),
				FString::Printf(TEXT("Debug configuration '%s' is set but cannot be loaded; observer checks are skipped."),
					*Profile.DebugConfiguration.ToString()),
				EFluxPrimeValidationRole::Any, nullptr, TEXT("DebugConfiguration"),
				TEXT("Fix the soft reference or clear it."));
		}
	}

	Out.ManagerConfiguration = Manager;
	Out.EntityCatalog = Catalog;
	Out.DebugConfiguration = Debug;
	ResolveLoadedManager(Out);
	return Out;
}

FFluxPrimeResolvedProfile FFluxPrimeConfigurationResolver::ResolveFromManager(const UFluxPrimeCrowdsManager& Manager,
	const FName ProfileName)
{
	return ResolveObjects(const_cast<UFluxPrimeModuleConfiguration*>(Manager.GetManagerConfiguration()),
		const_cast<UFluxPrimeEntityCatalogConfiguration*>(Manager.GetEntityCatalogIdentity()), nullptr, ProfileName);
}

bool FFluxPrimeConfigurationResolver::AreRequiredProfilesResolvable(TArray<FFluxPrimeDiagnostic>& OutDiagnostics,
	TArray<FName>* OutMissingProfiles)
{
	const UFluxPrimeEditorSettings* Settings = GetDefault<UFluxPrimeEditorSettings>();
	if (!Settings)
	{
		OutDiagnostics.Add(FluxPrimeEditor::MakeDiagnostic(EFluxPrimeDiagnosticSeverity::Error,
			TEXT("Context.Settings.Missing"), TEXT("FluxPrime editor settings are unavailable.")));
		return false;
	}

	bool bAllResolved = true;

	for (const FName RequiredName : Settings->RequiredProfiles)
	{
		const FFluxPrimeAuthoringProfile* Profile = Settings->FindProfile(RequiredName);
		if (!Profile)
		{
			bAllResolved = false;
			if (OutMissingProfiles) OutMissingProfiles->Add(RequiredName);
			OutDiagnostics.Add(FluxPrimeEditor::MakeDiagnostic(EFluxPrimeDiagnosticSeverity::Error,
				TEXT("Context.Profile.Missing"),
				FString::Printf(TEXT("Required profile '%s' is not declared in the FluxPrime editor settings."),
					*RequiredName.ToString())));
			continue;
		}

		const FFluxPrimeResolvedProfile Resolved = ResolveProfile(*Profile);
		if (!Resolved.IsComplete())
		{
			bAllResolved = false;
			if (OutMissingProfiles) OutMissingProfiles->Add(RequiredName);
		}

		for (const FFluxPrimeDiagnostic& Diagnostic : Resolved.Diagnostics)
		{
			FFluxPrimeDiagnostic Scoped = Diagnostic;
			if (!Scoped.Message.Contains(RequiredName.ToString()))
			{
				Scoped.Message = FString::Printf(TEXT("[%s] %s"), *RequiredName.ToString(), *Scoped.Message);
			}
			OutDiagnostics.Add(MoveTemp(Scoped));
		}
	}

	return bAllResolved;
}
