#pragma once

#include "CoreMinimal.h"
#include "Containers/ArrayView.h"
#include "GameplayTagContainer.h"
#include "FluxPrimeAnimationData.generated.h"

using FGetNotifyID = TFunction<int32(FGameplayTag)>;

namespace FluxAnimationConfig
{
	constexpr int8 AnimationArrayCount = 8;
}

/**
 * Dense global animation notify tag table where array index == runtime int32 notify id.
 * Passed by const reference or TConstArrayView across DLL boundaries with zero TFunction captures.
 */
USTRUCT()
struct FLUXPRIME_API FFluxPrimeGlobalNotifyTable
{
	GENERATED_BODY()

public:
	void Reset() { NotifyTags.Reset(); }

	int32 Num() const { return NotifyTags.Num(); }

	bool IsEmpty() const { return NotifyTags.IsEmpty(); }

	/** Appends Tag if valid and not already registered; returns its stable index or INDEX_NONE for invalid tags. */
	int32 RegisterNotify(FGameplayTag Tag)
	{
		if (!Tag.IsValid())
		{
			return INDEX_NONE;
		}

		const int32 Existing = FindNotifyID(Tag);
		if (Existing != INDEX_NONE)
		{
			return Existing;
		}

		return NotifyTags.Add(Tag);
	}

	/** Linear scan over the global notify table. Returns INDEX_NONE if invalid or absent. */
	int32 FindNotifyID(FGameplayTag Tag) const
	{
		return FindNotifyID(View(), Tag);
	}

	/** View-based lookup usable wherever only TConstArrayView<FGameplayTag> is supplied. */
	static int32 FindNotifyID(TConstArrayView<FGameplayTag> GlobalNotifyTags, FGameplayTag Tag)
	{
		if (!Tag.IsValid())
		{
			return INDEX_NONE;
		}

		for (int32 Index = 0; Index < GlobalNotifyTags.Num(); ++Index)
		{
			if (GlobalNotifyTags[Index] == Tag)
			{
				return Index;
			}
		}

		return INDEX_NONE;
	}

	FGameplayTag FindNotifyTag(int32 NotifyID) const
	{
		return NotifyTags.IsValidIndex(NotifyID) ? NotifyTags[NotifyID] : FGameplayTag();
	}

	TConstArrayView<FGameplayTag> View() const
	{
		return TConstArrayView<FGameplayTag>(NotifyTags);
	}

	UPROPERTY()
	TArray<FGameplayTag> NotifyTags;
};

USTRUCT(BlueprintType)
struct FLUXPRIME_API FFluxPrimeAnimationNotify
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	FGameplayTag AnimationNotifyTag;

	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	int32 AnimationNotifyFrame = 0;
};

using FFluxCrowdsAnimationNotify = FFluxPrimeAnimationNotify;

USTRUCT(BlueprintType)
struct FLUXPRIME_API FFluxPrimeRuntimeAnimationNotify
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere)
	int32 AnimationNotifyID = INDEX_NONE;

	UPROPERTY(EditAnywhere)
	int32 AnimationNotifyFrame = 0;
};

using FFluxCrowdsRuntimeAnimationNotify = FFluxPrimeRuntimeAnimationNotify;

/** Half-open slice [Start, Start + Count) into FFluxPrimeRuntimeAnimationNotifyTable::FlatNotifies. */
USTRUCT()
struct FLUXPRIME_API FFluxPrimeRuntimeNotifyRange
{
	GENERATED_BODY()

	UPROPERTY()
	int32 Start = 0;

	UPROPERTY()
	int32 Count = 0;
};

/**
 * Compiled notify lookup: one flat table for every archetype.
 * Built by FluxPrimeAnimationNotifyCompile::Compile and never authored by hand.
 */
USTRUCT()
struct FLUXPRIME_API FFluxPrimeRuntimeAnimationNotifyTable
{
	GENERATED_BODY()

public:
	FORCEINLINE bool IsValid(int32 Archetype, int32 State) const
	{
		return GlobalStateCount > 0
			&& State >= 0 && State < GlobalStateCount
			&& Archetype >= 0
			&& StateRanges.IsValidIndex(Archetype * GlobalStateCount + State);
	}

	FORCEINLINE const FFluxPrimeRuntimeNotifyRange& GetRange(int32 Archetype, int32 State) const
	{
		return StateRanges[Archetype * GlobalStateCount + State];
	}

	UPROPERTY()
	int32 GlobalStateCount = 0;

	/** Indexed by Archetype * GlobalStateCount + State. */
	UPROPERTY()
	TArray<FFluxPrimeRuntimeNotifyRange> StateRanges;

	/** Every notify for every archetype; each state slice is sorted by frame. */
	UPROPERTY()
	TArray<FFluxPrimeRuntimeAnimationNotify> FlatNotifies;
};

USTRUCT(BlueprintType)
struct FLUXPRIME_API FFluxPrimeRuntimeAnimationMapping
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere)
	TArray<uint32> AnimationStart;

	UPROPERTY(EditAnywhere)
	TArray<uint32> AnimationEnd;

	UPROPERTY(EditAnywhere)
	TArray<bool> AnimationForceNotify;

	/** False for global state ids this archetype does not author; those entries are holes, not 0-frame clips. */
	UPROPERTY(EditAnywhere)
	TArray<bool> AnimationStateValid;
};

USTRUCT(BlueprintType)
struct FLUXPRIME_API FFluxPrimeAnimationMapping
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere)
	FFluxPrimeAnimationNotify AnimationNotify[FluxAnimationConfig::AnimationArrayCount];

	UPROPERTY(EditAnywhere)
	uint32 AnimationStart = 0;

	UPROPERTY(EditAnywhere)
	uint32 AnimationEnd = 0;

	UPROPERTY(EditAnywhere)
	bool AnimationLoop = false;
};

using FFluxPrimeCrowdsAnimationMapping = FFluxPrimeAnimationMapping;

USTRUCT(BlueprintType)
struct FLUXPRIME_API FFluxPrimeAnimationDefinition
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	FGameplayTag StateTag;

	UPROPERTY(EditAnywhere)
	int8 AnimationIndex = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly)
	int32 AnimationStartFrame = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly)
	int32 AnimationEndFrame = 0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	bool AnimationForceNotify = false;

	/** Authored notify list. Unbounded; the runtime compiles it into a flat table. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Notify")
	TArray<FFluxPrimeAnimationNotify> Notifies;
};