#pragma once

#include "CoreMinimal.h"
#include "fluxPrime.h"
#include "Generics/Systems/FluxPrimeSpatialGridSystem.h"
#include "Generics/Systems/Animation/FluxPrimeAnimationSystem.h"
#include "Framework/Systems/FluxPrimeSnapshotSystem.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperInt.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperBool.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperFloat.h"
#include "Data/FluxPrimeCrowdsPayloadData.h"
#include "Framework/Systems/FluxPrimeBaseSystem.h"
#include "Framework/Configurations/FluxPrimeSystemsConfiguration.h"
#include "FluxPrimeCrowdsSnapshotSystem.generated.h"

USTRUCT(BlueprintType)
struct FLUXPRIMECROWDS_API FSnapshotSystemDataTagConfig
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataIdConfig;
	
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataCellIdConfig;
	
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataStateConfig;
	
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataLocationConfig;
	
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataCurrentWaypointLocationConfig;
	
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataTargetLocationConfig;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataConditionAliveConfig;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataRotationConfig;

	/** Written on the client so interpolation has a sample timestamp. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataSnapshotSampleTimeConfig;

	/** Written on the client so interpolation can lerp yaw from the authoritative facing. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataSnapshotTargetRotationConfig;

	/** The previous sample's target, kept so the client eases between two real samples. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataSnapshotPrevLocationConfig;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataSnapshotPrevRotationConfig;

	/** Server-reported spacing of the newest sample; becomes the interpolation window length. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataSnapshotIntervalConfig;

	/** Client time the newest sample landed, so the window is evaluated without network latency. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataSnapshotConsumedTimeConfig;
	
	bool IsValid() const
	{
		return EntityDataIdConfig.EntityDataTag.IsValid() 
		   && EntityDataCellIdConfig.EntityDataTag.IsValid()
		   && EntityDataStateConfig.EntityDataTag.IsValid()
		   && EntityDataLocationConfig.EntityDataTag.IsValid()
		   && EntityDataCurrentWaypointLocationConfig.EntityDataTag.IsValid()
		   && EntityDataTargetLocationConfig.EntityDataTag.IsValid()
		   && EntityDataConditionAliveConfig.EntityDataTag.IsValid()
		   && EntityDataRotationConfig.EntityDataTag.IsValid()
		   && EntityDataSnapshotSampleTimeConfig.EntityDataTag.IsValid()
		   && EntityDataSnapshotTargetRotationConfig.EntityDataTag.IsValid()
		   && EntityDataSnapshotPrevLocationConfig.EntityDataTag.IsValid()
		   && EntityDataSnapshotPrevRotationConfig.EntityDataTag.IsValid()
		   && EntityDataSnapshotIntervalConfig.EntityDataTag.IsValid()
		   && EntityDataSnapshotConsumedTimeConfig.EntityDataTag.IsValid();
	}
};

/** Initialization inputs. The outbound sink is domain-neutral. */
USTRUCT()
struct FLUXPRIMECROWDS_API FFluxPrimeSnapshotSystemContext
{
	GENERATED_BODY()
	
	UPROPERTY()
	TObjectPtr<UWorld> world = nullptr;
	
	TArray<FFluxPrimeArchetypeDataStore>* dataStores = nullptr;
	FOnFluxPrimePayload* onOutboundPayload = nullptr;
	bool hasAuthority = false;
	TFunction<void(int32, int32)> ResetClientReaction;
};

/**
 * Crowd specialization of the core snapshot system.
 *
 * The base owns cadence, batching, bounds safety, sequence stamps, and staging. This type owns
 * only what is crowd-specific: the neighbour-cell plus distance LOD relevancy score, the row wire
 * format (including travel yaw), and the client apply that writes the authoritative waypoint.
 *
 * The struct name and module path are unchanged so existing SystemsConfiguration fragments load
 * without a CoreRedirect.
 */
USTRUCT(BlueprintType)
struct FLUXPRIMECROWDS_API FFluxPrimeCrowdsSnapshotSystem : public FFluxPrimeSnapshotSystem
{
	GENERATED_BODY()
	
public:
	void SetInterpolationSampleGap(float MaxGap) { MaxReactionSampleGap = MaxGap; }

	int32 FindReactionRow(const FFluxPrimeArchetypeDataStore& Store, int32 Archetype, const FVector& Position,
		float MaxDistance, float AmbiguityMargin) const
	{
		const int16 LocationID = BufferID(EntityDataCurrentWaypointLocationID, Archetype);
		const int16 AliveID = BufferID(EntityDataConditionAliveID, Archetype);
		if (!Store.IsValidBufferIndex(LocationID) || Position.ContainsNaN()
			|| !FMath::IsFinite(MaxDistance) || MaxDistance <= 0.f) return INDEX_NONE;

		const auto* Locations = reinterpret_cast<const FVector*>(Store.GetRawBufferData(LocationID));
		const auto* Alive = Store.IsValidBufferIndex(AliveID)
			? reinterpret_cast<const FFluxPrimeWrapperBool*>(Store.GetRawBufferData(AliveID)) : nullptr;
		const auto* AwaitingRows = PendingCompactionRows.IsValidIndex(Archetype) ? &PendingCompactionRows[Archetype] : nullptr;
		int32 Count = FMath::Min(Store.GetActiveEntityCount(), Store.GetElementCount(LocationID));
		if (Alive) Count = FMath::Min(Count, Store.GetElementCount(AliveID));
		if (!Locations) return INDEX_NONE;

		const int16 ArrivalID = BufferID(EntityDataSnapshotConsumedTimeID, Archetype);
		const int16 SampleID = BufferID(EntityDataSnapshotSampleTimeID, Archetype);
		const auto* Arrivals = Store.GetElementCount(ArrivalID) >= Count
			? reinterpret_cast<const FFluxPrimeWrapperFloat*>(Store.GetRawBufferData(ArrivalID)) : nullptr;
		const auto* Samples = Store.GetElementCount(SampleID) >= Count
			? reinterpret_cast<const FFluxPrimeWrapperFloat*>(Store.GetRawBufferData(SampleID)) : nullptr;
		const double OldestArrival = GetSampleArrivalTime() - MaxReactionSampleGap;
		const double MaxDistanceSquared = FMath::Square(double(MaxDistance));
		double BestSquared = TNumericLimits<double>::Max();
		double SecondSquared = TNumericLimits<double>::Max();
		int32 BestRow = INDEX_NONE;
		for (int32 Row = 0; Row < Count; ++Row)
		{
			if ((Alive && !Alive[Row].ValueBool) || (AwaitingRows && AwaitingRows->IsValidIndex(Row) && (*AwaitingRows)[Row])) continue;
			if (Samples && Arrivals && Samples[Row].ValueFloat > 0.f && Arrivals[Row].ValueFloat < OldestArrival) continue;
			const double DistanceSquared = FVector::DistSquared(Position, Locations[Row]);
			if (!FMath::IsFinite(DistanceSquared) || DistanceSquared > MaxDistanceSquared) continue;

			if (DistanceSquared < BestSquared)
			{
				SecondSquared = BestSquared;
				BestSquared = DistanceSquared;
				BestRow = Row;
			}
			else
			{
				SecondSquared = FMath::Min(SecondSquared, DistanceSquared);
			}
		}
		const double Margin = FMath::IsFinite(AmbiguityMargin) ? FMath::Max(AmbiguityMargin, 0.f) : 0.0;
		if (SecondSquared <= MaxDistanceSquared && (SecondSquared == BestSquared
			|| FMath::Sqrt(SecondSquared) - FMath::Sqrt(BestSquared) < Margin)) return INDEX_NONE;
		return BestRow;
	}

	virtual void ValidateConfiguration(const FFluxPrimeConfigurationView& View,
		TArray<FFluxPrimeConfigDiagnostic>& Out) const override
	{
		if (GetMaxBandwidthBuffer() < 1)
		{
			FluxPrimeCapabilities::AddDiagnostic(Out, EFluxPrimeConfigSeverity::Error,
				TEXT("Snapshot.ZeroBandwidth"), TEXT("MaxBandwidthBuffer"),
				FString::Printf(TEXT("MaxBandwidthBuffer is %d; the snapshot system stages at least one row per batch."),
					GetMaxBandwidthBuffer()),
				EFluxPrimeConfigRole::Any, View.SystemsConfiguration,
				TEXT("Set MaxBandwidthBuffer to at least 1."));
		}
	}

private:
	UPROPERTY(EditAnywhere)
	FSnapshotSystemDataTagConfig DataTagConfig;
	
	UPROPERTY(EditAnywhere)
	FFluxPrimeSpatialGridSystem SpatialGridSystems = FFluxPrimeSpatialGridSystem();
	
	TArray<int16> EntityDataIdID, EntityDataCellIdID, EntityDataStateID, EntityDataLocationID,
		EntityDataCurrentWaypointLocationID, EntityDataTargetLocationID, EntityDataConditionAliveID,
		EntityDataRotationID, EntityDataSnapshotSampleTimeID, EntityDataSnapshotTargetRotationID,
		EntityDataSnapshotPrevLocationID, EntityDataSnapshotPrevRotationID,
		EntityDataSnapshotIntervalID, EntityDataSnapshotConsumedTimeID;

	/** Cached per-archetype buffers, refreshed once per snapshot tick instead of per row. */
	struct FArchetypeView
	{
		FFluxPrimeWrapperInt32* CellId = nullptr;
		FFluxPrimeWrapperInt8* State = nullptr;
		FFluxPrimeWrapperBool* Alive = nullptr;
		const FVector* Location = nullptr;
		const FVector* TargetLocation = nullptr;
		const FRotator* Rotation = nullptr;
	};

	TArray<FArchetypeView> ArchetypeViews;
	TFunction<void(int32, int32)> ResetClientReaction;
	/** A generation can arrive in several sparse batches. Old positions cannot identify moved rows. */
	TArray<TBitArray<>> PendingCompactionRows;
	float MaxReactionSampleGap = 1.5f;

	/** Reused payload instance: arrays keep capacity, so a steady-state tick does not allocate. */
	FInstancedStruct PayloadInstance;

	float CellSize = 1.0f;
	float CellWidth = 1.0f;
	float CellHeight = 1.0f;
	FVector GridOrigin = FVector::ZeroVector;

private:
	/**
	 * True when the entity cell is one of the nine cells around the agent's target cell.
	 *
	 * The ids are built exactly as the previous per-entity fill did, including the wrap
	 * aliasing an out-of-range neighbor column produces on a row edge.
	 */
	static bool IsNeighborCellId(const int32 entityCellId, const int32 agentCellX, const int32 agentCellY, const int32 cellWidth)
	{
		const int32 centerCellId = (agentCellY * cellWidth) + agentCellX;
		if (entityCellId == centerCellId) return true;

		for (int32 y = -1; y <= 1; ++y)
		{
			for (int32 x = -1; x <= 1; ++x)
			{
				if (x == 0 && y == 0) continue;
				if ((agentCellY + y) * cellWidth + (agentCellX + x) == entityCellId) return true;
			}
		}

		return false;
	}

	/**
	 * Resolves a buffer a client can run without.
	 *
	 * A profile that replicates without interpolation simply omits these tags, so a missing or
	 * mistyped input leaves the id unset and the system valid instead of disabling replication.
	 */
	void TryResolvedOptionalData(FFluxPrimeArchetypeDataStore& dataStore,
		const FFluxPrimeDataConfig& dataConfig, int16& dataID)
	{
		dataID = INDEX_NONE;
		if (!dataConfig.EntityDataTag.IsValid() || dataConfig.ExpectedStructType == nullptr) return;
		dataStore.TryResolveTag(dataConfig.EntityDataTag, dataConfig.ExpectedStructType, dataID);
	}

	/** Buffer id for one archetype, or INDEX_NONE when the profile does not provide it. */
	static int16 BufferID(const TArray<int16>& IDs, int32 archetype)
	{
		return IDs.IsValidIndex(archetype) ? IDs[archetype] : static_cast<int16>(INDEX_NONE);
	}

	/** Highest row the configured buffers can hold for this archetype. */
	int32 GetBufferRowLimit(const FFluxPrimeArchetypeDataStore& dataStore, int32 archetype) const
	{
		if (!EntityDataCurrentWaypointLocationID.IsValidIndex(archetype) ||
			!EntityDataStateID.IsValidIndex(archetype) ||
			!EntityDataConditionAliveID.IsValidIndex(archetype)) return 0;

		const int32 waypointBuffer = EntityDataCurrentWaypointLocationID[archetype];
		const int32 stateBuffer = EntityDataStateID[archetype];
		const int32 aliveBuffer = EntityDataConditionAliveID[archetype];

		if (!dataStore.IsValidBufferIndex(waypointBuffer) ||
			!dataStore.IsValidBufferIndex(stateBuffer) ||
			!dataStore.IsValidBufferIndex(aliveBuffer)) return 0;

		int32 limit = dataStore.GetTotalEntityCount();
		limit = FMath::Min(limit, dataStore.GetElementCount(waypointBuffer));
		limit = FMath::Min(limit, dataStore.GetElementCount(stateBuffer));
		limit = FMath::Min(limit, dataStore.GetElementCount(aliveBuffer));
		return limit;
	}

	bool IsValidRow(const TArray<FFluxPrimeArchetypeDataStore>& dataStores,
		const FFluxPrimeCrowdsSnapshotData& row) const
	{
		if (!dataStores.IsValidIndex(row.CrowdType)) return false;
		const int32 limit = GetBufferRowLimit(dataStores[row.CrowdType], row.CrowdType);
		return row.CrowdIndex >= 0 && row.CrowdIndex < limit
			&& row.CrowdIndex < dataStores[row.CrowdType].GetActiveEntityCount();
	}

	// The module owns both fragments and their fixed-size pools through the next initialization.
	const FFluxPrimeAnimationSystem* Animation = nullptr;
	TArray<FFluxPrimeAnimationSystem::FPlaybackBuffers> PlaybackViews;
	bool bAuthority = false;

public:
	bool BindPlayback(const FFluxPrimeAnimationSystem& System, const TArray<FFluxPrimeArchetypeDataStore>& Stores)
	{
		Animation = nullptr;
		PlaybackViews.Reset();
		if (!IsAllDataValid || Stores.Num() != EntityDataStateID.Num()
			|| DataTagConfig.EntityDataConditionAliveConfig.ExpectedStructType != FFluxPrimeWrapperBool::StaticStruct()) return false;
		PlaybackViews.SetNum(Stores.Num());
		for (int32 Index = 0; Index < Stores.Num(); ++Index)
		{
			const auto& Store = Stores[Index];
			if (GetBufferRowLimit(Store, Index) != Store.GetTotalEntityCount()
				|| !System.BindReplicatedPlayback(Store, Index, EntityDataStateID[Index], bAuthority, PlaybackViews[Index]))
			{
				PlaybackViews.Reset();
				return false;
			}
		}
		Animation = &System;
		return true;
	}

private:
	void CapturePlayback(FFluxPrimeCrowdsSnapshotData& Row) const
	{
		if (!Animation || !bAuthority || !Row.CrowdConditionAlive) return;
		const auto* Range = Animation->FindRange(Row.CrowdType, Row.CrowdState);
		if (!Range || Range->AuthorityPolicy != EFluxPrimeAnimationAuthorityPolicy::Gameplay) return;

		const auto& View = PlaybackViews[Row.CrowdType];
		const int32 Index = Row.CrowdIndex;
		const int32 ClipIndex = View.Clips[Index].ValueInt32;
		const float Start = View.Starts[Index].ValueFloat;
		const float Now = GetSnapshotSampleTime();
		if (View.AnimStates[Index].ValueInt8 != Row.CrowdState || ClipIndex < Range->Start
			|| ClipIndex >= Range->Start + Range->Count || ClipIndex - Range->Start > MAX_uint8
			|| !FMath::IsFinite(View.Cursors[Index].ValueFloat) || View.Cursors[Index].ValueFloat < 0.f
			|| !FMath::IsFinite(Start) || !FMath::IsFinite(Now) || Start > Now) return;

		const auto& Clip = Animation->GetRuntimeNotifyTable().FlatClips[ClipIndex];
		const float Phase = Animation->ClipPhase(Clip, Start, Now);
		if (!FMath::IsFinite(Phase) || Phase < 0.f || Phase >= Animation->ClipDuration(Clip)) return;
		Row.VariantOrdinal = static_cast<uint8>(ClipIndex - Range->Start);
		Row.PhaseSeconds = Phase;
		Row.RestartSerial = View.Serials[Index].ValueUint32;
		Row.bHasPlayback = true;
	}

	void StagePlayback(const FFluxPrimeCrowdsSnapshotData& Row, int8 OldState, bool bWasAlive, float Arrival) const
	{
		const auto& View = PlaybackViews[Row.CrowdType];
		const int32 Index = Row.CrowdIndex;
		if (bWasAlive != Row.CrowdConditionAlive || (!Row.CrowdConditionAlive && View.Clips[Index].ValueInt32 != INDEX_NONE))
		{
			View.Invalidate(Index);
		}
		if (!Row.CrowdConditionAlive) return;

		// Several batches can arrive before the next animation tick. A previous state's
		// correction must not survive a round trip through a different state.
		auto& Pending = View.Pending[Index];
		if (OldState != Row.CrowdState) Pending = {};
		const auto* Range = Animation->FindRange(Row.CrowdType, Row.CrowdState);
		if (!Range) return;
		if (Range->AuthorityPolicy == EFluxPrimeAnimationAuthorityPolicy::Cosmetic)
		{
			if (View.Cursors[Index].ValueFloat <= FFluxPrimeAnimationSystem::FPlaybackBuffers::HoldingPose)
			{
				View.Cursors[Index].ValueFloat = -1.f;
			}
			return;
		}
		if (!Row.bHasPlayback || Range->AuthorityPolicy != EFluxPrimeAnimationAuthorityPolicy::Gameplay
			|| Row.VariantOrdinal >= Range->Count || !FMath::IsFinite(Row.PhaseSeconds) || Row.PhaseSeconds < 0.f) return;

		const int32 ClipIndex = Range->Start + Row.VariantOrdinal;
		const auto& Clip = Animation->GetRuntimeNotifyTable().FlatClips[ClipIndex];
		const float LocalStart = Arrival - Row.PhaseSeconds;
		if (Row.PhaseSeconds >= Animation->ClipDuration(Clip) || !FMath::IsFinite(LocalStart)) return;
		Pending.ClipIndex = ClipIndex;
		Pending.RestartSerial = Row.RestartSerial;
		Pending.LocalStartSeconds = LocalStart;
	}

protected:
	virtual int32 GetRowStride() const override { return sizeof(FFluxPrimeCrowdsSnapshotData); }

	virtual int32 GetSendRowLimit(const FFluxPrimeArchetypeDataStore& dataStore, int32 archetype) const override
	{
		// Exact active prefix. The old "+1 sentinel row" existed only to cover a spawn whose count
		// had not arrived yet; counts now travel in the same payload as the rows.
		int32 Limit = FMath::Min(dataStore.GetActiveEntityCount(), GetBufferRowLimit(dataStore, archetype));
		Limit = FMath::Min(Limit, dataStore.GetElementCount(BufferID(EntityDataCellIdID, archetype)));
		Limit = FMath::Min(Limit, dataStore.GetElementCount(BufferID(EntityDataTargetLocationID, archetype)));
		Limit = FMath::Min(Limit, dataStore.GetElementCount(BufferID(EntityDataLocationID, archetype)));
		return FMath::Min(Limit, dataStore.GetElementCount(BufferID(EntityDataRotationID, archetype)));
	}

	virtual int32 GetApplyRowLimit(const FFluxPrimeArchetypeDataStore& dataStore, int32 archetype) const override
	{
		return GetBufferRowLimit(dataStore, archetype);
	}

	virtual void OnSnapshotInitialized(const FFluxPrimeSnapshotInitContext& Context) override
	{
		IsAllDataValid = true;
		bAuthority = Context.HasAuthority;
		Animation = nullptr;
		PlaybackViews.Reset();
		const int32 archetypeCount = Context.DataStores ? Context.DataStores->Num() : 0;
		PendingCompactionRows.Reset();
		if (!bAuthority && ResetClientReaction) PendingCompactionRows.SetNum(archetypeCount);

		EntityDataIdID.Init(INDEX_NONE, archetypeCount);
		EntityDataCellIdID.Init(INDEX_NONE, archetypeCount);
		EntityDataStateID.Init(INDEX_NONE, archetypeCount);
		EntityDataLocationID.Init(INDEX_NONE, archetypeCount);
		EntityDataCurrentWaypointLocationID.Init(INDEX_NONE, archetypeCount);
		EntityDataTargetLocationID.Init(INDEX_NONE, archetypeCount);
		EntityDataConditionAliveID.Init(INDEX_NONE, archetypeCount);
		EntityDataRotationID.Init(INDEX_NONE, archetypeCount);
		EntityDataSnapshotSampleTimeID.Init(INDEX_NONE, archetypeCount);
		EntityDataSnapshotTargetRotationID.Init(INDEX_NONE, archetypeCount);
		EntityDataSnapshotPrevLocationID.Init(INDEX_NONE, archetypeCount);
		EntityDataSnapshotPrevRotationID.Init(INDEX_NONE, archetypeCount);
		EntityDataSnapshotIntervalID.Init(INDEX_NONE, archetypeCount);
		EntityDataSnapshotConsumedTimeID.Init(INDEX_NONE, archetypeCount);
		ArchetypeViews.SetNum(archetypeCount);

		if (!Context.DataStores) return;

		// Once for the whole profile. The previous code called this inside the archetype loop,
		// which multiplied the grid member allocation by the archetype count.
		SpatialGridSystems.Initialized(*Context.DataStores);
		if (!SpatialGridSystems.IsDataValid()) IsAllDataValid = false;

		int16 indexDataId = 0;
		for (auto& dataStore : *Context.DataStores)
		{
			TryInitializedData(dataStore, DataTagConfig.EntityDataIdConfig, EntityDataIdID[indexDataId]);
			TryInitializedData(dataStore, DataTagConfig.EntityDataCellIdConfig, EntityDataCellIdID[indexDataId]);
			TryInitializedData(dataStore, DataTagConfig.EntityDataStateConfig, EntityDataStateID[indexDataId]);
			TryInitializedData(dataStore, DataTagConfig.EntityDataLocationConfig, EntityDataLocationID[indexDataId]);
			TryInitializedData(dataStore, DataTagConfig.EntityDataCurrentWaypointLocationConfig, EntityDataCurrentWaypointLocationID[indexDataId]);
			TryInitializedData(dataStore, DataTagConfig.EntityDataTargetLocationConfig, EntityDataTargetLocationID[indexDataId]);
			TryInitializedData(dataStore, DataTagConfig.EntityDataConditionAliveConfig, EntityDataConditionAliveID[indexDataId]);
			TryInitializedData(dataStore, DataTagConfig.EntityDataRotationConfig, EntityDataRotationID[indexDataId]);

			TryResolvedOptionalData(dataStore, DataTagConfig.EntityDataSnapshotSampleTimeConfig, EntityDataSnapshotSampleTimeID[indexDataId]);
			TryResolvedOptionalData(dataStore, DataTagConfig.EntityDataSnapshotTargetRotationConfig, EntityDataSnapshotTargetRotationID[indexDataId]);
			TryResolvedOptionalData(dataStore, DataTagConfig.EntityDataSnapshotPrevLocationConfig, EntityDataSnapshotPrevLocationID[indexDataId]);
			TryResolvedOptionalData(dataStore, DataTagConfig.EntityDataSnapshotPrevRotationConfig, EntityDataSnapshotPrevRotationID[indexDataId]);
			TryResolvedOptionalData(dataStore, DataTagConfig.EntityDataSnapshotIntervalConfig, EntityDataSnapshotIntervalID[indexDataId]);
			TryResolvedOptionalData(dataStore, DataTagConfig.EntityDataSnapshotConsumedTimeConfig, EntityDataSnapshotConsumedTimeID[indexDataId]);

			indexDataId++;
		}

		PayloadInstance = FInstancedStruct::Make(FFluxPrimeCrowdsSnapshotDataPayload{});
	}

	virtual void OnSnapshotTick(TArray<FFluxPrimeArchetypeDataStore>& DataStores) override
	{
		SpatialGridSystems.UpdateSpatialGridSystem(DataStores);

		CellSize = FMath::Max(SpatialGridSystems.GetCellSize(), KINDA_SMALL_NUMBER);
		CellWidth = FMath::Max(SpatialGridSystems.GetCellWidth(), 1.0f);
		CellHeight = FMath::Max(SpatialGridSystems.GetCellHeight(), 1.0f);
		GridOrigin = SpatialGridSystems.GetOrigin();

		for (int32 archetype = 0; archetype < DataStores.Num() && archetype < ArchetypeViews.Num(); ++archetype)
		{
			FFluxPrimeArchetypeDataStore& dataStore = DataStores[archetype];
			FArchetypeView& view = ArchetypeViews[archetype];

			view.CellId = reinterpret_cast<FFluxPrimeWrapperInt32*>(dataStore.GetRawBufferData(EntityDataCellIdID[archetype]));
			view.State = reinterpret_cast<FFluxPrimeWrapperInt8*>(dataStore.GetRawBufferData(EntityDataStateID[archetype]));
			view.Alive = reinterpret_cast<FFluxPrimeWrapperBool*>(dataStore.GetRawBufferData(EntityDataConditionAliveID[archetype]));
			view.Location = reinterpret_cast<const FVector*>(dataStore.GetRawBufferData(EntityDataLocationID[archetype]));
			view.TargetLocation = reinterpret_cast<const FVector*>(dataStore.GetRawBufferData(EntityDataTargetLocationID[archetype]));
			view.Rotation = reinterpret_cast<const FRotator*>(dataStore.GetRawBufferData(EntityDataRotationID[archetype]));
		}
	}

	virtual bool WantsRow(const FFluxPrimeSnapshotRowView& View) override
	{
		if (!ArchetypeViews.IsValidIndex(View.Archetype)) return false;

		const FArchetypeView& view = ArchetypeViews[View.Archetype];
		if (!view.Location || !view.TargetLocation || !view.CellId) return false;

		const int32 tick = GetNetworkTickCounter();
		const bool bSendOnEvenTick = (tick % 2 == 0);
		const bool bSendOnFifthTick = (tick % 5 == 0);
		const bool bSendOnTwentiethTick = (tick % 20 == 0);

		int32 agentCellX = FMath::FloorToInt((view.TargetLocation[View.Row].X - GridOrigin.X) / CellSize);
		int32 agentCellY = FMath::FloorToInt((view.TargetLocation[View.Row].Y - GridOrigin.Y) / CellSize);

		agentCellX = FMath::Clamp(agentCellX, 0, static_cast<int32>(CellWidth) - 1);
		agentCellY = FMath::Clamp(agentCellY, 0, static_cast<int32>(CellHeight) - 1);

		const int32 entityCellID = view.CellId[View.Row].ValueInt32;

		if (IsNeighborCellId(entityCellID, agentCellX, agentCellY, static_cast<int32>(CellWidth)))
		{
			const float distSq = FVector::DistSquared(view.Location[View.Row], view.TargetLocation[View.Row]);

			if (distSq < 4000000.0f) return true;
			if (distSq < 25000000.0f) return bSendOnEvenTick;
			return bSendOnFifthTick;
		}

		return bSendOnTwentiethTick;
	}

	virtual void WriteRow(uint8* DstRow, const FFluxPrimeSnapshotRowView& View) override
	{
		if (!DstRow) return;

		// Core counts this slot even on early return. Reconstruct it in reused staging so
		// invalid rows keep INDEX_NONE and cannot inherit playback from an earlier batch.
		auto* row = new (DstRow) FFluxPrimeCrowdsSnapshotData{};
		if (!ArchetypeViews.IsValidIndex(View.Archetype) || View.Archetype > MAX_int8 || !View.Store
			|| View.Row < 0 || View.Row >= MAX_int16 || View.Row >= View.Store->GetActiveEntityCount()
			|| View.Row >= View.Store->GetTotalEntityCount()) return;

		const FArchetypeView& view = ArchetypeViews[View.Archetype];
		if (!view.State || !view.Alive || !view.Location) return;

		row->CrowdIndex = static_cast<int16>(View.Row);
		row->CrowdType = static_cast<int8>(View.Archetype);
		row->CrowdState = view.State[View.Row].ValueInt8;
		row->CrowdConditionAlive = view.Alive[View.Row].ValueBool;
		row->CrowdNewWaypointLocation = view.Location[View.Row];
		row->CrowdYaw = view.Rotation ? view.Rotation[View.Row].Yaw : 0.0f;
		CapturePlayback(*row);
	}

	virtual void FlushBatch(TConstArrayView<uint8> Rows, int32 RowCount,
		const FFluxPrimeSnapshotEnvelope& Envelope,
		const TArray<FFluxPrimeArchetypeDataStore>& DataStores) override
	{
		FFluxPrimeCrowdsSnapshotDataPayload* payload =
			PayloadInstance.GetMutablePtr<FFluxPrimeCrowdsSnapshotDataPayload>();
		if (!payload) return;

		payload->Envelope = Envelope;

		payload->SnapshotDatas.SetNumUninitialized(RowCount);
		if (RowCount > 0)
		{
			FMemory::Memcpy(payload->SnapshotDatas.GetData(), Rows.GetData(),
				static_cast<SIZE_T>(RowCount) * sizeof(FFluxPrimeCrowdsSnapshotData));
		}

		payload->SnapshotActiveEntityCountDatas.SetNumUninitialized(DataStores.Num());
		for (int32 index = 0; index < DataStores.Num(); ++index)
		{
			payload->SnapshotActiveEntityCountDatas[index] = DataStores[index].GetActiveEntityCount();
		}

		if (FOnFluxPrimePayload* outbound = GetOutboundSink())
		{
			outbound->ExecuteIfBound(PayloadInstance);
		}
	}

	virtual bool ReadEnvelope(const FInstancedStruct& Payload, FFluxPrimeSnapshotEnvelope& Out) const override
	{
		const FFluxPrimeCrowdsSnapshotDataPayload* payload =
			Payload.GetPtr<FFluxPrimeCrowdsSnapshotDataPayload>();
		if (!payload) return false;

		Out = payload->Envelope;
		return true;
	}

	/**
	 * Client snap for a compaction generation change.
	 *
	 * Rows are addressed by index, so a swap puts a survivor into the slot the client still holds at
	 * the dead entity's last position. Clearing the sample timestamp and window for the active prefix
	 * makes the next apply snap to the authoritative waypoint instead of easing across the map.
	 */
	virtual void OnClientCompactionGenerationChanged(TArray<FFluxPrimeArchetypeDataStore>& DataStores,
		int32 NewGeneration) override
	{
		for (int32 archetype = 0; archetype < DataStores.Num(); ++archetype)
		{
			FFluxPrimeArchetypeDataStore& dataStore = DataStores[archetype];
			const int32 activeCount = FMath::Clamp(dataStore.GetActiveEntityCount(), 0,
				GetBufferRowLimit(dataStore, archetype));
			if (PendingCompactionRows.IsValidIndex(archetype)) PendingCompactionRows[archetype].Init(true, activeCount);
			if (activeCount <= 0) continue;

			const FVector* waypoints = TryGetVectorBuffer(dataStore, BufferID(EntityDataCurrentWaypointLocationID, archetype));
			const FRotator* rotations = TryGetRotatorBuffer(dataStore, BufferID(EntityDataRotationID, archetype));
			FVector* prevLocations = TryGetVectorBuffer(dataStore, BufferID(EntityDataSnapshotPrevLocationID, archetype));
			FRotator* prevRotations = TryGetRotatorBuffer(dataStore, BufferID(EntityDataSnapshotPrevRotationID, archetype));
			FRotator* targetRotations = TryGetRotatorBuffer(dataStore, BufferID(EntityDataSnapshotTargetRotationID, archetype));
			FFluxPrimeWrapperFloat* sampleTimes = TryGetFloatBuffer(dataStore, BufferID(EntityDataSnapshotSampleTimeID, archetype));
			FFluxPrimeWrapperFloat* intervals = TryGetFloatBuffer(dataStore, BufferID(EntityDataSnapshotIntervalID, archetype));
			FFluxPrimeWrapperFloat* consumedTimes = TryGetFloatBuffer(dataStore, BufferID(EntityDataSnapshotConsumedTimeID, archetype));

			for (int32 i = 0; i < activeCount; ++i)
			{
				if (ResetClientReaction) ResetClientReaction(archetype, i);
				if (Animation && !bAuthority) PlaybackViews[archetype].Invalidate(i);
				if (prevLocations && waypoints) prevLocations[i] = waypoints[i];
				if (prevRotations && targetRotations) prevRotations[i] = targetRotations[i];
				if (targetRotations && rotations) targetRotations[i] = rotations[i];
				if (sampleTimes) sampleTimes[i].ValueFloat = 0.0f;
				if (intervals) intervals[i].ValueFloat = 0.0f;
				if (consumedTimes) consumedTimes[i].ValueFloat = 0.0f;
			}
		}
	}

	virtual void OnSnapshotApplied(TArray<FFluxPrimeArchetypeDataStore>& DataStores,
		const FInstancedStruct& Payload) override
	{
		const FFluxPrimeCrowdsSnapshotDataPayload* data =
			Payload.GetPtr<FFluxPrimeCrowdsSnapshotDataPayload>();
		if (!data) return;

		const TArray<int32>& counts = data->SnapshotActiveEntityCountDatas;

		if (counts.Num() != DataStores.Num())
		{
			UE_LOG(LogFluxPrime, Error,
				TEXT("Snapshot system rejected active-count payload of %d stores: expected %d archetypes."),
				counts.Num(), DataStores.Num());
			return;
		}

		for (int32 index = 0; index < counts.Num(); ++index)
		{
			const int32 limit = GetApplyRowLimit(DataStores[index], index);
			if (counts[index] < 0 || counts[index] > limit)
			{
				UE_LOG(LogFluxPrime, Error,
					TEXT("Snapshot system rejected active-count payload: store %d count %d is outside 0..%d."),
					index, counts[index], limit);
				return;
			}
		}

		// Counts repeat in every batch. Only invalidate rows crossing the active boundary.
		for (int32 index = 0; index < counts.Num(); ++index)
		{
			if (!bAuthority && (Animation || ResetClientReaction))
			{
				const int32 OldCount = FMath::Clamp(DataStores[index].GetActiveEntityCount(), 0, GetApplyRowLimit(DataStores[index], index));
				const int32 End = FMath::Max(OldCount, counts[index]);
				for (int32 Row = FMath::Min(OldCount, counts[index]); Row < End; ++Row)
				{
					if (Animation) PlaybackViews[index].Invalidate(Row);
					if (ResetClientReaction) ResetClientReaction(index, Row);
				}
			}
			DataStores[index].SetActiveEntityCount(counts[index]);
		}

		int32 rejectedEntries = 0;
		const float Arrival = static_cast<float>(GetSampleArrivalTime());

		for (const FFluxPrimeCrowdsSnapshotData& row : data->SnapshotDatas)
		{
			if (!IsValidRow(DataStores, row))
			{
				++rejectedEntries;
				continue;
			}

			FFluxPrimeArchetypeDataStore& dataStore = DataStores[row.CrowdType];

			FVector* currentWaypoint = reinterpret_cast<FVector*>(
				dataStore.GetRawBufferData(EntityDataCurrentWaypointLocationID[row.CrowdType]));
			FFluxPrimeWrapperInt8* state = reinterpret_cast<FFluxPrimeWrapperInt8*>(
				dataStore.GetRawBufferData(EntityDataStateID[row.CrowdType]));
			FFluxPrimeWrapperBool* alive = reinterpret_cast<FFluxPrimeWrapperBool*>(
				dataStore.GetRawBufferData(EntityDataConditionAliveID[row.CrowdType]));

			check(currentWaypoint);
			check(state);
			check(alive);

			// Interpolation state is sampled before the row is retargeted: the transform the client
			// is easing toward becomes the start of the next window, and the previous envelope time
			// gives the window its length. A profile that replicates without interpolation simply
			// omits these buffers, so the bookkeeping is skipped rather than asserted.
			FFluxPrimeWrapperFloat* sampleTime = TryGetFloatBuffer(dataStore, EntityDataSnapshotSampleTimeID[row.CrowdType]);
			FFluxPrimeWrapperFloat* interval = TryGetFloatBuffer(dataStore, EntityDataSnapshotIntervalID[row.CrowdType]);
			FFluxPrimeWrapperFloat* arrivalTime = TryGetFloatBuffer(dataStore, EntityDataSnapshotConsumedTimeID[row.CrowdType]);
			FVector* prevLocation = TryGetVectorBuffer(dataStore, EntityDataSnapshotPrevLocationID[row.CrowdType]);
			FRotator* prevRotation = TryGetRotatorBuffer(dataStore, EntityDataSnapshotPrevRotationID[row.CrowdType]);
			FRotator* targetRotation = TryGetRotatorBuffer(dataStore, EntityDataSnapshotTargetRotationID[row.CrowdType]);

			const bool bHasInterpolationState = sampleTime && interval && arrivalTime
				&& prevLocation && prevRotation && targetRotation;
			bool bDiscontinuous = false;

			if (bHasInterpolationState)
			{
				const float previousSampleTime = sampleTime[row.CrowdIndex].ValueFloat;
				interval[row.CrowdIndex].ValueFloat = previousSampleTime > 0.0f
					? FMath::Max(data->Envelope.SampleTime - previousSampleTime, 0.0f)
					: 0.0f;
				const float Span = interval[row.CrowdIndex].ValueFloat;
				bDiscontinuous = Span <= 0.0f || Span > MaxReactionSampleGap;

				prevLocation[row.CrowdIndex] = currentWaypoint[row.CrowdIndex];
				prevRotation[row.CrowdIndex] = targetRotation[row.CrowdIndex];
			}

			if (ResetClientReaction && (!row.CrowdConditionAlive || !alive[row.CrowdIndex].ValueBool || bDiscontinuous))
			{
				ResetClientReaction(row.CrowdType, row.CrowdIndex);
			}
			if (PendingCompactionRows.IsValidIndex(row.CrowdType)
				&& PendingCompactionRows[row.CrowdType].IsValidIndex(row.CrowdIndex))
			{
				PendingCompactionRows[row.CrowdType][row.CrowdIndex] = false;
			}

			if (Animation && !bAuthority)
			{
				StagePlayback(row, state[row.CrowdIndex].ValueInt8, alive[row.CrowdIndex].ValueBool, Arrival);
			}
			currentWaypoint[row.CrowdIndex] = row.CrowdNewWaypointLocation;
			state[row.CrowdIndex].ValueInt8 = row.CrowdState;
			alive[row.CrowdIndex].ValueBool = row.CrowdConditionAlive;

			if (bHasInterpolationState)
			{
				sampleTime[row.CrowdIndex].ValueFloat = data->Envelope.SampleTime;
				targetRotation[row.CrowdIndex] = FRotator(0.0f, row.CrowdYaw, 0.0f);
				arrivalTime[row.CrowdIndex].ValueFloat = Arrival;
			}
		}

		if (rejectedEntries > 0)
		{
			UE_LOG(LogFluxPrime, Error,
				TEXT("Snapshot system rejected %d of %d entries: archetype, row, or cached buffer is out of range."),
				rejectedEntries, data->SnapshotDatas.Num());
		}
	}

private:
	FFluxPrimeWrapperFloat* TryGetFloatBuffer(FFluxPrimeArchetypeDataStore& dataStore, int16 bufferId) const
	{
		if (!dataStore.IsValidBufferIndex(bufferId)) return nullptr;
		return reinterpret_cast<FFluxPrimeWrapperFloat*>(dataStore.GetRawBufferData(bufferId));
	}

	FVector* TryGetVectorBuffer(FFluxPrimeArchetypeDataStore& dataStore, int16 bufferId) const
	{
		if (!dataStore.IsValidBufferIndex(bufferId)) return nullptr;
		return reinterpret_cast<FVector*>(dataStore.GetRawBufferData(bufferId));
	}

	FRotator* TryGetRotatorBuffer(FFluxPrimeArchetypeDataStore& dataStore, int16 bufferId) const
	{
		if (!dataStore.IsValidBufferIndex(bufferId)) return nullptr;
		return reinterpret_cast<FRotator*>(dataStore.GetRawBufferData(bufferId));
	}

public:
	/** Crowd-typed entry point; forwards to the core base with a domain-neutral context. */
	void Initialized(const FFluxPrimeSnapshotSystemContext& Context)
	{
		ResetClientReaction = Context.hasAuthority ? TFunction<void(int32, int32)>{} : Context.ResetClientReaction;
		FFluxPrimeSnapshotInitContext base;
		base.World = Context.world;
		base.DataStores = Context.dataStores;
		base.Outbound = Context.onOutboundPayload;
		base.HasAuthority = Context.hasAuthority;

		FFluxPrimeSnapshotSystem::Initialized(base);
	}
};
