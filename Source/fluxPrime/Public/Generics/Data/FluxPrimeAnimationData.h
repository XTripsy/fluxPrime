#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "FluxPrimeAnimationData.generated.h"

using FGetNotifyID = TFunction<int32(FGameplayTag)>;

namespace FluxAnimationConfig
{
	constexpr int8 AnimationArrayCount = 8;
}

USTRUCT(BlueprintType)
struct FLUXPRIME_API FFluxCrowdsAnimationNotify
{
	GENERATED_BODY()
	
	UPROPERTY(EditAnywhere)
	FGameplayTag AnimationNotifyTag;
	
	UPROPERTY(EditAnywhere)
	int32 AnimationNotifyFrame = 0;
};

USTRUCT(BlueprintType)
struct FLUXPRIME_API FFluxCrowdsRuntimeAnimationNotify
{
	GENERATED_BODY()
	
	UPROPERTY(EditAnywhere)
	int32 AnimationNotifyID = 0;
	
	UPROPERTY(EditAnywhere)
	int32 AnimationNotifyFrame = 0;
};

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

/** Only states proven cosmetic may select clips locally on clients. */
UENUM()
enum class EFluxPrimeAnimationAuthorityPolicy : uint8
{
	Unknown,
	Cosmetic,
	Gameplay
};

/** One baked VAT clip with inclusive frame bounds and its own flat notify slice. */
USTRUCT()
struct FLUXPRIME_API FFluxPrimeRuntimeAnimationClip
{
	GENERATED_BODY()

	UPROPERTY()
	int32 VATIndex = INDEX_NONE;

	UPROPERTY()
	uint16 StartFrame = 0;

	UPROPERTY()
	uint16 EndFrame = 0;

	UPROPERTY()
	FFluxPrimeRuntimeNotifyRange NotifyRange;
};

/** Half-open slice of FlatClips for one archetype/state slot. Zero count denotes a hole. */
USTRUCT()
struct FLUXPRIME_API FFluxPrimeRuntimeStateClipRange
{
	GENERATED_BODY()

	UPROPERTY()
	int32 Start = 0;

	UPROPERTY()
	int32 Count = 0;

	UPROPERTY()
	bool bForceNotify = false;

	UPROPERTY()
	bool bRerollOnLoop = false;

	UPROPERTY()
	EFluxPrimeAnimationAuthorityPolicy AuthorityPolicy = EFluxPrimeAnimationAuthorityPolicy::Unknown;

	/** Single clips and equal weights need no alias table. */
	UPROPERTY()
	int32 SamplerOffset = INDEX_NONE;
};

/**
 * Compiled notify lookup: one flat table for every archetype.
 * Built by FluxPrimeAnimationNotifyCompile::Compile and never authored by hand.
 */
USTRUCT()
struct FLUXPRIME_API FFluxPrimeRuntimeAnimationNotifyTable
{
	GENERATED_BODY()

	UPROPERTY()
	int32 GlobalStateCount = 0;

	/** Indexed by Archetype * GlobalStateCount + State. */
	UPROPERTY()
	TArray<FFluxPrimeRuntimeNotifyRange> StateRanges;

	/** Every notify for every archetype; each state slice is sorted by frame. */
	UPROPERTY()
	TArray<FFluxCrowdsRuntimeAnimationNotify> FlatNotifies;

	/** Indexed by Archetype * GlobalStateCount + State, alongside the legacy StateRanges. */
	UPROPERTY(Transient)
	TArray<FFluxPrimeRuntimeStateClipRange> StateClipRanges;

	UPROPERTY(Transient)
	TArray<FFluxPrimeRuntimeAnimationClip> FlatClips;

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
struct FLUXPRIME_API FFluxPrimeCrowdsAnimationMapping
{
	GENERATED_BODY()
	
	UPROPERTY(EditAnywhere)
	FFluxCrowdsAnimationNotify AnimationNotify[FluxAnimationConfig::AnimationArrayCount];
	
	UPROPERTY(EditAnywhere)
	uint32 AnimationStart = 0;
	
	UPROPERTY(EditAnywhere)
	uint32 AnimationEnd = 0;
	
	UPROPERTY(EditAnywhere)
	bool AnimationLoop = false;
};

USTRUCT(BlueprintType)
struct FLUXPRIME_API FFluxPrimeAnimationVariant
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere)
	int32 AnimationIndex = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly)
	int32 AnimationStartFrame = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly)
	int32 AnimationEndFrame = 0;

	/** Relative selection weight. Must be finite and strictly positive. */
	UPROPERTY(EditAnywhere)
	float Weight = 1.0f;

	/** Absolute VAT frames within this clip's inclusive bounds. */
	UPROPERTY(EditAnywhere, Category = "Notify")
	TArray<FFluxCrowdsAnimationNotify> Notifies;
};

USTRUCT(BlueprintType)
struct FLUXPRIME_API FFluxPrimeAnimationDefinition
{
	GENERATED_BODY()
	
	UPROPERTY(EditAnywhere)
	FGameplayTag StateTag;
	
	/** Legacy clip fields retain their serialized names and types for migration. */
	UPROPERTY()
	int8 AnimationIndex = 0;
	
	UPROPERTY(BlueprintReadOnly)
	int32 AnimationStartFrame = 0;
	
	UPROPERTY(BlueprintReadOnly)
	int32 AnimationEndFrame = 0;
	
	UPROPERTY(EditAnywhere)
	bool AnimationForceNotify = false;

	/** Legacy state-level notify list. */
	UPROPERTY()
	TArray<FFluxCrowdsAnimationNotify> Notifies;

	// Keep both properties serialized but out of Details until variant consumers are ready.
	UPROPERTY(EditAnywhere)
	bool bRerollOnLoop = false;

	UPROPERTY(EditAnywhere)
	TArray<FFluxPrimeAnimationVariant> Variants;
};
