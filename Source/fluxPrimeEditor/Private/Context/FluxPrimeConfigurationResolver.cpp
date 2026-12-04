// Copyright Epic Games, Inc. All Rights Reserved.

#include "Context/FluxPrimeConfigurationResolver.h"

#include "Framework/Capabilities/FluxPrimeCapabilities.h"
#include "Framework/Configurations/FluxPrimeDataStoreConfiguration.h"
#include "Framework/Configurations/FluxPrimeEntityCatalogConfiguration.h"
#include "Framework/Configurations/FluxPrimeModuleConfiguration.h"
#include "Framework/Configurations/FluxPrimeSystemsConfiguration.h"
#include "Framework/Core/FluxPrimeBaseManager.h"
#include "Framework/Core/FluxPrimeBaseModule.h"
#include "Framework/Systems/StateMachine/FluxPrimeStateMachineRegistry.h"
#include "Settings/FluxPrimeEditorSettings.h"
#include "StructUtils/InstancedStruct.h"

namespace
{
	FString RoleLabel(const EFluxPrimeModuleRole Role)
	{
		switch (Role)
		{
		case EFluxPrimeModuleRole::Data:
			return TEXT("data module");
		case EFluxPrimeModuleRole::Systems:
			return TEXT("systems module");
		case EFluxPrimeModuleRole::Spawner:
			return TEXT("spawner module");
		default:
			return TEXT("module");
		}
	}

	FName MissingCode(const EFluxPrimeModuleRole Role)
	{
		switch (Role)
		{
		case EFluxPrimeModuleRole::Data:
			return TEXT("Context.DataModule.Missing");
		case EFluxPrimeModuleRole::Systems:
			return TEXT("Context.SystemsModule.Missing");
		case EFluxPrimeModuleRole::Spawner:
			return TEXT("Context.SpawnerModule.Missing");
		default:
			return TEXT("Context.Module.Missing");
		}
	}

	FName AmbiguousCode(const EFluxPrimeModuleRole Role)
	{
		switch (Role)
		{
		case EFluxPrimeModuleRole::Data:
			return TEXT("Context.DataModule.Ambiguous");
		case EFluxPrimeModuleRole::Systems:
			return TEXT("Context.SystemsModule.Ambiguous");
		case EFluxPrimeModuleRole::Spawner:
			return TEXT("Context.SpawnerModule.Ambiguous");
		default:
			return TEXT("Context.Module.Ambiguous");
		}
	}

	/** Resolves the datastore/systems reference from an already resolved profile. */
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
				TEXT("Add a data module before the systems module, plus a spawner module."));
			return;
		}

		FFluxPrimeConfigurationResolver::ResolveModuleFragments(Out);

		if (Out.DataModuleIndex != INDEX_NONE &&
			Out.ManagerConfiguration->ModuleFragments.IsValidIndex(Out.DataModuleIndex))
		{
			const FFluxPrimeBaseModule* DataModule =
				Out.ManagerConfiguration->ModuleFragments[Out.DataModuleIndex].GetPtr<FFluxPrimeBaseModule>();
			const UFluxPrimeDataStoreConfiguration* DataStore = DataModule ? DataModule->GetDataStoreIdentity() : nullptr;
			if (DataStore)
			{
				Out.DataStoreIdentity = const_cast<UFluxPrimeDataStoreConfiguration*>(DataStore);
			}
			else
			{
				Out.AddDiagnostic(EFluxPrimeDiagnosticSeverity::Error, TEXT("Context.DataStore.Missing"),
					TEXT("The data module has no DataStoreIdentity, so no buffers can be registered."),
					EFluxPrimeValidationRole::Any, Out.ManagerConfiguration.Get(),
					TEXT("ModuleFragments[Data].DataStoreIdentity"),
					TEXT("Assign the datastore identity that declares the tag schema for this manager."));
			}
		}

		if (Out.SystemsModuleIndex != INDEX_NONE &&
			Out.ManagerConfiguration->ModuleFragments.IsValidIndex(Out.SystemsModuleIndex))
		{
			const FFluxPrimeBaseModule* SystemsModule =
				Out.ManagerConfiguration->ModuleFragments[Out.SystemsModuleIndex].GetPtr<FFluxPrimeBaseModule>();
			const UFluxPrimeSystemsConfiguration* Systems = SystemsModule ? SystemsModule->GetSystemsConfiguration() : nullptr;
			if (Systems)
			{
				Out.SystemsConfiguration = const_cast<UFluxPrimeSystemsConfiguration*>(Systems);
			}
			else
			{
				Out.AddDiagnostic(EFluxPrimeDiagnosticSeverity::Error, TEXT("Context.SystemsConfiguration.Missing"),
					TEXT("The systems module has no SystemsConfiguration, so no system can be registered."),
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

	// 1. Domain selection: collect every explicit (non-None) bound domain.
	TSet<FName> BoundDomains;
	for (const FInstancedStruct& Fragment : Fragments)
	{
		if (!Fragment.IsValid()) continue;
		const FFluxPrimeBaseModule* Module = Fragment.GetPtr<FFluxPrimeBaseModule>();
		if (Module && !Module->GetDomainName().IsNone())
		{
			BoundDomains.Add(Module->GetDomainName());
		}
	}

	FName ResolvedDomain = NAME_None;
	const FFluxPrimeDomainDescriptor* Descriptor = nullptr;
	if (BoundDomains.Num() > 1)
	{
		TArray<FString> Names;
		for (const FName& Domain : BoundDomains) Names.Add(Domain.ToString());
		Names.Sort();
		Out.AddDiagnostic(EFluxPrimeDiagnosticSeverity::Error, TEXT("Context.DomainConflict"),
			FString::Printf(TEXT("The profile binds %d domains (%s); exactly one bound domain is required."),
				BoundDomains.Num(), *FString::Join(Names, TEXT(", "))),
			EFluxPrimeValidationRole::Any, Out.ManagerConfiguration.Get(), TEXT("ModuleFragments"),
			TEXT("Use a single domain in one manager configuration."));
	}
	else if (BoundDomains.Num() == 1)
	{
		ResolvedDomain = BoundDomains.Array()[0];
		Descriptor = FFluxPrimeStateMachineRegistry::Get().FindDomain(ResolvedDomain);
		if (!Descriptor)
		{
			Out.AddDiagnostic(EFluxPrimeDiagnosticSeverity::Error, TEXT("Context.DomainUnavailable"),
				FString::Printf(TEXT("Domain '%s' is bound but no registered descriptor provides its requirements."),
					*ResolvedDomain.ToString()),
				EFluxPrimeValidationRole::Any, Out.ManagerConfiguration.Get(), TEXT("ModuleFragments"),
				TEXT("Load the module that registers this domain or select a registered domain."));
		}
	}

	// 2. Classify fragments by generic role.
	TMap<EFluxPrimeModuleRole, int32> RoleCounts;
	TMap<EFluxPrimeModuleRole, int32> RoleFirstIndex;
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

		const FFluxPrimeBaseModule* Module = Fragment.GetPtr<FFluxPrimeBaseModule>();
		if (!Module)
		{
			continue;
		}

		const EFluxPrimeModuleRole Role = Module->GetModuleRole();
		++RoleCounts.FindOrAdd(Role);
		if (!RoleFirstIndex.Contains(Role))
		{
			RoleFirstIndex.Add(Role, Index);
		}
	}

	// 3. Role cardinality from the descriptor, with a neutral default for unbound profiles.
	TArray<FFluxPrimeModuleRequirement> Requirements;
	if (Descriptor)
	{
		Requirements = Descriptor->RequiredModules;
	}
	else
	{
		Requirements.Add({EFluxPrimeModuleRole::Data, 1, 1, false});
		Requirements.Add({EFluxPrimeModuleRole::Systems, 1, 1, false});
		Requirements.Add({EFluxPrimeModuleRole::Spawner, 0, 1, true});
	}

	for (const FFluxPrimeModuleRequirement& Requirement : Requirements)
	{
		if (Requirement.Role == EFluxPrimeModuleRole::Other) continue;

		const int32 Count = RoleCounts.FindRef(Requirement.Role);
		const FString Label = RoleLabel(Requirement.Role);

		if (Count < Requirement.MinCount)
		{
			const EFluxPrimeDiagnosticSeverity Severity = Requirement.bMissingIsWarning
				? EFluxPrimeDiagnosticSeverity::Warning
				: EFluxPrimeDiagnosticSeverity::Error;
			Out.AddDiagnostic(Severity, MissingCode(Requirement.Role),
				FString::Printf(TEXT("No %s is configured."), *Label),
				EFluxPrimeValidationRole::Any, Out.ManagerConfiguration.Get(), TEXT("ModuleFragments"),
				FString::Printf(TEXT("Add a %s to the manager configuration."), *Label));
		}
		else if (Count > Requirement.MaxCount)
		{
			Out.AddDiagnostic(EFluxPrimeDiagnosticSeverity::Error, AmbiguousCode(Requirement.Role),
				FString::Printf(TEXT("%d %ss are configured; the runtime keeps the last one and the context is ambiguous."),
					Count, *Label),
				EFluxPrimeValidationRole::Any, Out.ManagerConfiguration.Get(), TEXT("ModuleFragments"),
				FString::Printf(TEXT("Keep at most %d %s."), Requirement.MaxCount, *Label));
		}
	}

	if (const int32* DataIndex = RoleFirstIndex.Find(EFluxPrimeModuleRole::Data))
	{
		Out.DataModuleIndex = *DataIndex;
	}
	if (const int32* SystemsIndex = RoleFirstIndex.Find(EFluxPrimeModuleRole::Systems))
	{
		Out.SystemsModuleIndex = *SystemsIndex;
	}
	if (const int32* SpawnerIndex = RoleFirstIndex.Find(EFluxPrimeModuleRole::Spawner))
	{
		Out.SpawnerModuleIndex = *SpawnerIndex;
	}

	// 4. Ordering from descriptor precedence, or the neutral data-before-systems default.
	TArray<TPair<EFluxPrimeModuleRole, EFluxPrimeModuleRole>> Precedence;
	if (Descriptor)
	{
		Precedence = Descriptor->Precedence;
	}
	else
	{
		Precedence.Add({EFluxPrimeModuleRole::Data, EFluxPrimeModuleRole::Systems});
	}

	for (const TPair<EFluxPrimeModuleRole, EFluxPrimeModuleRole>& Edge : Precedence)
	{
		const int32* FirstIndex = RoleFirstIndex.Find(Edge.Key);
		const int32* SecondIndex = RoleFirstIndex.Find(Edge.Value);
		if (!FirstIndex || !SecondIndex) continue;

		if (*SecondIndex < *FirstIndex)
		{
			const FString FirstLabel = RoleLabel(Edge.Key);
			const FString SecondLabel = RoleLabel(Edge.Value);
			const TCHAR* FirstField = Edge.Key == EFluxPrimeModuleRole::Data
				? TEXT("ModuleFragments[Data]")
				: TEXT("ModuleFragments[first]");
			Out.AddDiagnostic(EFluxPrimeDiagnosticSeverity::Error, TEXT("Context.ModuleOrder"),
				FString::Printf(TEXT("The %s (index %d) is ordered before the %s (index %d); ")
					TEXT("the later module initializes without its prerequisite."),
					*SecondLabel, *SecondIndex, *FirstLabel, *FirstIndex),
				EFluxPrimeValidationRole::Any, Out.ManagerConfiguration.Get(),
				FString::Printf(TEXT("ModuleFragments[%d]"), *SecondIndex),
				FString::Printf(TEXT("Move the %s after the %s."), *SecondLabel, *FirstLabel));
			(void)FirstField;
		}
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

	if (Profile.ModuleConfiguration.IsNull())
	{
		Out.AddDiagnostic(EFluxPrimeDiagnosticSeverity::Error, TEXT("Context.Manager.Missing"),
			TEXT("The profile has no manager configuration."),
			EFluxPrimeValidationRole::Any, nullptr, TEXT("ManagerConfiguration"),
			TEXT("Assign a UManagerConfiguration to the profile."));
	}
	else
	{
		Manager = Profile.ModuleConfiguration.LoadSynchronous();
		if (!Manager)
		{
			Out.AddDiagnostic(EFluxPrimeDiagnosticSeverity::Error, TEXT("Context.Manager.Unloadable"),
				FString::Printf(TEXT("Manager configuration '%s' cannot be loaded."),
					*Profile.ModuleConfiguration.ToString()),
				EFluxPrimeValidationRole::Any, nullptr, TEXT("ManagerConfiguration"),
				TEXT("Fix the soft reference or restore the asset."));
		}
	}

	if (Profile.EntityCatalogConfiguration.IsNull())
	{
		Out.AddDiagnostic(EFluxPrimeDiagnosticSeverity::Error, TEXT("Context.Catalog.Missing"),
			TEXT("The profile has no entity catalog."),
			EFluxPrimeValidationRole::Any, nullptr, TEXT("EntityCatalog"),
			TEXT("Assign a UFluxPrimeEntityCatalogIdentity to the profile."));
	}
	else
	{
		Catalog = Profile.EntityCatalogConfiguration.LoadSynchronous();
		if (!Catalog)
		{
			Out.AddDiagnostic(EFluxPrimeDiagnosticSeverity::Error, TEXT("Context.Catalog.Unloadable"),
				FString::Printf(TEXT("Entity catalog '%s' cannot be loaded."), *Profile.EntityCatalogConfiguration.ToString()),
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

FFluxPrimeResolvedProfile FFluxPrimeConfigurationResolver::ResolveFromManager(const UFluxPrimeBaseManager& Manager,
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
