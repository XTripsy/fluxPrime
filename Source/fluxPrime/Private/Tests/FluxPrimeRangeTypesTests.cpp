// Copyright Epic Games, Inc. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Framework/Configurations/FluxPrimeEntityConfiguration.h"
#include "Framework/Data/FluxPrimeRangeTypes.h"
#include "Misc/DataValidation.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeRangeTypesUnitTest,
	"FluxPrime.Core.RangeTypes.UnitAndMigration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeRangeTypesUnitTest::RunTest(const FString& Parameters)
{
	// 1. FFluxPrimeIntRange: IsFixed, Roll, Roll(Stream), degenerate Min > Max, Normalize.
	{
		const FFluxPrimeIntRange Fixed(42, 42);
		TestTrue(TEXT("Equal int range reports IsFixed"), Fixed.IsFixed());
		TestEqual(TEXT("Fixed int Roll() returns exact Min"), Fixed.Roll(), 42);

		FRandomStream FixedStream(12345);
		const int32 SeedBefore = FixedStream.GetCurrentSeed();
		TestEqual(TEXT("Fixed int Roll(Stream) returns exact Min"), Fixed.Roll(FixedStream), 42);
		TestEqual(TEXT("Fixed int Roll(Stream) does not advance RNG stream"), FixedStream.GetCurrentSeed(), SeedBefore);

		const FFluxPrimeIntRange Degenerate(25, 10);
		TestTrue(TEXT("Inverted int range reports IsFixed"), Degenerate.IsFixed());
		TestEqual(TEXT("Inverted int Roll() returns Min"), Degenerate.Roll(), 25);
		TestEqual(TEXT("Inverted int Roll(Stream) returns Min"), Degenerate.Roll(FixedStream), 25);

		const FFluxPrimeIntRange Ranged(8, 14);
		TestFalse(TEXT("Ranged int Min < Max is not fixed"), Ranged.IsFixed());
		FRandomStream Stream(777);
		TSet<int32> Observed;
		for (int32 i = 0; i < 200; ++i)
		{
			const int32 Sample = Ranged.Roll(Stream);
			TestTrue(TEXT("Int Roll(Stream) stays within [Min, Max]"), Sample >= 8 && Sample <= 14);
			Observed.Add(Sample);
		}
		TestTrue(TEXT("Int Roll(Stream) produces multiple distinct values across [8, 14]"), Observed.Num() >= 4);

		FFluxPrimeIntRange ToNormalize(40000, -5);
		ToNormalize.Normalize(1, 32767);
		TestEqual(TEXT("Normalize clamps Min to 32767"), ToNormalize.Min, 32767);
		TestEqual(TEXT("Normalize pushes inverted Max up to Min"), ToNormalize.Max, 32767);
	}

	// 2. FFluxPrimeFloatRange: IsFixed, Roll, Roll(Stream), degenerate Min > Max, Normalize.
	{
		const FFluxPrimeFloatRange Fixed(12.5f, 12.5f);
		TestTrue(TEXT("Equal float range reports IsFixed"), Fixed.IsFixed());
		TestTrue(TEXT("Fixed float Roll() returns exact Min"), FMath::IsNearlyEqual(Fixed.Roll(), 12.5f));

		FRandomStream FixedStream(54321);
		const int32 SeedBefore = FixedStream.GetCurrentSeed();
		TestTrue(TEXT("Fixed float Roll(Stream) returns exact Min"), FMath::IsNearlyEqual(Fixed.Roll(FixedStream), 12.5f));
		TestEqual(TEXT("Fixed float Roll(Stream) does not advance RNG stream"), FixedStream.GetCurrentSeed(), SeedBefore);

		const FFluxPrimeFloatRange Degenerate(9.0f, 3.0f);
		TestTrue(TEXT("Inverted float range reports IsFixed"), Degenerate.IsFixed());
		TestTrue(TEXT("Inverted float Roll() returns Min"), FMath::IsNearlyEqual(Degenerate.Roll(), 9.0f));
		TestTrue(TEXT("Inverted float Roll(Stream) returns Min"), FMath::IsNearlyEqual(Degenerate.Roll(FixedStream), 9.0f));

		const FFluxPrimeFloatRange Ranged(2.5f, 7.5f);
		TestFalse(TEXT("Ranged float Min < Max is not fixed"), Ranged.IsFixed());
		FRandomStream Stream(888);
		float ObservedMin = TNumericLimits<float>::Max();
		float ObservedMax = TNumericLimits<float>::Lowest();
		for (int32 i = 0; i < 200; ++i)
		{
			const float Sample = Ranged.Roll(Stream);
			TestTrue(TEXT("Float Roll(Stream) stays within [Min, Max]"), Sample >= 2.5f && Sample <= 7.5f);
			ObservedMin = FMath::Min(ObservedMin, Sample);
			ObservedMax = FMath::Max(ObservedMax, Sample);
		}
		TestTrue(TEXT("Float Roll(Stream) spans non-trivial range"), (ObservedMax - ObservedMin) > 2.0f);

		FFluxPrimeFloatRange ToNormalize(15.0f, 3.0f);
		ToNormalize.Normalize(0.0f, 100.0f);
		TestTrue(TEXT("Normalize preserves Min"), FMath::IsNearlyEqual(ToNormalize.Min, 15.0f));
		TestTrue(TEXT("Normalize pushes inverted Max up to Min"), FMath::IsNearlyEqual(ToNormalize.Max, 15.0f));
	}

	// 3. SerializeFromMismatchedTag: legacy scalar int32 / float -> fixed range Min == Max.
	{
		TArray<uint8> Bytes;
		{
			FMemoryWriter Writer(Bytes);
			int32 LegacyInt = 73;
			Writer << LegacyInt;
		}
		FMemoryReader Reader(Bytes);
		FFluxPrimeIntRange LoadedInt(0, 0);
		TestTrue(TEXT("IntRange loads legacy IntProperty tag"), LoadedInt.TryLoadFromLegacyTagType(NAME_IntProperty, Reader));
		TestEqual(TEXT("Legacy int Min == 73"), LoadedInt.Min, 73);
		TestEqual(TEXT("Legacy int Max == 73"), LoadedInt.Max, 73);
	}
	{
		TArray<uint8> Bytes;
		{
			FMemoryWriter Writer(Bytes);
			float LegacyFloat = 17.25f;
			Writer << LegacyFloat;
		}
		FMemoryReader Reader(Bytes);
		FFluxPrimeFloatRange LoadedFloat(0.0f, 0.0f);
		TestTrue(TEXT("FloatRange loads legacy FloatProperty tag"), LoadedFloat.TryLoadFromLegacyTagType(NAME_FloatProperty, Reader));
		TestTrue(TEXT("Legacy float Min == 17.25"), FMath::IsNearlyEqual(LoadedFloat.Min, 17.25f));
		TestTrue(TEXT("Legacy float Max == 17.25"), FMath::IsNearlyEqual(LoadedFloat.Max, 17.25f));
	}

	// 4. UFluxPrimeBaseEntityConfiguration::IsDataValid rejects inverted / out-of-range Size.
	{
		UFluxPrimeEntityConfiguration* Entity = NewObject<UFluxPrimeEntityConfiguration>(GetTransientPackage());
		TestEqual(TEXT("Default Size is fixed (5, 5)"), Entity->Size, FFluxPrimeIntRange(5, 5));

		{
			FDataValidationContext ValidationCtx;
			TestTrue(TEXT("Default Size passes IsDataValid"),
				Entity->IsDataValid(ValidationCtx) != EDataValidationResult::Invalid);
		}
		{
			Entity->Size = FFluxPrimeIntRange(20, 10);
			FDataValidationContext ValidationCtx;
			TestTrue(TEXT("Inverted Size fails IsDataValid"),
				Entity->IsDataValid(ValidationCtx) == EDataValidationResult::Invalid);
			TestTrue(TEXT("Inverted Size reports validation error"), ValidationCtx.GetNumErrors() > 0);
		}
		{
			Entity->Size = FFluxPrimeIntRange(0, 10);
			FDataValidationContext ValidationCtx;
			TestTrue(TEXT("Size < 1 fails IsDataValid"),
				Entity->IsDataValid(ValidationCtx) == EDataValidationResult::Invalid);
		}
		{
			Entity->Size = FFluxPrimeIntRange(5, 40000);
			FDataValidationContext ValidationCtx;
			TestTrue(TEXT("Size > 32767 fails IsDataValid"),
				Entity->IsDataValid(ValidationCtx) == EDataValidationResult::Invalid);
		}
	}

	return true;
}

#endif
