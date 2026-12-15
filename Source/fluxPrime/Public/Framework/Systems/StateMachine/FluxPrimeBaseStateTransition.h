#pragma once

#include "CoreMinimal.h"
#include "Containers/ArrayView.h"
#include "fluxPrime.h"
#include "GameplayTagContainer.h"
#include "StructUtils/InstancedStruct.h"
#include "Framework/Data/FluxPrimeStateData.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "FluxPrimeBaseStateTransition.generated.h"

struct FFluxPrimeArchetypeDataStore;

using FFluxPrimeTransitionConditionExecute = bool (*)(FInstancedStruct&, const int32, const int32, FFluxPrimeArchetypeDataStore&);

struct FFluxPrimeStateTransitionExecutor
{
	FInstancedStruct* Data = nullptr;
	FFluxPrimeTransitionConditionExecute ConditionExecute = nullptr;

	int8 FromState = INDEX_NONE;
	int8 NextState = INDEX_NONE;
};

USTRUCT()
struct FLUXPRIME_API FFluxPrimeTransitionFragment
{
	GENERATED_BODY()
	
	UPROPERTY(EditAnywhere)
	FGameplayTag FromStateTag;
	
	UPROPERTY(EditAnywhere)
	FGameplayTag ToStateTag;
	
	UPROPERTY(EditAnywhere, meta=(BaseStruct="FluxPrimeBaseTransition", ExcludeBaseStruct))
	FInstancedStruct TransitionFragment;
};

USTRUCT(BlueprintType)
struct FLUXPRIME_API FFluxPrimeBaseStateTransition
{
	GENERATED_BODY()

public:
	/** Read-only access for editor validation; the serialized array stays protected. */
	const TArray<FFluxPrimeTransitionFragment>& GetTransitionFragments() const { return TransitionFragments; }

#if WITH_EDITOR
	/** Authoring surface for the Workbench graph. Mutates TransitionFragments only, never the executors. */
	FFluxPrimeTransitionFragment& AddTransitionFragment() { return TransitionFragments.AddDefaulted_GetRef(); }

	bool RemoveTransitionFragment(const int32 Index)
	{
		if (!TransitionFragments.IsValidIndex(Index)) return false;
		TransitionFragments.RemoveAt(Index);
		return true;
	}

	FInstancedStruct* GetMutableTransitionFragment(const int32 Index)
	{
		return TransitionFragments.IsValidIndex(Index) ? &TransitionFragments[Index].TransitionFragment : nullptr;
	}

	bool SetTransitionFragmentType(const int32 Index, const UScriptStruct* Type)
	{
		FInstancedStruct* Fragment = GetMutableTransitionFragment(Index);
		if (!Fragment || !Type) return false;
		Fragment->InitializeAs(Type);
		return true;
	}
#endif

	/** Editor ordering support; moves one entry by one position. Returns false when either index is out of range. */
	bool MoveTransitionFragment(const int32 Index, const int32 Offset)
	{
		const int32 Target = Index + Offset;
		if (FMath::Abs(Offset) != 1 || !TransitionFragments.IsValidIndex(Index) ||
			!TransitionFragments.IsValidIndex(Target))
		{
			return false;
		}
		TransitionFragments.Swap(Index, Target);
		return true;
	}

	void ExecuteStateTransition(int8& currentState, int32 indexDataID, int32 indexEntity, FFluxPrimeArchetypeDataStore& dataStore)
	{
#if defined(FLUXPRIME_VERBOSE_TRACE) && FLUXPRIME_VERBOSE_TRACE
		TRACE_CPUPROFILER_EVENT_SCOPE(FluxPrime_State_Transition_Systems);
#endif
		
		for (auto& pair : Transition)
		{
			if (currentState == pair.FromState && pair.ConditionExecute && pair.Data &&
				pair.ConditionExecute(*pair.Data, indexDataID, indexEntity, dataStore))
			{
				ChangeState(currentState, pair.NextState);
				break;
			}
		}
	}

protected:
	/** Registers one fragment using a global state tag view (preferred, DLL-safe, zero lambda overhead). */
	int32 RegisterTransition(const FFluxPrimeTransitionConditionExecute Condition,
		TConstArrayView<FGameplayTag> GlobalStateTags,
		FInstancedStruct& source, FGameplayTag fromState, FGameplayTag newState)
	{
		check(Condition);

		const int32 idFromState = FFluxPrimeGlobalStateTable::FindStateID(GlobalStateTags, fromState);
		const int32 idNewState = FFluxPrimeGlobalStateTable::FindStateID(GlobalStateTags, newState);
		return RegisterTransitionResolved(Condition, idFromState, idNewState, source, fromState, newState);
	}

	/** Convenience overload accepting FFluxPrimeGlobalStateTable directly. */
	int32 RegisterTransition(const FFluxPrimeTransitionConditionExecute Condition,
		const FFluxPrimeGlobalStateTable& StateTable,
		FInstancedStruct& source, FGameplayTag fromState, FGameplayTag newState)
	{
		return RegisterTransition(Condition, StateTable.View(), source, fromState, newState);
	}

	/** Legacy overload retained for unmigrated callers using FGetStateID callbacks. */
	int32 RegisterTransition(const FFluxPrimeTransitionConditionExecute Condition, const FGetStateID getStateID,
		FInstancedStruct& source, FGameplayTag fromState, FGameplayTag newState)
	{
		check(Condition);
		check(getStateID);

		const int32 idFromState = getStateID(fromState);
		const int32 idNewState = getStateID(newState);
		return RegisterTransitionResolved(Condition, idFromState, idNewState, source, fromState, newState);
	}

	UPROPERTY(EditAnywhere)
	TArray<FFluxPrimeTransitionFragment> TransitionFragments;
	
	TArray<FFluxPrimeStateTransitionExecutor> Transition;
		
private:
	int32 RegisterTransitionResolved(const FFluxPrimeTransitionConditionExecute Condition,
		const int32 idFromState, const int32 idNewState,
		FInstancedStruct& source, FGameplayTag fromState, FGameplayTag newState)
	{
		if (idFromState == INDEX_NONE || idNewState == INDEX_NONE ||
			idFromState < 0 || idFromState > TNumericLimits<int8>::Max() ||
			idNewState < 0 || idNewState > TNumericLimits<int8>::Max())
		{
			UE_LOG(LogFluxPrime, Error,
				TEXT("State transition registration rejected: '%s' (%d) -> '%s' (%d) is outside valid int8 range [0, %d]."),
				*fromState.ToString(), idFromState, *newState.ToString(), idNewState, TNumericLimits<int8>::Max());
			return INDEX_NONE;
		}
		
		FFluxPrimeStateTransitionExecutor executor;
		executor.FromState = static_cast<int8>(idFromState);
		executor.NextState = static_cast<int8>(idNewState);
		executor.Data = &source;
		executor.ConditionExecute = Condition;

		return Transition.Add(MoveTemp(executor));
	}

	void ChangeState(int8& fromState, const int8& newState)
	{
		fromState = newState;
	}
};
