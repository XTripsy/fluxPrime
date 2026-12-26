// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Math/RandomStream.h"
#include "UObject/PropertyTag.h"
#include "FluxPrimeRangeTypes.generated.h"

/**
 * Domain-agnostic inclusive integer Min-Max stat range.
 * When Min >= Max (including Min == Max), the value is strictly fixed with zero RNG variance.
 * Supports automatic legacy scalar-to-fixed-range loading via SerializeFromMismatchedTag.
 */
USTRUCT(BlueprintType)
struct FLUXPRIME_API FFluxPrimeIntRange
{
	GENERATED_BODY()

public:
	FFluxPrimeIntRange() = default;

	explicit FFluxPrimeIntRange(const int32 InFixedValue)
		: Min(InFixedValue)
		, Max(InFixedValue)
	{
	}

	FFluxPrimeIntRange(const int32 InMin, const int32 InMax)
		: Min(InMin)
		, Max(InMax)
	{
	}

	/** True when this range produces a deterministic fixed value (Min >= Max). */
	bool IsFixed() const
	{
		return Min >= Max;
	}

	/** Rolls an inclusive integer in [Min, Max], or returns Min directly when fixed. */
	int32 Roll() const
	{
		if (IsFixed())
		{
			return Min;
		}
		return FMath::RandRange(Min, Max);
	}

	/** Deterministic roll using a caller-owned FRandomStream; returns Min directly when fixed. */
	int32 Roll(FRandomStream& Stream) const
	{
		if (IsFixed())
		{
			return Min;
		}
		return Stream.RandRange(Min, Max);
	}

	/** Clamps both bounds to [ClampMinVal, ClampMaxVal] and ensures Min <= Max. */
	void Normalize(const int32 ClampMinVal = TNumericLimits<int32>::Lowest(),
		const int32 ClampMaxVal = TNumericLimits<int32>::Max())
	{
		Min = FMath::Clamp(Min, ClampMinVal, ClampMaxVal);
		Max = FMath::Clamp(Max, ClampMinVal, ClampMaxVal);
		if (Min > Max)
		{
			Max = Min;
		}
	}

	/** Transparently loads legacy scalar int properties as fixed ranges (Min = Max = LegacyValue). */
	bool SerializeFromMismatchedTag(const FPropertyTag& Tag, FArchive& Ar)
	{
		return TryLoadFromLegacyTagType(Tag.Type, Ar);
	}

	/** Reads a legacy scalar archive payload identified by TagType into a fixed Min == Max range. */
	bool TryLoadFromLegacyTagType(const FName TagType, FArchive& Ar)
	{
		if (TagType == NAME_IntProperty)
		{
			int32 LegacyValue = 0;
			Ar << LegacyValue;
			Min = LegacyValue;
			Max = LegacyValue;
			return true;
		}
		if (TagType == NAME_Int16Property)
		{
			int16 LegacyValue = 0;
			Ar << LegacyValue;
			Min = static_cast<int32>(LegacyValue);
			Max = Min;
			return true;
		}
		if (TagType == NAME_Int64Property)
		{
			int64 LegacyValue = 0;
			Ar << LegacyValue;
			Min = static_cast<int32>(FMath::Clamp<int64>(LegacyValue,
				TNumericLimits<int32>::Lowest(), TNumericLimits<int32>::Max()));
			Max = Min;
			return true;
		}
		if (TagType == NAME_UInt32Property)
		{
			uint32 LegacyValue = 0;
			Ar << LegacyValue;
			Min = static_cast<int32>(FMath::Min<uint32>(LegacyValue,
				static_cast<uint32>(TNumericLimits<int32>::Max())));
			Max = Min;
			return true;
		}
		return false;
	}

	bool operator==(const FFluxPrimeIntRange& Other) const
	{
		return Min == Other.Min && Max == Other.Max;
	}

	bool operator!=(const FFluxPrimeIntRange& Other) const
	{
		return !(*this == Other);
	}

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Range")
	int32 Min = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Range")
	int32 Max = 0;
};

template<>
struct TStructOpsTypeTraits<FFluxPrimeIntRange> : public TStructOpsTypeTraitsBase2<FFluxPrimeIntRange>
{
	enum
	{
		WithSerializeFromMismatchedTag = true,
		WithIdenticalViaEquality = true,
	};
};

/**
 * Domain-agnostic inclusive floating-point Min-Max stat range.
 * When Min >= Max or nearly equal, the value is strictly fixed with zero RNG variance.
 * Supports automatic legacy scalar-to-fixed-range loading via SerializeFromMismatchedTag.
 */
USTRUCT(BlueprintType)
struct FLUXPRIME_API FFluxPrimeFloatRange
{
	GENERATED_BODY()

public:
	FFluxPrimeFloatRange() = default;

	explicit FFluxPrimeFloatRange(const float InFixedValue)
		: Min(InFixedValue)
		, Max(InFixedValue)
	{
	}

	FFluxPrimeFloatRange(const float InMin, const float InMax)
		: Min(InMin)
		, Max(InMax)
	{
	}

	/** True when this range produces a deterministic fixed value (Min >= Max or nearly equal). */
	bool IsFixed() const
	{
		return Min >= Max || FMath::IsNearlyEqual(Min, Max);
	}

	/** Rolls a float in [Min, Max], or returns Min directly when fixed. */
	float Roll() const
	{
		if (IsFixed())
		{
			return Min;
		}
		return FMath::FRandRange(Min, Max);
	}

	/** Deterministic roll using a caller-owned FRandomStream; returns Min directly when fixed. */
	float Roll(FRandomStream& Stream) const
	{
		if (IsFixed())
		{
			return Min;
		}
		return Stream.FRandRange(Min, Max);
	}

	/** Sanitizes non-finite bounds, clamps to [ClampMinVal, ClampMaxVal], and ensures Min <= Max. */
	void Normalize(const float ClampMinVal = -TNumericLimits<float>::Max(),
		const float ClampMaxVal = TNumericLimits<float>::Max())
	{
		if (!FMath::IsFinite(Min))
		{
			Min = 0.0f;
		}
		if (!FMath::IsFinite(Max))
		{
			Max = Min;
		}
		Min = FMath::Clamp(Min, ClampMinVal, ClampMaxVal);
		Max = FMath::Clamp(Max, ClampMinVal, ClampMaxVal);
		if (Min > Max)
		{
			Max = Min;
		}
	}

	/** Transparently loads legacy scalar float/double/int properties as fixed ranges (Min = Max = LegacyValue). */
	bool SerializeFromMismatchedTag(const FPropertyTag& Tag, FArchive& Ar)
	{
		return TryLoadFromLegacyTagType(Tag.Type, Ar);
	}

	/** Reads a legacy scalar archive payload identified by TagType into a fixed Min == Max range. */
	bool TryLoadFromLegacyTagType(const FName TagType, FArchive& Ar)
	{
		if (TagType == NAME_FloatProperty)
		{
			float LegacyValue = 0.0f;
			Ar << LegacyValue;
			Min = LegacyValue;
			Max = LegacyValue;
			return true;
		}
		if (TagType == NAME_DoubleProperty)
		{
			double LegacyValue = 0.0;
			Ar << LegacyValue;
			Min = static_cast<float>(LegacyValue);
			Max = Min;
			return true;
		}
		if (TagType == NAME_IntProperty)
		{
			int32 LegacyValue = 0;
			Ar << LegacyValue;
			Min = static_cast<float>(LegacyValue);
			Max = Min;
			return true;
		}
		return false;
	}

	bool operator==(const FFluxPrimeFloatRange& Other) const
	{
		return FMath::IsNearlyEqual(Min, Other.Min) && FMath::IsNearlyEqual(Max, Other.Max);
	}

	bool operator!=(const FFluxPrimeFloatRange& Other) const
	{
		return !(*this == Other);
	}

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Range")
	float Min = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Range")
	float Max = 0.0f;
};

template<>
struct TStructOpsTypeTraits<FFluxPrimeFloatRange> : public TStructOpsTypeTraitsBase2<FFluxPrimeFloatRange>
{
	enum
	{
		WithSerializeFromMismatchedTag = true,
		WithIdenticalViaEquality = true,
	};
};
