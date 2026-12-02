#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Settings/FluxPrimeWorkbenchUserSettings.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeWorkbenchSettingsDefaultsTest,
	"FluxPrime.Editor.Workbench.SettingsDefaults",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeWorkbenchSettingsDefaultsTest::RunTest(const FString& Parameters)
{
	const UFluxPrimeWorkbenchUserSettings* Settings = GetDefault<UFluxPrimeWorkbenchUserSettings>();
	TestNotNull(TEXT("Settings object resolves"), Settings);
	if (!Settings) return false;

	TestFalse(TEXT("Layout starts unlocked"), Settings->bIsLayoutLocked);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeWorkbenchSettingsNodePositionTest,
	"FluxPrime.Editor.Workbench.SettingsNodePositionsRoundTrip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeWorkbenchSettingsNodePositionTest::RunTest(const FString& Parameters)
{
	UFluxPrimeWorkbenchUserSettings* Settings = GetMutableDefault<UFluxPrimeWorkbenchUserSettings>();
	const FString Key = TEXT("/Game/Systems/fluxPrime/Test.StateIdentity|fluxPrime.States.Idle");

	Settings->SetStateNodePosition(Key, FVector2D(120.0, 64.0));
	const FVector2D* Found = Settings->FindStateNodePosition(Key);
	TestNotNull(TEXT("Stored position resolves"), Found);
	if (Found) TestTrue(TEXT("Stored position keeps its value"), Found->Equals(FVector2D(120.0, 64.0)));

	TestNull(TEXT("Unknown asset resolves to nothing"), Settings->FindStateNodePosition(TEXT("missing|tag")));

	Settings->ClearStateNodePositions(TEXT("/Game/Systems/fluxPrime/Test.StateIdentity"));
	TestNull(TEXT("Clearing by asset removes its entries"), Settings->FindStateNodePosition(Key));
	return true;
}

#endif
