#pragma once

#include "CoreMinimal.h"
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

namespace FluxPrimeCustomDataLayout
{
	// VAT blend source start time, start frame, end frame, then the same three destination fields.
	inline constexpr int32 AnimationFloatCount = 6;
	inline constexpr int32 ReactionStartTimeIndex = AnimationFloatCount;
	inline constexpr int32 ReactionAngleIndex = ReactionStartTimeIndex + 1;
	inline constexpr int32 TotalCustomDataFloatCount = ReactionAngleIndex + 1;
	inline constexpr float DefaultReactionStartTime = -100.0f;
	inline constexpr float DefaultReactionAngle = 0.0f;

	/** Writes both reaction fields. The caller owns the render-state flush. */
	inline bool SetReaction(UInstancedStaticMeshComponent& Component, int32 Row, float StartTime, float Angle)
	{
		if (Component.NumCustomDataFloats < TotalCustomDataFloatCount
			|| Row < 0 || Row >= Component.GetInstanceCount()
			|| int64(Row) * Component.NumCustomDataFloats + TotalCustomDataFloatCount > Component.PerInstanceSMCustomData.Num())
		{
			return false;
		}

		Component.SetCustomDataValue(Row, ReactionStartTimeIndex, StartTime, false);
		Component.SetCustomDataValue(Row, ReactionAngleIndex, Angle, false);
		return true;
	}
}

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

/** Local correction, separate from the active blend source. ClipIndex is the presence flag.
 * LocalStartSeconds is the client arrival time minus the sampled phase, in game seconds. */
USTRUCT()
struct FLUXPRIME_API FFluxPrimePendingAnimationSample
{
	GENERATED_BODY()

	int32 ClipIndex = INDEX_NONE;
	uint32 RestartSerial = 0;
	float LocalStartSeconds = 0.f;
};

static_assert(sizeof(FFluxPrimePendingAnimationSample) == 12);

struct FLUXPRIME_API FFluxPrimeAnimationRowIDs
{
	int16 ActiveClipIndex = INDEX_NONE;
	int16 RestartSerial = INDEX_NONE;
	int16 Cycle = INDEX_NONE;
	int16 PendingSample = INDEX_NONE;
};

/**
 * Crowds schema under fluxPrime.Data.Crowds. All four columns are allocated on server
 * and client (24 bytes/row). Only clients consume corrections. The active index
 * determines serial validity so all uint32 serial values remain usable.
 * EntityActiveClipIndex       FFluxPrimeWrapperInt32           4 bytes, global or INDEX_NONE
 * EntityAnimationRestartSerial FFluxPrimeWrapperUint32         4 bytes, activation/restart
 * EntityAnimationCycle         FFluxPrimeWrapperUint32         4 bytes, completed cycles
 * EntityPendingAnimationSample FFluxPrimePendingAnimationSample 12 bytes, local correction
 */
USTRUCT(BlueprintType)
struct FLUXPRIME_API FFluxPrimeAnimationRowConfig
{
	GENERATED_BODY()

	FFluxPrimeAnimationRowConfig()
	{
		ActiveClipIndex.ExpectedStructType = FFluxPrimeWrapperInt32::StaticStruct();
		RestartSerial.ExpectedStructType = FFluxPrimeWrapperUint32::StaticStruct();
		Cycle.ExpectedStructType = FFluxPrimeWrapperUint32::StaticStruct();
		PendingSample.ExpectedStructType = FFluxPrimePendingAnimationSample::StaticStruct();
	}

	bool IsValid() const
	{
		return ActiveClipIndex.EntityDataTag.IsValid() && RestartSerial.EntityDataTag.IsValid()
			&& Cycle.EntityDataTag.IsValid() && PendingSample.EntityDataTag.IsValid()
			&& RestartSerial.EntityDataTag != Cycle.EntityDataTag
			&& ActiveClipIndex.ExpectedStructType == FFluxPrimeWrapperInt32::StaticStruct()
			&& RestartSerial.ExpectedStructType == FFluxPrimeWrapperUint32::StaticStruct()
			&& Cycle.ExpectedStructType == FFluxPrimeWrapperUint32::StaticStruct()
			&& PendingSample.ExpectedStructType == FFluxPrimePendingAnimationSample::StaticStruct();
	}

	/** Resolve atomically, before any buffer is read. The pool owner also checks the client schema. */
	bool Resolve(const FFluxPrimeArchetypeDataStore& Store, int32 Archetype, FFluxPrimeAnimationRowIDs& Out,
		const UFluxPrimeDataStoreConfiguration* Schema = nullptr) const
	{
		Out = {};
		if (!IsValid())
		{
			UE_LOG(LogFluxPrime, Error, TEXT("Animation archetype %d requires complete, distinct playback bindings with the declared wrapper types."), Archetype);
			return false;
		}
		const int32 PoolSize = Store.GetTotalEntityCount();
		const int32 ActiveCount = Store.GetActiveEntityCount();
		if (PoolSize <= 0 || PoolSize > MAX_int16 || ActiveCount < 0 || ActiveCount > PoolSize)
		{
			UE_LOG(LogFluxPrime, Error, TEXT("Animation archetype %d has invalid row counts (active %d, pool %d)."),
				Archetype, ActiveCount, PoolSize);
			return false;
		}
		const auto Bind = [&](const FFluxPrimeDataConfig& Field, int16& ID)
		{
			const FGameplayTag Tag = Field.EntityDataTag;
			if (Schema && !Schema->DataConfigEditors.ContainsByPredicate([Tag](const auto& Entry)
				{ return Entry.DataTag == Tag && Entry.AvailableOnLocalClient; }))
			{
				UE_LOG(LogFluxPrime, Error, TEXT("Animation archetype %d tag '%s' is missing from the client schema."), Archetype, *Tag.ToString());
				return false;
			}
			if (Store.GetDataID(Tag) > MAX_int16 || !Store.TryResolveTag(Tag, Field.ExpectedStructType, ID))
			{
				UE_LOG(LogFluxPrime, Error, TEXT("Animation archetype %d cannot bind tag '%s' as %s."), Archetype,
					*Tag.ToString(), *Field.ExpectedStructType->GetName());
				return false;
			}
			if (Store.GetElementCount(ID) != PoolSize)
			{
				UE_LOG(LogFluxPrime, Error, TEXT("Animation archetype %d tag '%s' has %d rows, expected pool size %d."), Archetype,
					*Tag.ToString(), Store.GetElementCount(ID), PoolSize);
				return false;
			}
			return true;
		};
		FFluxPrimeAnimationRowIDs IDs;
		if (!Bind(ActiveClipIndex, IDs.ActiveClipIndex) || !Bind(RestartSerial, IDs.RestartSerial)
			|| !Bind(Cycle, IDs.Cycle) || !Bind(PendingSample, IDs.PendingSample)) return false;
		Out = IDs;
		return true;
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
		   && (PlaybackRows.IsEmpty() || (PlaybackRows.Num() == 1 && PlaybackRows[0].IsValid()));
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

	/** Leave empty for legacy single clips. Add exactly one binding set for variant playback. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	TArray<FFluxPrimeAnimationRowConfig> PlaybackRows;
};

USTRUCT(BlueprintType)
struct FLUXPRIME_API FFluxPrimeAnimationSystemsContext
{
	GENERATED_BODY()
	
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
	virtual EFluxPrimeOrderClass GetOrderClass() const override { return EFluxPrimeOrderClass::Animation; }

	/** Copies presentation only; datastore relocation already preserves playback and notify phase. */
	TFunction<void(int32, int32, int32)> CreatePresentationRelocator() const
	{
		return CreatePresentationRelocator(nullptr);
	}

	/** Overload exposing lightweight relocation/dirty-flush diagnostics to callers and tests. */
	TFunction<void(int32, int32, int32)> CreatePresentationRelocator(
		const TSharedPtr<FFluxPrimePresentationRelocatorStats>& ExternalStats,
		TFunction<void(int32)> MarkCustomDataDirty = {}) const
	{
		TSharedRef<FFluxPrimePresentationRelocatorStats> Stats = ExternalStats.IsValid()
			? ExternalStats.ToSharedRef()
			: MakeShared<FFluxPrimePresentationRelocatorStats>();
		LastRelocatorStats = Stats;
		return CreatePresentationRelocator(ComponentsISMC, Stats, MoveTemp(MarkCustomDataDirty));
	}

	static TFunction<void(int32, int32, int32)> CreatePresentationRelocator(
		const TArray<TObjectPtr<UInstancedStaticMeshComponent>>* Instances,
		const TSharedRef<FFluxPrimePresentationRelocatorStats>& Stats,
		TFunction<void(int32)> MarkCustomDataDirty)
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

		// No system/module address survives FInstancedStruct copies or teardown.
		return [Components = MoveTemp(Components), BatchState, MarkCustomDataDirty = MoveTemp(MarkCustomDataDirty)]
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
			if (!Component || Component->NumCustomDataFloats < FluxPrimeCustomDataLayout::AnimationFloatCount || Source < 0 || Destination < 0 ||
				Source >= Component->GetInstanceCount() || Destination >= Component->GetInstanceCount()) return;

			const int32 Stride = Component->NumCustomDataFloats;
			// Older six-float components still relocate VAT. Fields beyond this layout belong to the caller.
			const int32 FieldCount = Stride >= FluxPrimeCustomDataLayout::TotalCustomDataFloatCount
				? FluxPrimeCustomDataLayout::TotalCustomDataFloatCount : FluxPrimeCustomDataLayout::AnimationFloatCount;
			if (int64(FMath::Max(Source, Destination)) * Stride + FieldCount > Component->PerInstanceSMCustomData.Num()) return;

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

	/** Publish clips and their alias tables together, only after all profile checks succeed. */
	bool InitializeAnimationMapping(const TArray<TObjectPtr<UFluxPrimeAnimationData>>& resolvedAnimationData,
		int32 globalStateCount, const FFluxPrimeSystemFacts& NotifyFacts = {})
	{
		Compiled = {};
		FluxPrimeAnimationNotifyCompile::FCompiledAnimationTable Candidate;
		const auto Result = FluxPrimeAnimationNotifyCompile::Compile(
			resolvedAnimationData, GetStateID, GetNotifyID, globalStateCount, Candidate);
		if (!Result.bSuccess)
		{
			for (const auto& Error : Result.Errors)
			{
				UE_LOG(LogFluxPrime, Error, TEXT("Animation archetype %d state '%s' %s: %s"),
					Error.Archetype, *Error.StateTag.ToString(), *Error.Field, *Error.Message);
			}
			return false;
		}

		const FNotifyRoles Roles(NotifyFacts, GetNotifyID, bHasAuthority);
		for (int32 Archetype = 0; Archetype < resolvedAnimationData.Num(); ++Archetype)
		{
			const float Rate = resolvedAnimationData[Archetype]->SampleRate;
			if (!FMath::IsFinite(SourceFrameRate) || SourceFrameRate <= 0.0f || !FMath::IsNearlyEqual(Rate, SourceFrameRate))
			{
				UE_LOG(LogFluxPrime, Error, TEXT("Animation archetype %d VAT SampleRate %g differs from SourceFrameRate %g."),
					Archetype, Rate, SourceFrameRate);
				return false;
			}

			for (int32 State = 0; State < globalStateCount; ++State)
			{
				auto& Range = Candidate.Table.StateClipRanges[Archetype * globalStateCount + State];
				if (Range.Count == 0) continue;
				Range.AuthorityPolicy = Roles.Classify(Candidate.Table, Range);
				if (Range.bRerollOnLoop && Range.AuthorityPolicy != EFluxPrimeAnimationAuthorityPolicy::Cosmetic)
				{
					UE_LOG(LogFluxPrime, Error, TEXT("Animation archetype %d state %d loop reroll requires proven cosmetic playback."), Archetype, State);
					return false;
				}
				// Unbound legacy profiles still run their one baked clip.
				if (Range.Count == 1 && (!bNetworked || DataTagConfig.PlaybackRows.IsEmpty())) continue;
				if (DataTagConfig.PlaybackRows.Num() != 1)
				{
					UE_LOG(LogFluxPrime, Error, TEXT("Animation archetype %d state %d requires variant playback bindings."), Archetype, State);
					return false;
				}
				if (Range.AuthorityPolicy == EFluxPrimeAnimationAuthorityPolicy::Unknown)
				{
					UE_LOG(LogFluxPrime, Error, TEXT("Animation archetype %d state %d has missing or conflicting notify roles or inconsistent gameplay events."), Archetype, State);
					return false;
				}
				if (Range.AuthorityPolicy != EFluxPrimeAnimationAuthorityPolicy::Gameplay || (!bNetworked && bHasAuthority)) continue;
				if (!bReplicatedPlayback)
				{
					UE_LOG(LogFluxPrime, Error, TEXT("Animation archetype %d state %d requires replicated gameplay playback."), Archetype, State);
					return false;
				}
				if (Range.Count > int32(MAX_uint8) + 1)
				{
					UE_LOG(LogFluxPrime, Error, TEXT("Animation archetype %d state %d has %d replicated clips, exceeding the limit of 256."), Archetype, State, Range.Count);
					return false;
				}
			}
		}

		Compiled = MoveTemp(Candidate);
		return true;
	}

	const FFluxPrimeRuntimeAnimationNotifyTable& GetRuntimeNotifyTable() const
	{
		return Compiled.Table;
	}

	const FFluxPrimeRuntimeStateClipRange* FindRange(int32 Archetype, int32 State) const
	{
		const auto& Table = Compiled.Table;
		if (Archetype < 0 || Archetype > MAX_int8 || State < 0 || State >= Table.GlobalStateCount) return nullptr;
		const int32 Slot = Archetype * Table.GlobalStateCount + State;
		if (!Table.StateClipRanges.IsValidIndex(Slot)) return nullptr;
		const auto& Range = Table.StateClipRanges[Slot];
		return Range.Count > 0 ? &Range : nullptr;
	}

	/** Borrowed SoA columns for the lifetime of the initialized pool. */
	struct FPlaybackBuffers
	{
		// A count or generation can precede the row's first state in a later batch.
		// Ordinary spawns have a known state and reset the cursor to -1 instead.
		static constexpr float AwaitingState = -3.f;
		static constexpr float HoldingPose = -2.f;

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
			Clips[Row].ValueInt32 = INDEX_NONE;
			Serials[Row].ValueUint32 = 0;
			Cycles[Row].ValueUint32 = 0;
			Pending[Row] = {};
			AnimStates[Row].ValueInt8 = INDEX_NONE;
			Starts[Row].ValueFloat = 0.f;
			Cursors[Row].ValueFloat = AwaitingState;
			Requests[Row].ValueInt32 = INDEX_NONE;
		}
	};

	bool HasPlaybackBindings() const { return DataTagConfig.PlaybackRows.Num() == 1 && DataTagConfig.PlaybackRows[0].IsValid(); }
	bool UsesReplicatedPlayback() const { return bReplicatedPlayback; }
	TConstArrayView<int16> GetNotifyRequestIDs() const { return EntityDataRequestAnimationNotifyID; }

	bool BindReplicatedPlayback(const FFluxPrimeArchetypeDataStore& Store, int32 Archetype,
		int16 StateID, bool bAuthority, FPlaybackBuffers& Out) const
	{
		if (!IsAllDataValid || !bReplicatedPlayback || bAuthority != bHasAuthority
			|| !PlaybackRowIDs.IsValidIndex(Archetype) || StateID != EntityDataStateID[Archetype]) return false;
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
		const float Phase = float((Frames - FMath::FloorToDouble(Frames / Length) * Length) / SourceFrameRate);
		// A float rounded to the exclusive end represents the next loop.
		return Phase == ClipDuration(Clip) ? 0.f : Phase;
	}

	/** Ticks where more than one notify triggered for a single entity (Option A diagnostics). */
	int64 GetNotifyOverlapCount() const
	{
		return NotifyOverlapCount;
	}

	void Initialized(const FFluxPrimeAnimationSystemsContext& context)
	{
		check(context.world);
		check(context.componentsISMC);
		check(context.resolvedAnimationData);
		check(context.getStateID);
		check(context.getNotifyID);
		check(context.dataStores);

		IsAllDataValid = true;

		int32 countData = context.dataStores->Num();
		PlaybackRowIDs.Reset();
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
		GetStateID = context.getStateID;
		GetNotifyID = context.getNotifyID;
		bHasAuthority = context.hasAuthority;
		bNetworked = context.networked;
		bReplicatedPlayback = bNetworked && context.replicatedPlayback && HasPlaybackBindings();
		SessionSeed = context.sessionSeed;
		LastGameTime = -1.f;
		
		if (!InitializeAnimationMapping(*context.resolvedAnimationData, context.globalStateCount, context.notifyFacts))
		{
			IsAllDataValid = false;
			return;
		}
		
		if (countData != context.resolvedAnimationData->Num() || countData != context.componentsISMC->Num()
			|| DataTagConfig.PlaybackRows.Num() > 1)
		{
			UE_LOG(LogFluxPrime, Error, TEXT("Animation requires matching store, asset and component counts and at most one playback binding set."));
			IsAllDataValid = false;
			return;
		}
		if (!DataTagConfig.PlaybackRows.IsEmpty())
		{
			const auto& Playback = DataTagConfig.PlaybackRows[0];
			const FGameplayTag ClipTag = Playback.ActiveClipIndex.EntityDataTag;
			if (ClipTag.IsValid() && (ClipTag == DataTagConfig.EntityDataCellIdConfig.EntityDataTag
				|| ClipTag == DataTagConfig.EntityDataRequestAnimationNotifyConfig.EntityDataTag))
			{
				UE_LOG(LogFluxPrime, Error, TEXT("Active clip tag '%s' cannot share the cell ID or notify request buffer."), *ClipTag.ToString());
				IsAllDataValid = false;
				return;
			}
			PlaybackRowIDs.SetNum(countData);
			for (int32 Index = 0; Index < countData; ++Index)
			{
				if (!Playback.Resolve((*context.dataStores)[Index], Index, PlaybackRowIDs[Index]))
				{
					PlaybackRowIDs.Reset();
					IsAllDataValid = false;
					return;
				}
			}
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
				UE_LOG(LogFluxPrime, Error, TEXT("Animation archetype %d requires distinct, pool-sized playback columns of the correct types."), indexDataId);
				IsAllDataValid = false;
				return;
			}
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

				const auto* Target = FindRange(indexDataID, State);
				const int16 EntityID = entityDataId[i].ValueInt16;
				if (bReplicatedPlayback && !bHasAuthority)
				{
					if (!Target || Target->AuthorityPolicy != EFluxPrimeAnimationAuthorityPolicy::Cosmetic
						|| Cursor <= FPlaybackBuffers::HoldingPose)
					{
						UpdateReplicatedAnimation(i, indexDataID, State, Target, Playback, Now);
						if (Playback.Pending[i].ClipIndex != INDEX_NONE) Playback.Pending[i] = {};
						continue;
					}
					if (Playback.Pending[i].ClipIndex != INDEX_NONE) Playback.Pending[i] = {};
				}
				const int32 ClipIndex = Target && FMath::IsFinite(Now) ? UpdateAnimation(i, indexDataID, EntityID,
					State, *Target, Playback, AnimState, Start, Cursor, Now) : INDEX_NONE;
				if (ClipIndex == INDEX_NONE || !FMath::IsFinite(Start) || Start > Now || !FMath::IsFinite(Cursor))
				{
					if (Playback.Clips) Playback.Clips[i].ValueInt32 = INDEX_NONE;
					Cursor = -1.0f;
					continue;
				}

				if (Cursor < 0.f)
				{
					// Entry/restart establishes the cursor without firing first-frame events.
					Cursor = Compiled.Table.FlatClips[ClipIndex].StartFrame;
					continue;
				}
				if (Now == LastGameTime) continue; // Freeze unpaid loops during a pause too.

				// Authoritative gameplay must advance and dispatch even with no viewer in this cell.
				const bool bGameplay = Target->AuthorityPolicy == EFluxPrimeAnimationAuthorityPolicy::Gameplay;
				const bool bEmit = (bHasAuthority || Target->AuthorityPolicy == EFluxPrimeAnimationAuthorityPolicy::Cosmetic)
					&& (Target->bForceNotify || (bReplicatedPlayback && bGameplay)
						|| entityDataCellId[i].ValueInt32 == SpatialGridSystem.GetSpatialGridSystemsCellID(entityDataTargetLocation[i]));
				FNotifyHits Hits;
				if (Target->bRerollOnLoop && Target->Count > 1)
				{
					AdvanceRerolls(i, indexDataID, EntityID, State, Playback, Start, Cursor, Now, bEmit, Hits);
				}
				else
				{
					AdvanceFixedClip(Compiled.Table.FlatClips[ClipIndex], Start, Cursor, Now,
						Playback.Cycles ? &Playback.Cycles[i].ValueUint32 : nullptr, bEmit, Hits);
				}
				Request = Hits.Last;
				if (Hits.bOverlap) ++NotifyOverlapCount;
			}

			indexDataID++;
		}
		LastGameTime = Now;
	}

private:
	/** Initialization only. A client cosmetic handler cannot override a server gameplay tag. */
	struct FNotifyRoles
	{
		FNotifyRoles(const FFluxPrimeSystemFacts& Facts, const FGetNotifyID& Resolve, bool bAuthority)
		{
			if (!Resolve.IsSet()) return;
			const auto Role = bAuthority ? EFluxPrimeConfigRole::Server : EFluxPrimeConfigRole::Client;
			for (const auto& Fact : Facts.GameplayNotifyTags)
			{
				if (Fact.Role != EFluxPrimeConfigRole::Client) Gameplay.Add(Resolve(Fact.Tag));
			}
			for (const auto& Fact : Facts.CosmeticNotifyTags)
			{
				const int32 ID = Resolve(Fact.Tag);
				if (Gameplay.Contains(ID)) Conflicts.Add(ID);
				if (Fact.Role == Role || Fact.Role == EFluxPrimeConfigRole::Any) Cosmetic.Add(ID);
			}
		}

		EFluxPrimeAnimationAuthorityPolicy Classify(const FFluxPrimeRuntimeAnimationNotifyTable& Table,
			const FFluxPrimeRuntimeStateClipRange& Range) const
		{
			using EPolicy = EFluxPrimeAnimationAuthorityPolicy;
			TArray<int32, TInlineAllocator<4>> Required;
			for (int32 Offset = 0; Offset < Range.Count; ++Offset)
			{
				const auto& Slice = Table.FlatClips[Range.Start + Offset].NotifyRange;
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

		TSet<int32> Gameplay, Cosmetic, Conflicts;
	};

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
		if (PlaybackRowIDs.IsEmpty()) return Result;
		const auto& IDs = PlaybackRowIDs[Archetype];
		Result.Clips = reinterpret_cast<FFluxPrimeWrapperInt32*>(Store.GetRawBufferData(IDs.ActiveClipIndex));
		Result.Serials = reinterpret_cast<FFluxPrimeWrapperUint32*>(Store.GetRawBufferData(IDs.RestartSerial));
		Result.Cycles = reinterpret_cast<FFluxPrimeWrapperUint32*>(Store.GetRawBufferData(IDs.Cycle));
		Result.Pending = reinterpret_cast<FFluxPrimePendingAnimationSample*>(Store.GetRawBufferData(IDs.PendingSample));
		return Result;
	}

	struct FNotifyHits
	{
		int32 Last = INDEX_NONE;
		bool bOverlap = false;
	};

	// Slices are stable-sorted. Scan chronological segments into one result per entity tick.
	void ScanNotifies(const FFluxPrimeRuntimeAnimationClip& Clip, float After, float Through, FNotifyHits& Hits) const
	{
#if defined(FLUXPRIME_VERBOSE_TRACE) && FLUXPRIME_VERBOSE_TRACE
		TRACE_CPUPROFILER_EVENT_SCOPE(FluxPrime_Animation_Systems_PlayNotifyAnimation);
#endif
		const auto& Range = Clip.NotifyRange;
		for (int32 I = Range.Start; I < Range.Start + Range.Count; ++I)
		{
			const auto& Notify = Compiled.Table.FlatNotifies[I];
			if (Notify.AnimationNotifyFrame > Through) break;
			if (Notify.AnimationNotifyFrame <= After) continue;
			Hits.bOverlap |= Hits.Last != INDEX_NONE;
			Hits.Last = Notify.AnimationNotifyID;
		}
	}

	static int32 ClipLength(const FFluxPrimeRuntimeAnimationClip& Clip)
	{
		return int32(Clip.EndFrame) - int32(Clip.StartFrame) + 1;
	}

	double ElapsedFrames(float Start, float Now) const
	{
		// VAT start times are floats. Recognize an exact frame expressed in that same clock.
		const double Frames = (double(Now) - Start) * SourceFrameRate;
		const double Next = FMath::CeilToDouble(Frames);
		return float(Start + Next / SourceFrameRate) == Now ? Next : Frames;
	}

	void AdvanceFixedClip(const FFluxPrimeRuntimeAnimationClip& Clip, float Start, float& Cursor,
		float Now, uint32* Cycle, bool bEmit, FNotifyHits& Hits) const
	{
		const int32 Length = ClipLength(Clip);
		const double Frames = ElapsedFrames(Start, Now);
		const double Completed = FMath::FloorToDouble(Frames / Length);
		const float Current = float(Clip.StartFrame + (Frames - Completed * Length));
		// Legacy single-clip rows have no cycle column. Their start time stays fixed across wraps.
		const double Previous = Cycle ? double(*Cycle) : LastGameTime > Start
			? FMath::FloorToDouble(ElapsedFrames(Start, LastGameTime) / Length) : 0.;
		if (Cycle) *Cycle = uint32(Completed);
		if (bEmit && Clip.NotifyRange.Count > 0)
		{
			if (Completed > Previous)
			{
				ScanNotifies(Clip, Cursor, Clip.EndFrame, Hits);
				// Identical whole loops can only repeat the same last event and set overlap.
				if (Completed - Previous > 1.)
				{
					ScanNotifies(Clip, -1.f, Clip.EndFrame, Hits);
					if (Completed - Previous > 2.) Hits.bOverlap = true;
				}
				Cursor = -1.f;
			}
			ScanNotifies(Clip, Cursor, Current, Hits);
		}
		Cursor = Current;
	}

	void AdvanceRerolls(int16 Row, int32 Archetype, int16 EntityID, int8 State, const FPlaybackBuffers& Playback,
		float& Start, float& Cursor, float Now, bool bEmit, FNotifyHits& Hits)
	{
		// Variable durations require a draw per boundary. Leave Start at the last paid
		// boundary so the next advancing game tick includes any remaining hitch time.
		constexpr int32 MaxLoopsPerTick = 8;
		int32& Index = Playback.Clips[Row].ValueInt32;
		uint32& Cycle = Playback.Cycles[Row].ValueUint32;
		const auto* Clip = &Compiled.Table.FlatClips[Index];
		double Remaining = ElapsedFrames(Start, Now);
		const double Origin = Start;
		int32 PaidFrames = 0;
		const auto* Previous = Clip;
		float PreviousStart = Start;
		for (int32 Loop = 0; Loop < MaxLoopsPerTick && Remaining >= ClipLength(*Clip); ++Loop)
		{
			const int32 Length = ClipLength(*Clip);
			if (bEmit) ScanNotifies(*Clip, Cursor, Clip->EndFrame, Hits);
			const int32 Selected = FluxPrimeAnimationNotifyCompile::SelectClip(Compiled, SessionSeed, Archetype,
				uint32(EntityID), State, Playback.Serials[Row].ValueUint32 + Cycle + 1u);
			if (Selected == INDEX_NONE)
			{
				Index = INDEX_NONE;
				Cursor = -1.f;
				Hits = {};
				return;
			}

			Previous = Clip;
			PreviousStart = Start;
			Remaining -= Length;
			PaidFrames += Length;
			Start = float(Origin + PaidFrames / double(SourceFrameRate));
			Index = Selected;
			Clip = &Compiled.Table.FlatClips[Index];
			++Cycle;
			// A suppressed hitch may already have consumed events beyond this boundary.
			Cursor = Clip->StartFrame + FMath::Max(-1.f, Cursor - Previous->StartFrame - Length);
		}

		if (PaidFrames > 0)
		{
			SwitchAnimation(Row, Archetype, Clip->StartFrame, Clip->EndFrame,
				Previous->StartFrame, Previous->EndFrame, PreviousStart, Start);
		}
		const bool bInDebt = Remaining >= ClipLength(*Clip);
		const float Current = Clip->StartFrame + (bInDebt ? 0.f : float(Remaining));
		if (bEmit) ScanNotifies(*Clip, Cursor, Current, Hits);
		// While filtered, consume the entire interval even if selection owes more loops.
		// Carry that notify cursor forward in clip-relative frames until playback catches up.
		Cursor = !bEmit && bInDebt ? Clip->StartFrame + float(Remaining) : FMath::Max(Cursor, Current);
	}
	
	/** Clients never select or scan gameplay clips. Corrections only move the presentation clock. */
	void UpdateReplicatedAnimation(int16 Row, int32 Archetype, int8 State,
		const FFluxPrimeRuntimeStateClipRange* Target, const FPlaybackBuffers& Playback, float Now)
	{
		const auto& Sample = Playback.Pending[Row];
		int8& AnimState = Playback.AnimStates[Row].ValueInt8;
		float& Start = Playback.Starts[Row].ValueFloat;
		float& Cursor = Playback.Cursors[Row].ValueFloat;
		int32& Active = Playback.Clips[Row].ValueInt32;
		uint32& Serial = Playback.Serials[Row].ValueUint32;
		uint32& Cycle = Playback.Cycles[Row].ValueUint32;
		const auto* Previous = AnimState == State ? Target : FindRange(Archetype, AnimState);
		const bool bHasSource = Previous && Active >= Previous->Start && Active < Previous->Start + Previous->Count
			&& Cursor >= 0.f && FMath::IsFinite(Start) && Start <= Now;
		const bool bHasSample = Target && Target->AuthorityPolicy == EFluxPrimeAnimationAuthorityPolicy::Gameplay
			&& Sample.ClipIndex >= Target->Start && Sample.ClipIndex < Target->Start + Target->Count
			&& FMath::IsFinite(Sample.LocalStartSeconds) && Sample.LocalStartSeconds <= Now;
		const bool bContinuing = bHasSource && AnimState == State;
		if (!FMath::IsFinite(Now) || (!bHasSample && !bContinuing))
		{
			// Write a stationary frame once, including after a pool reset. No clip is selected.
			if (Cursor != FPlaybackBuffers::HoldingPose || Active != INDEX_NONE)
			{
				SwitchAnimation(Row, Archetype, 0, 0, 0, 0, 0.f, 0.f);
				Playback.Invalidate(Row);
				Cursor = FPlaybackBuffers::HoldingPose;
			}
			return;
		}

		const auto& Clips = Compiled.Table.FlatClips;
		if (bHasSample)
		{
			const auto& Clip = Clips[Sample.ClipIndex];
			if (!bContinuing || Active != Sample.ClipIndex || Serial != Sample.RestartSerial)
			{
				const auto& Source = bHasSource ? Clips[Active] : Clip;
				SwitchAnimation(Row, Archetype, Clip.StartFrame, Clip.EndFrame, Source.StartFrame, Source.EndFrame,
					bHasSource ? Start : Sample.LocalStartSeconds, Sample.LocalStartSeconds);
				Active = Sample.ClipIndex;
				Serial = Sample.RestartSerial;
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
					if (ComponentsISMC)
					{
						(*ComponentsISMC)[Archetype]->SetCustomDataValue(Row, 3, Start, false);
					}
				}
			}
		}

		FNotifyHits Ignored;
		AdvanceFixedClip(Clips[Active], Start, Cursor, Now, &Cycle, false, Ignored);
	}

	int32 UpdateAnimation(int16 Row, int32 Archetype, int16 EntityID, int8 State,
		const FFluxPrimeRuntimeStateClipRange& Target, const FPlaybackBuffers& Playback,
		int8& AnimState, float& Start, float& Cursor, float Now)
	{
#if defined(FLUXPRIME_VERBOSE_TRACE) && FLUXPRIME_VERBOSE_TRACE
		TRACE_CPUPROFILER_EVENT_SCOPE(FluxPrime_Animation_Systems_UpdateAnimation);
#endif
		const auto* Previous = AnimState == State ? &Target : FindRange(Archetype, AnimState);
		// Unbound single-clip profiles use the spawner's negative cursor as their only reset marker.
		const int32 OldIndex = Playback.Clips ? Playback.Clips[Row].ValueInt32
			: (Previous && Cursor >= 0.f ? Previous->Start : INDEX_NONE);
		const bool bHasSource = Previous && OldIndex >= Previous->Start && OldIndex < Previous->Start + Previous->Count;
		// Resetting just the cursor requests a restart while retaining the bound clip for blending.
		if (AnimState == State && bHasSource && Cursor >= 0.f) return OldIndex;

		// The system counter survives pool resets. Reusing a row with the same state and
		// ordinal still publishes a new serial, while ordinary loops keep the stored value.
		const uint32 Serial = ++SelectionSerial;
		const int32 Selected = Target.Count == 1 ? Target.Start
			: FluxPrimeAnimationNotifyCompile::SelectClip(Compiled, SessionSeed, Archetype, uint32(EntityID), State, Serial);
		if (Selected == INDEX_NONE) return INDEX_NONE;

		const auto& Current = Compiled.Table.FlatClips[Selected];
		const auto& Source = bHasSource ? Compiled.Table.FlatClips[OldIndex] : Current;
		SwitchAnimation(Row, Archetype, Current.StartFrame, Current.EndFrame, Source.StartFrame, Source.EndFrame,
			bHasSource ? Start : Now, Now);
		if (Playback.Clips)
		{
			Playback.Clips[Row].ValueInt32 = Selected;
			Playback.Serials[Row].ValueUint32 = Serial;
			Playback.Cycles[Row].ValueUint32 = 0;
		}
		AnimState = State;
		Start = Now;
		Cursor = -1.f;
		return Selected;
	}

	void SwitchAnimation(uint16 instanceIndexEntity, int32 type, uint16 currentStartFrame, uint16 currentEndFrame, uint16 previousStartFrame, uint16 previousEndFrame, float previousStartTime, float realTime)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(FluxPrime_Animation_Systems_Switch);
		
		if (!ComponentsISMC) return;
		check(ComponentsISMC->IsValidIndex(type));
	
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
	
	FluxPrimeAnimationNotifyCompile::FCompiledAnimationTable Compiled;
	bool bHasAuthority = true;
	bool bNetworked = false;
	bool bReplicatedPlayback = false;
	uint32 SessionSeed = 0;
	uint32 SelectionSerial = 0;
	float LastGameTime = -1.f;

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
