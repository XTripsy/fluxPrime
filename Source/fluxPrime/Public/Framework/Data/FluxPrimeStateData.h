#pragma once

#include "CoreMinimal.h"
#include "Containers/ArrayView.h"
#include "GameplayTagContainer.h"
#include "StructUtils/InstancedStruct.h"
#include "FluxPrimeStateData.generated.h"

using FGetStateID = TFunction<int32(FGameplayTag)>;

/** Runtime state ids travel in int8 buffers and transition fields, so the global table cannot exceed this. */
constexpr int32 FluxPrimeMaxGlobalStateCount = TNumericLimits<int8>::Max() + 1;

/**
 * Dense global state tag table where array index == runtime int8 state id [0, 127].
 * Owned by UFluxPrimeBaseManager and passed by const reference or TConstArrayView across DLL boundaries.
 */
USTRUCT()
struct FLUXPRIME_API FFluxPrimeGlobalStateTable
{
	GENERATED_BODY()

public:
	void Reset() { StateTags.Reset(); }

	int32 Num() const { return StateTags.Num(); }

	bool IsEmpty() const { return StateTags.IsEmpty(); }

	/** Appends Tag if valid and not already registered; returns its stable index or INDEX_NONE for invalid tags. */
	int32 RegisterState(FGameplayTag Tag)
	{
		if (!Tag.IsValid())
		{
			return INDEX_NONE;
		}

		const int32 Existing = FindStateID(Tag);
		if (Existing != INDEX_NONE)
		{
			return Existing;
		}

		return StateTags.Add(Tag);
	}

	/** Linear scan over the small global state table (<= 128 entries). Returns INDEX_NONE if invalid or absent. */
	int32 FindStateID(FGameplayTag Tag) const
	{
		return FindStateID(View(), Tag);
	}

	/** View-based lookup usable wherever only TConstArrayView<FGameplayTag> is supplied. */
	static int32 FindStateID(TConstArrayView<FGameplayTag> GlobalStateTags, FGameplayTag Tag)
	{
		if (!Tag.IsValid())
		{
			return INDEX_NONE;
		}

		for (int32 Index = 0; Index < GlobalStateTags.Num(); ++Index)
		{
			if (GlobalStateTags[Index] == Tag)
			{
				return Index;
			}
		}

		return INDEX_NONE;
	}

	FGameplayTag FindStateTag(int32 StateID) const
	{
		return StateTags.IsValidIndex(StateID) ? StateTags[StateID] : FGameplayTag();
	}

	TConstArrayView<FGameplayTag> View() const
	{
		return TConstArrayView<FGameplayTag>(StateTags);
	}

	UPROPERTY()
	TArray<FGameplayTag> StateTags;
};

USTRUCT()
struct FLUXPRIME_API FFluxPrimeStateDataEditor
{
	GENERATED_BODY()
	
	UPROPERTY(EditAnywhere)
	FGameplayTag IdentityState;
	
	UPROPERTY(EditAnywhere, meta=(BaseStruct="FluxPrimeBaseState", ExcludeBaseStruct))
	FInstancedStruct State;
	
	UPROPERTY(EditAnywhere, meta=(BaseStruct="FluxPrimeBaseStateTransition", ExcludeBaseStruct))
	FInstancedStruct Transition;
};

/** Per-archetype deep copy of authored state and transition fragments for runtime execution. */
USTRUCT()
struct FLUXPRIME_API FFluxPrimeCompiledArchetypeStateData
{
	GENERATED_BODY()

	UPROPERTY()
	TArray<FFluxPrimeStateDataEditor> StateData;
};