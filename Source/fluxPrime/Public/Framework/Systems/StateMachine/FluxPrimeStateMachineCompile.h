#pragma once

#include "CoreMinimal.h"
#include "Containers/ArrayView.h"
#include "Framework/Configurations/FluxPrimeStateConfiguration.h"
#include "Framework/Data/FluxPrimeStateData.h"

/** One rejected archetype, state slot, or table invariant during state machine compilation. */
struct FFluxPrimeStateMachineCompileError
{
	int32 Archetype = INDEX_NONE;
	FGameplayTag StateTag;
	FString Field;
	FString Message;
};

struct FFluxPrimeStateMachineCompileResult
{
	bool bSuccess = false;
	TArray<FFluxPrimeStateMachineCompileError> Errors;
};

/**
 * Pure authoring -> runtime compile step for state machines.
 *
 * Builds the global state tag table and validates/copies each archetype's authored state slots
 * into runtime-owned storage without UWorld, DataStore, or UObject ownership.
 */
namespace FluxPrimeStateMachineCompile
{
	inline void AddError(FFluxPrimeStateMachineCompileResult& Result, int32 Archetype,
		const FGameplayTag& StateTag, FString Field, FString Message)
	{
		FFluxPrimeStateMachineCompileError& Error = Result.Errors.AddDefaulted_GetRef();
		Error.Archetype = Archetype;
		Error.StateTag = StateTag;
		Error.Field = MoveTemp(Field);
		Error.Message = MoveTemp(Message);
	}

	/**
	 * Collects unique state tags across all archetypes in first-seen order.
	 * Rejects missing StateIdentity assets, invalid state tags, empty tables, and > 128 states.
	 */
	inline FFluxPrimeStateMachineCompileResult BuildGlobalStateTable(
		TConstArrayView<const UFluxPrimeStateConfiguration*> ArchetypeStates,
		FFluxPrimeGlobalStateTable& OutTable)
	{
		FFluxPrimeStateMachineCompileResult Result;
		OutTable.Reset();

		if (ArchetypeStates.IsEmpty())
		{
			AddError(Result, INDEX_NONE, FGameplayTag(), TEXT("ArchetypeStates"),
				TEXT("State machine compile needs at least one archetype state configuration."));
			return Result;
		}

		for (int32 Archetype = 0; Archetype < ArchetypeStates.Num(); ++Archetype)
		{
			const UFluxPrimeStateConfiguration* StateConfig = ArchetypeStates[Archetype];
			if (!StateConfig)
			{
				AddError(Result, Archetype, FGameplayTag(), TEXT("StateIdentity"),
					FString::Printf(TEXT("State machine compile archetype %d has no StateIdentity."), Archetype));
				continue;
			}

			for (int32 SlotIndex = 0; SlotIndex < StateConfig->StateData.Num(); ++SlotIndex)
			{
				const FFluxPrimeStateDataEditor& Entry = StateConfig->StateData[SlotIndex];
				if (!Entry.IdentityState.IsValid())
				{
					AddError(Result, Archetype, Entry.IdentityState,
						FString::Printf(TEXT("StateData[%d].IdentityState"), SlotIndex),
						FString::Printf(TEXT("State machine compile archetype %d slot %d has an invalid state tag."),
							Archetype, SlotIndex));
					continue;
				}

				OutTable.RegisterState(Entry.IdentityState);
			}
		}

		if (OutTable.IsEmpty())
		{
			AddError(Result, INDEX_NONE, FGameplayTag(), TEXT("GlobalStateTable"),
				TEXT("State machine compile produced an empty global state table."));
		}
		else if (OutTable.Num() > FluxPrimeMaxGlobalStateCount)
		{
			AddError(Result, INDEX_NONE, FGameplayTag(), TEXT("GlobalStateTable"),
				FString::Printf(TEXT("State machine compile global state count %d exceeds the int8 runtime ")
					TEXT("carrier limit of %d."), OutTable.Num(), FluxPrimeMaxGlobalStateCount));
		}

		Result.bSuccess = Result.Errors.IsEmpty();
		if (!Result.bSuccess)
		{
			OutTable.Reset();
		}
		return Result;
	}

	/**
	 * Validates every archetype's authored state slots against GlobalStateTags, deep-copies authored
	 * fragments into OutRuntimeStateData, and outputs each authored slot's global state id.
	 * Clears both outputs on any error so failed rebuilds never leave stale pointers or partial mappings.
	 */
	template<typename TArchetypeStateData = FFluxPrimeCompiledArchetypeStateData>
	inline FFluxPrimeStateMachineCompileResult CompileArchetypeMappings(
		TConstArrayView<const UFluxPrimeStateConfiguration*> ArchetypeStates,
		TConstArrayView<FGameplayTag> GlobalStateTags,
		TArray<TArchetypeStateData>& OutRuntimeStateData,
		TArray<TArray<int32>>& OutAuthoredSlotToGlobalStateId)
	{
		FFluxPrimeStateMachineCompileResult Result;
		OutRuntimeStateData.Reset();
		OutAuthoredSlotToGlobalStateId.Reset();

		const int32 GlobalStateCount = GlobalStateTags.Num();
		if (GlobalStateCount <= 0)
		{
			AddError(Result, INDEX_NONE, FGameplayTag(), TEXT("GlobalStateTable"),
				TEXT("State machine compile needs a non-empty global state table."));
			return Result;
		}

		if (GlobalStateCount > FluxPrimeMaxGlobalStateCount)
		{
			AddError(Result, INDEX_NONE, FGameplayTag(), TEXT("GlobalStateTable"),
				FString::Printf(TEXT("State machine compile global state count %d exceeds the int8 runtime ")
					TEXT("carrier limit of %d."), GlobalStateCount, FluxPrimeMaxGlobalStateCount));
			return Result;
		}

		for (int32 FirstIndex = 0; FirstIndex < GlobalStateCount; ++FirstIndex)
		{
			if (!GlobalStateTags[FirstIndex].IsValid()) continue;

			for (int32 SecondIndex = FirstIndex + 1; SecondIndex < GlobalStateCount; ++SecondIndex)
			{
				if (GlobalStateTags[SecondIndex] == GlobalStateTags[FirstIndex])
				{
					AddError(Result, INDEX_NONE, GlobalStateTags[SecondIndex], TEXT("GlobalStateTable"),
						FString::Printf(TEXT("State machine compile global state table contains duplicate tag '%s' ")
							TEXT("at indices %d and %d."),
							*GlobalStateTags[SecondIndex].ToString(), FirstIndex, SecondIndex));
					break;
				}
			}
		}

		if (!Result.Errors.IsEmpty())
		{
			return Result;
		}

		TArray<TArchetypeStateData> TempRuntimeStateData;
		TArray<TArray<int32>> TempSlotMappings;
		TempRuntimeStateData.Reserve(ArchetypeStates.Num());
		TempSlotMappings.Reserve(ArchetypeStates.Num());

		for (int32 Archetype = 0; Archetype < ArchetypeStates.Num(); ++Archetype)
		{
			const UFluxPrimeStateConfiguration* StateConfig = ArchetypeStates[Archetype];
			if (!StateConfig)
			{
				AddError(Result, Archetype, FGameplayTag(), TEXT("StateIdentity"),
					FString::Printf(TEXT("State machine compile archetype %d has no StateIdentity."), Archetype));
				continue;
			}

			TArchetypeStateData& RuntimeCopy = TempRuntimeStateData.AddDefaulted_GetRef();
			RuntimeCopy.StateData = StateConfig->StateData;

			TArray<int32>& SlotToGlobalStateId = TempSlotMappings.AddDefaulted_GetRef();
			SlotToGlobalStateId.Reserve(RuntimeCopy.StateData.Num());

			TArray<bool> StateAssigned;
			StateAssigned.Init(false, GlobalStateCount);

			for (int32 SlotIndex = 0; SlotIndex < RuntimeCopy.StateData.Num(); ++SlotIndex)
			{
				const FFluxPrimeStateDataEditor& Entry = RuntimeCopy.StateData[SlotIndex];
				const FString Field = FString::Printf(TEXT("StateData[%d]"), SlotIndex);

				if (!Entry.IdentityState.IsValid())
				{
					AddError(Result, Archetype, Entry.IdentityState, Field,
						FString::Printf(TEXT("State machine compile archetype %d slot %d has an invalid state tag."),
							Archetype, SlotIndex));
					SlotToGlobalStateId.Add(INDEX_NONE);
					continue;
				}

				const int32 GlobalStateId = FFluxPrimeGlobalStateTable::FindStateID(GlobalStateTags, Entry.IdentityState);
				if (GlobalStateId == INDEX_NONE || GlobalStateId < 0 || GlobalStateId >= GlobalStateCount)
				{
					AddError(Result, Archetype, Entry.IdentityState, Field,
						FString::Printf(TEXT("State machine compile archetype %d: state tag '%s' is not registered ")
							TEXT("in the global state table (count %d)."),
							Archetype, *Entry.IdentityState.ToString(), GlobalStateCount));
					SlotToGlobalStateId.Add(INDEX_NONE);
					continue;
				}

				if (StateAssigned[GlobalStateId])
				{
					AddError(Result, Archetype, Entry.IdentityState, Field,
						FString::Printf(TEXT("State machine compile archetype %d: state tag '%s' is authored more ")
							TEXT("than once (global state id %d)."),
							Archetype, *Entry.IdentityState.ToString(), GlobalStateId));
					SlotToGlobalStateId.Add(INDEX_NONE);
					continue;
				}

				StateAssigned[GlobalStateId] = true;
				SlotToGlobalStateId.Add(GlobalStateId);
			}
		}

		Result.bSuccess = Result.Errors.IsEmpty();
		if (Result.bSuccess)
		{
			OutRuntimeStateData = MoveTemp(TempRuntimeStateData);
			OutAuthoredSlotToGlobalStateId = MoveTemp(TempSlotMappings);
		}
		else
		{
			OutRuntimeStateData.Reset();
			OutAuthoredSlotToGlobalStateId.Reset();
		}

		return Result;
	}

	template<typename TArchetypeStateData = FFluxPrimeCompiledArchetypeStateData>
	inline FFluxPrimeStateMachineCompileResult CompileArchetypeMappings(
		TConstArrayView<const UFluxPrimeStateConfiguration*> ArchetypeStates,
		const FFluxPrimeGlobalStateTable& StateTable,
		TArray<TArchetypeStateData>& OutRuntimeStateData,
		TArray<TArray<int32>>& OutAuthoredSlotToGlobalStateId)
	{
		return CompileArchetypeMappings(ArchetypeStates, StateTable.View(), OutRuntimeStateData,
			OutAuthoredSlotToGlobalStateId);
	}
}
