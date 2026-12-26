// Copyright Epic Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Details/FluxPrimeRangeCustomization.h"
#include "Framework/Configurations/FluxPrimeBaseEntityConfiguration.h"
#include "Framework/Data/FluxPrimeRangeTypes.h"
#include "UObject/UnrealType.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeRangeCustomizationUnitTest,
	"FluxPrime.Editor.Details.RangeCustomization",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeRangeCustomizationUnitTest::RunTest(const FString& Parameters)
{
	// 1. Headless instantiation & metadata presence on UFluxPrimeBaseEntityConfiguration::Size.
	TestTrue(TEXT("IntRange customization constructs cleanly in headless mode"),
		FFluxPrimeIntRangeCustomization::MakeInstance().ToSharedPtr().IsValid());
	TestTrue(TEXT("FloatRange customization constructs cleanly in headless mode"),
		FFluxPrimeFloatRangeCustomization::MakeInstance().ToSharedPtr().IsValid());

	const FProperty* SizeProp = FindFProperty<FStructProperty>(
		UFluxPrimeBaseEntityConfiguration::StaticClass(),
		GET_MEMBER_NAME_CHECKED(UFluxPrimeBaseEntityConfiguration, Size));
	if (TestNotNull(TEXT("Size struct property exists on UFluxPrimeBaseEntityConfiguration"), SizeProp))
	{
		TestEqual(TEXT("Size ClampMin metadata is 1"), SizeProp->GetMetaData(TEXT("ClampMin")), FString(TEXT("1")));
		TestEqual(TEXT("Size ClampMax metadata is 32767"), SizeProp->GetMetaData(TEXT("ClampMax")), FString(TEXT("32767")));
	}

	// 2. Editor-only initial Lock state (zero bool on runtime structs).
	TestEqual(TEXT("FFluxPrimeIntRange has exact 8-byte runtime footprint (no lock bool)"),
		sizeof(FFluxPrimeIntRange), sizeof(int32) * 2);
	TestEqual(TEXT("FFluxPrimeFloatRange has exact 8-byte runtime footprint (no lock bool)"),
		sizeof(FFluxPrimeFloatRange), sizeof(float) * 2);

	const TArray<FFluxPrimeIntRange> AllFixedInt = { FFluxPrimeIntRange(10, 10), FFluxPrimeIntRange(20, 20) };
	const TArray<FFluxPrimeIntRange> MixedInt = { FFluxPrimeIntRange(10, 10), FFluxPrimeIntRange(8, 14) };
	TestTrue(TEXT("All fixed int ranges initialize locked"),
		FFluxPrimeIntRangeCustomization::ComputeInitialLockedState(AllFixedInt));
	TestFalse(TEXT("Mixed selection with any ranged int initializes unlocked"),
		FFluxPrimeIntRangeCustomization::ComputeInitialLockedState(MixedInt));

	const TArray<FFluxPrimeFloatRange> AllFixedFloat = { FFluxPrimeFloatRange(5.0f, 5.0f) };
	const TArray<FFluxPrimeFloatRange> RangedFloat = { FFluxPrimeFloatRange(5.0f, 12.5f) };
	TestTrue(TEXT("Fixed float range initializes locked"),
		FFluxPrimeFloatRangeCustomization::ComputeInitialLockedState(AllFixedFloat));
	TestFalse(TEXT("Ranged float initializes unlocked"),
		FFluxPrimeFloatRangeCustomization::ComputeInitialLockedState(RangedFloat));

	// 3. Int clamping, locked mirroring, and Min <= Max auto-guard.
	FFluxPrimeRangeEditLimits<int32> IntLimits;
	IntLimits.ClampMin = 1;
	IntLimits.ClampMax = 32767;

	const FFluxPrimeIntRange LockedEdit = FFluxPrimeIntRangeCustomization::ApplyMinEdit(
		FFluxPrimeIntRange(10, 10), 25, true, IntLimits);
	TestEqual(TEXT("Locked Min edit mirrors Max = Min"), LockedEdit, FFluxPrimeIntRange(25, 25));

	const FFluxPrimeIntRange ClampedLockedEdit = FFluxPrimeIntRangeCustomization::ApplyMinEdit(
		FFluxPrimeIntRange(10, 10), 50000, true, IntLimits);
	TestEqual(TEXT("Locked edit clamps to int16 max"), ClampedLockedEdit, FFluxPrimeIntRange(32767, 32767));

	const FFluxPrimeIntRange MinPushesMax = FFluxPrimeIntRangeCustomization::ApplyMinEdit(
		FFluxPrimeIntRange(10, 15), 22, false, IntLimits);
	TestEqual(TEXT("Raising Min above Max pushes Max = Min"), MinPushesMax, FFluxPrimeIntRange(22, 22));

	const FFluxPrimeIntRange MaxPushesMin = FFluxPrimeIntRangeCustomization::ApplyMaxEdit(
		FFluxPrimeIntRange(10, 15), 6, false, IntLimits);
	TestEqual(TEXT("Lowering Max below Min pushes Min = Max"), MaxPushesMin, FFluxPrimeIntRange(6, 6));

	const FFluxPrimeIntRange IndependentMax = FFluxPrimeIntRangeCustomization::ApplyMaxEdit(
		FFluxPrimeIntRange(10, 15), 25, false, IntLimits);
	TestEqual(TEXT("Raising Max when unlocked preserves Min"), IndependentMax, FFluxPrimeIntRange(10, 25));

	// 4. Float clamping, locked mirroring, and Min <= Max auto-guard.
	FFluxPrimeRangeEditLimits<float> FloatLimits;
	FloatLimits.ClampMin = 0.0f;

	const FFluxPrimeFloatRange LockedFloatEdit = FFluxPrimeFloatRangeCustomization::ApplyMinEdit(
		FFluxPrimeFloatRange(2.0f, 2.0f), 7.5f, true, FloatLimits);
	TestEqual(TEXT("Locked float Min edit mirrors Max = Min"), LockedFloatEdit, FFluxPrimeFloatRange(7.5f, 7.5f));

	const FFluxPrimeFloatRange FloatMinPushesMax = FFluxPrimeFloatRangeCustomization::ApplyMinEdit(
		FFluxPrimeFloatRange(2.0f, 5.0f), 8.25f, false, FloatLimits);
	TestEqual(TEXT("Raising float Min above Max pushes Max = Min"), FloatMinPushesMax, FFluxPrimeFloatRange(8.25f, 8.25f));

	const FFluxPrimeFloatRange FloatMaxClampsZero = FFluxPrimeFloatRangeCustomization::ApplyMaxEdit(
		FFluxPrimeFloatRange(2.0f, 5.0f), -4.0f, false, FloatLimits);
	TestEqual(TEXT("Lowering float Max below ClampMin clamps both to 0"), FloatMaxClampsZero, FFluxPrimeFloatRange(0.0f, 0.0f));

	// 5. Status labels.
	TestEqual(TEXT("Fixed status text"),
		FFluxPrimeIntRangeCustomization::FormatStatusText(false, true).ToString(), FString(TEXT("Fixed")));
	TestEqual(TEXT("Random status text"),
		FFluxPrimeIntRangeCustomization::FormatStatusText(false, false).ToString(), FString(TEXT("Random")));
	TestEqual(TEXT("Multiple status text"),
		FFluxPrimeIntRangeCustomization::FormatStatusText(true, true).ToString(), FString(TEXT("Multiple")));

	return true;
}

#endif
