#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Validation/FluxPrimeValidationService.h"
#include "Framework/Configurations/FluxPrimeEntityCatalogConfiguration.h"
#include "Tests/FluxPrimeEditorTestUtils.h"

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
