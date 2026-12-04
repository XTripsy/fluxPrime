#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Validation/FluxPrimeValidationService.h"
#include "Framework/Configurations/FluxPrimeEntityCatalogConfiguration.h"
#include "Tests/FluxPrimeEditorTestUtils.h"
#include "Tests/FluxPrimeSessionTestIdentity.h"
#include "Framework/Configurations/FluxPrimeStateConfiguration.h"

namespace
{
	FGameplayTag GetGenericValidationStateTag()
	{
		return FGameplayTag::RequestGameplayTag(TEXT("fluxPrime.States.Walk"));
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeGenericGlobalRegistryTest,
	"FluxPrime.Editor.Validation.GenericGlobalRegistry",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeGenericGlobalRegistryTest::RunTest(const FString& Parameters)
{
	FluxPrimeEditorTest::FFluxPrimeEditorFixture Fixture;
	auto* Catalog = NewObject<UFluxPrimeEntityCatalogConfiguration>(Fixture.Package);
	auto* Identity = NewObject<UFluxPrimeSessionTestIdentity>(Fixture.Package);
	auto* State = NewObject<UFluxPrimeStateConfiguration>(Fixture.Package);
	State->StateData.AddDefaulted_GetRef().IdentityState = GetGenericValidationStateTag();
	Identity->StateIdentity = State;
	Catalog->ArchetypeEntityCatalog.AddDefaulted_GetRef().EntityIdentity = Identity;

	FFluxPrimeGlobalRegistry Registry;
	Registry.Build(Catalog);
	TestTrue(TEXT("Generic identity contributes its state capability"), Registry.HasState(GetGenericValidationStateTag()));
	TestEqual(TEXT("One state is registered"), Registry.StateTags.Num(), 1);
	TestFalse(TEXT("Registry construction leaves the package clean"), Fixture.Package->IsDirty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeEntityDiagnosticContractTest,
	"FluxPrime.Editor.Validation.EntityDiagnosticContract",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeEntityDiagnosticContractTest::RunTest(const FString& Parameters)
{
	FluxPrimeEditorTest::FFluxPrimeEditorFixture Fixture;
	auto* Catalog = NewObject<UFluxPrimeEntityCatalogConfiguration>(Fixture.Package);
	auto* Identity = NewObject<UFluxPrimeSessionTestIdentity>(Fixture.Package);
	Identity->Identity = TEXT("GenericDiagnostic");
	Identity->bEmitValidationDiagnostic = true;
	auto& Entry = Catalog->ArchetypeEntityCatalog.AddDefaulted_GetRef();
	Entry.EntityIdentity = Identity;
	Entry.TotalEntityOnPool = 1;
	FFluxPrimeResolvedProfile Context;
	Context.EntityCatalog = Catalog;
	const auto Report = FFluxPrimeValidationService::Validate(Context);
	int32 Count = 0;
	for (const auto& Diagnostic : Report.Diagnostics)
	{
		if (Diagnostic.Code != TEXT("Test.Entity.Invariant")) continue;
		++Count;
		TestTrue(TEXT("Severity preserved"), Diagnostic.Severity == EFluxPrimeDiagnosticSeverity::Warning);
		TestTrue(TEXT("Role preserved"), Diagnostic.Role == EFluxPrimeValidationRole::Client);
		TestTrue(TEXT("Owner preserved"), Diagnostic.Asset.Get() == Identity);
		TestEqual(TEXT("Field preserved"), Diagnostic.Field, FString(TEXT("TestValue.Nested")));
		TestEqual(TEXT("Correction preserved"), Diagnostic.Correction, FString(TEXT("Fixture correction.")));
	}
	TestEqual(TEXT("Entity hook diagnostic appears exactly once"), Count, 1);
	TestFalse(TEXT("Validation leaves package clean"), Fixture.Package->IsDirty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeGenericStateDiagnosticTest,
	"FluxPrime.Editor.Validation.GenericStateDiagnostics",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeGenericStateDiagnosticTest::RunTest(const FString& Parameters)
{
	FluxPrimeEditorTest::FFluxPrimeEditorFixture Fixture;
	auto* Catalog = NewObject<UFluxPrimeEntityCatalogConfiguration>(Fixture.Package);
	auto* Identity = NewObject<UFluxPrimeSessionTestIdentity>(Fixture.Package);
	auto* State = NewObject<UFluxPrimeStateConfiguration>(Fixture.Package);
	State->StateData.AddDefaulted_GetRef().IdentityState = GetGenericValidationStateTag();
	Identity->Identity = TEXT("GenericState");
	Identity->StateIdentity = State;
	auto& Entry = Catalog->ArchetypeEntityCatalog.AddDefaulted_GetRef();
	Entry.EntityIdentity = Identity;
	Entry.TotalEntityOnPool = 1;
	FFluxPrimeResolvedProfile Context;
	Context.EntityCatalog = Catalog;
	const auto Report = FFluxPrimeValidationService::Validate(Context);
	int32 Count = 0;
	for (const auto& Diagnostic : Report.Diagnostics)
	{
		if (Diagnostic.Code != TEXT("State.EmptyStateFragment")) continue;
		++Count;
		TestTrue(TEXT("Empty fragment is an error"), Diagnostic.Severity == EFluxPrimeDiagnosticSeverity::Error);
		TestTrue(TEXT("State finding is role independent"), Diagnostic.Role == EFluxPrimeValidationRole::Any);
		TestTrue(TEXT("State asset owns the finding"), Diagnostic.Asset.Get() == State);
		TestEqual(TEXT("State field path preserved"), Diagnostic.Field,
			FString(TEXT("ArchetypeEntityCatalog[0].StateData.State")));
	}
	TestEqual(TEXT("Generic state fragment is validated once"), Count, 1);
	TestFalse(TEXT("State validation leaves package clean"), Fixture.Package->IsDirty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeCandidateContextTest,
	"FluxPrime.Editor.Validation.CandidatePreservesContextErrors",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeCandidateContextTest::RunTest(const FString& Parameters)
{
	FluxPrimeEditorTest::FFluxPrimeEditorFixture Fixture;
	UFluxPrimeEntityCatalogConfiguration* Catalog = NewObject<UFluxPrimeEntityCatalogConfiguration>(Fixture.Package);
	const FFluxPrimeResolvedProfile Context = FFluxPrimeConfigurationResolver::ResolveObjects(nullptr, Catalog);
	const FFluxPrimeValidationReport Report = FFluxPrimeValidationService::ValidateCandidateCatalog(Context, Catalog);
	TestTrue(TEXT("Registration retains the missing-manager error"), Report.Diagnostics.ContainsByPredicate(
		[](const FFluxPrimeDiagnostic& Diagnostic) { return Diagnostic.Code == TEXT("Context.Manager.Missing"); }));
	TestFalse(TEXT("Candidate validation leaves packages clean"), Fixture.Package->IsDirty());
	return true;
}

#endif
