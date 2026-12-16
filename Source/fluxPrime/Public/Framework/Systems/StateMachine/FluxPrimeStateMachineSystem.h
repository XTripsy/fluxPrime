#pragma once

#include "CoreMinimal.h"
#include "Containers/ArrayView.h"
#include "fluxPrime.h"
#include "Framework/Data/FluxPrimeIdentityData.h"
#include "Framework/Data/FluxPrimeStateData.h"
#include "Framework/Systems/FluxPrimeSystemInitContext.h"
#include "Framework/Systems/StateMachine/FluxPrimeBaseStateMachineSystem.h"
#include "Framework/Systems/StateMachine/FluxPrimeStateMachineCompile.h"
#include "Framework/Systems/StateMachine/FluxPrimeStateMachineRegistry.h"
#include "Generics/Data/FluxPrimeMeshOrientationConfig.h"
#include "FluxPrimeStateMachineSystem.generated.h"

class UWorld;

/**
 * Borrowed initialization inputs for FFluxPrimeStateMachineSystem.
 * Global state IDs are resolved directly via GlobalStateTags without TFunction lambdas.
 */
struct FLUXPRIME_API FFluxPrimeStateMachineSystemContext
{
	TConstArrayView<FGameplayTag> GlobalStateTags;
	const TArray<FFluxPrimeArchetypeEntityCatalog>* EntityCatalog = nullptr;
	TArray<FFluxPrimeArchetypeDataStore>* DataStores = nullptr;
	const FFluxPrimeMeshOrientationConfig* MeshOrientation = nullptr;
	UWorld* World = nullptr;
};

/**
 * Domain-agnostic state machine runtime system.
 *
 * Compiles per-archetype authored UFluxPrimeStateConfiguration assets into deep-copied runtime
 * storage via FluxPrimeStateMachineCompile, resolves state IDs strictly through GlobalStateTags,
 * and dispatches registered states and transition wrappers from FFluxPrimeStateMachineRegistry.
 */
USTRUCT(BlueprintType)
struct FLUXPRIME_API FFluxPrimeStateMachineSystem : public FFluxPrimeBaseStateMachineSystem
{
	GENERATED_BODY()

public:
	void Initialized(const FFluxPrimeStateMachineSystemContext& Context)
	{
		IsAllDataValid = true;
		EntityDataStateID.Reset();
		// Executors hold pointers into RuntimeStateData; clear both together so failed rebuilds never leave dangling pointers.
		RuntimeDataStateMachine.Reset();
		RuntimeStateData.Reset();

		if (!Context.DataStores)
		{
			UE_LOG(LogFluxPrime, Error,
				TEXT("Core state machine system cannot initialize: DataStores is null."));
			IsAllDataValid = false;
			return;
		}

		if (!Context.EntityCatalog)
		{
			UE_LOG(LogFluxPrime, Error,
				TEXT("Core state machine system cannot initialize: EntityCatalog is null."));
			IsAllDataValid = false;
			return;
		}

		if (Context.DataStores->Num() != Context.EntityCatalog->Num())
		{
			UE_LOG(LogFluxPrime, Error,
				TEXT("Core state machine system cannot initialize: %d data stores do not match %d catalog archetypes."),
				Context.DataStores->Num(), Context.EntityCatalog->Num());
			IsAllDataValid = false;
			return;
		}

		if (Context.GlobalStateTags.IsEmpty())
		{
			UE_LOG(LogFluxPrime, Error,
				TEXT("Core state machine system cannot initialize: GlobalStateTags is empty."));
			IsAllDataValid = false;
			return;
		}

		TArray<const UFluxPrimeStateConfiguration*> ArchetypeStates;
		ArchetypeStates.Reserve(Context.EntityCatalog->Num());
		for (const FFluxPrimeArchetypeEntityCatalog& Entry : *Context.EntityCatalog)
		{
			const UFluxPrimeBaseEntityConfiguration* BaseIdentity = Entry.EntityIdentity;
			ArchetypeStates.Add(BaseIdentity ? BaseIdentity->StateIdentity.Get() : nullptr);
		}

		TArray<TArray<int32>> SlotMappings;
		const FFluxPrimeStateMachineCompileResult CompileResult =
			FluxPrimeStateMachineCompile::CompileArchetypeMappings<FFluxPrimeCompiledArchetypeStateData>(
				ArchetypeStates, Context.GlobalStateTags, RuntimeStateData, SlotMappings);
		if (!CompileResult.bSuccess)
		{
			for (const FFluxPrimeStateMachineCompileError& Error : CompileResult.Errors)
			{
				UE_LOG(LogFluxPrime, Error, TEXT("%s"), *Error.Message);
			}
			IsAllDataValid = false;
			return;
		}

		if (!InitializeStateDataBufferIDs(*Context.DataStores))
		{
			RuntimeStateData.Reset();
			return;
		}

		RegisterCompiledStateData(*Context.DataStores, Context.GlobalStateTags, SlotMappings,
			Context.MeshOrientation, Context.World);
	}

	virtual void InitializeSystem(const FFluxPrimeSystemInitContext& Context) override
	{
		FFluxPrimeStateMachineSystemContext MachineContext;
		MachineContext.GlobalStateTags = Context.GlobalStateTags;
		MachineContext.EntityCatalog = Context.EntityCatalog;
		MachineContext.DataStores = Context.DataStores;
		MachineContext.MeshOrientation = Context.MeshOrientation;
		MachineContext.World = Context.World;
		Initialized(MachineContext);
	}

	/** Runtime copies of each archetype's authored state and transition fragments. */
	const TArray<FFluxPrimeCompiledArchetypeStateData>& GetRuntimeStateData() const { return RuntimeStateData; }

	/** Runtime executor tables indexed by [Archetype][GlobalStateID]. */
	const TArray<FFluxPrimeRuntimeDataStateMapping>& GetRuntimeDataStateMachine() const { return RuntimeDataStateMachine; }

private:
	bool InitializeStateDataBufferIDs(TArray<FFluxPrimeArchetypeDataStore>& DataStores)
	{
		EntityDataStateID.Init(INDEX_NONE, DataStores.Num());

		for (int32 StoreIndex = 0; StoreIndex < DataStores.Num(); ++StoreIndex)
		{
			TryInitializedData(DataStores[StoreIndex], DataTagConfig.EntityDataStateConfig, EntityDataStateID[StoreIndex]);
		}

		return IsAllDataValid;
	}

	void InitializeStateFragment(TArray<FFluxPrimeArchetypeDataStore>& DataStores, int32 ArchetypeIndex,
		int32 TargetState, FInstancedStruct& SourceState, const FFluxPrimeMeshOrientationConfig* MeshOrientation,
		UWorld* World, TConstArrayView<FGameplayTag> GlobalStateTags)
	{
		if (!SourceState.IsValid())
		{
			return;
		}

		const FFluxPrimeRegisteredStateType* Entry =
			FFluxPrimeStateMachineRegistry::Get().FindState(SourceState.GetScriptStruct());
		if (!Entry || !Entry->Execute)
		{
			UE_LOG(LogFluxPrime, Warning,
				TEXT("Core state machine system skipped unregistered state struct '%s' (archetype %d, state id %d)."),
				SourceState.GetScriptStruct() ? *SourceState.GetScriptStruct()->GetName() : TEXT("null"),
				ArchetypeIndex, TargetState);
			return;
		}

		const int32 RegisteredIndex = RegisterStateRuntimeData(Entry->Execute, SourceState, ArchetypeIndex, TargetState);
		if (RegisteredIndex == INDEX_NONE || !Entry->Init)
		{
			return;
		}

		FFluxPrimeStateInitContext StateContext;
		StateContext.DataStores = &DataStores;
		StateContext.MeshOrientation = MeshOrientation;
		StateContext.World = World;
		StateContext.GlobalStateTags = GlobalStateTags;
		Entry->Init(SourceState, StateContext);
	}

	void InitializeTransitionFragment(TArray<FFluxPrimeArchetypeDataStore>& DataStores, int32 ArchetypeIndex,
		int32 TargetState, FInstancedStruct& SourceTransition, TConstArrayView<FGameplayTag> GlobalStateTags)
	{
		if (!SourceTransition.IsValid())
		{
			return;
		}

		const FFluxPrimeRegisteredTransitionWrapperType* Entry =
			FFluxPrimeStateMachineRegistry::Get().FindTransitionWrapper(SourceTransition.GetScriptStruct());
		if (!Entry || !Entry->Execute)
		{
			UE_LOG(LogFluxPrime, Warning,
				TEXT("Core state machine system skipped unregistered transition wrapper '%s' (archetype %d, state id %d)."),
				SourceTransition.GetScriptStruct() ? *SourceTransition.GetScriptStruct()->GetName() : TEXT("null"),
				ArchetypeIndex, TargetState);
			return;
		}

		const int32 RegisteredIndex =
			RegisterTransitionRuntimeData(Entry->Execute, SourceTransition, ArchetypeIndex, TargetState);
		if (RegisteredIndex == INDEX_NONE || !Entry->Init)
		{
			return;
		}

		FFluxPrimeTransitionInitContext TransitionContext;
		TransitionContext.DataStores = &DataStores;
		TransitionContext.GlobalStateTags = GlobalStateTags;
		Entry->Init(SourceTransition, TransitionContext);
	}

	void RegisterCompiledStateData(TArray<FFluxPrimeArchetypeDataStore>& DataStores,
		TConstArrayView<FGameplayTag> GlobalStateTags, const TArray<TArray<int32>>& SlotMappings,
		const FFluxPrimeMeshOrientationConfig* MeshOrientation, UWorld* World)
	{
		const int32 GlobalStateCount = GlobalStateTags.Num();
		const int32 ArchetypeCount = RuntimeStateData.Num();
		RuntimeDataStateMachine.Init(FFluxPrimeRuntimeDataStateMapping(), ArchetypeCount);

		for (int32 ArchetypeIndex = 0; ArchetypeIndex < ArchetypeCount; ++ArchetypeIndex)
		{
			TArray<FFluxPrimeStateDataEditor>& ArchetypeSlots = RuntimeStateData[ArchetypeIndex].StateData;
			const TArray<int32>& MappedStateIds = SlotMappings[ArchetypeIndex];
			RuntimeDataStateMachine[ArchetypeIndex].State.SetNum(GlobalStateCount);
			RuntimeDataStateMachine[ArchetypeIndex].Transition.SetNum(GlobalStateCount);

			for (int32 SlotIndex = 0; SlotIndex < ArchetypeSlots.Num(); ++SlotIndex)
			{
				const int32 TargetState = MappedStateIds[SlotIndex];
				InitializeStateFragment(DataStores, ArchetypeIndex, TargetState, ArchetypeSlots[SlotIndex].State,
					MeshOrientation, World, GlobalStateTags);
				InitializeTransitionFragment(DataStores, ArchetypeIndex, TargetState,
					ArchetypeSlots[SlotIndex].Transition, GlobalStateTags);
			}
		}
	}

	/** Per-archetype deep copies of authored state data. Executors point only into these copies. */
	UPROPERTY()
	TArray<FFluxPrimeCompiledArchetypeStateData> RuntimeStateData;
};
