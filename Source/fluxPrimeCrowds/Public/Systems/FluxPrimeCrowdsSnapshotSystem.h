#pragma once

#include "CoreMinimal.h"
#include "fluxPrime.h"
#include "Generics/Systems/FluxPrimeSpatialGridSystem.h"
#include "Generics/Data/FluxPrimePayloadData.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperInt.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperBool.h"
#include "Event/FluxPrimeCrowdsEvent.h"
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
	
	bool IsValid() const
	{
		return EntityDataIdConfig.EntityDataTag.IsValid() 
		   && EntityDataCellIdConfig.EntityDataTag.IsValid()
		   && EntityDataStateConfig.EntityDataTag.IsValid()
		   && EntityDataLocationConfig.EntityDataTag.IsValid()
		   && EntityDataCurrentWaypointLocationConfig.EntityDataTag.IsValid()
		   && EntityDataTargetLocationConfig.EntityDataTag.IsValid()
		   && EntityDataConditionAliveConfig.EntityDataTag.IsValid();
	}
};

USTRUCT()
struct FLUXPRIMECROWDS_API FFluxPrimeSnapshotSystemContext
{
	GENERATED_BODY()
	
	UPROPERTY()
	TObjectPtr<UWorld> world = nullptr;
	
	TArray<FFluxPrimeArchetypeDataStore>* dataStores = nullptr;
	FOnCrowdsManagerActionChange* onManagerActionChange = nullptr;
	bool hasAuthority = false;
};

USTRUCT(BlueprintType)
struct FLUXPRIMECROWDS_API FFluxPrimeCrowdsSnapshotSystem : public FFluxPrimeBaseSystem
{
	GENERATED_BODY()
	
public:
	virtual EFluxPrimeOrderClass GetOrderClass() const override { return EFluxPrimeOrderClass::Prerequisite; }

	virtual void ValidateConfiguration(const FFluxPrimeConfigurationView& View,
		TArray<FFluxPrimeConfigDiagnostic>& Out) const override
	{
		if (MaxBandwidthBuffer < 1)
		{
			FluxPrimeCapabilities::AddDiagnostic(Out, EFluxPrimeConfigSeverity::Error,
				TEXT("Snapshot.ZeroBandwidth"), TEXT("MaxBandwidthBuffer"),
				FString::Printf(TEXT("MaxBandwidthBuffer is %d; the snapshot system writes a staging row before checking the batch limit."),
					MaxBandwidthBuffer),
				EFluxPrimeConfigRole::Any, View.SystemsConfiguration,
				TEXT("Set MaxBandwidthBuffer to at least 1."));
		}
	}

private:
	UPROPERTY(EditAnywhere)
	FSnapshotSystemDataTagConfig DataTagConfig;
	
	UPROPERTY(EditAnywhere)
	FFluxPrimeSpatialGridSystem SpatialGridSystems = FFluxPrimeSpatialGridSystem();
	
	UPROPERTY(EditAnywhere, meta = (ToolTip = "1s is equal 1Hz, so its mean 0.1s is equal 10Hz"))
	float CycleFrequencyBuffer = 0.1f;
	
	UPROPERTY(EditAnywhere)
	int32 MaxBandwidthBuffer = 128;
	
	FOnCrowdsManagerActionChange* OnManagerActionChange = nullptr;
	TArray<int16> EntityDataIdID, EntityDataCellIdID, EntityDataStateID, EntityDataLocationID, EntityDataCurrentWaypointLocationID, EntityDataTargetLocationID, EntityDataConditionAliveID;
	TArray<int32> EntityActiveCount;
	
	FFluxPrimeCrowdsSnapshotDataPayload SnapshotDataPayload;
	
	float CurrentTime = 0;
	int32 NetworkTickCounter = 0;
	bool HasAuthority = false;
	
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
	
public:
	/** Read-only access for editor validation; the serialized property stays private. */
	int32 GetMaxBandwidthBuffer() const { return MaxBandwidthBuffer; }

	void Initialized(FFluxPrimeSnapshotSystemContext context)
	{
		check(context.world);
		check(context.onManagerActionChange);
		check(context.dataStores);
		
		OnManagerActionChange = context.onManagerActionChange;
		HasAuthority = context.hasAuthority;
		IsAllDataValid = true;
		
		int32 countData = context.dataStores->Num();
		EntityDataIdID.Init(0, countData);
		EntityDataCellIdID.Init(0, countData);
		EntityDataStateID.Init(0, countData);
		EntityDataLocationID.Init(0, countData);
		EntityDataCurrentWaypointLocationID.Init(0, countData);
		EntityDataTargetLocationID.Init(0, countData);
		EntityDataConditionAliveID.Init(0, countData);
		
		int16 indexDataId = 0;
		for (auto& dataStore : *context.dataStores)
		{
			SpatialGridSystems.Initialized(*context.dataStores);
			
			TryInitializedData(dataStore, DataTagConfig.EntityDataIdConfig, EntityDataIdID[indexDataId]);
			TryInitializedData(dataStore, DataTagConfig.EntityDataCellIdConfig, EntityDataCellIdID[indexDataId]);
			TryInitializedData(dataStore, DataTagConfig.EntityDataStateConfig, EntityDataStateID[indexDataId]);
			TryInitializedData(dataStore, DataTagConfig.EntityDataLocationConfig, EntityDataLocationID[indexDataId]);
			TryInitializedData(dataStore, DataTagConfig.EntityDataCurrentWaypointLocationConfig, EntityDataCurrentWaypointLocationID[indexDataId]);
			TryInitializedData(dataStore, DataTagConfig.EntityDataTargetLocationConfig, EntityDataTargetLocationID[indexDataId]);
			TryInitializedData(dataStore, DataTagConfig.EntityDataConditionAliveConfig, EntityDataConditionAliveID[indexDataId]);
			indexDataId++;
		}
		
		SnapshotDataPayload.SnapshotDatas.Init(FFluxPrimeCrowdsSnapshotData(), MaxBandwidthBuffer);
		EntityActiveCount.Init(0, context.dataStores->Num());
	}

private:
	/** Highest row this snapshot may write: the configured pool capped by every buffer it writes to. */
	int32 GetSafeRowLimit(const FFluxPrimeArchetypeDataStore& dataStore, int32 crowdType) const
	{
		if (!EntityDataCurrentWaypointLocationID.IsValidIndex(crowdType) ||
			!EntityDataStateID.IsValidIndex(crowdType) ||
			!EntityDataConditionAliveID.IsValidIndex(crowdType)) return 0;

		const int32 waypointBuffer = EntityDataCurrentWaypointLocationID[crowdType];
		const int32 stateBuffer = EntityDataStateID[crowdType];
		const int32 aliveBuffer = EntityDataConditionAliveID[crowdType];

		if (!dataStore.IsValidBufferIndex(waypointBuffer) ||
			!dataStore.IsValidBufferIndex(stateBuffer) ||
			!dataStore.IsValidBufferIndex(aliveBuffer)) return 0;

		int32 limit = dataStore.GetTotalEntityCount();
		limit = FMath::Min(limit, dataStore.GetElementCount(waypointBuffer));
		limit = FMath::Min(limit, dataStore.GetElementCount(stateBuffer));
		limit = FMath::Min(limit, dataStore.GetElementCount(aliveBuffer));
		return limit;
	}

	bool IsValidSnapshotEntry(const TArray<FFluxPrimeArchetypeDataStore>& dataStores,
		const FFluxPrimeCrowdsSnapshotData& pair) const
	{
		if (!dataStores.IsValidIndex(pair.CrowdType)) return false;

		const int32 rowLimit = GetSafeRowLimit(dataStores[pair.CrowdType], pair.CrowdType);
		return pair.CrowdIndex >= 0 && pair.CrowdIndex < rowLimit;
	}

	bool IsValidActiveCountPayload(const TArray<FFluxPrimeArchetypeDataStore>& dataStores,
		const TArray<int32>& counts) const
	{
		if (counts.Num() > dataStores.Num()) return false;

		for (int32 index = 0; index < counts.Num(); ++index)
		{
			const int32 rowLimit = GetSafeRowLimit(dataStores[index], index);
			if (counts[index] < 0 || counts[index] > rowLimit) return false;
		}

		return true;
	}
	
public:
	void SyncData(TArray<FFluxPrimeArchetypeDataStore>& dataStores, const FInstancedStruct& payload)
	{
		if (dataStores.IsEmpty()) return;
		
		if (payload.GetScriptStruct() == FFluxPrimeCrowdsSnapshotDataPayload::StaticStruct())
		{
			const FFluxPrimeCrowdsSnapshotDataPayload& data = payload.Get<FFluxPrimeCrowdsSnapshotDataPayload>();
			auto& pairData = data.SnapshotDatas;
			
			if (pairData.IsEmpty()) return;

			int32 rejectedEntries = 0;
			
			for (auto& pair : pairData)
			{
				if (!IsValidSnapshotEntry(dataStores, pair))
				{
					rejectedEntries++;
					continue;
				}
				
				FVector* entityDataCurrentWaypointLocation = reinterpret_cast<FVector*>(dataStores[pair.CrowdType].GetRawBufferData(EntityDataCurrentWaypointLocationID[pair.CrowdType]));
				FFluxPrimeWrapperInt8* entityDataState = reinterpret_cast<FFluxPrimeWrapperInt8*>(dataStores[pair.CrowdType].GetRawBufferData(EntityDataStateID[pair.CrowdType]));
				FFluxPrimeWrapperBool* entityDataConditionAlive = reinterpret_cast<FFluxPrimeWrapperBool*>(dataStores[pair.CrowdType].GetRawBufferData(EntityDataConditionAliveID[pair.CrowdType]));
				
				// Per-row trace: VeryVerbose so the default Verbose category gate skips the
				// FString formatting, which dominated the row path in traces.
				if (pair.CrowdType != 0) UE_LOG(LogFluxPrime, VeryVerbose, TEXT("DEBUG MODE :: SNAPSHOT SYSTEM :: TYPE RECEIVE %d | LOCATION RECEIVE %s"), pair.CrowdType, *entityDataCurrentWaypointLocation[pair.CrowdIndex].ToString());
				
				check(entityDataCurrentWaypointLocation);
				check(entityDataState);
				check(entityDataConditionAlive);
			
				entityDataCurrentWaypointLocation[pair.CrowdIndex] = pair.CrowdNewWaypointLocation;
				entityDataState[pair.CrowdIndex].ValueInt8 = pair.CrowdState;
				entityDataConditionAlive[pair.CrowdIndex].ValueBool = pair.CrowdConditionAlive;
			}

			if (rejectedEntries > 0)
			{
				UE_LOG(LogFluxPrime, Error,
					TEXT("Snapshot system rejected %d of %d entries: archetype, row, or cached buffer is out of range."),
					rejectedEntries, pairData.Num());
			}
		}
		
		if (payload.GetScriptStruct() == FFluxPrimeCrowdsSnapshotActiveEntityPayload::StaticStruct())
		{
			const FFluxPrimeCrowdsSnapshotActiveEntityPayload& data = payload.Get<FFluxPrimeCrowdsSnapshotActiveEntityPayload>();
			auto& pairData = data.SnapshotActiveEntityCountDatas;

			if (pairData.IsEmpty()) return;

			if (!IsValidActiveCountPayload(dataStores, pairData))
			{
				UE_LOG(LogFluxPrime, Error,
					TEXT("Snapshot system rejected active-count payload of %d stores: array length or a count is out of range."),
					pairData.Num());
				return;
			}
			
			for (int i = 0; i < pairData.Num(); ++i)
			{
				if (i != 0) UE_LOG(LogFluxPrime, VeryVerbose, TEXT("DEBUG MODE :: SNAPSHOT SYSTEM :: ACTIVE RECEIVE %d"), pairData[i]);
				dataStores[i].SetActiveEntityCount(pairData[i]);
			}
		}
		
	}
	
	void ExecuteSystem(float deltaTime, TArray<FFluxPrimeArchetypeDataStore>& dataStores)
	{
		if (!HasAuthority) return;
		
		TRACE_CPUPROFILER_EVENT_SCOPE(FluxPrime_Snapshot_Systems);
		
		if (!IsAllDataValid)
		{
			UE_LOG(LogFluxPrime, Verbose, TEXT("SNAPSHOT SYSTEM :: data invalid; system skipped"));
			return;
		}
		
		check(OnManagerActionChange);
		
		CurrentTime += deltaTime;
    
		if (CurrentTime < CycleFrequencyBuffer) return;
		
		SpatialGridSystems.UpdateSpatialGridSystem(dataStores);
		
		CurrentTime = 0.0f;
		NetworkTickCounter++;

		auto& snapshotData = SnapshotDataPayload.SnapshotDatas;
		
		int16 indexDataID = 0;
		bool bSendData = false;
		int32 indexEntityData = INDEX_NONE;
		
		const float cellSize = SpatialGridSystems.GetCellSize();
		const float cellWidth = SpatialGridSystems.GetCellWidth();
		const float cellHeight = SpatialGridSystems.GetCellHeight();
		const int32 cellWidthInt = static_cast<int32>(cellWidth);
		const FVector origin = SpatialGridSystems.GetOrigin();

		// Bandwidth decimation only depends on the tick counter, not on the entity.
		const bool bSendOnEvenTick = (NetworkTickCounter % 2 == 0);
		const bool bSendOnFifthTick = (NetworkTickCounter % 5 == 0);
		const bool bSendOnTwentiethTick = (NetworkTickCounter % 20 == 0);
		FFluxPrimeCrowdsSnapshotData* snapshotRows = snapshotData.GetData();

		TRACE_CPUPROFILER_EVENT_SCOPE(FluxPrime_Snapshot_EntityScan);

		for (auto& dataStore : dataStores)
		{
			FFluxPrimeWrapperInt16* entityDataId = reinterpret_cast<FFluxPrimeWrapperInt16*>(dataStore.GetRawBufferData(EntityDataIdID[indexDataID]));
			FFluxPrimeWrapperInt32* entityDataCellId = reinterpret_cast<FFluxPrimeWrapperInt32*>(dataStore.GetRawBufferData(EntityDataCellIdID[indexDataID]));
			FFluxPrimeWrapperInt8* entityDataState = reinterpret_cast<FFluxPrimeWrapperInt8*>(dataStore.GetRawBufferData(EntityDataStateID[indexDataID]));
			FFluxPrimeWrapperBool* entityDataConditionAlive = reinterpret_cast<FFluxPrimeWrapperBool*>(dataStore.GetRawBufferData(EntityDataConditionAliveID[indexDataID]));
			FVector* entityDataLocation = reinterpret_cast<FVector*>(dataStore.GetRawBufferData(EntityDataLocationID[indexDataID]));
			FVector* entityDataTargetLocation = reinterpret_cast<FVector*>(dataStore.GetRawBufferData(EntityDataTargetLocationID[indexDataID]));
			
			check(entityDataId);
			check(entityDataCellId);
			check(entityDataState);
			check(entityDataConditionAlive);
			check(entityDataLocation);
			check(entityDataTargetLocation);
			
			int32 activeEntityCount = FMath::Min(dataStore.GetActiveEntityCount()+1, dataStore.GetTotalEntityCount());
			EntityActiveCount[indexDataID] = activeEntityCount-1;
			
			for (int i = 0; i < activeEntityCount; ++i)
			{
				int32 agentCellX = FMath::FloorToInt((entityDataTargetLocation[i].X - origin.X) / cellSize);
				int32 agentCellY = FMath::FloorToInt((entityDataTargetLocation[i].Y - origin.Y) / cellSize);

				agentCellX = FMath::Clamp(agentCellX, 0, cellWidth - 1);
				agentCellY = FMath::Clamp(agentCellY, 0, cellHeight - 1);

				bSendData = false;
				const int32 entityCellID = entityDataCellId[i].ValueInt32;

				if (IsNeighborCellId(entityCellID, agentCellX, agentCellY, cellWidthInt))
				{
					const float distSq = FVector::DistSquared(entityDataLocation[i], entityDataTargetLocation[i]);

					if (distSq < 4000000.0f) bSendData = true;
					else if (distSq < 25000000.0f) bSendData = bSendOnEvenTick;
					else bSendData = bSendOnFifthTick;
				}
				else
				{
					bSendData = bSendOnTwentiethTick;
				}
				
				if (!bSendData) continue;
				
				indexEntityData++;
				snapshotRows[indexEntityData].CrowdIndex = i;
				snapshotRows[indexEntityData].CrowdType = indexDataID;
				snapshotRows[indexEntityData].CrowdState = entityDataState[i].ValueInt8;
				snapshotRows[indexEntityData].CrowdConditionAlive = entityDataConditionAlive[i].ValueBool;
				snapshotRows[indexEntityData].CrowdNewWaypointLocation = entityDataLocation[i];
				
				// Per-row trace: VeryVerbose so the default Verbose category gate skips the
				// FString formatting, which dominated the row-send path in traces.
				if (indexDataID != 0) UE_LOG(LogFluxPrime, VeryVerbose, TEXT("DEBUG MODE :: SNAPSHOT SYSTEM :: TYPE SEND %d | LOCATION SEND %s"), indexDataID, *entityDataLocation[i].ToString());
				
				if (indexEntityData >= MaxBandwidthBuffer-1)
				{
					TRACE_CPUPROFILER_EVENT_SCOPE(FluxPrime_Snapshot_BatchDispatch);
					FFluxPrimeCrowdsSnapshotDataPayload data;
					data.SnapshotDatas.Append(snapshotData.GetData(), indexEntityData + 1);
					FInstancedStruct payload = FInstancedStruct::Make(data);
		
					OnManagerActionChange->ExecuteIfBound(payload);
					
					indexEntityData = INDEX_NONE;
				}
			}
			
			indexDataID++;
		}
		
		if (!EntityActiveCount.IsEmpty())
		{
			TRACE_CPUPROFILER_EVENT_SCOPE(FluxPrime_Snapshot_ActiveCountDispatch);
			FFluxPrimeCrowdsSnapshotActiveEntityPayload data;
			data.SnapshotActiveEntityCountDatas = EntityActiveCount;
			FInstancedStruct payload = FInstancedStruct::Make(data);
		
			OnManagerActionChange->ExecuteIfBound(payload);
		}
		
		if (indexEntityData > INDEX_NONE)
		{
			TRACE_CPUPROFILER_EVENT_SCOPE(FluxPrime_Snapshot_BatchDispatch);
			FFluxPrimeCrowdsSnapshotDataPayload data;
			data.SnapshotDatas.Append(snapshotData.GetData(), indexEntityData + 1);
			FInstancedStruct payload = FInstancedStruct::Make(data);
		
			OnManagerActionChange->ExecuteIfBound(payload);
		}
	}
};
