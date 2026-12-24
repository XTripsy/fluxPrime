// Copyright Epic Games, Inc. All Rights Reserved.

#include "Framework/Capabilities/FluxPrimeBlueprintCapabilities.h"

#include "Framework/Configurations/FluxPrimeBaseEntityConfiguration.h"
#include "Framework/Configurations/FluxPrimeDataStoreConfiguration.h"
#include "Framework/Configurations/FluxPrimeDebugConfiguration.h"
#include "Framework/Configurations/FluxPrimeEntityCatalogConfiguration.h"
#include "Framework/Configurations/FluxPrimeModuleConfiguration.h"
#include "Framework/Configurations/FluxPrimeSystemsConfiguration.h"

namespace FluxPrimeBlueprintCapabilities
{
	EFluxPrimeBPConfigRole ToBPRole(const EFluxPrimeConfigRole Role)
	{
		switch (Role)
		{
		case EFluxPrimeConfigRole::Server: return EFluxPrimeBPConfigRole::Server;
		case EFluxPrimeConfigRole::Client: return EFluxPrimeBPConfigRole::Client;
		case EFluxPrimeConfigRole::Any:
		default: return EFluxPrimeBPConfigRole::Any;
		}
	}

	EFluxPrimeConfigRole FromBPRole(const EFluxPrimeBPConfigRole Role)
	{
		switch (Role)
		{
		case EFluxPrimeBPConfigRole::Server: return EFluxPrimeConfigRole::Server;
		case EFluxPrimeBPConfigRole::Client: return EFluxPrimeConfigRole::Client;
		case EFluxPrimeBPConfigRole::Any:
		default: return EFluxPrimeConfigRole::Any;
		}
	}

	EFluxPrimeBPConfigSeverity ToBPSeverity(const EFluxPrimeConfigSeverity Severity)
	{
		switch (Severity)
		{
		case EFluxPrimeConfigSeverity::Warning: return EFluxPrimeBPConfigSeverity::Warning;
		case EFluxPrimeConfigSeverity::Error: return EFluxPrimeBPConfigSeverity::Error;
		case EFluxPrimeConfigSeverity::Info:
		default: return EFluxPrimeBPConfigSeverity::Info;
		}
	}

	EFluxPrimeValidationPass FromBPValidationPass(const EFluxPrimeBPValidationPass Pass)
	{
		switch (Pass)
		{
		case EFluxPrimeBPValidationPass::Role: return EFluxPrimeValidationPass::Role;
		case EFluxPrimeBPValidationPass::Draft: return EFluxPrimeValidationPass::Draft;
		case EFluxPrimeBPValidationPass::CatalogEntry: return EFluxPrimeValidationPass::CatalogEntry;
		case EFluxPrimeBPValidationPass::Configuration:
		default: return EFluxPrimeValidationPass::Configuration;
		}
	}

	FFluxPrimeBPConfigReference ToBPReference(const FFluxPrimeConfigReference& Source)
	{
		FFluxPrimeBPConfigReference Target;
		Target.Slot = Source.Slot;
		Target.Asset = Source.Asset;
		Target.ExpectedClass = Source.ExpectedClass;
		Target.bRequiredForRegistration = Source.bRequiredForRegistration;
		return Target;
	}

	FFluxPrimeBPGlobalTagSnapshot ToBPGlobalTagSnapshot(const FFluxPrimeGlobalTagSnapshot& Source)
	{
		FFluxPrimeBPGlobalTagSnapshot Target;
		Target.StateTags = Source.StateTags;
		Target.NotifyTags = Source.NotifyTags;
		Target.StateTagIds = Source.StateTagIds;
		Target.DuplicateStateTags = Source.DuplicateStateTags;
		Target.DuplicateNotifyTags = Source.DuplicateNotifyTags;
		Target.InvalidTagFields = Source.InvalidTagFields;
		return Target;
	}

	FFluxPrimeGlobalTagSnapshot FromBPGlobalTagSnapshot(const FFluxPrimeBPGlobalTagSnapshot& Source)
	{
		FFluxPrimeGlobalTagSnapshot Target;
		Target.StateTags = Source.StateTags;
		Target.NotifyTags = Source.NotifyTags;
		Target.StateTagIds = Source.StateTagIds;
		Target.DuplicateStateTags = Source.DuplicateStateTags;
		Target.DuplicateNotifyTags = Source.DuplicateNotifyTags;
		Target.InvalidTagFields = Source.InvalidTagFields;
		return Target;
	}

	FFluxPrimeBPEntityFacts ToBPEntityFacts(const FFluxPrimeEntityFacts& Source)
	{
		FFluxPrimeBPEntityFacts Target;
		Target.RequestedAbilityTags.Reserve(Source.RequestedAbilityTags.Num());
		for (const FFluxPrimeTagFact& Fact : Source.RequestedAbilityTags)
		{
			FFluxPrimeBPTagFact BPFact;
			BPFact.Tag = Fact.Tag;
			BPFact.Owner = Fact.Owner;
			BPFact.Field = Fact.Field;
			BPFact.Role = ToBPRole(Fact.Role);
			Target.RequestedAbilityTags.Add(MoveTemp(BPFact));
		}

		Target.RequiredCapabilities.Reserve(Source.RequiredCapabilities.Num());
		for (const FFluxPrimeCapabilityFact& Fact : Source.RequiredCapabilities)
		{
			FFluxPrimeBPCapabilityFact BPFact;
			BPFact.Capability = Fact.Capability;
			BPFact.Owner = Fact.Owner;
			BPFact.Field = Fact.Field;
			BPFact.Role = ToBPRole(Fact.Role);
			Target.RequiredCapabilities.Add(MoveTemp(BPFact));
		}

		return Target;
	}

	FFluxPrimeBPConfigDiagnostic ToBPDiagnostic(const FFluxPrimeConfigDiagnostic& Source)
	{
		FFluxPrimeBPConfigDiagnostic Target;
		Target.Severity = ToBPSeverity(Source.Severity);
		Target.Role = ToBPRole(Source.Role);
		Target.Code = Source.Code;
		Target.Asset = Source.Asset;
		Target.Field = Source.Field;
		Target.Message = Source.Message;
		Target.Correction = Source.Correction;
		return Target;
	}
}
