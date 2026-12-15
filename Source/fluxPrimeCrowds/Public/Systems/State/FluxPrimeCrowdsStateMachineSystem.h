#pragma once

#include "CoreMinimal.h"
#include "Containers/ArrayView.h"
#include "Framework/Data/FluxPrimeIdentityData.h"
#include "Framework/Data/FluxPrimeStateData.h"
#include "Framework/Systems/StateMachine/FluxPrimeBaseStateMachineSystem.h"
#include "Framework/Systems/StateMachine/FluxPrimeStateMachineCompile.h"
#include "Framework/Systems/StateMachine/FluxPrimeStateMachineRegistry.h"
#include "Generics/Data/FluxPrimeMeshOrientationConfig.h"
#include "FluxPrimeCrowdsStateMachineSystem.generated.h"

class UWorld;

USTRUCT()
struct FLUXPRIMECROWDS_API FFluxPrimeCrowdsStateMachineSystemContext
{
	GENERATED_BODY()
	
	/** Preferred borrowed state tag table (index == runtime int8 state ID). */
	TConstArrayView<FGameplayTag> GlobalStateTags;

	FGetStateID getStateID = nullptr;
	/** Size of the manager's global state table. Executor arrays are indexed by it (inferred from GlobalStateTags when non-empty). */
	int32 globalStateCount = 0;
	TArray<FFluxPrimeArchetypeEntityCatalog>* entityCatalog = nullptr;
	TArray<FFluxPrimeArchetypeDataStore>* dataStores = nullptr;
	/** Shared mesh yaw source. States fall back to the config default when null. */
	const FFluxPrimeMeshOrientationConfig* meshOrientation = nullptr;

	UPROPERTY()
	TObjectPtr<UWorld> world = nullptr;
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
	
public:
	void Initialized(FFluxPrimeCrowdsStateMachineSystemContext context)
	{
		check(context.entityCatalog);
		check(context.dataStores);

		IsAllDataValid = true;
		EntityDataStateID.Reset();
		// Executors point into RuntimeStateData; drop both together so a failed rebuild cannot leave stale pointers.
		RuntimeDataStateMachine.Reset();
		RuntimeStateData.Reset();

		if (!context.GlobalStateTags.IsEmpty())
		{
			TArray<const UFluxPrimeStateConfiguration*> ArchetypeStates;
			ArchetypeStates.Reserve(context.entityCatalog->Num());
			for (const FFluxPrimeArchetypeEntityCatalog& Entry : *context.entityCatalog)
			{
				const UFluxPrimeBaseEntityConfiguration* BaseIdentity = Entry.EntityIdentity;
				ArchetypeStates.Add(BaseIdentity ? BaseIdentity->StateIdentity.Get() : nullptr);
			}

			TArray<TArray<int32>> SlotMappings;
			const FFluxPrimeStateMachineCompileResult CompileResult =
				FluxPrimeStateMachineCompile::CompileArchetypeMappings<FFluxPrimeRuntimeArchetypeStateData>(
					ArchetypeStates, context.GlobalStateTags, RuntimeStateData, SlotMappings);
			if (!CompileResult.bSuccess)
			{
				for (const FFluxPrimeStateMachineCompileError& Error : CompileResult.Errors)
				{
					UE_LOG(LogFluxPrime, Error, TEXT("%s"), *Error.Message);
				}
				IsAllDataValid = false;
				return;
			}

			if (context.dataStores->Num() != context.entityCatalog->Num())
			{
				UE_LOG(LogFluxPrime, Warning,
					TEXT("State machine system cannot initialize: %d data stores do not match %d catalog archetypes; ")
					TEXT("state ids and runtime executors would be indexed inconsistently."),
					context.dataStores->Num(), context.entityCatalog->Num());
				RuntimeStateData.Reset();
				IsAllDataValid = false;
				return;
			}

			if (!InitializeStateDataBufferIDs(*context.dataStores))
			{
				RuntimeStateData.Reset();
				return;
			}

			RegisterCompiledStateData(*context.dataStores, context.GlobalStateTags, SlotMappings,
				context.meshOrientation, context.world);
			return;
		}

		if (!context.getStateID)
		{
			UE_LOG(LogFluxPrime, Error,
				TEXT("State machine system cannot register states: the global state table is empty."));
			IsAllDataValid = false;
			return;
		}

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
			RuntimeStateData.Reset();
			IsAllDataValid = false;
			return;
		}

		if (!InitializeStateDataBufferIDs(*context.dataStores))
		{
			RuntimeStateData.Reset();
			return;
		}

		if (!RegisterStateDataLegacy(*context.dataStores, context.getStateID, context.globalStateCount,
			context.meshOrientation, context.world))
		{
			IsAllDataValid = false;
		}
	}

	/** Runtime copies of the authored state data, one entry per archetype. */
	const TArray<FFluxPrimeRuntimeArchetypeStateData>& GetRuntimeStateData() const { return RuntimeStateData; }

	/** Runtime executor tables, indexed by archetype and then by global state id. */
	const TArray<FFluxPrimeRuntimeDataStateMapping>& GetRuntimeDataStateMachine() const { return RuntimeDataStateMachine; }

private:
	bool InitializeStateDataBufferIDs(TArray<FFluxPrimeArchetypeDataStore>& dataStores)
	{
		EntityDataStateID.Init(INDEX_NONE, dataStores.Num());

		int32 indexDataId = 0;
		for (auto& dataStore : dataStores)
		{
			TryInitializedData(dataStore, DataTagConfig.EntityDataStateConfig, EntityDataStateID[indexDataId]);
			indexDataId++;
		}

		return IsAllDataValid;
	}

	void InitializedStateData(TArray<FFluxPrimeArchetypeDataStore>& dataStores, int32 indexData, int32 targetState,
		FInstancedStruct& sourceState, const FFluxPrimeMeshOrientationConfig* meshOrientation, UWorld* world,
		TConstArrayView<FGameplayTag> GlobalStateTags)
	{
		if (!sourceState.IsValid()) return;

		FFluxPrimeStateInitContext Context;
		Context.DataStores = &dataStores;
		Context.MeshOrientation = meshOrientation;
		Context.World = world;
		Context.GlobalStateTags = GlobalStateTags;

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
		FInstancedStruct& sourceTransition, TConstArrayView<FGameplayTag> GlobalStateTags, const FGetStateID& getStateID)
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
		Context.GlobalStateTags = GlobalStateTags;
		if (GlobalStateTags.IsEmpty())
		{
			Context.GetStateID = getStateID;
		}
		Entry->Init(sourceTransition, Context);
	}

	void RegisterCompiledStateData(TArray<FFluxPrimeArchetypeDataStore>& dataStores,
		TConstArrayView<FGameplayTag> GlobalStateTags, const TArray<TArray<int32>>& SlotMappings,
		const FFluxPrimeMeshOrientationConfig* meshOrientation, UWorld* world)
	{
		const int32 globalStateCount = GlobalStateTags.Num();
		const int32 entityCatalogCount = RuntimeStateData.Num();
		RuntimeDataStateMachine.Init(FFluxPrimeRuntimeDataStateMapping(), entityCatalogCount);

		for (int32 indexCatalog = 0; indexCatalog < entityCatalogCount; ++indexCatalog)
		{
			TArray<FFluxPrimeStateDataEditor>& tempData = RuntimeStateData[indexCatalog].StateData;
			const TArray<int32>& archetypeSlots = SlotMappings[indexCatalog];
			RuntimeDataStateMachine[indexCatalog].State.SetNum(globalStateCount);
			RuntimeDataStateMachine[indexCatalog].Transition.SetNum(globalStateCount);

			for (int32 slotIndex = 0; slotIndex < tempData.Num(); ++slotIndex)
			{
				const int32 targetState = archetypeSlots[slotIndex];
				InitializedStateData(dataStores, indexCatalog, targetState, tempData[slotIndex].State,
					meshOrientation, world, GlobalStateTags);
				InitializedTransitionData(dataStores, indexCatalog, targetState, tempData[slotIndex].Transition,
					GlobalStateTags, FGetStateID());
			}
		}
	}
	
	bool RegisterStateDataLegacy(TArray<FFluxPrimeArchetypeDataStore>& dataStores, const FGetStateID& getStateID,
		int32 globalStateCount, const FFluxPrimeMeshOrientationConfig* meshOrientation, UWorld* world)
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
				if (targetState == INDEX_NONE || targetState < 0 || targetState >= globalStateCount)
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

				InitializedStateData(dataStores, indexCatalog, targetState, pair.State, meshOrientation, world,
					TConstArrayView<FGameplayTag>());
				InitializedTransitionData(dataStores, indexCatalog, targetState, pair.Transition,
					TConstArrayView<FGameplayTag>(), getStateID);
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

	/** Per-archetype deep copies of the asset's state data. Executors point only into these copies. */
	UPROPERTY()
	TArray<FFluxPrimeRuntimeArchetypeStateData> RuntimeStateData;
};
