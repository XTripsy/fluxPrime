// Copyright Epic Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Data/FluxPrimeCrowdsIdentity.h"
#include "Framework/Capabilities/FluxPrimeCapabilities.h"
#include "Framework/Systems/StateMachine/FluxPrimeStateMachineRegistry.h"
#include "Modules/FluxPrimeCrowdsDataModule.h"
#include "Modules/FluxPrimeCrowdsSpawnerModule.h"
#include "Modules/FluxPrimeCrowdsSystemsModule.h"
#include "Systems/State/FluxPrimeCrowdsStateTransition.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeCrowdsDescriptorTest,
	"FluxPrime.Framework.Capabilities.CrowdsDescriptor",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FFluxPrimeCrowdsDescriptorTest::RunTest(const FString& Parameters)
{
	const FFluxPrimeDomainDescriptor* Descriptor =
		FFluxPrimeStateMachineRegistry::Get().FindDomain(FName(TEXT("Crowds")));
	if (!TestNotNull(TEXT("Crowds descriptor is registered"), Descriptor))
	{
		return false;
	}

	TestEqual(TEXT("Owner module is fluxPrimeCrowds"), Descriptor->OwnerModule, FName(TEXT("fluxPrimeCrowds")));
	TestEqual(TEXT("Catalog limit"), Descriptor->Limits.MaxCatalogEntries, 128);
	TestEqual(TEXT("Pool limit"), Descriptor->Limits.MaxPoolCapacity, 32767);
	TestEqual(TEXT("Global state limit"), Descriptor->Limits.MaxGlobalStates, FluxPrimeMaxGlobalStateCount);
	TestTrue(TEXT("Size range declared"), Descriptor->Limits.bHasSizeRange);
	TestTrue(TEXT("Health range declared"), Descriptor->Limits.bHasHealthRange);
	TestFalse(TEXT("Neutral identity not accepted"), Descriptor->bAcceptsNeutralIdentity);

	TestEqual(TEXT("Three module requirements"), Descriptor->RequiredModules.Num(), 3);
	TestEqual(TEXT("Spawner is optional"), Descriptor->RequiredModules[2].MinCount, 0);
	TestTrue(TEXT("Spawner missing is a warning"), Descriptor->RequiredModules[2].bMissingIsWarning);
	TestEqual(TEXT("One precedence edge"), Descriptor->Precedence.Num(), 1);

	TestNotNull(TEXT("Default identity class resolves"), Descriptor->GetDefaultIdentityClass
		? Descriptor->GetDefaultIdentityClass() : nullptr);
	TestTrue(TEXT("Default wrapper is the Crowds wrapper"),
		FFluxPrimeStateMachineRegistry::Get().GetDefaultTransitionWrapper(FName(TEXT("Crowds"))) ==
		FFluxPrimeCrowdsStateTransition::StaticStruct());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeModuleRoleTest,
	"FluxPrime.Framework.Capabilities.ModuleRoles",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FFluxPrimeModuleRoleTest::RunTest(const FString& Parameters)
{
	FFluxPrimeCrowdsDataModule DataModule;
	FFluxPrimeCrowdsSystemsModule SystemsModule;
	FFluxPrimeCrowdsSpawnerModule SpawnerModule;

	TestTrue(TEXT("Data role"), DataModule.GetModuleRole() == EFluxPrimeModuleRole::Data);
	TestTrue(TEXT("Systems role"), SystemsModule.GetModuleRole() == EFluxPrimeModuleRole::Systems);
	TestTrue(TEXT("Spawner role"), SpawnerModule.GetModuleRole() == EFluxPrimeModuleRole::Spawner);
	TestEqual(TEXT("Data domain"), DataModule.GetDomainName(), FName(TEXT("Crowds")));
	TestEqual(TEXT("Systems domain"), SystemsModule.GetDomainName(), FName(TEXT("Crowds")));
	TestEqual(TEXT("Spawner domain"), SpawnerModule.GetDomainName(), FName(TEXT("Crowds")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeEntityReferenceTest,
	"FluxPrime.Framework.Capabilities.EntityReferences",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FFluxPrimeEntityReferenceTest::RunTest(const FString& Parameters)
{
	UFluxPrimeCrowdsIdentity* Identity = NewObject<UFluxPrimeCrowdsIdentity>();
	TestTrue(TEXT("Crowds domain binding"), Identity->GetDomainName() == FName(TEXT("Crowds")));

	TArray<FFluxPrimeConfigReference> References;
	Identity->GetConfigurationReferences(References);
	TestTrue(TEXT("Base and domain slots present"), References.Num() >= 2);
	TestTrue(TEXT("First slot is Mesh"), References[0].Slot == FName(TEXT("Mesh")));
	TestTrue(TEXT("Second slot is State"), References[1].Slot == FName(TEXT("State")));
	TestTrue(TEXT("State is required for registration"), References[1].bRequiredForRegistration);
	TestTrue(TEXT("Crowds adds the Animation slot"),
		References.ContainsByPredicate([](const FFluxPrimeConfigReference& Reference)
		{
			return Reference.Slot == FName(TEXT("Animation"));
		}));

	FString Error;
	TestFalse(TEXT("Unknown slot rejected"),
		Identity->SetConfigurationReference(FName(TEXT("Missing")), nullptr, Error));
	TestFalse(TEXT("Unknown slot reports an error"), Error.IsEmpty());
	TestTrue(TEXT("Mesh slot accepts an empty asset"),
		Identity->SetConfigurationReference(FName(TEXT("Mesh")), nullptr, Error));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeCrowdsHealthDiagnosticTest,
	"FluxPrime.Framework.Capabilities.CrowdsHealthDiagnosticParity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FFluxPrimeCrowdsHealthDiagnosticTest::RunTest(const FString& Parameters)
{
	auto* Identity = NewObject<UFluxPrimeCrowdsIdentity>();
	FFluxPrimeConfigurationView View;
	FFluxPrimeCatalogCandidate Candidate;
	Candidate.Identity = Identity;
	Candidate.FieldPrefix = TEXT("ArchetypeEntityCatalog[3]");
	View.Candidate = &Candidate;
	Identity->Health = 0;
	TArray<FFluxPrimeConfigDiagnostic> Diagnostics;
	Identity->ValidateConfiguration(View, EFluxPrimeValidationPass::Draft, Diagnostics);
	TestEqual(TEXT("Draft permits zero health until registration"), Diagnostics.Num(), 0);
	Diagnostics.Reset();
	Identity->ValidateConfiguration(View, EFluxPrimeValidationPass::CatalogEntry, Diagnostics);
	if (TestEqual(TEXT("Catalog rejects zero health exactly once"), Diagnostics.Num(), 1))
	{
		TestTrue(TEXT("Health diagnostic code preserved"), Diagnostics[0].Code == TEXT("Catalog.HealthRange"));
		TestTrue(TEXT("Health severity preserved"), Diagnostics[0].Severity == EFluxPrimeConfigSeverity::Error);
		TestTrue(TEXT("Health role preserved"), Diagnostics[0].Role == EFluxPrimeConfigRole::Any);
		TestTrue(TEXT("Health owner is identity"), Diagnostics[0].Asset == FSoftObjectPath(Identity));
		TestEqual(TEXT("Health field remains identity-relative"), Diagnostics[0].Field, FString(TEXT("Health")));
	}
	return true;
}

#endif
