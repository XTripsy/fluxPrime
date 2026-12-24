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

/**
 * Local client correction, separate from the active blend source. ClipIndex is the presence flag.
 * LocalStartSeconds is the client arrival time minus the sampled phase, in game seconds.
 */
USTRUCT()
struct FLUXPRIME_API FFluxPrimePendingAnimationSample
{
	GENERATED_BODY()

	int32 ClipIndex = INDEX_NONE;
	uint32 RestartSerial = 0;
	float LocalStartSeconds = 0.0f;
};

static_assert(sizeof(FFluxPrimePendingAnimationSample) == 12,
	"FFluxPrimePendingAnimationSample must stay tightly packed at 12 bytes.");

struct FLUXPRIME_API FFluxPrimeAnimationRowIDs
{
	bool HasActiveClipIndex() const { return ActiveClipIndex != INDEX_NONE; }
	bool HasCycle() const { return Cycle != INDEX_NONE; }
	bool HasReplicatedPlayback() const
	{
		return ActiveClipIndex != INDEX_NONE
			&& Cycle != INDEX_NONE
			&& RestartSerial != INDEX_NONE
			&& PendingSample != INDEX_NONE;
	}

	int16 ActiveClipIndex = INDEX_NONE;
	int16 RestartSerial = INDEX_NONE;
	int16 Cycle = INDEX_NONE;
	int16 PendingSample = INDEX_NONE;
};

/**
 * Neutral tiered animation playback row bindings (typically under fluxPrime.Data.Animation.*):
 * - Profile A (4 B/row):  ActiveClipIndex (FFluxPrimeWrapperInt32)
 * - Profile B (8 B/row):  ActiveClipIndex + Cycle (FFluxPrimeWrapperUint32)
 * - Profile C (24 B/row): ActiveClipIndex + Cycle + RestartSerial (FFluxPrimeWrapperUint32)
 *                         + PendingSample (FFluxPrimePendingAnimationSample, all AvailableOnLocalClient)
 * Partial unrecognized combinations fail closed.
 */
USTRUCT(BlueprintType)
struct FLUXPRIME_API FFluxPrimeAnimationRowConfig
{
	GENERATED_BODY()

public:
	FFluxPrimeAnimationRowConfig()
	{
		ActiveClipIndex.ExpectedStructType = FFluxPrimeWrapperInt32::StaticStruct();
		RestartSerial.ExpectedStructType = FFluxPrimeWrapperUint32::StaticStruct();
		Cycle.ExpectedStructType = FFluxPrimeWrapperUint32::StaticStruct();
		PendingSample.ExpectedStructType = FFluxPrimePendingAnimationSample::StaticStruct();
	}

	bool HasActiveClipIndex() const { return ActiveClipIndex.EntityDataTag.IsValid(); }
	bool HasCycle() const { return Cycle.EntityDataTag.IsValid(); }
	bool HasRestartSerial() const { return RestartSerial.EntityDataTag.IsValid(); }
	bool HasPendingSample() const { return PendingSample.EntityDataTag.IsValid(); }

	bool IsProfileA() const
	{
		return HasActiveClipIndex() && !HasCycle() && !HasRestartSerial() && !HasPendingSample();
	}

	bool IsProfileB() const
	{
		return HasActiveClipIndex() && HasCycle() && !HasRestartSerial() && !HasPendingSample();
	}

	bool IsProfileC() const
	{
		return HasActiveClipIndex() && HasCycle() && HasRestartSerial() && HasPendingSample();
	}

	bool IsValid() const
	{
		const bool bHasClip = HasActiveClipIndex();
		const bool bHasCycle = HasCycle();
		const bool bHasSerial = HasRestartSerial();
		const bool bHasPending = HasPendingSample();

		// Only exact Profiles A, B, or C are permitted; partial combos fail closed.
		if (!bHasClip)
		{
			return false;
		}
		if (bHasSerial != bHasPending)
		{
			return false;
		}
		if (bHasSerial && !bHasCycle)
		{
			return false;
		}

		if (ActiveClipIndex.ExpectedStructType != FFluxPrimeWrapperInt32::StaticStruct())
		{
			return false;
		}
		if (bHasCycle && Cycle.ExpectedStructType != FFluxPrimeWrapperUint32::StaticStruct())
		{
			return false;
		}
		if (bHasSerial && RestartSerial.ExpectedStructType != FFluxPrimeWrapperUint32::StaticStruct())
		{
			return false;
		}
		if (bHasPending && PendingSample.ExpectedStructType != FFluxPrimePendingAnimationSample::StaticStruct())
		{
			return false;
		}

		// All bound tags must be pairwise distinct.
		TArray<FGameplayTag, TInlineAllocator<4>> BoundTags;
		BoundTags.Add(ActiveClipIndex.EntityDataTag);
		if (bHasCycle)
		{
			if (BoundTags.Contains(Cycle.EntityDataTag)) return false;
			BoundTags.Add(Cycle.EntityDataTag);
		}
		if (bHasSerial)
		{
			if (BoundTags.Contains(RestartSerial.EntityDataTag)) return false;
			BoundTags.Add(RestartSerial.EntityDataTag);
		}
		if (bHasPending)
		{
			if (BoundTags.Contains(PendingSample.EntityDataTag)) return false;
			BoundTags.Add(PendingSample.EntityDataTag);
		}

		return true;
	}

	/**
	 * Resolves bound playback columns atomically before any buffer is read.
	 * When Schema is supplied, Profile C requires every bound column to have AvailableOnLocalClient == true.
	 */
	bool Resolve(const FFluxPrimeArchetypeDataStore& Store, int32 Archetype, FFluxPrimeAnimationRowIDs& Out,
		const UFluxPrimeDataStoreConfiguration* Schema = nullptr) const
	{
		Out = {};
		if (!IsValid())
		{
			UE_LOG(LogFluxPrime, Error,
				TEXT("Animation archetype %d requires a valid tiered playback profile (A: ActiveClipIndex, B: +Cycle, C: +RestartSerial+PendingSample) with distinct tags and matching wrapper types."),
				Archetype);
			return false;
		}

		const int32 PoolSize = Store.GetTotalEntityCount();
		const int32 ActiveCount = Store.GetActiveEntityCount();
		if (PoolSize <= 0 || PoolSize > MAX_int16 || ActiveCount < 0 || ActiveCount > PoolSize)
		{
			UE_LOG(LogFluxPrime, Error,
				TEXT("Animation archetype %d has invalid row counts (active %d, pool %d)."),
				Archetype, ActiveCount, PoolSize);
			return false;
		}

		const bool bRequireClientSchema = Schema != nullptr && IsProfileC();
		const auto Bind = [&](const FFluxPrimeDataConfig& Field, int16& ID) -> bool
		{
			const FGameplayTag Tag = Field.EntityDataTag;
			if (bRequireClientSchema && !Schema->DataConfigEditors.ContainsByPredicate(
				[Tag](const FFluxPrimeDataConfigEditor& Entry)
				{
					return Entry.DataTag == Tag && Entry.AvailableOnLocalClient;
				}))
			{
				UE_LOG(LogFluxPrime, Error,
					TEXT("Animation archetype %d tag '%s' is missing AvailableOnLocalClient in the datastore schema for Profile C."),
					Archetype, *Tag.ToString());
				return false;
			}

			const int32 RawDataID = Store.GetDataID(Tag);
			if (RawDataID == INDEX_NONE || RawDataID > MAX_int16 || !Store.TryResolveTag(Tag, Field.ExpectedStructType, ID))
			{
				UE_LOG(LogFluxPrime, Error,
					TEXT("Animation archetype %d cannot bind tag '%s' as %s."),
					Archetype, *Tag.ToString(),
					Field.ExpectedStructType ? *Field.ExpectedStructType->GetName() : TEXT("null"));
				return false;
			}

			if (Store.GetElementCount(ID) != PoolSize)
			{
				UE_LOG(LogFluxPrime, Error,
					TEXT("Animation archetype %d tag '%s' has %d rows, expected pool size %d."),
					Archetype, *Tag.ToString(), Store.GetElementCount(ID), PoolSize);
				return false;
			}
			return true;
		};

		FFluxPrimeAnimationRowIDs IDs;
		if (!Bind(ActiveClipIndex, IDs.ActiveClipIndex))
		{
			return false;
		}
		if (HasCycle() && !Bind(Cycle, IDs.Cycle))
		{
			return false;
		}
		if (HasRestartSerial() && !Bind(RestartSerial, IDs.RestartSerial))
		{
			return false;
		}
		if (HasPendingSample() && !Bind(PendingSample, IDs.PendingSample))
		{
			return false;
		}

		Out = IDs;
		return true;
	}

	/** Explicitly initializes bound playback rows across [0, TotalEntityCount) because wrapper structs are uninitialized. */
	static void InitializePoolRows(FFluxPrimeArchetypeDataStore& Store, const FFluxPrimeAnimationRowIDs& RowIDs)
	{
		const int32 PoolCount = Store.GetTotalEntityCount();
		if (RowIDs.ActiveClipIndex != INDEX_NONE)
		{
			FFluxPrimeWrapperInt32* Clips = reinterpret_cast<FFluxPrimeWrapperInt32*>(Store.GetRawBufferData(RowIDs.ActiveClipIndex));
			for (int32 Row = 0; Row < PoolCount; ++Row)
			{
				Clips[Row].ValueInt32 = INDEX_NONE;
			}
		}
		if (RowIDs.Cycle != INDEX_NONE)
		{
			FFluxPrimeWrapperUint32* Cycles = reinterpret_cast<FFluxPrimeWrapperUint32*>(Store.GetRawBufferData(RowIDs.Cycle));
			for (int32 Row = 0; Row < PoolCount; ++Row)
			{
				Cycles[Row].ValueUint32 = 0;
			}
		}
		if (RowIDs.RestartSerial != INDEX_NONE)
		{
			FFluxPrimeWrapperUint32* Serials = reinterpret_cast<FFluxPrimeWrapperUint32*>(Store.GetRawBufferData(RowIDs.RestartSerial));
			for (int32 Row = 0; Row < PoolCount; ++Row)
			{
				Serials[Row].ValueUint32 = 0;
			}
		}
		if (RowIDs.PendingSample != INDEX_NONE)
		{
			FFluxPrimePendingAnimationSample* Pending = reinterpret_cast<FFluxPrimePendingAnimationSample*>(Store.GetRawBufferData(RowIDs.PendingSample));
			for (int32 Row = 0; Row < PoolCount; ++Row)
			{
				Pending[Row] = {};
			}
		}
	}

	/** Resets one spawned or recycled row's bound playback columns before publishing ActiveEntityCount. */
	static void ResetRow(FFluxPrimeArchetypeDataStore& Store, const FFluxPrimeAnimationRowIDs& RowIDs, int32 Row)
	{
		if (RowIDs.ActiveClipIndex != INDEX_NONE)
		{
			reinterpret_cast<FFluxPrimeWrapperInt32*>(Store.GetRawBufferData(RowIDs.ActiveClipIndex))[Row].ValueInt32 = INDEX_NONE;
		}
		if (RowIDs.Cycle != INDEX_NONE)
		{
			reinterpret_cast<FFluxPrimeWrapperUint32*>(Store.GetRawBufferData(RowIDs.Cycle))[Row].ValueUint32 = 0;
		}
		if (RowIDs.RestartSerial != INDEX_NONE)
		{
			reinterpret_cast<FFluxPrimeWrapperUint32*>(Store.GetRawBufferData(RowIDs.RestartSerial))[Row].ValueUint32 = 0;
		}
		if (RowIDs.PendingSample != INDEX_NONE)
		{
			reinterpret_cast<FFluxPrimePendingAnimationSample*>(Store.GetRawBufferData(RowIDs.PendingSample))[Row] = {};
		}
	}

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig ActiveClipIndex;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig RestartSerial;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig Cycle;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig PendingSample;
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
		   && EntityDataRequestAnimationNotifyConfig.EntityDataTag.IsValid()
		   && (PlaybackRows.IsEmpty()
		       || (PlaybackRows.Num() == 1
		           && PlaybackRows[0].IsValid()
		           && PlaybackRows[0].ActiveClipIndex.EntityDataTag != EntityDataCellIdConfig.EntityDataTag
		           && PlaybackRows[0].ActiveClipIndex.EntityDataTag != EntityDataRequestAnimationNotifyConfig.EntityDataTag));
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

	/** Leave empty for legacy single clips. Add exactly one tiered binding set (Profile A/B/C) for variant playback. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	TArray<FFluxPrimeAnimationRowConfig> PlaybackRows;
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
			[&resolvedAnimationData, GlobalStateTags, GlobalNotifyTags](
				FluxPrimeAnimationNotifyCompile::FCompiledAnimationTable& OutCompiled)
			{
				return FluxPrimeAnimationNotifyCompile::Compile(
					resolvedAnimationData, GlobalStateTags, GlobalNotifyTags, OutCompiled);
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
			[this, &resolvedAnimationData, globalStateCount](
				FluxPrimeAnimationNotifyCompile::FCompiledAnimationTable& OutCompiled)
			{
				return FluxPrimeAnimationNotifyCompile::Compile(
					resolvedAnimationData, GetStateID, GetNotifyID, globalStateCount, OutCompiled);
			});
	}

	const TArray<FFluxPrimeRuntimeAnimationMapping>& GetRuntimeAnimationMapping() const
	{
		return RuntimeAnimationMapping;
	}

	const FFluxPrimeRuntimeAnimationNotifyTable& GetRuntimeNotifyTable() const
	{
		return Compiled.Table;
	}

	const FluxPrimeAnimationNotifyCompile::FCompiledAnimationTable& GetCompiledAnimationTable() const
	{
		return Compiled;
	}

	const TArray<FFluxPrimeAnimationRowIDs>& GetPlaybackRowIDs() const
	{
		return PlaybackRowIDs;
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
		PlaybackRowIDs.Reset();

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

		if (DataTagConfig.PlaybackRows.Num() > 1)
		{
			UE_LOG(LogFluxPrime, Error,
				TEXT("Animation system rejected %d PlaybackRows entries; expected 0 (legacy) or 1 (tiered profile)."),
				DataTagConfig.PlaybackRows.Num());
			IsAllDataValid = false;
			return;
		}

		if (DataTagConfig.PlaybackRows.Num() == 1)
		{
			const FGameplayTag ActiveClipTag = DataTagConfig.PlaybackRows[0].ActiveClipIndex.EntityDataTag;
			if (ActiveClipTag.IsValid()
				&& (ActiveClipTag == DataTagConfig.EntityDataCellIdConfig.EntityDataTag
					|| ActiveClipTag == DataTagConfig.EntityDataRequestAnimationNotifyConfig.EntityDataTag))
			{
				UE_LOG(LogFluxPrime, Error,
					TEXT("Animation system rejected PlaybackRows[0].ActiveClipIndex tag '%s': cannot alias CellID or RequestAnimationNotify."),
					*ActiveClipTag.ToString());
				IsAllDataValid = false;
				return;
			}
		}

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

		if (!IsAllDataValid)
		{
			return;
		}

		if (DataTagConfig.PlaybackRows.Num() == 1)
		{
			TArray<FFluxPrimeAnimationRowIDs> PendingPlaybackRowIDs;
			PendingPlaybackRowIDs.SetNum(countData);
			for (int32 StoreIndex = 0; StoreIndex < countData; ++StoreIndex)
			{
				if (!DataTagConfig.PlaybackRows[0].Resolve((*context.dataStores)[StoreIndex], StoreIndex, PendingPlaybackRowIDs[StoreIndex]))
				{
					IsAllDataValid = false;
					return;
				}
			}
			PlaybackRowIDs = MoveTemp(PendingPlaybackRowIDs);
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
	template<typename TCompileTable>
	bool InitializeAnimationMappingImpl(
		const TArray<TObjectPtr<UFluxPrimeAnimationData>>& resolvedAnimationData,
		int32 globalStateCount,
		TCompileTable&& CompileTable)
	{
		Compiled = {};
		RuntimeAnimationMapping.Reset();

		FluxPrimeAnimationNotifyCompile::FCompiledAnimationTable Candidate;
		const FFluxPrimeAnimationNotifyCompileResult CompileResult = CompileTable(Candidate);

		for (const FFluxPrimeAnimationNotifyCompileError& Error : CompileResult.Errors)
		{
			UE_LOG(LogFluxPrime, Error, TEXT("Animation archetype %d state '%s' %s: %s"),
				Error.Archetype, *Error.StateTag.ToString(), *Error.Field, *Error.Message);
		}

		if (!CompileResult.bSuccess)
		{
			return false;
		}

		const int32 countCatalog = resolvedAnimationData.Num();
		TArray<FFluxPrimeRuntimeAnimationMapping> CandidateMapping;
		CandidateMapping.Init(FFluxPrimeRuntimeAnimationMapping(), countCatalog);

		for (int32 Archetype = 0; Archetype < countCatalog; ++Archetype)
		{
			FFluxPrimeRuntimeAnimationMapping& Mapping = CandidateMapping[Archetype];
			Mapping.AnimationStart.Init(0, globalStateCount);
			Mapping.AnimationEnd.Init(0, globalStateCount);
			Mapping.AnimationForceNotify.Init(false, globalStateCount);
			Mapping.AnimationStateValid.Init(false, globalStateCount);

			for (int32 State = 0; State < globalStateCount; ++State)
			{
				const FFluxPrimeRuntimeStateClipRange& Range =
					Candidate.Table.StateClipRanges[Archetype * globalStateCount + State];
				if (Range.Count <= 0)
				{
					continue;
				}

				const FFluxPrimeRuntimeAnimationClip& FirstClip = Candidate.Table.FlatClips[Range.Start];
				Mapping.AnimationStart[State] = FirstClip.StartFrame;
				Mapping.AnimationEnd[State] = FirstClip.EndFrame;
				Mapping.AnimationForceNotify[State] = Range.bForceNotify;
				Mapping.AnimationStateValid[State] = true;
			}
		}

		RuntimeAnimationMapping = MoveTemp(CandidateMapping);
		Compiled = MoveTemp(Candidate);
		return countCatalog > 0;
	}

	bool IsValidAnimationState(int32 type, int32 state) const
	{
		return RuntimeAnimationMapping.IsValidIndex(type) &&
			RuntimeAnimationMapping[type].AnimationStart.IsValidIndex(state) &&
			RuntimeAnimationMapping[type].AnimationStateValid.IsValidIndex(state) &&
			RuntimeAnimationMapping[type].AnimationStateValid[state] &&
			Compiled.Table.IsValid(type, state);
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
		
		const FFluxPrimeRuntimeNotifyRange& Range = Compiled.Table.GetRange(crowdType, animationState);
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
			const FFluxPrimeRuntimeAnimationNotify& Notify = Compiled.Table.FlatNotifies[i];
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

	/** Compiled 2-tier animation and notify table. Transient: rebuilt on every Initialized, never saved. */
	FluxPrimeAnimationNotifyCompile::FCompiledAnimationTable Compiled;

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

	TArray<FFluxPrimeAnimationRowIDs> PlaybackRowIDs;
	mutable TSharedPtr<FFluxPrimePresentationRelocatorStats> LastRelocatorStats;
};