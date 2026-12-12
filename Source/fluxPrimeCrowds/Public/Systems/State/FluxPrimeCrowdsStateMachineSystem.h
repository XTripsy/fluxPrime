#pragma once

#include "CoreMinimal.h"
#include "Framework/Data/FluxPrimeIdentityData.h"
#include "Framework/Data/FluxPrimeStateData.h"
#include "Framework/Systems/StateMachine/FluxPrimeBaseStateMachineSystem.h"
#include "Framework/Systems/StateMachine/FluxPrimeStateMachineRegistry.h"
#include "Generics/Data/FluxPrimeMeshOrientationConfig.h"
#include "FluxPrimeCrowdsStateMachineSystem.generated.h"

USTRUCT()
struct FLUXPRIMECROWDS_API FFluxPrimeCrowdsStateMachineSystemContext
{
	GENERATED_BODY()
	
	FGetStateID getStateID = nullptr;
	/** Size of the manager's global state table. Executor arrays are indexed by it. */
	int32 globalStateCount = 0;
	TArray<FFluxPrimeArchetypeEntityCatalog>* entityCatalog = nullptr;
	TArray<FFluxPrimeArchetypeDataStore>* dataStores = nullptr;
	/** Shared mesh yaw source. States fall back to the config default when null. */
	const FFluxPrimeMeshOrientationConfig* meshOrientation = nullptr;
};

USTRUCT()
struct FLUXPRIMECROWDS_API FFluxPrimeRuntimeArchetypeStateData
{
	GENERATED_BODY()

	UPROPERTY()
	TArray<FFluxPrimeStateDataEditor> StateData;
};

USTRUCT(BlueprintType)
struct FLUXPRIMECROWDS_API FFluxPrimeCrowdsStateMachineSystem : public FFluxPrimeBaseStateMachineSystem
{
	GENERATED_BODY()
	
private:
	/** Per-archetype deep copies of the asset's state data. Executors point only into these copies. */
	UPROPERTY()
	TArray<FFluxPrimeRuntimeArchetypeStateData> RuntimeStateData;

	void InitializedStateData(TArray<FFluxPrimeArchetypeDataStore>& dataStores, int32 indexData, int32 targetState,
		FInstancedStruct& sourceState, const FFluxPrimeMeshOrientationConfig* meshOrientation)
	{
		if (!sourceState.IsValid()) return;

		FFluxPrimeStateInitContext Context;
		Context.DataStores = &dataStores;
		Context.MeshOrientation = meshOrientation;

		bool bRegistered = false;
		for (const FFluxPrimeRegisteredStateType& Entry : FFluxPrimeStateMachineRegistry::Get().GetStateTypes())
		{
			if (!Entry.GetStruct || Entry.GetStruct() != sourceState.GetScriptStruct()) continue;

			const int32 currentIndex = RegisterStateRuntimeData(Entry.Execute, sourceState, indexData, targetState);
			if (currentIndex == INDEX_NONE) continue;

			bRegistered = true;
			if (Entry.Init) Entry.Init(sourceState, Context);
		}

		if (!bRegistered)
		{
			UE_LOG(LogFluxPrime, Warning,
				TEXT("State machine system skipped an unregistered state struct '%s' (archetype %d, state id %d)."),
				sourceState.GetScriptStruct() ? *sourceState.GetScriptStruct()->GetName() : TEXT("null"), indexData, targetState);
		}
	}
	 
	void InitializedTransitionData(TArray<FFluxPrimeArchetypeDataStore>& dataStores, int32 indexData, int32 targetState,
		FInstancedStruct& sourceTransition, const FGetStateID getStateID)
	{
		if (!sourceTransition.IsValid()) return;

		const FFluxPrimeRegisteredTransitionWrapperType* Entry =
			FFluxPrimeStateMachineRegistry::Get().FindTransitionWrapper(sourceTransition.GetScriptStruct());
		if (!Entry || !Entry->Execute)
		{
			UE_LOG(LogFluxPrime, Warning,
				TEXT("State machine system skipped an unregistered transition struct '%s' (archetype %d, state id %d)."),
				sourceTransition.GetScriptStruct() ? *sourceTransition.GetScriptStruct()->GetName() : TEXT("null"),
				indexData, targetState);
			return;
		}

		const int32 currentIndex = RegisterTransitionRuntimeData(Entry->Execute, sourceTransition, indexData, targetState);
		if (currentIndex == INDEX_NONE) return;
		if (!Entry->Init) return;

		FFluxPrimeTransitionInitContext Context;
		Context.DataStores = &dataStores;
		Context.GetStateID = getStateID;
		Entry->Init(sourceTransition, Context);
	}
	
	bool RegisterStateData(TArray<FFluxPrimeArchetypeDataStore>& dataStores, const FGetStateID getStateID,
		int32 globalStateCount, const FFluxPrimeMeshOrientationConfig* meshOrientation)
	{
		if (globalStateCount <= 0)
		{
			UE_LOG(LogFluxPrime, Error,
				TEXT("State machine system cannot register states: the global state table is empty."));
			return false;
		}

		if (globalStateCount > FluxPrimeMaxGlobalStateCount)
		{
			UE_LOG(LogFluxPrime, Error,
				TEXT("State machine system cannot register states: global state count %d exceeds the int8 runtime ")
				TEXT("carrier limit of %d."),
				globalStateCount, FluxPrimeMaxGlobalStateCount);
			return false;
		}

		const int32 entityCatalogCount = RuntimeStateData.Num();
		RuntimeDataStateMachine.Init(FFluxPrimeRuntimeDataStateMapping(), entityCatalogCount);
		
		for (int indexCatalog = 0; indexCatalog < entityCatalogCount; ++indexCatalog)
		{
			TArray<FFluxPrimeStateDataEditor>& tempData = RuntimeStateData[indexCatalog].StateData;
			RuntimeDataStateMachine[indexCatalog].State.SetNum(globalStateCount);
			RuntimeDataStateMachine[indexCatalog].Transition.SetNum(globalStateCount);

			TArray<bool> stateAssigned;
			stateAssigned.Init(false, globalStateCount);

			for (auto& pair : tempData)
			{
				const int32 targetState = getStateID(pair.IdentityState);
				if (targetState == INDEX_NONE || targetState >= globalStateCount)
				{
					UE_LOG(LogFluxPrime, Error,
						TEXT("State machine system cannot initialize archetype %d: state tag '%s' is not registered ")
						TEXT("in the global state table (count %d)."),
						indexCatalog, *pair.IdentityState.ToString(), globalStateCount);
					RuntimeDataStateMachine.Reset();
					return false;
				}

				if (stateAssigned[targetState])
				{
					UE_LOG(LogFluxPrime, Error,
						TEXT("State machine system cannot initialize archetype %d: state tag '%s' is authored more ")
						TEXT("than once (global state id %d)."),
						indexCatalog, *pair.IdentityState.ToString(), targetState);
					RuntimeDataStateMachine.Reset();
					return false;
				}

				stateAssigned[targetState] = true;

				InitializedStateData(dataStores, indexCatalog, targetState, pair.State, meshOrientation);
				InitializedTransitionData(dataStores, indexCatalog, targetState, pair.Transition, getStateID);
			}
		}

		return true;
	}
	
	/** Copies each archetype's authored state and transition fragments so runtime data never touches the asset. */
	bool BuildRuntimeStateData(const TArray<FFluxPrimeArchetypeEntityCatalog>& entityCatalog)
	{
		RuntimeStateData.Reset();
		RuntimeStateData.Reserve(entityCatalog.Num());

		for (int32 indexCatalog = 0; indexCatalog < entityCatalog.Num(); ++indexCatalog)
		{
			const UFluxPrimeBaseEntityConfiguration* baseIdentity = entityCatalog[indexCatalog].EntityIdentity;
			const UFluxPrimeStateConfiguration* stateIdentity = baseIdentity ? baseIdentity->StateIdentity : nullptr;
			if (!stateIdentity)
			{
				UE_LOG(LogFluxPrime, Error,
					TEXT("State machine system cannot initialize: archetype index %d has no StateIdentity."), indexCatalog);
				return false;
			}

			RuntimeStateData.Add(FFluxPrimeRuntimeArchetypeStateData());
			RuntimeStateData.Last().StateData = stateIdentity->StateData;
		}

		return true;
	}
	
public:
	void Initialized(FFluxPrimeCrowdsStateMachineSystemContext context)
	{
		check(context.getStateID);
		check(context.entityCatalog);
		check(context.dataStores);

		IsAllDataValid = true;
		EntityDataStateID.Reset();
		// Executors point into RuntimeStateData; drop both together so a failed rebuild cannot leave stale pointers.
		RuntimeDataStateMachine.Reset();

		if (!BuildRuntimeStateData(*context.entityCatalog))
		{
			IsAllDataValid = false;
			return;
		}

		if (context.dataStores->Num() != context.entityCatalog->Num())
		{
			UE_LOG(LogFluxPrime, Warning,
				TEXT("State machine system cannot initialize: %d data stores do not match %d catalog archetypes; ")
				TEXT("state ids and runtime executors would be indexed inconsistently."),
				context.dataStores->Num(), context.entityCatalog->Num());
			IsAllDataValid = false;
			return;
		}
		
		EntityDataStateID.Init(INDEX_NONE, context.dataStores->Num());

		int32 indexDataId = 0;
		for (auto& dataStore : *context.dataStores)
		{
			TryInitializedData(dataStore, DataTagConfig.EntityDataStateConfig, EntityDataStateID[indexDataId]);
			indexDataId++;
		}

		if (!IsAllDataValid) return;

		if (!RegisterStateData(*context.dataStores, context.getStateID, context.globalStateCount, context.meshOrientation))
		{
			IsAllDataValid = false;
		}
	}

	/** Runtime copies of the authored state data, one entry per archetype. */
	const TArray<FFluxPrimeRuntimeArchetypeStateData>& GetRuntimeStateData() const { return RuntimeStateData; }

	/** Runtime executor tables, indexed by archetype and then by global state id. */
	const TArray<FFluxPrimeRuntimeDataStateMapping>& GetRuntimeDataStateMachine() const { return RuntimeDataStateMachine; }
};
