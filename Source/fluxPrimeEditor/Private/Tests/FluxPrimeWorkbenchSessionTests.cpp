#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Workbench/FluxPrimeWorkbenchSession.h"
#include "Tests/FluxPrimeEditorTestUtils.h"
#include "Tests/FluxPrimeSessionTestIdentity.h"
#include "Domains/Crowds/Data/FluxPrimeCrowdsIdentity.h"
#include "Framework/Configurations/FluxPrimeDataStoreConfiguration.h"
#include "Framework/Configurations/FluxPrimeEntityCatalogConfiguration.h"
#include "Modules/ModuleManager.h"
#include "PropertyEditorModule.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeNoGlobalDataConfigLayoutTest,
	"FluxPrime.Editor.Session.NoGlobalDataConfigLayout",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeNoGlobalDataConfigLayoutTest::RunTest(const FString& Parameters)
{
	FPropertyEditorModule& PropertyModule =
		FModuleManager::LoadModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor"));
	const FCustomPropertyTypeLayoutMap NoInstanceLayouts;
	TestFalse(TEXT("Standalone editors render native FFluxPrimeDataConfig rows"),
		PropertyModule.IsCustomizedStruct(FFluxPrimeDataConfig::StaticStruct(), NoInstanceLayouts));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeSessionResolutionTest,
	"FluxPrime.Editor.Session.ExplicitResolution",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeSessionResolutionTest::RunTest(const FString& Parameters)
{
	FluxPrimeEditorTest::FFluxPrimeEditorFixture Fixture;
	FluxPrimeEditorTest::ConfigureValidManager(Fixture);
	FFluxPrimeWorkbenchSession Session;
	FFluxPrimeWorkbenchSession OtherSession;
	TestNull(TEXT("Empty session never inherits a project profile"), Session.ResolveEffectiveDataStore());
	Session.PopulateFromManagerConfig(Fixture.Manager);
	TestNotNull(TEXT("Manager supplies its datastore"), Session.ResolveEffectiveDataStore());
	TestTrue(TEXT("Manager supplies its systems"), Session.ResolveEffectiveSystemsConfig() == Fixture.Systems);
	UFluxPrimeDataStoreConfiguration* Override = NewObject<UFluxPrimeDataStoreConfiguration>(Fixture.Package);
	Session.DataStoreOverride = Override;
	TestTrue(TEXT("Explicit datastore wins"), Session.ResolveEffectiveDataStore() == Override);
	TestNull(TEXT("Other session remains isolated"), OtherSession.ResolveEffectiveDataStore());
	Session.PopulateFromManagerConfig(nullptr);
	TestTrue(TEXT("Clearing manager preserves explicit override"), Session.ResolveEffectiveDataStore() == Override);
	Session.DataStoreOverride.Reset();
	TestNull(TEXT("Cleared session has no fallback"), Session.ResolveEffectiveDataStore());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeSessionIntakeTest,
	"FluxPrime.Editor.Session.AssetIntake",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeSessionIntakeTest::RunTest(const FString& Parameters)
{
	FluxPrimeEditorTest::FFluxPrimeEditorFixture Fixture;
	FFluxPrimeWorkbenchSession Session;
	UFluxPrimeBaseEntityConfiguration* Identity = NewObject<UFluxPrimeSessionTestIdentity>(Fixture.Package);
	UFluxPrimeEntityCatalogConfiguration* Catalog = NewObject<UFluxPrimeEntityCatalogConfiguration>(Fixture.Package);
	FFluxPrimeArchetypeEntityCatalog Entry;
	Entry.EntityIdentity = Identity;
	Entry.TotalEntityOnPool = 3;
	Catalog->ArchetypeEntityCatalog.Add(Entry);
	Catalog->ArchetypeEntityCatalog.Add(Entry);
	TestTrue(TEXT("Catalog accepted"), Session.AddAsset(Catalog));
	TestTrue(TEXT("Catalog is the explicit registration target"), Session.TargetCatalog.Get() == Catalog);
	TestEqual(TEXT("Repeated identities import once"), Session.WorkspaceIdentities.Num(), 1);
	TestTrue(TEXT("Framework identity accepted"), Session.AddAsset(Identity));
	TestEqual(TEXT("Repeated drop remains deduplicated"), Session.WorkspaceIdentities.Num(), 1);
	TestTrue(TEXT("Dropped identity selected"), Session.ActiveSelectedIdentity.Get() == Identity);
	TestEqual(TEXT("Drop preserves catalog entries"), Catalog->ArchetypeEntityCatalog.Num(), 2);
	TestFalse(TEXT("Drop leaves package clean"), Fixture.Package->IsDirty());
	TestFalse(TEXT("Unsupported object rejected"), Session.AddAsset(Fixture.Package));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeSessionLifetimeTest,
	"FluxPrime.Editor.Session.RetainsAssetsUntilSessionCloses",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeSessionLifetimeTest::RunTest(const FString& Parameters)
{
	TWeakObjectPtr<UFluxPrimeSessionTestIdentity> Identity;
	{
		FFluxPrimeWorkbenchSession Session;
		Identity = NewObject<UFluxPrimeSessionTestIdentity>(GetTransientPackage());
		Session.AddAsset(Identity.Get());
		CollectGarbage(RF_NoFlags);
		TestTrue(TEXT("Open session retains a dropped identity through GC"), Identity.IsValid());
	}
	CollectGarbage(RF_NoFlags);
	TestFalse(TEXT("Closed session releases its identity"), Identity.IsValid());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeSessionDraftValidationTest,
	"FluxPrime.Editor.Session.ValidatesUnregisteredDraft",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeSessionDraftValidationTest::RunTest(const FString& Parameters)
{
	FluxPrimeEditorTest::FFluxPrimeEditorFixture Fixture;
	FFluxPrimeWorkbenchSession Session;
	UFluxPrimeCrowdsIdentity* Draft = NewObject<UFluxPrimeCrowdsIdentity>(Fixture.Package);
	Draft->Identity = NAME_None;
	Session.AddAsset(Draft);
	const auto Report = Session.Validate();
	TestTrue(TEXT("Unregistered draft receives identity diagnostics"), Report.Diagnostics.ContainsByPredicate(
		[Draft](const FFluxPrimeDiagnostic& Diagnostic) { return Diagnostic.IsError() && Diagnostic.Asset.Get() == Draft; }));
	TestNull(TEXT("Validation does not assign a target catalog"), Session.TargetCatalog.Get());
	TestFalse(TEXT("Validation does not dirty the draft package"), Fixture.Package->IsDirty());
	FFluxPrimeWorkbenchSession Other;
	TestFalse(TEXT("Other session does not inspect this draft"), Other.Validate().Diagnostics.ContainsByPredicate(
		[Draft](const FFluxPrimeDiagnostic& Diagnostic) { return Diagnostic.Asset.Get() == Draft; }));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeSessionGenericValidationTest,
	"FluxPrime.Editor.Session.GenericDomainValidation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeSessionGenericValidationTest::RunTest(const FString& Parameters)
{
	FluxPrimeEditorTest::FFluxPrimeEditorFixture Fixture;
	FFluxPrimeWorkbenchSession Session;
	auto* Identity = NewObject<UFluxPrimeSessionTestIdentity>(Fixture.Package);
	Session.AddAsset(Identity);
	const auto Report = Session.Validate();
	TestFalse(TEXT("Generic session does not demand a Crowds identity"), Report.Diagnostics.ContainsByPredicate(
		[](const FFluxPrimeDiagnostic& D) { return D.Code == TEXT("Catalog.IdentityClass"); }));
	TestTrue(TEXT("Generic identity still gets shared name validation"), Report.Diagnostics.ContainsByPredicate(
		[](const FFluxPrimeDiagnostic& D) { return D.Code == TEXT("Catalog.IdentityNameEmpty"); }));
	FluxPrimeEditorTest::ConfigureValidManager(Fixture);
	Session.PopulateFromManagerConfig(Fixture.Manager);
	TestTrue(TEXT("Explicit Crowds manager rejects incompatible identity"), Session.Validate().Diagnostics.ContainsByPredicate(
		[](const FFluxPrimeDiagnostic& D) { return D.Code == TEXT("Catalog.IdentityClass"); }));
	return true;
}
#endif
