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
	bool hasAuthority = true;
	bool networked = false;
	/** The domain has an ordered sender and receiver for this profile. */
	bool replicatedPlayback = false;
	uint32 sessionSeed = 0;
	FFluxPrimeSystemFacts notifyFacts;
	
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
	static constexpr int32 MaxLoopsPerTick = 8;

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
		TConstArrayView<FGameplayTag> GlobalNotifyTags,
		const FFluxPrimeSystemFacts& NotifyFacts = {})
	{
		return InitializeAnimationMappingImpl(
			resolvedAnimationData,
			GlobalStateTags.Num(),
			NotifyFacts,
			true,
			[GlobalNotifyTags](FGameplayTag Tag) -> int32
			{
				return FFluxPrimeGlobalNotifyTable::FindNotifyID(GlobalNotifyTags, Tag);
			},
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
		const FFluxPrimeGlobalNotifyTable& GlobalNotifyTable,
		const FFluxPrimeSystemFacts& NotifyFacts = {})
	{
		return InitializeAnimationMapping(resolvedAnimationData, GlobalStateTable.View(), GlobalNotifyTable.View(), NotifyFacts);
	}

	/** Builds per-archetype runtime mappings indexed by the manager's global state ids (legacy resolver path). */
	bool InitializeAnimationMapping(const TArray<TObjectPtr<UFluxPrimeAnimationData>>& resolvedAnimationData,
		int32 globalStateCount,
		const FFluxPrimeSystemFacts& NotifyFacts = {})
	{
		return InitializeAnimationMappingImpl(
			resolvedAnimationData,
			globalStateCount,
			NotifyFacts,
			GetNotifyID.IsSet(),
			[this](FGameplayTag Tag) -> int32
			{
				return GetNotifyID(Tag);
			},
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

	const FFluxPrimeRuntimeStateClipRange* FindRange(int32 Archetype, int32 State) const
	{
		const FFluxPrimeRuntimeAnimationNotifyTable& Table = Compiled.Table;
		if (Archetype < 0 || Archetype > MAX_int8 || State < 0 || State >= Table.GlobalStateCount)
		{
			return nullptr;
		}
		const int32 Slot = Archetype * Table.GlobalStateCount + State;
		if (!Table.StateClipRanges.IsValidIndex(Slot))
		{
			return nullptr;
		}
		const FFluxPrimeRuntimeStateClipRange& Range = Table.StateClipRanges[Slot];
		return Range.Count > 0 ? &Range : nullptr;
	}

	/** Borrowed SoA columns for the lifetime of the initialized pool. Optional columns stay null in lower tiers. */
	struct FPlaybackBuffers
	{
		// A count or generation can precede the row's first state in a later batch.
		// Ordinary spawns have a known state and reset the cursor to -1 instead.
		static constexpr float AwaitingState = -3.0f;
		static constexpr float HoldingPose = -2.0f;

		FFluxPrimeWrapperInt32* Clips = nullptr;
		FFluxPrimeWrapperUint32* Serials = nullptr;
		FFluxPrimeWrapperUint32* Cycles = nullptr;
		FFluxPrimePendingAnimationSample* Pending = nullptr;
		FFluxPrimeWrapperInt8* AnimStates = nullptr;
		FFluxPrimeWrapperFloat* Starts = nullptr;
		FFluxPrimeWrapperFloat* Cursors = nullptr;
		FFluxPrimeWrapperInt32* Requests = nullptr;

		void Invalidate(int32 Row) const
		{
			if (Clips) Clips[Row].ValueInt32 = INDEX_NONE;
			if (Serials) Serials[Row].ValueUint32 = 0;
			if (Cycles) Cycles[Row].ValueUint32 = 0;
			if (Pending) Pending[Row] = {};
			if (AnimStates) AnimStates[Row].ValueInt8 = INDEX_NONE;
			if (Starts) Starts[Row].ValueFloat = 0.0f;
			if (Cursors) Cursors[Row].ValueFloat = AwaitingState;
			if (Requests) Requests[Row].ValueInt32 = INDEX_NONE;
		}
	};

	bool HasPlaybackBindings() const
	{
		return DataTagConfig.PlaybackRows.Num() == 1 && DataTagConfig.PlaybackRows[0].IsValid();
	}

	bool HasCycleBinding() const
	{
		return HasPlaybackBindings() && DataTagConfig.PlaybackRows[0].HasCycle();
	}

	bool HasReplicatedPlaybackBindings() const
	{
		return HasPlaybackBindings() && DataTagConfig.PlaybackRows[0].IsProfileC();
	}

	bool UsesReplicatedPlayback() const { return bReplicatedPlayback; }

	TConstArrayView<int16> GetNotifyRequestIDs() const { return EntityDataRequestAnimationNotifyID; }

	bool BindReplicatedPlayback(const FFluxPrimeArchetypeDataStore& Store, int32 Archetype,
		int16 StateID, bool bAuthority, FPlaybackBuffers& Out) const
	{
		if (!IsAllDataValid || !bReplicatedPlayback || bAuthority != bHasAuthority
			|| !PlaybackRowIDs.IsValidIndex(Archetype) || !PlaybackRowIDs[Archetype].HasReplicatedPlayback()
			|| !EntityDataStateID.IsValidIndex(Archetype) || StateID != EntityDataStateID[Archetype])
		{
			return false;
		}
		Out = GetPlaybackBuffers(Store, Archetype);
		return true;
	}

	float ClipDuration(const FFluxPrimeRuntimeAnimationClip& Clip) const
	{
		return ClipLength(Clip) / SourceFrameRate;
	}

	float ClipPhase(const FFluxPrimeRuntimeAnimationClip& Clip, float Start, float Now) const
	{
		const double Frames = ElapsedFrames(Start, Now);
		const int32 Length = ClipLength(Clip);
		const float Phase = static_cast<float>((Frames - FMath::FloorToDouble(Frames / Length) * Length) / SourceFrameRate);
		// A float rounded to the exclusive end represents the next loop.
		return Phase == ClipDuration(Clip) ? 0.0f : Phase;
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
		bHasAuthority = context.hasAuthority;
		bNetworked = context.networked;
		bReplicatedPlayback = bNetworked && context.replicatedPlayback && HasReplicatedPlaybackBindings();
		SessionSeed = context.sessionSeed;
		LastGameTime = -1.0f;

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
				context.GlobalNotifyTags,
				context.notifyFacts);
		}
		else if (context.getStateID.IsSet())
		{
			GetStateID = context.getStateID;
			GetNotifyID = context.getNotifyID;
			bMappingInitialized = InitializeAnimationMapping(
				*context.resolvedAnimationData,
				context.globalStateCount,
				context.notifyFacts);
		}
		else
		{
			GetStateID.Reset();
			GetNotifyID.Reset();
			bMappingInitialized = InitializeAnimationMapping(
				*context.resolvedAnimationData,
				context.GlobalStateTags,
				context.GlobalNotifyTags,
				context.notifyFacts);
		}

		if (!bMappingInitialized)
		{
			IsAllDataValid = false;
			return;
		}

		if (countData != context.resolvedAnimationData->Num()
			|| (context.componentsISMC && countData != context.componentsISMC->Num()))
		{
			UE_LOG(LogFluxPrime, Error,
				TEXT("Animation system requires matching store, animation asset, and component counts."));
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
			if (bReplicatedPlayback && IsAllDataValid && !ValidatePlaybackColumns(dataStore, indexDataId))
			{
				UE_LOG(LogFluxPrime, Error,
					TEXT("Animation archetype %d requires distinct, pool-sized playback columns of the correct types."),
					indexDataId);
				IsAllDataValid = false;
				return;
			}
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
		
		const float Now = World->GetTimeSeconds();

		int32 indexDataID = 0;
		for (auto& dataStore : dataStores)
		{
			FFluxPrimeWrapperInt16* entityDataId = reinterpret_cast<FFluxPrimeWrapperInt16*>(dataStore.GetRawBufferData(EntityDataIdID[indexDataID]));
			FFluxPrimeWrapperInt8* entityDataState = reinterpret_cast<FFluxPrimeWrapperInt8*>(dataStore.GetRawBufferData(EntityDataStateID[indexDataID]));
			FFluxPrimeWrapperInt32* entityDataCellId = reinterpret_cast<FFluxPrimeWrapperInt32*>(dataStore.GetRawBufferData(EntityDataCellIdID[indexDataID]));
			FVector* entityDataTargetLocation = reinterpret_cast<FVector*>(dataStore.GetRawBufferData(EntityDataTargetLocationID[indexDataID]));
			const FPlaybackBuffers Playback = GetPlaybackBuffers(dataStore, indexDataID);
			
			check(entityDataId);
			check(entityDataState);
			check(Playback.AnimStates);
			check(Playback.Starts);
			check(Playback.Cursors);
			check(entityDataCellId);
			check(entityDataTargetLocation);
			check(Playback.Requests);

			for (int16 i = 0; i < dataStore.GetActiveEntityCount(); ++i)
			{
				const int8 State = entityDataState[i].ValueInt8;
				int8& AnimState = Playback.AnimStates[i].ValueInt8;
				float& Start = Playback.Starts[i].ValueFloat;
				float& Cursor = Playback.Cursors[i].ValueFloat;
				int32& Request = Playback.Requests[i].ValueInt32;
				Request = INDEX_NONE;

				const FFluxPrimeRuntimeStateClipRange* Target = FindRange(indexDataID, State);
				const int16 EntityID = entityDataId[i].ValueInt16;

				if (bReplicatedPlayback && !bHasAuthority)
				{
					if (!Target || Target->AuthorityPolicy != EFluxPrimeAnimationAuthorityPolicy::Cosmetic
						|| Cursor <= FPlaybackBuffers::HoldingPose)
					{
						UpdateReplicatedAnimation(i, indexDataID, State, Target, Playback, Now);
						if (Playback.Pending && Playback.Pending[i].ClipIndex != INDEX_NONE)
						{
							Playback.Pending[i] = {};
						}
						continue;
					}
					if (Playback.Pending && Playback.Pending[i].ClipIndex != INDEX_NONE)
					{
						Playback.Pending[i] = {};
					}
				}

				int32 ClipIndex = Target && FMath::IsFinite(Now)
					? UpdateAnimation(i, indexDataID, EntityID, State, *Target, Playback, AnimState, Start, Cursor, Now)
					: INDEX_NONE;
				if (ClipIndex == INDEX_NONE || !FMath::IsFinite(Start) || Start > Now || !FMath::IsFinite(Cursor))
				{
					if (Playback.Clips)
					{
						Playback.Clips[i].ValueInt32 = INDEX_NONE;
					}
					Cursor = -1.0f;
					continue;
				}

				const FFluxPrimeRuntimeAnimationClip& Clip = Compiled.Table.FlatClips[ClipIndex];
				if (Cursor < 0.0f)
				{
					// Entry/restart establishes the cursor without firing first-frame events.
					Cursor = static_cast<float>(Clip.StartFrame);
					continue;
				}
				if (Now == LastGameTime)
				{
					continue;
				}

				const bool bGameplay = Target->AuthorityPolicy == EFluxPrimeAnimationAuthorityPolicy::Gameplay;
				const bool bEmit = (bHasAuthority || Target->AuthorityPolicy == EFluxPrimeAnimationAuthorityPolicy::Cosmetic)
					&& (Target->bForceNotify || (bReplicatedPlayback && bGameplay)
						|| entityDataCellId[i].ValueInt32 == SpatialGridSystem.GetSpatialGridSystemsCellID(entityDataTargetLocation[i]));

				if (Target->bRerollOnLoop && Target->Count > 1
					&& Target->AuthorityPolicy == EFluxPrimeAnimationAuthorityPolicy::Cosmetic
					&& Playback.Clips && Playback.Cycles)
				{
					AdvanceRerolls(i, indexDataID, EntityID, State, *Target, Playback, ClipIndex, Start, Cursor, Request, Now, bEmit);
				}
				else
				{
					AdvanceFixedClip(i, Clip, Playback, Start, Cursor, Request, Now, bEmit);
				}
			}
			
			indexDataID++;
		}

		LastGameTime = Now;
	}
	
private:
	/** Initialization only. A client cosmetic handler cannot override a server gameplay tag. */
	struct FNotifyRoles
	{
		template<typename TResolveNotifyID>
		FNotifyRoles(const FFluxPrimeSystemFacts& Facts, bool bHasResolver, TResolveNotifyID&& Resolve, bool bAuthority)
		{
			if (!bHasResolver)
			{
				return;
			}
			const EFluxPrimeConfigRole Role = bAuthority ? EFluxPrimeConfigRole::Server : EFluxPrimeConfigRole::Client;
			for (const FFluxPrimeTagFact& Fact : Facts.GameplayNotifyTags)
			{
				if (Fact.Role != EFluxPrimeConfigRole::Client)
				{
					const int32 ID = Resolve(Fact.Tag);
					if (ID != INDEX_NONE)
					{
						Gameplay.Add(ID);
					}
				}
			}
			for (const FFluxPrimeTagFact& Fact : Facts.CosmeticNotifyTags)
			{
				const int32 ID = Resolve(Fact.Tag);
				if (ID == INDEX_NONE)
				{
					continue;
				}
				if (Gameplay.Contains(ID))
				{
					Conflicts.Add(ID);
				}
				if (Fact.Role == Role || Fact.Role == EFluxPrimeConfigRole::Any)
				{
					Cosmetic.Add(ID);
				}
			}
		}

		EFluxPrimeAnimationAuthorityPolicy Classify(const FFluxPrimeRuntimeAnimationNotifyTable& Table,
			const FFluxPrimeRuntimeStateClipRange& Range) const
		{
			using EPolicy = EFluxPrimeAnimationAuthorityPolicy;
			TArray<int32, TInlineAllocator<4>> Required;
			for (int32 Offset = 0; Offset < Range.Count; ++Offset)
			{
				const FFluxPrimeRuntimeNotifyRange& Slice = Table.FlatClips[Range.Start + Offset].NotifyRange;
				int32 Event = 0;
				for (int32 N = 0; N < Slice.Count; ++N)
				{
					const int32 ID = Table.FlatNotifies[Slice.Start + N].AnimationNotifyID;
					if (Conflicts.Contains(ID)) return EPolicy::Unknown;
					if (Cosmetic.Contains(ID)) continue;
					if (!Gameplay.Contains(ID)) return EPolicy::Unknown;
					if (Offset == 0) Required.Add(ID);
					else if (!Required.IsValidIndex(Event) || Required[Event] != ID) return EPolicy::Unknown;
					++Event;
				}
				if (Event != Required.Num()) return EPolicy::Unknown;
			}
			return Required.IsEmpty() ? EPolicy::Cosmetic : EPolicy::Gameplay;
		}

		TSet<int32> Gameplay;
		TSet<int32> Cosmetic;
		TSet<int32> Conflicts;
	};

	template<typename TResolveNotifyID, typename TCompileTable>
	bool InitializeAnimationMappingImpl(
		const TArray<TObjectPtr<UFluxPrimeAnimationData>>& resolvedAnimationData,
		int32 globalStateCount,
		const FFluxPrimeSystemFacts& NotifyFacts,
		bool bHasNotifyResolver,
		TResolveNotifyID&& ResolveNotifyID,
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

		const FNotifyRoles Roles(NotifyFacts, bHasNotifyResolver, ResolveNotifyID, bHasAuthority);
		const int32 countCatalog = resolvedAnimationData.Num();

		for (int32 Archetype = 0; Archetype < countCatalog; ++Archetype)
		{
			const float Rate = resolvedAnimationData[Archetype]->SampleRate;
			if (!FMath::IsFinite(SourceFrameRate) || SourceFrameRate <= 0.0f || !FMath::IsNearlyEqual(Rate, SourceFrameRate))
			{
				UE_LOG(LogFluxPrime, Error,
					TEXT("Animation archetype %d VAT SampleRate %g differs from SourceFrameRate %g."),
					Archetype, Rate, SourceFrameRate);
				return false;
			}

			for (int32 State = 0; State < globalStateCount; ++State)
			{
				FFluxPrimeRuntimeStateClipRange& Range =
					Candidate.Table.StateClipRanges[Archetype * globalStateCount + State];
				if (Range.Count == 0)
				{
					continue;
				}

				Range.AuthorityPolicy = Roles.Classify(Candidate.Table, Range);
				if (Range.bRerollOnLoop && Range.AuthorityPolicy != EFluxPrimeAnimationAuthorityPolicy::Cosmetic)
				{
					UE_LOG(LogFluxPrime, Error,
						TEXT("Animation archetype %d state %d loop reroll requires proven cosmetic playback."),
						Archetype, State);
					return false;
				}

				if (Range.bRerollOnLoop && Range.Count > 1 && !HasCycleBinding())
				{
					UE_LOG(LogFluxPrime, Error,
						TEXT("Animation archetype %d state %d loop reroll requires Profile B/C Cycle binding."),
						Archetype, State);
					return false;
				}

				// Unbound legacy single-clip profiles still run their one baked clip.
				if (Range.Count == 1 && (!bNetworked || DataTagConfig.PlaybackRows.IsEmpty()))
				{
					continue;
				}

				if (!HasPlaybackBindings())
				{
					UE_LOG(LogFluxPrime, Error,
						TEXT("Animation archetype %d state %d requires Profile A/B/C playback bindings."),
						Archetype, State);
					return false;
				}

				if (Range.AuthorityPolicy == EFluxPrimeAnimationAuthorityPolicy::Unknown)
				{
					UE_LOG(LogFluxPrime, Error,
						TEXT("Animation archetype %d state %d has missing or conflicting notify roles or inconsistent gameplay events."),
						Archetype, State);
					return false;
				}

				if (Range.AuthorityPolicy != EFluxPrimeAnimationAuthorityPolicy::Gameplay || (!bNetworked && bHasAuthority))
				{
					continue;
				}

				if (!bReplicatedPlayback || !HasReplicatedPlaybackBindings())
				{
					UE_LOG(LogFluxPrime, Error,
						TEXT("Animation archetype %d state %d requires Profile C replicated gameplay playback."),
						Archetype, State);
					return false;
				}

				if (Range.Count > static_cast<int32>(MAX_uint8) + 1)
				{
					UE_LOG(LogFluxPrime, Error,
						TEXT("Animation archetype %d state %d has %d replicated clips, exceeding the limit of 256."),
						Archetype, State, Range.Count);
					return false;
				}
			}
		}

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

	bool ValidatePlaybackColumns(const FFluxPrimeArchetypeDataStore& Store, int32 Index) const
	{
		const auto Valid = [&](const FFluxPrimeDataConfig& Config, UScriptStruct* Type, int16 ID)
		{
			return Config.ExpectedStructType == Type && Store.GetDataID(Config.EntityDataTag) == ID
				&& Store.GetElementCount(ID) == Store.GetTotalEntityCount();
		};
		return SpatialGridSystem.IsDataValid()
			&& EntityDataStateID[Index] != EntityDataAnimStateID[Index]
			&& EntityDataStartTimeAnimID[Index] != EntityDataPreviousFrameAnimID[Index]
			&& EntityDataCellIdID[Index] != EntityDataRequestAnimationNotifyID[Index]
			&& Valid(DataTagConfig.EntityDataIdConfig, FFluxPrimeWrapperInt16::StaticStruct(), EntityDataIdID[Index])
			&& Valid(DataTagConfig.EntityDataStateConfig, FFluxPrimeWrapperInt8::StaticStruct(), EntityDataStateID[Index])
			&& Valid(DataTagConfig.EntityDataAnimStateConfig, FFluxPrimeWrapperInt8::StaticStruct(), EntityDataAnimStateID[Index])
			&& Valid(DataTagConfig.EntityDataStartTimeAnimConfig, FFluxPrimeWrapperFloat::StaticStruct(), EntityDataStartTimeAnimID[Index])
			&& Valid(DataTagConfig.EntityDataPreviousFrameAnimConfig, FFluxPrimeWrapperFloat::StaticStruct(), EntityDataPreviousFrameAnimID[Index])
			&& Valid(DataTagConfig.EntityDataCellIdConfig, FFluxPrimeWrapperInt32::StaticStruct(), EntityDataCellIdID[Index])
			&& Valid(DataTagConfig.EntityDataTargetLocationConfig, TBaseStructure<FVector>::Get(), EntityDataTargetLocationID[Index])
			&& Valid(DataTagConfig.EntityDataRequestAnimationNotifyConfig, FFluxPrimeWrapperInt32::StaticStruct(), EntityDataRequestAnimationNotifyID[Index]);
	}

	FPlaybackBuffers GetPlaybackBuffers(const FFluxPrimeArchetypeDataStore& Store, int32 Archetype) const
	{
		FPlaybackBuffers Result;
		Result.AnimStates = reinterpret_cast<FFluxPrimeWrapperInt8*>(Store.GetRawBufferData(EntityDataAnimStateID[Archetype]));
		Result.Starts = reinterpret_cast<FFluxPrimeWrapperFloat*>(Store.GetRawBufferData(EntityDataStartTimeAnimID[Archetype]));
		Result.Cursors = reinterpret_cast<FFluxPrimeWrapperFloat*>(Store.GetRawBufferData(EntityDataPreviousFrameAnimID[Archetype]));
		Result.Requests = reinterpret_cast<FFluxPrimeWrapperInt32*>(Store.GetRawBufferData(EntityDataRequestAnimationNotifyID[Archetype]));
		if (!PlaybackRowIDs.IsValidIndex(Archetype))
		{
			return Result;
		}
		const FFluxPrimeAnimationRowIDs& IDs = PlaybackRowIDs[Archetype];
		if (IDs.ActiveClipIndex != INDEX_NONE)
		{
			Result.Clips = reinterpret_cast<FFluxPrimeWrapperInt32*>(Store.GetRawBufferData(IDs.ActiveClipIndex));
		}
		if (IDs.RestartSerial != INDEX_NONE)
		{
			Result.Serials = reinterpret_cast<FFluxPrimeWrapperUint32*>(Store.GetRawBufferData(IDs.RestartSerial));
		}
		if (IDs.Cycle != INDEX_NONE)
		{
			Result.Cycles = reinterpret_cast<FFluxPrimeWrapperUint32*>(Store.GetRawBufferData(IDs.Cycle));
		}
		if (IDs.PendingSample != INDEX_NONE)
		{
			Result.Pending = reinterpret_cast<FFluxPrimePendingAnimationSample*>(Store.GetRawBufferData(IDs.PendingSample));
		}
		return Result;
	}

	static int32 ClipLength(const FFluxPrimeRuntimeAnimationClip& Clip)
	{
		return static_cast<int32>(Clip.EndFrame) - static_cast<int32>(Clip.StartFrame) + 1;
	}

	double ElapsedFrames(float Start, float Now) const
	{
		// VAT start times are floats. Recognize an exact frame expressed in that same clock.
		const double Frames = (static_cast<double>(Now) - Start) * SourceFrameRate;
		const double Next = FMath::CeilToDouble(Frames);
		return static_cast<float>(Start + Next / SourceFrameRate) == Now ? Next : Frames;
	}

	void ScanNotifies(const FFluxPrimeRuntimeNotifyRange& Range, double After, double Through,
		bool bIncludeStart, int32& Request, int32& Hits) const
	{
#if defined(FLUXPRIME_VERBOSE_TRACE) && FLUXPRIME_VERBOSE_TRACE
		TRACE_CPUPROFILER_EVENT_SCOPE(FluxPrime_Animation_Systems_PlayNotifyAnimation);
#endif
		if (Range.Count <= 0 || Through < After)
		{
			return;
		}

		const int32 EndIndex = Range.Start + Range.Count;
		for (int32 i = Range.Start; i < EndIndex; ++i)
		{
			const FFluxPrimeRuntimeAnimationNotify& Notify = Compiled.Table.FlatNotifies[i];
			const double NotifyFrame = static_cast<double>(Notify.AnimationNotifyFrame);
			// The slice is sorted by frame, so scanning can stop early past Through.
			if (NotifyFrame > Through)
			{
				break;
			}
			if (bIncludeStart ? (NotifyFrame < After) : (NotifyFrame <= After))
			{
				continue;
			}
			Request = Notify.AnimationNotifyID;
			++Hits;
		}
	}

	void AdvanceFixedClip(int16 Row, const FFluxPrimeRuntimeAnimationClip& Clip,
		const FPlaybackBuffers& Playback, float Start, float& Cursor, int32& Request, float Now, bool bEmit)
	{
#if defined(FLUXPRIME_VERBOSE_TRACE) && FLUXPRIME_VERBOSE_TRACE
		TRACE_CPUPROFILER_EVENT_SCOPE(FluxPrime_Animation_Systems_PlayAnimation);
#endif
		const int32 Length = ClipLength(Clip);
		const double Frames = ElapsedFrames(Start, Now);
		const double Completed = FMath::Max(0.0, FMath::FloorToDouble(Frames / Length));
		const float Current = static_cast<float>(Clip.StartFrame + (Frames - Completed * Length));

		uint32 DeltaCycles = 0;
		if (Playback.Cycles)
		{
			uint32& StoredCycle = Playback.Cycles[Row].ValueUint32;
			const uint64 CompletedCycles = static_cast<uint64>(Completed);
			const uint64 PrevCycle = static_cast<uint64>(StoredCycle);
			DeltaCycles = CompletedCycles > PrevCycle
				? static_cast<uint32>(FMath::Min<uint64>(CompletedCycles - PrevCycle, static_cast<uint64>(MaxLoopsPerTick) + 1u))
				: 0u;
			StoredCycle = static_cast<uint32>(CompletedCycles);
		}
		else
		{
			// Profile A / Legacy: derive crossed loop count from LastGameTime delta when available.
			const double PrevCompleted = (LastGameTime >= Start && FMath::IsFinite(LastGameTime))
				? FMath::Max(0.0, FMath::FloorToDouble(ElapsedFrames(Start, LastGameTime) / Length))
				: 0.0;
			if (Completed > PrevCompleted)
			{
				DeltaCycles = static_cast<uint32>(FMath::Min(Completed - PrevCompleted, static_cast<double>(MaxLoopsPerTick) + 1.0));
			}
			else if (Current < Cursor)
			{
				DeltaCycles = 1u;
			}
		}

		if (bEmit && Clip.NotifyRange.Count > 0)
		{
			int32 Hits = 0;
			if (DeltaCycles == 0u)
			{
				ScanNotifies(Clip.NotifyRange, Cursor, Current, false, Request, Hits);
			}
			else
			{
				ScanNotifies(Clip.NotifyRange, Cursor, static_cast<double>(Clip.EndFrame), false, Request, Hits);
				const uint32 IntermediateLoops = FMath::Min<uint32>(DeltaCycles - 1u, static_cast<uint32>(MaxLoopsPerTick));
				for (uint32 Loop = 0; Loop < IntermediateLoops; ++Loop)
				{
					ScanNotifies(Clip.NotifyRange, static_cast<double>(Clip.StartFrame), static_cast<double>(Clip.EndFrame), true, Request, Hits);
				}
				ScanNotifies(Clip.NotifyRange, static_cast<double>(Clip.StartFrame), Current, true, Request, Hits);
			}
			if (Hits > 1)
			{
				++NotifyOverlapCount;
			}
		}

		Cursor = Current;
	}

	void AdvanceRerolls(int16 Row, int32 Archetype, int16 EntityID, int8 State,
		const FFluxPrimeRuntimeStateClipRange& Target, const FPlaybackBuffers& Playback,
		int32& ClipIndex, float& Start, float& Cursor, int32& Request, float Now, bool bEmit)
	{
#if defined(FLUXPRIME_VERBOSE_TRACE) && FLUXPRIME_VERBOSE_TRACE
		TRACE_CPUPROFILER_EVENT_SCOPE(FluxPrime_Animation_Systems_PlayAnimation);
#endif
		const TArray<FFluxPrimeRuntimeAnimationClip>& Clips = Compiled.Table.FlatClips;
		uint32& Cycle = Playback.Cycles[Row].ValueUint32;
		const uint32 BaseSerial = Playback.Serials ? Playback.Serials[Row].ValueUint32 : SelectionSerial;

		int32 Hits = 0;
		int32 Loops = 0;
		bool bSwitched = false;
		int32 LastSourceClip = ClipIndex;
		float LastSourceStart = Start;
		double ClipStart = Start;

		while (Loops < MaxLoopsPerTick)
		{
			const FFluxPrimeRuntimeAnimationClip& Clip = Clips[ClipIndex];
			const int32 Length = ClipLength(Clip);
			const double Frames = ElapsedFrames(static_cast<float>(ClipStart), Now);
			if (Frames < Length)
			{
				const float Current = static_cast<float>(Clip.StartFrame + Frames);
				if (bEmit && Clip.NotifyRange.Count > 0)
				{
					if (bSwitched)
					{
						ScanNotifies(Clip.NotifyRange, static_cast<double>(Clip.StartFrame), Current, true, Request, Hits);
					}
					else
					{
						ScanNotifies(Clip.NotifyRange, Cursor, Current, false, Request, Hits);
					}
				}
				Cursor = Current;
				break;
			}

			// Outgoing tail (or full intermediate clip if already switched during this tick).
			if (bEmit && Clip.NotifyRange.Count > 0)
			{
				if (bSwitched)
				{
					ScanNotifies(Clip.NotifyRange, static_cast<double>(Clip.StartFrame), static_cast<double>(Clip.EndFrame), true, Request, Hits);
				}
				else
				{
					ScanNotifies(Clip.NotifyRange, Cursor, static_cast<double>(Clip.EndFrame), false, Request, Hits);
				}
			}

			LastSourceClip = ClipIndex;
			LastSourceStart = static_cast<float>(ClipStart);
			ClipStart = FMath::Min(ClipStart + static_cast<double>(Length) / SourceFrameRate, static_cast<double>(Now));
			const uint32 DrawSerial = BaseSerial + Cycle + 1u;
			++Cycle;
			++Loops;

			const int32 NextClip = FluxPrimeAnimationNotifyCompile::SelectClip(
				Compiled, SessionSeed, Archetype, static_cast<uint32>(EntityID), State, DrawSerial);
			if (NextClip == INDEX_NONE)
			{
				break;
			}
			ClipIndex = NextClip;
			bSwitched = true;
		}

		if (Loops == MaxLoopsPerTick)
		{
			const FFluxPrimeRuntimeAnimationClip& FinalClip = Clips[ClipIndex];
			const int32 FinalLength = ClipLength(FinalClip);
			const double RemainingFrames = ElapsedFrames(static_cast<float>(ClipStart), Now);
			if (RemainingFrames < FinalLength)
			{
				const float Current = static_cast<float>(FinalClip.StartFrame + RemainingFrames);
				if (bEmit && FinalClip.NotifyRange.Count > 0)
				{
					ScanNotifies(FinalClip.NotifyRange, static_cast<double>(FinalClip.StartFrame), Current, true, Request, Hits);
				}
				Cursor = Current;
			}
			else
			{
				if (bEmit && FinalClip.NotifyRange.Count > 0)
				{
					ScanNotifies(FinalClip.NotifyRange, static_cast<double>(FinalClip.StartFrame), static_cast<double>(FinalClip.EndFrame), true, Request, Hits);
				}
				Cursor = static_cast<float>(FinalClip.EndFrame);
			}
		}

		if (bSwitched)
		{
			Start = static_cast<float>(ClipStart);
			Playback.Clips[Row].ValueInt32 = ClipIndex;
			const FFluxPrimeRuntimeAnimationClip& FinalClip = Clips[ClipIndex];
			const FFluxPrimeRuntimeAnimationClip& SourceClip = Clips[LastSourceClip];
			SwitchAnimation(Row, Archetype, FinalClip.StartFrame, FinalClip.EndFrame,
				SourceClip.StartFrame, SourceClip.EndFrame, LastSourceStart, Start);
		}

		if (Hits > 1)
		{
			++NotifyOverlapCount;
		}
	}

	/** Clients never select or scan gameplay clips. Corrections only move the presentation clock. */
	void UpdateReplicatedAnimation(int16 Row, int32 Archetype, int8 State,
		const FFluxPrimeRuntimeStateClipRange* Target, const FPlaybackBuffers& Playback, float Now)
	{
		if (!Playback.Clips || !Playback.Serials || !Playback.Cycles || !Playback.Pending)
		{
			return;
		}

		const FFluxPrimePendingAnimationSample& Sample = Playback.Pending[Row];
		int8& AnimState = Playback.AnimStates[Row].ValueInt8;
		float& Start = Playback.Starts[Row].ValueFloat;
		float& Cursor = Playback.Cursors[Row].ValueFloat;
		int32& Active = Playback.Clips[Row].ValueInt32;
		uint32& Serial = Playback.Serials[Row].ValueUint32;
		uint32& Cycle = Playback.Cycles[Row].ValueUint32;

		const FFluxPrimeRuntimeStateClipRange* Previous = AnimState == State ? Target : FindRange(Archetype, AnimState);
		const bool bHasSource = Previous && Active >= Previous->Start && Active < Previous->Start + Previous->Count
			&& Cursor >= 0.0f && FMath::IsFinite(Start) && Start <= Now;
		const bool bHasSample = Target && Target->AuthorityPolicy == EFluxPrimeAnimationAuthorityPolicy::Gameplay
			&& Sample.ClipIndex >= Target->Start && Sample.ClipIndex < Target->Start + Target->Count
			&& FMath::IsFinite(Sample.LocalStartSeconds) && Sample.LocalStartSeconds <= Now;
		const bool bContinuing = bHasSource && AnimState == State;

		if (!FMath::IsFinite(Now) || (!bHasSample && !bContinuing))
		{
			// Write a stationary frame once, including after a pool reset. No clip is selected.
			if (Cursor != FPlaybackBuffers::HoldingPose || Active != INDEX_NONE)
			{
				SwitchAnimation(Row, Archetype, 0, 0, 0, 0, 0.0f, 0.0f);
				Playback.Invalidate(Row);
				Cursor = FPlaybackBuffers::HoldingPose;
			}
			return;
		}

		const TArray<FFluxPrimeRuntimeAnimationClip>& Clips = Compiled.Table.FlatClips;
		if (bHasSample)
		{
			const FFluxPrimeRuntimeAnimationClip& Clip = Clips[Sample.ClipIndex];
			if (!bContinuing || Active != Sample.ClipIndex || Serial != Sample.RestartSerial)
			{
				const FFluxPrimeRuntimeAnimationClip& Source = bHasSource ? Clips[Active] : Clip;
				SwitchAnimation(Row, Archetype, Clip.StartFrame, Clip.EndFrame, Source.StartFrame, Source.EndFrame,
					bHasSource ? Start : Sample.LocalStartSeconds, Sample.LocalStartSeconds);
				Active = Sample.ClipIndex;
				Serial = Sample.RestartSerial;
				Cycle = 0;
				Start = Sample.LocalStartSeconds;
				AnimState = State;
			}
			else
			{
				// Compare across the wrap and keep the previous blend source intact on a clock correction.
				const float Drift = FMath::Abs(ClipPhase(Clip, Start, Now) - ClipPhase(Clip, Sample.LocalStartSeconds, Now));
				if (FMath::Min(Drift, ClipDuration(Clip) - Drift) > 0.5f / SourceFrameRate)
				{
					Start = Sample.LocalStartSeconds;
					if (ComponentsISMC && ComponentsISMC->IsValidIndex(Archetype) && (*ComponentsISMC)[Archetype])
					{
						(*ComponentsISMC)[Archetype]->SetCustomDataValue(Row, 3, Start, false);
					}
				}
			}
		}

		const FFluxPrimeRuntimeAnimationClip& ActiveClip = Clips[Active];
		const int32 Length = ClipLength(ActiveClip);
		const double Frames = ElapsedFrames(Start, Now);
		const double Completed = FMath::FloorToDouble(Frames / Length);
		Cycle = static_cast<uint32>(Completed);
		Cursor = static_cast<float>(ActiveClip.StartFrame + (Frames - Completed * Length));
	}
	
	int32 UpdateAnimation(int16 Row, int32 Archetype, int16 EntityID, int8 State,
		const FFluxPrimeRuntimeStateClipRange& Target, const FPlaybackBuffers& Playback,
		int8& AnimState, float& Start, float& Cursor, float Now)
	{
#if defined(FLUXPRIME_VERBOSE_TRACE) && FLUXPRIME_VERBOSE_TRACE
		TRACE_CPUPROFILER_EVENT_SCOPE(FluxPrime_Animation_Systems_UpdateAnimation);
#endif
		const FFluxPrimeRuntimeStateClipRange* Previous = AnimState == State ? &Target : FindRange(Archetype, AnimState);
		// Unbound single-clip profiles use the spawner's negative cursor as their only reset marker.
		const int32 OldIndex = Playback.Clips
			? Playback.Clips[Row].ValueInt32
			: (Previous && Cursor >= 0.0f ? Previous->Start : INDEX_NONE);
		const bool bHasSource = Previous && OldIndex >= Previous->Start && OldIndex < Previous->Start + Previous->Count;
		// Resetting just the cursor requests a restart while retaining the bound clip for blending.
		if (AnimState == State && bHasSource && Cursor >= 0.0f)
		{
			return OldIndex;
		}

		// The system counter survives pool resets. Reusing a row with the same state and
		// ordinal still publishes a new serial, while ordinary loops keep the stored value.
		const uint32 Serial = ++SelectionSerial;
		const int32 Selected = Target.Count == 1
			? Target.Start
			: FluxPrimeAnimationNotifyCompile::SelectClip(
				Compiled, SessionSeed, Archetype, static_cast<uint32>(EntityID), State, Serial);
		if (Selected == INDEX_NONE)
		{
			return INDEX_NONE;
		}

		const FFluxPrimeRuntimeAnimationClip& Current = Compiled.Table.FlatClips[Selected];
		const FFluxPrimeRuntimeAnimationClip& Source = bHasSource ? Compiled.Table.FlatClips[OldIndex] : Current;
		SwitchAnimation(Row, Archetype, Current.StartFrame, Current.EndFrame, Source.StartFrame, Source.EndFrame,
			bHasSource ? Start : Now, Now);
		if (Playback.Clips)
		{
			Playback.Clips[Row].ValueInt32 = Selected;
		}
		if (Playback.Serials)
		{
			Playback.Serials[Row].ValueUint32 = Serial;
		}
		if (Playback.Cycles)
		{
			Playback.Cycles[Row].ValueUint32 = 0;
		}
		AnimState = State;
		Start = Now;
		Cursor = -1.0f;
		return Selected;
	}
	
	void SwitchAnimation(uint16 instanceIndexEntity, int32 type, uint16 currentStartFrame, uint16 currentEndFrame, uint16 previousStartFrame, uint16 previousEndFrame, float previousStartTime, float realTime)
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

	bool bHasAuthority = true;
	bool bNetworked = false;
	bool bReplicatedPlayback = false;
	uint32 SessionSeed = 0;
	uint32 SelectionSerial = 0;
	float LastGameTime = -1.0f;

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