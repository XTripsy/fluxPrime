// Copyright Epic Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Context/FluxPrimeConfigurationResolver.h"
#include "Domains/Crowds/Modules/FluxPrimeCrowdsDataModule.h"
#include "Framework/Configurations/FluxPrimeModuleConfiguration.h"
#include "Framework/Configurations/FluxPrimeEntityCatalogConfiguration.h"
#include "Settings/FluxPrimeEditorSettings.h"
#include "Tests/FluxPrimeEditorTestUtils.h"

namespace
{
	const FFluxPrimeDiagnostic* FindDiagnostic(const FFluxPrimeResolvedProfile& Resolved, const FName Code)
	{
		return Resolved.Diagnostics.FindByPredicate([Code](const FFluxPrimeDiagnostic& Diagnostic)
		{
			return Diagnostic.Code == Code;
		});
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeEditorContextValidTest,
	"FluxPrime.Editor.Context.ValidProfile",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeEditorContextValidTest::RunTest(const FString& Parameters)
{
	FluxPrimeEditorTest::FFluxPrimeEditorFixture Fixture;
	FluxPrimeEditorTest::ConfigureValidManager(Fixture);
	UFluxPrimeEntityCatalogConfiguration* Catalog = NewObject<UFluxPrimeEntityCatalogConfiguration>(Fixture.Package);

	const FFluxPrimeResolvedProfile Resolved = FFluxPrimeConfigurationResolver::ResolveObjects(
		Fixture.Manager, Catalog, nullptr, TEXT("Valid"));

	TestFalse(TEXT("Valid profile reports no errors"), Resolved.HasErrors());
	TestTrue(TEXT("Valid profile is complete"), Resolved.IsComplete());
	TestEqual(TEXT("Data module index is resolved"), Resolved.DataModuleIndex, 0);
	TestEqual(TEXT("Systems module index is resolved"), Resolved.SystemsModuleIndex, 1);
	TestEqual(TEXT("Spawner module index is resolved"), Resolved.SpawnerModuleIndex, 2);
	TestTrue(TEXT("Datastore identity is resolved"), Resolved.DataStoreIdentity.Get() == Fixture.DataStore);
	TestTrue(TEXT("Systems configuration is resolved"), Resolved.SystemsConfiguration.Get() == Fixture.Systems);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeEditorContextEmptyTest,
	"FluxPrime.Editor.Context.EmptyProfile",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeEditorContextEmptyTest::RunTest(const FString& Parameters)
{
	const FFluxPrimeResolvedProfile Resolved = FFluxPrimeConfigurationResolver::ResolveObjects(nullptr, nullptr);

	TestTrue(TEXT("Empty profile reports errors"), Resolved.HasErrors());
	TestFalse(TEXT("Empty profile is not complete"), Resolved.IsComplete());
	TestNotNull(TEXT("Missing manager is reported"),
		FindDiagnostic(Resolved, TEXT("Context.Manager.Missing")));
	TestNotNull(TEXT("Missing catalog is reported"),
		FindDiagnostic(Resolved, TEXT("Context.Catalog.Missing")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeEditorContextUnloadableTest,
	"FluxPrime.Editor.Context.UnloadableSoftReference",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeEditorContextUnloadableTest::RunTest(const FString& Parameters)
{
	FFluxPrimeAuthoringProfile Profile;
	Profile.ProfileName = TEXT("Unloadable");
	Profile.ManagerConfiguration = TSoftObjectPtr<UFluxPrimeModuleConfiguration>(
		FSoftObjectPath(TEXT("/Game/FluxPrimeEditor/__MissingManager.__MissingManager")));
	Profile.EntityCatalog = TSoftObjectPtr<UFluxPrimeEntityCatalogConfiguration>(
		FSoftObjectPath(TEXT("/Game/FluxPrimeEditor/__MissingCatalog.__MissingCatalog")));

	const FFluxPrimeResolvedProfile Resolved = FFluxPrimeConfigurationResolver::ResolveProfile(Profile);

	TestTrue(TEXT("Unloadable profile reports errors"), Resolved.HasErrors());
	TestNotNull(TEXT("Unloadable manager is reported"),
		FindDiagnostic(Resolved, TEXT("Context.Manager.Unloadable")));
	TestNotNull(TEXT("Unloadable catalog is reported"),
		FindDiagnostic(Resolved, TEXT("Context.Catalog.Unloadable")));
	TestNull(TEXT("Unloadable manager stays unresolved"), Resolved.ManagerConfiguration.Get());
	TestNull(TEXT("Unloadable catalog stays unresolved"), Resolved.EntityCatalog.Get());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeEditorContextAmbiguousTest,
	"FluxPrime.Editor.Context.AmbiguousFragments",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeEditorContextAmbiguousTest::RunTest(const FString& Parameters)
{
	FluxPrimeEditorTest::FFluxPrimeEditorFixture Fixture;
	Fixture.Manager->ModuleFragments.Add(FluxPrimeEditorTest::MakeDataModule(Fixture.DataStore));
	Fixture.Manager->ModuleFragments.Add(FluxPrimeEditorTest::MakeDataModule(Fixture.DataStore));
	Fixture.Manager->ModuleFragments.Add(FluxPrimeEditorTest::MakeSystemsModule(Fixture.Systems));
	UFluxPrimeEntityCatalogConfiguration* Catalog = NewObject<UFluxPrimeEntityCatalogConfiguration>(Fixture.Package);

	const FFluxPrimeResolvedProfile Resolved = FFluxPrimeConfigurationResolver::ResolveObjects(
		Fixture.Manager, Catalog);

	TestTrue(TEXT("Ambiguous data modules report an error"),
		FindDiagnostic(Resolved, TEXT("Context.DataModule.Ambiguous")) != nullptr);
	TestFalse(TEXT("Ambiguous profile is not complete"), Resolved.IsComplete());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeEditorContextMisorderedTest,
	"FluxPrime.Editor.Context.MisorderedFragments",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeEditorContextMisorderedTest::RunTest(const FString& Parameters)
{
	FluxPrimeEditorTest::FFluxPrimeEditorFixture Fixture;
	Fixture.Manager->ModuleFragments.Add(FluxPrimeEditorTest::MakeSystemsModule(Fixture.Systems));
	Fixture.Manager->ModuleFragments.Add(FluxPrimeEditorTest::MakeDataModule(Fixture.DataStore));
	UFluxPrimeEntityCatalogConfiguration* Catalog = NewObject<UFluxPrimeEntityCatalogConfiguration>(Fixture.Package);

	const FFluxPrimeResolvedProfile Resolved = FFluxPrimeConfigurationResolver::ResolveObjects(
		Fixture.Manager, Catalog);

	const FFluxPrimeDiagnostic* Order = FindDiagnostic(Resolved,
		TEXT("Context.ModuleOrder"));
	TestNotNull(TEXT("Misordered modules report an error"), Order);
	if (Order)
	{
		TestTrue(TEXT("Module order error is an error"), Order->Severity == EFluxPrimeDiagnosticSeverity::Error);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeEditorContextMissingDatastoreTest,
	"FluxPrime.Editor.Context.MissingDatastore",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeEditorContextMissingDatastoreTest::RunTest(const FString& Parameters)
{
	FluxPrimeEditorTest::FFluxPrimeEditorFixture Fixture;
	Fixture.Manager->ModuleFragments.Add(FluxPrimeEditorTest::MakeDataModule(nullptr));
	Fixture.Manager->ModuleFragments.Add(FluxPrimeEditorTest::MakeSystemsModule(Fixture.Systems));
	UFluxPrimeEntityCatalogConfiguration* Catalog = NewObject<UFluxPrimeEntityCatalogConfiguration>(Fixture.Package);

	const FFluxPrimeResolvedProfile Resolved = FFluxPrimeConfigurationResolver::ResolveObjects(
		Fixture.Manager, Catalog);

	TestNotNull(TEXT("Missing datastore is reported"),
		FindDiagnostic(Resolved, TEXT("Context.DataStore.Missing")));
	TestNull(TEXT("Missing datastore stays unresolved"), Resolved.DataStoreIdentity.Get());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeEditorContextReadOnlyTest,
	"FluxPrime.Editor.Context.LeavesPackagesUnchanged",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeEditorContextReadOnlyTest::RunTest(const FString& Parameters)
{
	FluxPrimeEditorTest::FFluxPrimeEditorFixture Fixture;
	FluxPrimeEditorTest::ConfigureValidManager(Fixture);
	UFluxPrimeEntityCatalogConfiguration* Catalog = NewObject<UFluxPrimeEntityCatalogConfiguration>(Fixture.Package);

	TestFalse(TEXT("Fixture starts clean"), Fixture.Package->IsDirty());

	const FFluxPrimeResolvedProfile Resolved = FFluxPrimeConfigurationResolver::ResolveObjects(
		Fixture.Manager, Catalog);

	TestFalse(TEXT("Resolution leaves the fixture package clean"), Fixture.Package->IsDirty());
	TestFalse(TEXT("Resolution reports no errors"), Resolved.HasErrors());
	return true;
}

#endif


