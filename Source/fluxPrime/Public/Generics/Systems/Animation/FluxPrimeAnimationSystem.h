#pragma once

#include "CoreMinimal.h"
#include "Containers/ArrayView.h"
#include "fluxPrime.h"
#include "Generics/Data/FluxPrimeAnimationData.h"
#include "Generics/Systems/FluxPrimeSpatialGridSystem.h"
#include "Framework/Systems/FluxPrimeBaseSystem.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Generics/Data/FluxPrimeAnimationIdentity.h"
#include "Generics/Systems/Animation/FluxPrimeAnimationNotifyCompile.h"
#include "Framework/Core/FluxPrimeDataStore.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperFloat.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperInt.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "FluxPrimeAnimationSystem.generated.h"

namespace FluxPrimeRelocatorBatch
{
	inline constexpr int32 Begin = MIN_int32 + 1;
	inline constexpr int32 End = MIN_int32 + 2;
}

struct FLUXPRIME_API FFluxPrimePresentationRelocatorStats
{
	int64 RelocatedRowCount = 0;
	int64 MarkRenderStateDirtyCallCount = 0;
	int64 BatchFlushCount = 0;
};

USTRUCT(BlueprintType)
struct FLUXPRIME_API FAnimationSystemDataTagConfig
{
	GENERATED_BODY()

public:
	bool IsValid() const
	{
		return EntityDataIdConfig.EntityDataTag.IsValid()
		   && EntityDataStateConfig.EntityDataTag.IsValid() 
		   && EntityDataAnimStateConfig.EntityDataTag.IsValid() 
		   && EntityDataStartTimeAnimConfig.EntityDataTag.IsValid() 
		   && EntityDataPreviousFrameAnimConfig.EntityDataTag.IsValid() 
		   && EntityDataCellIdConfig.EntityDataTag.IsValid() 
		   && EntityDataTargetLocationConfig.EntityDataTag.IsValid() 
		   && EntityDataRequestAnimationNotifyConfig.EntityDataTag.IsValid();
	}

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataIdConfig;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataStateConfig;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataAnimStateConfig;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataStartTimeAnimConfig;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataPreviousFrameAnimConfig;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataCellIdConfig;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataTargetLocationConfig;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataRequestAnimationNotifyConfig;
};

USTRUCT(BlueprintType)
struct FLUXPRIME_API FFluxPrimeAnimationSystemsContext
{
	GENERATED_BODY()
	
	/** Preferred borrowed tag tables: when GlobalStateTags is non-empty, Initialized compiles with zero TFunction captures. */
	TConstArrayView<FGameplayTag> GlobalStateTags;
	TConstArrayView<FGameplayTag> GlobalNotifyTags;

	FGetStateID getStateID = nullptr;
	FGetNotifyID getNotifyID = nullptr;
	/** Size of the manager's global state table. Per-archetype animation arrays are indexed by it. */
	int32 globalStateCount = 0;
	
	UPROPERTY()
	TObjectPtr<UWorld> world;
	
	TArray<TObjectPtr<UInstancedStaticMeshComponent>>* componentsISMC = nullptr;
	/** One resolved animation asset per archetype, in catalog order. */
	const TArray<TObjectPtr<UFluxPrimeAnimationData>>* resolvedAnimationData = nullptr;
	
	TArray<FFluxPrimeArchetypeDataStore>* dataStores = nullptr;
};

USTRUCT(BlueprintType)
struct FLUXPRIME_API FFluxPrimeAnimationSystem : public FFluxPrimeBaseSystem
{
	GENERATED_BODY()
	
public:
	static constexpr int32 AnimationCustomDataFloatCount = 6;

	virtual EFluxPrimeOrderClass GetOrderClass() const override { return EFluxPrimeOrderClass::Animation; }

	/** Copies presentation only; datastore relocation already preserves playback and notify phase. */
	TFunction<void(int32, int32, int32)> CreatePresentationRelocator() const
	{
		return CreatePresentationRelocator(nullptr);
	}

	/** Overload exposing lightweight relocation/dirty-flush diagnostics and optional stride/dirty callback. */
	TFunction<void(int32, int32, int32)> CreatePresentationRelocator(
		const TSharedPtr<FFluxPrimePresentationRelocatorStats>& ExternalStats,
		TFunction<void(int32)> MarkCustomDataDirty = {},
		int32 MaxRelocatedFloatCount = AnimationCustomDataFloatCount) const
	{
		TSharedRef<FFluxPrimePresentationRelocatorStats> Stats = ExternalStats.IsValid()
			? ExternalStats.ToSharedRef()
			: MakeShared<FFluxPrimePresentationRelocatorStats>();
		LastRelocatorStats = Stats;
		return CreatePresentationRelocator(ComponentsISMC, Stats, MoveTemp(MarkCustomDataDirty), MaxRelocatedFloatCount);
	}

	static TFunction<void(int32, int32, int32)> CreatePresentationRelocator(
		const TArray<TObjectPtr<UInstancedStaticMeshComponent>>* Instances,
		const TSharedRef<FFluxPrimePresentationRelocatorStats>& Stats,
		TFunction<void(int32)> MarkCustomDataDirty = {},
		int32 MaxRelocatedFloatCount = AnimationCustomDataFloatCount)
	{
		struct FRelocatorBatchState
		{
			FRelocatorBatchState(int32 NumArchetypes, const TSharedRef<FFluxPrimePresentationRelocatorStats>& InStats)
				: Stats(InStats)
			{
				DirtyArchetypes.Init(false, NumArchetypes);
			}

			TBitArray<> DirtyArchetypes;
			TSharedRef<FFluxPrimePresentationRelocatorStats> Stats;
			int32 BatchDepth = 0;
		};

		TArray<TWeakObjectPtr<UInstancedStaticMeshComponent>> Components;
		if (Instances)
		{
			Components.Reserve(Instances->Num());
			for (const auto& Component : *Instances)
			{
				Components.Add(Component.Get());
			}
		}

		TSharedRef<FRelocatorBatchState> BatchState = MakeShared<FRelocatorBatchState>(Components.Num(), Stats);
		const int32 RequestedFloatCount = FMath::Max(MaxRelocatedFloatCount, AnimationCustomDataFloatCount);

		// No system/module address survives FInstancedStruct copies or teardown.
		return [Components = MoveTemp(Components), BatchState, MarkCustomDataDirty = MoveTemp(MarkCustomDataDirty), RequestedFloatCount]
			(int32 Archetype, int32 Source, int32 Destination)
		{
			if (Archetype == INDEX_NONE)
			{
				if (Source == FluxPrimeRelocatorBatch::Begin)
				{
					if (BatchState->BatchDepth == 0 && BatchState->DirtyArchetypes.Num() > 0)
					{
						BatchState->DirtyArchetypes.SetRange(0, BatchState->DirtyArchetypes.Num(), false);
					}
					++BatchState->BatchDepth;
				}
				else if (Source == FluxPrimeRelocatorBatch::End)
				{
					if (BatchState->BatchDepth <= 0)
					{
						return;
					}
					--BatchState->BatchDepth;
					if (BatchState->BatchDepth == 0)
					{
						bool bFlushedAny = false;
						for (TConstSetBitIterator<> It(BatchState->DirtyArchetypes); It; ++It)
						{
							bFlushedAny = true;
							const int32 DirtyArchetype = It.GetIndex();
							if (Components.IsValidIndex(DirtyArchetype))
							{
								if (UInstancedStaticMeshComponent* Component = Components[DirtyArchetype].Get())
								{
									Component->MarkRenderStateDirty();
									++BatchState->Stats->MarkRenderStateDirtyCallCount;
								}
							}
						}
						if (bFlushedAny)
						{
							BatchState->DirtyArchetypes.SetRange(0, BatchState->DirtyArchetypes.Num(), false);
						}
						++BatchState->Stats->BatchFlushCount;
					}
				}
				return;
			}

			if (Source == Destination || !Components.IsValidIndex(Archetype)) return;
			UInstancedStaticMeshComponent* Component = Components[Archetype].Get();
			if (!Component || Component->NumCustomDataFloats < AnimationCustomDataFloatCount || Source < 0 || Destination < 0 ||
				Source >= Component->GetInstanceCount() || Destination >= Component->GetInstanceCount()) return;

			const int32 Stride = Component->NumCustomDataFloats;
			const int32 FieldCount = FMath::Min(Stride, RequestedFloatCount);
			if (static_cast<int64>(FMath::Max(Source, Destination)) * Stride + FieldCount > Component->PerInstanceSMCustomData.Num()) return;

			for (int32 Field = 0; Field < FieldCount; ++Field)
			{
				Component->SetCustomDataValue(Destination, Field,
					Component->PerInstanceSMCustomData[Source * Stride + Field], false);
			}

			++BatchState->Stats->RelocatedRowCount;
			if (MarkCustomDataDirty)
			{
				MarkCustomDataDirty(Archetype);
			}
			else if (BatchState->BatchDepth > 0)
			{
				BatchState->DirtyArchetypes[Archetype] = true;
			}
			else
			{
				Component->MarkRenderStateDirty();
				++BatchState->Stats->MarkRenderStateDirtyCallCount;
			}
		};
	}

	/** Diagnostic counters from the most recently created presentation relocator. */
	FFluxPrimePresentationRelocatorStats GetLastRelocatorStats() const
	{
		return LastRelocatorStats.IsValid() ? *LastRelocatorStats : FFluxPrimePresentationRelocatorStats();
	}

	/** Builds per-archetype runtime mappings and notifies directly from global tag views (zero TFunction captures). */
	bool InitializeAnimationMapping(const TArray<TObjectPtr<UFluxPrimeAnimationData>>& resolvedAnimationData,
		TConstArrayView<FGameplayTag> GlobalStateTags,
		TConstArrayView<FGameplayTag> GlobalNotifyTags)
	{
		return InitializeAnimationMappingImpl(
			resolvedAnimationData,
			GlobalStateTags.Num(),
			true,
			[GlobalStateTags](FGameplayTag Tag) -> int32
			{
				return FFluxPrimeGlobalStateTable::FindStateID(GlobalStateTags, Tag);
			},
			[&resolvedAnimationData, GlobalStateTags, GlobalNotifyTags](FFluxPrimeRuntimeAnimationNotifyTable& OutTable)
			{
				return FluxPrimeAnimationNotifyCompile::Compile(
					resolvedAnimationData, GlobalStateTags, GlobalNotifyTags, OutTable);
			});
	}

	/** Convenience overload accepting FFluxPrimeGlobalStateTable and FFluxPrimeGlobalNotifyTable directly. */
	bool InitializeAnimationMapping(const TArray<TObjectPtr<UFluxPrimeAnimationData>>& resolvedAnimationData,
		const FFluxPrimeGlobalStateTable& GlobalStateTable,
		const FFluxPrimeGlobalNotifyTable& GlobalNotifyTable)
	{
		return InitializeAnimationMapping(resolvedAnimationData, GlobalStateTable.View(), GlobalNotifyTable.View());
	}

	/** Builds per-archetype runtime mappings indexed by the manager's global state ids (legacy resolver path). */
	bool InitializeAnimationMapping(const TArray<TObjectPtr<UFluxPrimeAnimationData>>& resolvedAnimationData,
		int32 globalStateCount)
	{
		return InitializeAnimationMappingImpl(
			resolvedAnimationData,
			globalStateCount,
			GetStateID.IsSet(),
			[this](FGameplayTag Tag) -> int32
			{
				return GetStateID(Tag);
			},
			[this, &resolvedAnimationData, globalStateCount](FFluxPrimeRuntimeAnimationNotifyTable& OutTable)
			{
				return FluxPrimeAnimationNotifyCompile::Compile(
					resolvedAnimationData, GetStateID, GetNotifyID, globalStateCount, OutTable);
			});
	}

	const TArray<FFluxPrimeRuntimeAnimationMapping>& GetRuntimeAnimationMapping() const
	{
		return RuntimeAnimationMapping;
	}

	const FFluxPrimeRuntimeAnimationNotifyTable& GetRuntimeNotifyTable() const
	{
		return RuntimeNotifyTable;
	}

	/** Ticks where more than one notify triggered for a single entity (Option A diagnostics). */
	int64 GetNotifyOverlapCount() const
	{
		return NotifyOverlapCount;
	}

	void Initialized(FFluxPrimeAnimationSystemsContext context)
	{
		check(context.world);
		check(context.resolvedAnimationData);
		check(context.dataStores);

		IsAllDataValid = true;
		NotifyOverlapCount = 0;

		int32 countData = context.dataStores->Num();
		EntityDataIdID.Reset();
		EntityDataStateID.Reset();
		EntityDataAnimStateID.Reset();
		EntityDataStartTimeAnimID.Reset();
		EntityDataPreviousFrameAnimID.Reset();
		EntityDataCellIdID.Reset();
		EntityDataTargetLocationID.Reset();
		EntityDataRequestAnimationNotifyID.Reset();
		EntityDataIdID.Init(0, countData);
		EntityDataStateID.Init(0, countData);
		EntityDataAnimStateID.Init(0, countData);
		EntityDataStartTimeAnimID.Init(0, countData);
		EntityDataPreviousFrameAnimID.Init(0, countData);
		EntityDataCellIdID.Init(0, countData);
		EntityDataTargetLocationID.Init(0, countData);
		EntityDataRequestAnimationNotifyID.Init(0, countData);
		
		World = context.world;
		ComponentsISMC = context.componentsISMC;

		const bool bUseTablePath = !context.GlobalStateTags.IsEmpty();
		bool bMappingInitialized = false;
		if (bUseTablePath)
		{
			GetStateID.Reset();
			GetNotifyID.Reset();
			bMappingInitialized = InitializeAnimationMapping(
				*context.resolvedAnimationData,
				context.GlobalStateTags,
				context.GlobalNotifyTags);
		}
		else if (context.getStateID.IsSet())
		{
			GetStateID = context.getStateID;
			GetNotifyID = context.getNotifyID;
			bMappingInitialized = InitializeAnimationMapping(*context.resolvedAnimationData, context.globalStateCount);
		}
		else
		{
			GetStateID.Reset();
			GetNotifyID.Reset();
			bMappingInitialized = InitializeAnimationMapping(
				*context.resolvedAnimationData,
				context.GlobalStateTags,
				context.GlobalNotifyTags);
		}

		if (!bMappingInitialized)
		{
			IsAllDataValid = false;
			return;
		}
		
		SpatialGridSystem.Initialized(*context.dataStores);
		
		int32 indexDataId = 0;
		for (auto& dataStore : *context.dataStores)
		{
			TryInitializedData(dataStore, DataTagConfig.EntityDataIdConfig, EntityDataIdID[indexDataId]);
			TryInitializedData(dataStore, DataTagConfig.EntityDataStateConfig, EntityDataStateID[indexDataId]);
			TryInitializedData(dataStore, DataTagConfig.EntityDataAnimStateConfig, EntityDataAnimStateID[indexDataId]);
			TryInitializedData(dataStore, DataTagConfig.EntityDataStartTimeAnimConfig, EntityDataStartTimeAnimID[indexDataId]);
			TryInitializedData(dataStore, DataTagConfig.EntityDataPreviousFrameAnimConfig, EntityDataPreviousFrameAnimID[indexDataId]);
			TryInitializedData(dataStore, DataTagConfig.EntityDataCellIdConfig, EntityDataCellIdID[indexDataId]);
			TryInitializedData(dataStore, DataTagConfig.EntityDataTargetLocationConfig, EntityDataTargetLocationID[indexDataId]);
			TryInitializedData(dataStore, DataTagConfig.EntityDataRequestAnimationNotifyConfig, EntityDataRequestAnimationNotifyID[indexDataId]);
			indexDataId++;
		}
	}
	
	virtual void ExecuteSystem(float deltaTime, TArray<FFluxPrimeArchetypeDataStore>& dataStores) override
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(FluxPrime_Animation_Systems_Update);
		
		if (!IsAllDataValid)
		{
			UE_LOG(LogFluxPrime, Verbose, TEXT("ANIMATION SYSTEM :: data invalid; system skipped"));
			return;
		}
		
		SpatialGridSystem.UpdateCellIds(dataStores);
		
		float realTime = World->GetTimeSeconds();

		int8 indexDataID = 0;
		for (auto& dataStore : dataStores)
		{
			FFluxPrimeWrapperInt16* entityDataId = reinterpret_cast<FFluxPrimeWrapperInt16*>(dataStore.GetRawBufferData(EntityDataIdID[indexDataID]));
			FFluxPrimeWrapperInt8* entityDataState = reinterpret_cast<FFluxPrimeWrapperInt8*>(dataStore.GetRawBufferData(EntityDataStateID[indexDataID]));
			FFluxPrimeWrapperInt8* entityDataAnimState = reinterpret_cast<FFluxPrimeWrapperInt8*>(dataStore.GetRawBufferData(EntityDataAnimStateID[indexDataID]));
			FFluxPrimeWrapperFloat* entityDataStartTimeAnim = reinterpret_cast<FFluxPrimeWrapperFloat*>(dataStore.GetRawBufferData(EntityDataStartTimeAnimID[indexDataID]));
			FFluxPrimeWrapperFloat* entityDataPreviousFrameAnim = reinterpret_cast<FFluxPrimeWrapperFloat*>(dataStore.GetRawBufferData(EntityDataPreviousFrameAnimID[indexDataID]));
			FFluxPrimeWrapperInt32* entityDataCellId = reinterpret_cast<FFluxPrimeWrapperInt32*>(dataStore.GetRawBufferData(EntityDataCellIdID[indexDataID]));
			FVector* entityDataTargetLocation = reinterpret_cast<FVector*>(dataStore.GetRawBufferData(EntityDataTargetLocationID[indexDataID]));
			FFluxPrimeWrapperInt32* entityDataRequestAnimationNotify = reinterpret_cast<FFluxPrimeWrapperInt32*>(dataStore.GetRawBufferData(EntityDataRequestAnimationNotifyID[indexDataID]));
			
			check(entityDataId);
			check(entityDataState);
			check(entityDataAnimState);
			check(entityDataStartTimeAnim);
			check(entityDataPreviousFrameAnim);
			check(entityDataCellId);
			check(entityDataTargetLocation);
			check(entityDataRequestAnimationNotify);

			for (int16 i = 0; i < dataStore.GetActiveEntityCount(); ++i)
			{
				const int8 state = entityDataState[i].ValueInt8;
				const int8 animationState = entityDataAnimState[i].ValueInt8;
				if (!IsValidAnimationState(indexDataID, state) || !IsValidAnimationState(indexDataID, animationState)) continue;

				UpdateAnimation(i, indexDataID, entityDataState[i].ValueInt8,  entityDataAnimState[i].ValueInt8, 
					entityDataStartTimeAnim[i].ValueFloat, entityDataPreviousFrameAnim[i].ValueFloat, realTime);
				
				int32 targetCellId = SpatialGridSystem.GetSpatialGridSystemsCellID(entityDataTargetLocation[i]);
				
				if (entityDataCellId[i].ValueInt32 != targetCellId && !RuntimeAnimationMapping[indexDataID].AnimationForceNotify[entityDataState[i].ValueInt8]) continue;
			
				PlayAnimation(entityDataAnimState[i].ValueInt8, entityDataStartTimeAnim[i].ValueFloat, indexDataID,
					entityDataPreviousFrameAnim[i].ValueFloat, entityDataRequestAnimationNotify[i].ValueInt32, realTime);
			}
			
			indexDataID++;
		}
	}
	
private:
	template<typename TResolveStateID, typename TCompileNotifies>
	bool InitializeAnimationMappingImpl(
		const TArray<TObjectPtr<UFluxPrimeAnimationData>>& resolvedAnimationData,
		int32 globalStateCount,
		bool bHasStateResolver,
		TResolveStateID&& ResolveStateID,
		TCompileNotifies&& CompileNotifies)
	{
		const int32 countCatalog = resolvedAnimationData.Num();

		if (globalStateCount <= 0)
		{
			UE_LOG(LogFluxPrime, Error,
				TEXT("Animation system cannot initialize: the global state table is empty."));
			return false;
		}

		if (globalStateCount > FluxPrimeMaxGlobalStateCount)
		{
			UE_LOG(LogFluxPrime, Error,
				TEXT("Animation system cannot initialize: global state count %d exceeds the int8 runtime carrier ")
				TEXT("limit of %d."),
				globalStateCount, FluxPrimeMaxGlobalStateCount);
			return false;
		}

		RuntimeAnimationMapping.Init(FFluxPrimeRuntimeAnimationMapping(), countCatalog);

		for (int i = 0; i < countCatalog; ++i)
		{
			UFluxPrimeAnimationData* dataAnim = resolvedAnimationData[i];
			if (!dataAnim)
			{
				UE_LOG(LogFluxPrime, Error,
					TEXT("Animation system cannot initialize archetype %d: no animation asset is resolved."), i);
				return false;
			}

			FFluxPrimeRuntimeAnimationMapping& mapping = RuntimeAnimationMapping[i];

			mapping.AnimationStart.Init(0, globalStateCount);
			mapping.AnimationEnd.Init(0, globalStateCount);
			mapping.AnimationForceNotify.Init(false, globalStateCount);
			mapping.AnimationStateValid.Init(false, globalStateCount);

			for (const FFluxPrimeAnimationDefinition& pair : dataAnim->DataAnimations)
			{
				if (!bHasStateResolver)
				{
					UE_LOG(LogFluxPrime, Error,
						TEXT("Animation system cannot initialize archetype %d: no state-id resolver is bound."), i);
					return false;
				}

				const int32 index = ResolveStateID(pair.StateTag);
				if (index == INDEX_NONE || index < 0 || index >= globalStateCount)
				{
					UE_LOG(LogFluxPrime, Error,
						TEXT("Animation system cannot initialize archetype %d: state tag '%s' is not registered ")
						TEXT("in the global state table (count %d)."),
						i, *pair.StateTag.ToString(), globalStateCount);
					return false;
				}

				if (pair.AnimationStartFrame < 0 || pair.AnimationEndFrame < pair.AnimationStartFrame)
				{
					UE_LOG(LogFluxPrime, Error,
						TEXT("Animation system cannot initialize archetype %d: state '%s' has invalid frames %d-%d."),
						i, *pair.StateTag.ToString(), pair.AnimationStartFrame, pair.AnimationEndFrame);
					return false;
				}

				mapping.AnimationStart[index] = pair.AnimationStartFrame;
				mapping.AnimationEnd[index] = pair.AnimationEndFrame;
				mapping.AnimationForceNotify[index] = pair.AnimationForceNotify;
				mapping.AnimationStateValid[index] = true;
			}
		}

		const FFluxPrimeAnimationNotifyCompileResult CompileResult = CompileNotifies(RuntimeNotifyTable);

		for (const FFluxPrimeAnimationNotifyCompileError& Error : CompileResult.Errors)
		{
			UE_LOG(LogFluxPrime, Error, TEXT("Animation system cannot initialize notifies: %s"), *Error.Message);
		}

		if (!CompileResult.bSuccess)
		{
			return false;
		}

		return countCatalog > 0;
	}

	bool IsValidAnimationState(int32 type, int32 state) const
	{
		return RuntimeAnimationMapping.IsValidIndex(type) &&
			RuntimeAnimationMapping[type].AnimationStart.IsValidIndex(state) &&
			RuntimeAnimationMapping[type].AnimationStateValid.IsValidIndex(state) &&
			RuntimeAnimationMapping[type].AnimationStateValid[state] &&
			RuntimeNotifyTable.IsValid(type, state);
	}

	bool IsNotifyTriggered(float PrevFrame, float CurrentFrame, float NotifyFrame)
	{
		if (PrevFrame < 0.0f) return false;
		
		if (CurrentFrame >= PrevFrame)
		{
			return NotifyFrame > PrevFrame && NotifyFrame <= CurrentFrame;
		}

		return NotifyFrame > PrevFrame || NotifyFrame <= CurrentFrame;
	}
	
	void PlayAnimation(int8& animationState, float& startTimeAnimation, 
		int8& crowdType, float& previousFrameAnimation, int32& requestAnimationNotify, float realTime)
	{
#if defined(FLUXPRIME_VERBOSE_TRACE) && FLUXPRIME_VERBOSE_TRACE
		TRACE_CPUPROFILER_EVENT_SCOPE(FluxPrime_Animation_Systems_PlayAnimation);
#endif
		
		if (!IsValidAnimationState(crowdType, animationState)) return;

		float startFrame = RuntimeAnimationMapping[crowdType].AnimationStart[animationState];
		float endFrame = RuntimeAnimationMapping[crowdType].AnimationEnd[animationState];
		
		float localAnimTime = realTime - startTimeAnimation;
		float realTimeFrames = localAnimTime * SourceFrameRate;
		float reminder = FMath::Fmod(realTimeFrames, (endFrame - startFrame) + 1.0f);
		float current = startFrame + reminder;
		
		const FFluxPrimeRuntimeNotifyRange& Range = RuntimeNotifyTable.GetRange(crowdType, animationState);
		if (Range.Count > 0) PlayAnimationNotify(Range, requestAnimationNotify, current, previousFrameAnimation);
		previousFrameAnimation = current;
	}

	void PlayAnimationNotify(const FFluxPrimeRuntimeNotifyRange& Range, int32& requestAnimationNotify,
		float currentFrame, float previousFrame)
	{
#if defined(FLUXPRIME_VERBOSE_TRACE) && FLUXPRIME_VERBOSE_TRACE
		TRACE_CPUPROFILER_EVENT_SCOPE(FluxPrime_Animation_Systems_PlayNotifyAnimation);
#endif

		const bool bWrapped = currentFrame < previousFrame;
		const int32 EndIndex = Range.Start + Range.Count;
		int32 TriggeredThisTick = 0;

		for (int32 i = Range.Start; i < EndIndex; ++i)
		{
			const FFluxPrimeRuntimeAnimationNotify& Notify = RuntimeNotifyTable.FlatNotifies[i];
			const float NotifyFrame = static_cast<float>(Notify.AnimationNotifyFrame);

			// The slice is sorted by frame, so a non-wrapping tick can stop early.
			if (!bWrapped && NotifyFrame > currentFrame) break;
			if (!IsNotifyTriggered(previousFrame, currentFrame, NotifyFrame)) continue;

			requestAnimationNotify = Notify.AnimationNotifyID;
			++TriggeredThisTick;
		}

		if (TriggeredThisTick > 1)
		{
			++NotifyOverlapCount;
		}
	}
	
	void UpdateAnimation(int16& instanceIndexEntity, int8& type, int8& state, 
		int8& animationState, float& startTimeAnimation, float& previousFrameAnimation, float realTime)
	{
#if defined(FLUXPRIME_VERBOSE_TRACE) && FLUXPRIME_VERBOSE_TRACE
		TRACE_CPUPROFILER_EVENT_SCOPE(FluxPrime_Animation_Systems_UpdateAnimation);
#endif
		
		if (!IsValidAnimationState(type, animationState) || !IsValidAnimationState(type, state)) return;

		if (animationState != state)
		{
			// previous
			uint8 indexAnimation = animationState;
			uint16 previousStartFrame = RuntimeAnimationMapping[type].AnimationStart[indexAnimation];
			uint16 previousEndFrame = RuntimeAnimationMapping[type].AnimationEnd[indexAnimation];
			const float previousTime = startTimeAnimation;
			
			// change current state
			animationState = state;
			
			// current
			indexAnimation = animationState;
			uint16 currentStartFrame = RuntimeAnimationMapping[type].AnimationStart[indexAnimation];
			uint16 currentEndFrame = RuntimeAnimationMapping[type].AnimationEnd[indexAnimation];
			
			SwitchAnimation(instanceIndexEntity, type, currentStartFrame, currentEndFrame, previousStartFrame, previousEndFrame, previousTime, realTime);
			
			// update start time
			startTimeAnimation = realTime;
			previousFrameAnimation = -1.0f;
		}
	}
	
	void SwitchAnimation(uint16 instanceIndexEntity, int8 type, uint16 currentStartFrame, uint16 currentEndFrame, uint16 previousStartFrame, uint16 previousEndFrame, float previousStartTime, float realTime)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(FluxPrime_Animation_Systems_Switch);
		
		if (!ComponentsISMC || !ComponentsISMC->IsValidIndex(type) || !(*ComponentsISMC)[type]) return;
	
		// previous
		(*ComponentsISMC)[type]->SetCustomDataValue(
			instanceIndexEntity,
			0,
			previousStartTime,
			false
			);
	
		(*ComponentsISMC)[type]->SetCustomDataValue(
			instanceIndexEntity,
			1,
			previousStartFrame,
			false
			);
	
		(*ComponentsISMC)[type]->SetCustomDataValue(
			instanceIndexEntity,
			2,
			previousEndFrame,
			false
			);
		
		// current
		(*ComponentsISMC)[type]->SetCustomDataValue(
			instanceIndexEntity,
			3,
			realTime,
			false
			);
	
		(*ComponentsISMC)[type]->SetCustomDataValue(
			instanceIndexEntity,
			4,
			currentStartFrame,
			false
			);
	
		(*ComponentsISMC)[type]->SetCustomDataValue(
			instanceIndexEntity,
			5,
			currentEndFrame,
			false
			);
	}

	FGetStateID GetStateID;
	FGetNotifyID GetNotifyID;
	
	TArray<TObjectPtr<UInstancedStaticMeshComponent>>* ComponentsISMC = nullptr;
	
	UPROPERTY()
	TArray<FFluxPrimeRuntimeAnimationMapping> RuntimeAnimationMapping;

	/** Compiled notify table. Transient: rebuilt on every Initialized, never saved. */
	UPROPERTY(Transient)
	FFluxPrimeRuntimeAnimationNotifyTable RuntimeNotifyTable;

	/** Option A observability: ticks where more than one notify triggered for one entity. */
	UPROPERTY(Transient)
	int64 NotifyOverlapCount = 0;

	UPROPERTY()
	TObjectPtr<UWorld> World;
	
	UPROPERTY(EditAnywhere)
	FFluxPrimeSpatialGridSystem SpatialGridSystem = FFluxPrimeSpatialGridSystem();
	
	UPROPERTY(EditAnywhere)
	FAnimationSystemDataTagConfig DataTagConfig;

	UPROPERTY(EditAnywhere, Category = "Animation", meta = (ClampMin = "0.001"))
	float SourceFrameRate = 30.0f;
	
	TArray<int16> EntityDataIdID, EntityDataStateID, EntityDataAnimStateID, EntityDataStartTimeAnimID, EntityDataPreviousFrameAnimID, EntityDataCellIdID, EntityDataTargetLocationID, EntityDataRequestAnimationNotifyID;

	mutable TSharedPtr<FFluxPrimePresentationRelocatorStats> LastRelocatorStats;
};