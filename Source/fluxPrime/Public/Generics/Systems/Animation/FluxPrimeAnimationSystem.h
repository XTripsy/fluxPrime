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
		const TSharedPtr<FFluxPrimePresentationRelocatorStats>& ExternalStats) const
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
		if (ComponentsISMC)
		{
			Components.Reserve(ComponentsISMC->Num());
			for (const auto& Component : *ComponentsISMC)
			{
				Components.Add(Component.Get());
			}
		}

		TSharedRef<FFluxPrimePresentationRelocatorStats> StatsRef = ExternalStats.IsValid()
			? ExternalStats.ToSharedRef()
			: MakeShared<FFluxPrimePresentationRelocatorStats>();
		LastRelocatorStats = StatsRef;

		TSharedRef<FRelocatorBatchState> BatchState = MakeShared<FRelocatorBatchState>(Components.Num(), StatsRef);

		// No system/module address survives FInstancedStruct copies or teardown.
		return [Components = MoveTemp(Components), BatchState](int32 Archetype, int32 Source, int32 Destination)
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
			if (!Component || Component->NumCustomDataFloats < 6 || Source < 0 || Destination < 0 ||
				Source >= Component->GetInstanceCount() || Destination >= Component->GetInstanceCount()) return;

			const int32 Stride = Component->NumCustomDataFloats;
			if (Source * Stride + 6 > Component->PerInstanceSMCustomData.Num()) return;

			for (int32 Field = 0; Field < 6; ++Field)
			{
				Component->SetCustomDataValue(Destination, Field,
					Component->PerInstanceSMCustomData[Source * Stride + Field], false);
			}

			++BatchState->Stats->RelocatedRowCount;
			if (BatchState->BatchDepth > 0)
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
				if (Range.bRerollOnLoop)
				{
					UE_LOG(LogFluxPrime, Error, TEXT("Animation archetype %d state %d loop reroll is not enabled yet."), Archetype, State);
					return false;
				}
				if (Range.Count == 1) continue;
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
				if (Range.AuthorityPolicy == EFluxPrimeAnimationAuthorityPolicy::Gameplay && (bNetworked || !bHasAuthority))
				{
					UE_LOG(LogFluxPrime, Error, TEXT("Animation archetype %d state %d requires replicated gameplay playback."), Archetype, State);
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
		SessionSeed = context.sessionSeed;
		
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

		int32 indexDataID = 0;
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

			FPlaybackBuffers Playback;
			if (!PlaybackRowIDs.IsEmpty())
			{
				const auto& IDs = PlaybackRowIDs[indexDataID];
				Playback.Clips = reinterpret_cast<FFluxPrimeWrapperInt32*>(dataStore.GetRawBufferData(IDs.ActiveClipIndex));
				Playback.Serials = reinterpret_cast<FFluxPrimeWrapperUint32*>(dataStore.GetRawBufferData(IDs.RestartSerial));
				Playback.Cycles = reinterpret_cast<FFluxPrimeWrapperUint32*>(dataStore.GetRawBufferData(IDs.Cycle));
			}

			for (int16 i = 0; i < dataStore.GetActiveEntityCount(); ++i)
			{
				const int8 State = entityDataState[i].ValueInt8;
				int8& AnimState = entityDataAnimState[i].ValueInt8;
				float& Start = entityDataStartTimeAnim[i].ValueFloat;
				float& Cursor = entityDataPreviousFrameAnim[i].ValueFloat;
				int32& Request = entityDataRequestAnimationNotify[i].ValueInt32;
				Request = INDEX_NONE;

				const auto* Target = FindRange(indexDataID, State);
				const int32 ClipIndex = Target ? UpdateAnimation(i, indexDataID, entityDataId[i].ValueInt16,
					State, *Target, Playback, AnimState, Start, Cursor, realTime) : INDEX_NONE;
				if (ClipIndex == INDEX_NONE)
				{
					if (Playback.Clips) Playback.Clips[i].ValueInt32 = INDEX_NONE;
					Cursor = -1.0f;
					continue;
				}

				const bool bEmit = (bHasAuthority || Target->AuthorityPolicy == EFluxPrimeAnimationAuthorityPolicy::Cosmetic)
					&& (Target->bForceNotify || entityDataCellId[i].ValueInt32 == SpatialGridSystem.GetSpatialGridSystemsCellID(entityDataTargetLocation[i]));
				PlayAnimation(Compiled.Table.FlatClips[ClipIndex], Start, Cursor, Request, realTime, bEmit);
			}

			indexDataID++;
		}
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

	struct FPlaybackBuffers
	{
		FFluxPrimeWrapperInt32* Clips = nullptr;
		FFluxPrimeWrapperUint32* Serials = nullptr;
		FFluxPrimeWrapperUint32* Cycles = nullptr;
	};

	const FFluxPrimeRuntimeStateClipRange* FindRange(int32 Archetype, int32 State) const
	{
		const auto& Table = Compiled.Table;
		if (State < 0 || State >= Table.GlobalStateCount) return nullptr;
		const int32 Slot = Archetype * Table.GlobalStateCount + State;
		if (!Table.StateClipRanges.IsValidIndex(Slot)) return nullptr;
		const auto& Range = Table.StateClipRanges[Slot];
		return Range.Count > 0 ? &Range : nullptr;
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
	
	void PlayAnimation(const FFluxPrimeRuntimeAnimationClip& Clip, float StartTime,
		float& Cursor, int32& Request, float Now, bool bEmit)
	{
#if defined(FLUXPRIME_VERBOSE_TRACE) && FLUXPRIME_VERBOSE_TRACE
		TRACE_CPUPROFILER_EVENT_SCOPE(FluxPrime_Animation_Systems_PlayAnimation);
#endif
		const int32 Length = int32(Clip.EndFrame) - Clip.StartFrame + 1;
		const float Current = Clip.StartFrame + FMath::Fmod((Now - StartTime) * SourceFrameRate, float(Length));
		if (bEmit && Clip.NotifyRange.Count > 0) PlayAnimationNotify(Clip.NotifyRange, Request, Current, Cursor);
		Cursor = Current;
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
			const FFluxCrowdsRuntimeAnimationNotify& Notify = Compiled.Table.FlatNotifies[i];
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
	uint32 SessionSeed = 0;
	uint32 SelectionSerial = 0;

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
