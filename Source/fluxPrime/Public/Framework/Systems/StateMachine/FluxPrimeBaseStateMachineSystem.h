#pragma once

#include "CoreMinimal.h"
#include "fluxPrime.h"
#include "StructUtils/InstancedStruct.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperInt.h"
#include "Framework/Systems/FluxPrimeBaseSystem.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "FluxPrimeBaseStateMachineSystem.generated.h"

USTRUCT(BlueprintType)
struct FLUXPRIME_API FStateMachineSystemDataTagConfig
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataStateConfig;

	bool IsValid() const
	{
		return EntityDataStateConfig.EntityDataTag.IsValid();
	}
};

using FStateExecute = void(*)(FInstancedStruct&, float, const int32, const int32, FFluxPrimeArchetypeDataStore&);
using FStateTransitionExecute = void(*)(FInstancedStruct&, int8&, const int32, const int32, FFluxPrimeArchetypeDataStore&);

struct FStateExecutor
{
	FInstancedStruct* Data = nullptr;
	FStateExecute Execute = nullptr;
};

struct FStateTransitionExecutor
{
	FInstancedStruct* Data = nullptr;
	FStateTransitionExecute Execute = nullptr;
};

USTRUCT()
struct FLUXPRIME_API FFluxPrimeRuntimeDataStateMapping
{
	GENERATED_BODY()
	
	TArray<FStateExecutor> State;
	TArray<FStateTransitionExecutor> Transition;
};

USTRUCT(BlueprintType)
struct FLUXPRIME_API FFluxPrimeBaseStateMachineSystem : public FFluxPrimeBaseSystem
{
	GENERATED_BODY()
	
protected:
	TArray<FFluxPrimeRuntimeDataStateMapping> RuntimeDataStateMachine;
	
public:
	UPROPERTY(EditAnywhere)
	FStateMachineSystemDataTagConfig DataTagConfig;
	
	TArray<int16> EntityDataStateID;
	
protected:
	/** Registers a registry-provided state executor for one archetype/state slot. */
	int32 RegisterStateRuntimeData(const FStateExecute Execute, FInstancedStruct& sourceState, int32 indexData, int32 targetState)
	{
		if (!Execute || indexData == INDEX_NONE || targetState == INDEX_NONE) return INDEX_NONE;
		if (!RuntimeDataStateMachine.IsValidIndex(indexData)) return INDEX_NONE;
		if (!RuntimeDataStateMachine[indexData].State.IsValidIndex(targetState)) return INDEX_NONE;
		
		FStateExecutor executorState;
		executorState.Data = &sourceState;
		executorState.Execute = Execute;
		
		RuntimeDataStateMachine[indexData].State[targetState] = MoveTemp(executorState);
		return targetState;
	}
	
	/** Registers a registry-provided transition wrapper executor for one archetype/state slot. */
	int32 RegisterTransitionRuntimeData(const FStateTransitionExecute Execute, FInstancedStruct& sourceTransition, int32 indexData, int32 targetState)
	{
		if (!Execute || indexData == INDEX_NONE || targetState == INDEX_NONE) return INDEX_NONE;
		if (!RuntimeDataStateMachine.IsValidIndex(indexData)) return INDEX_NONE;
		if (!RuntimeDataStateMachine[indexData].Transition.IsValidIndex(targetState)) return INDEX_NONE;
		
		FStateTransitionExecutor executorTransition;
		executorTransition.Data = &sourceTransition;
		executorTransition.Execute = Execute;
		
		RuntimeDataStateMachine[indexData].Transition[targetState] = MoveTemp(executorTransition);
		return targetState;
	}
	
public:
	void ExecuteSystem(float deltaTime, TArray<FFluxPrimeArchetypeDataStore>& dataStores)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(FluxPrime_FSM_Systems);
		
		if (!IsAllDataValid)
		{
			UE_LOG(LogFluxPrime, Verbose, TEXT("BASE STATE MACHINE SYSTEM :: data invalid; system skipped"));
			return;
		}
		
		if (RuntimeDataStateMachine.IsEmpty()) return;

		int16 indexDataID = 0;
		for (auto& dataStore : dataStores)
		{
			FFluxPrimeWrapperInt8* entityDataState = reinterpret_cast<FFluxPrimeWrapperInt8*>(dataStore.GetRawBufferData(EntityDataStateID[indexDataID]));
			
			check(entityDataState);
			
			int8 currentState = -1;
			for (int indexEntity = 0; indexEntity < dataStore.GetActiveEntityCount(); ++indexEntity)
			{
				currentState = entityDataState[indexEntity].ValueInt8;
				FFluxPrimeRuntimeDataStateMapping& pairData = RuntimeDataStateMachine[indexDataID];
				
				if (pairData.State.IsValidIndex(currentState))
				{
					FStateExecutor& pairState = pairData.State[currentState];
					if (pairState.Execute && pairState.Data)
					{
						pairState.Execute(*pairState.Data, deltaTime, indexDataID, indexEntity, dataStore);
					}
				}
				
				if (pairData.Transition.IsValidIndex(currentState))
				{
					FStateTransitionExecutor& pairTransition = pairData.Transition[currentState];
					if (pairTransition.Execute && pairTransition.Data)
					{
						pairTransition.Execute(*pairTransition.Data, entityDataState[indexEntity].ValueInt8, indexDataID, indexEntity, dataStore);
					}
				}
			}
			
			indexDataID++;
		}
	}
};
