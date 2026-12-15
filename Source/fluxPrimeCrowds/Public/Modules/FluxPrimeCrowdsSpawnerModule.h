#pragma once

#include "CoreMinimal.h"
#include "Containers/ArrayView.h"
#include "Data/FluxPrimeCrowdsIdentity.h"
#include "Framework/Core/FluxPrimeDataStore.h"
#include "Framework/Core/FluxPrimeBaseModule.h"
#include "Framework/Data/FluxPrimeStateData.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperBool.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperFloat.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperInt.h"
#include "FluxPrimeCrowdsSpawnerModule.generated.h"

USTRUCT(BlueprintType)
struct FLUXPRIMECROWDS_API FSpawnerModuleDataTagConfig
{
	GENERATED_BODY()

public:
	bool IsValid() const
	{
		return EntityDataLocationConfig.EntityDataTag.IsValid()
			&& EntityDataRotationConfig.EntityDataTag.IsValid()
			&& EntityDataCurrentWaypointLocationConfig.EntityDataTag.IsValid()
			&& EntityDataHealthConfig.EntityDataTag.IsValid()
			&& EntityDataStateConfig.EntityDataTag.IsValid()
			&& EntityDataMaxSpeedConfig.EntityDataTag.IsValid()
			&& EntityDataConditionConfig.EntityDataTag.IsValid()
			&& EntityDataRequestBackToPoolConfig.EntityDataTag.IsValid()
			&& EntityDataRequestAbilityConfig.EntityDataTag.IsValid()
			&& EntityDataRequestAnimationNotifyConfig.EntityDataTag.IsValid()
			&& EntityDataStartTimeAnimationConfig.EntityDataTag.IsValid()
			&& EntityDataPreviousAnimationFrameConfig.EntityDataTag.IsValid()
			&& EntityDataTargetIdConfig.EntityDataTag.IsValid()
			&& EntityDataLastOptimizeTimeConfig.EntityDataTag.IsValid()
			&& EntityDataLastMoveTargetTimeConfig.EntityDataTag.IsValid()
			&& EntityDataCountCorridorConfig.EntityDataTag.IsValid()
			&& EntityDataRequestNeedReplanConfig.EntityDataTag.IsValid()
			&& EntityDataCountWaypointsConfig.EntityDataTag.IsValid()
			&& EntityDataIdConfig.EntityDataTag.IsValid();
	}

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataLocationConfig = {};
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataRotationConfig = {};
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataCurrentWaypointLocationConfig = {};
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataHealthConfig = {};
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataStateConfig = {};
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataMaxSpeedConfig = {};
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataConditionConfig = {};
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataRequestBackToPoolConfig = {};
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataRequestAbilityConfig = {};
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataRequestAnimationNotifyConfig = {};
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataStartTimeAnimationConfig = {};
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataPreviousAnimationFrameConfig = {};
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataTargetIdConfig = {};
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataLastOptimizeTimeConfig = {};
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataLastMoveTargetTimeConfig = {};
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataCountCorridorConfig = {};
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataRequestNeedReplanConfig = {};
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataCountWaypointsConfig = {};
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataIdConfig = {};

	/**
	 * Optional row-reuse resets.
	 *
	 * A recycled row keeps every buffer it had while it was dead, so a new occupant would inherit the
	 * previous one's motion, damage and (on clients) interpolation window. Each input is optional: a
	 * profile that omits it simply does not reset that buffer.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config|Row Reset")
	FFluxPrimeDataConfig EntityDataVelocityConfig = {};

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config|Row Reset")
	FFluxPrimeDataConfig EntityDataAccelerationConfig = {};

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config|Row Reset")
	FFluxPrimeDataConfig EntityDataDamageTakenConfig = {};

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config|Row Reset")
	FFluxPrimeDataConfig EntityDataCellIdConfig = {};

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config|Row Reset")
	FFluxPrimeDataConfig EntityDataSnapshotSampleTimeConfig = {};

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config|Row Reset")
	FFluxPrimeDataConfig EntityDataSnapshotIntervalConfig = {};

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config|Row Reset")
	FFluxPrimeDataConfig EntityDataSnapshotConsumedTimeConfig = {};

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config|Row Reset")
	FFluxPrimeDataConfig EntityDataSnapshotPrevLocationConfig = {};

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config|Row Reset")
	FFluxPrimeDataConfig EntityDataSnapshotPrevRotationConfig = {};

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config|Row Reset")
	FFluxPrimeDataConfig EntityDataSnapshotTargetRotationConfig = {};
};

struct FFluxPrimeCrowdsSpawnerComponentContext
{
	TConstArrayView<FGameplayTag> GlobalStateTags;
	FGetStateID getStateID = nullptr;
	TMap<FName, int8>* crowdsTypes = nullptr;
	UFluxPrimeCrowdsIdentity* identity = nullptr;
	FVector location = FVector::ZeroVector;
	FRotator rotation = FRotator::ZeroRotator;
	FGameplayTag newState;
	TArray<FFluxPrimeArchetypeDataStore>* dataStores = nullptr;
};

USTRUCT(BlueprintType)
struct FLUXPRIMECROWDS_API FFluxPrimeCrowdsSpawnerModule : public FFluxPrimeBaseModule
{
	GENERATED_BODY()

public:
	virtual EFluxPrimeModuleRole GetModuleRole() const override { return EFluxPrimeModuleRole::Spawner; }

	virtual FName GetDomainName() const override { return FName(TEXT("Crowds")); }

	void Initialized(TArray<FFluxPrimeArchetypeDataStore>& dataStores, const bool hasAuthority = true)
	{
		IsAllDataValid = true;
		IsInitialized = false;
		HasAuthority = hasAuthority;
		const int32 count = dataStores.Num();
		EntityDataLocationID.Init(INDEX_NONE, count);
		EntityDataRotationID.Init(INDEX_NONE, count);
		EntityDataCurrentWaypointLocationID.Init(INDEX_NONE, count);
		EntityDataHealthID.Init(INDEX_NONE, count);
		EntityDataStateID.Init(INDEX_NONE, count);
		EntityDataMaxSpeedID.Init(INDEX_NONE, count);
		EntityDataConditionID.Init(INDEX_NONE, count);
		EntityDataRequestBackToPoolID.Init(INDEX_NONE, count);
		EntityDataRequestAbilityID.Init(INDEX_NONE, count);
		EntityDataRequestAnimationNotifyID.Init(INDEX_NONE, count);
		EntityDataStartTimeAnimationID.Init(INDEX_NONE, count);
		EntityDataPreviousAnimationFrameID.Init(INDEX_NONE, count);
		EntityDataTargetIdID.Init(INDEX_NONE, count);
		EntityDataLastOptimizeTimeID.Init(INDEX_NONE, count);
		EntityDataLastMoveTargetTimeID.Init(INDEX_NONE, count);
		EntityDataCountCorridorID.Init(INDEX_NONE, count);
		EntityDataRequestNeedReplanID.Init(INDEX_NONE, count);
		EntityDataCountWaypointsID.Init(INDEX_NONE, count);
		EntityDataIdID.Init(INDEX_NONE, count);
		EntityDataVelocityID.Init(INDEX_NONE, count);
		EntityDataAccelerationID.Init(INDEX_NONE, count);
		EntityDataDamageTakenID.Init(INDEX_NONE, count);
		EntityDataCellIdID.Init(INDEX_NONE, count);
		EntityDataSnapshotSampleTimeID.Init(INDEX_NONE, count);
		EntityDataSnapshotIntervalID.Init(INDEX_NONE, count);
		EntityDataSnapshotConsumedTimeID.Init(INDEX_NONE, count);
		EntityDataSnapshotPrevLocationID.Init(INDEX_NONE, count);
		EntityDataSnapshotPrevRotationID.Init(INDEX_NONE, count);
		EntityDataSnapshotTargetRotationID.Init(INDEX_NONE, count);
		for (int32 i = 0; i < count; ++i)
		{
			auto& dataStore = dataStores[i];
			TryInitializedData(dataStore, DataTagConfig.EntityDataLocationConfig, EntityDataLocationID[i]);
			TryInitializedData(dataStore, DataTagConfig.EntityDataRotationConfig, EntityDataRotationID[i]);
			TryInitializedData(dataStore, DataTagConfig.EntityDataCurrentWaypointLocationConfig, EntityDataCurrentWaypointLocationID[i]);
			TryInitializedData(dataStore, DataTagConfig.EntityDataStateConfig, EntityDataStateID[i]);
			TryInitializedData(dataStore, DataTagConfig.EntityDataConditionConfig, EntityDataConditionID[i]);
			TryInitializedData(dataStore, DataTagConfig.EntityDataRequestBackToPoolConfig, EntityDataRequestBackToPoolID[i]);
			TryInitializedData(dataStore, DataTagConfig.EntityDataRequestAbilityConfig, EntityDataRequestAbilityID[i]);
			TryInitializedData(dataStore, DataTagConfig.EntityDataRequestAnimationNotifyConfig, EntityDataRequestAnimationNotifyID[i]);
			TryInitializedData(dataStore, DataTagConfig.EntityDataStartTimeAnimationConfig, EntityDataStartTimeAnimationID[i]);
			TryInitializedData(dataStore, DataTagConfig.EntityDataPreviousAnimationFrameConfig, EntityDataPreviousAnimationFrameID[i]);
			TryInitializedData(dataStore, DataTagConfig.EntityDataIdConfig, EntityDataIdID[i]);
			TryResolvedOptionalData(dataStore, DataTagConfig.EntityDataVelocityConfig, EntityDataVelocityID[i]);
			TryResolvedOptionalData(dataStore, DataTagConfig.EntityDataAccelerationConfig, EntityDataAccelerationID[i]);
			TryResolvedOptionalData(dataStore, DataTagConfig.EntityDataDamageTakenConfig, EntityDataDamageTakenID[i]);
			TryResolvedOptionalData(dataStore, DataTagConfig.EntityDataCellIdConfig, EntityDataCellIdID[i]);
			TryResolvedOptionalData(dataStore, DataTagConfig.EntityDataSnapshotSampleTimeConfig, EntityDataSnapshotSampleTimeID[i]);
			TryResolvedOptionalData(dataStore, DataTagConfig.EntityDataSnapshotIntervalConfig, EntityDataSnapshotIntervalID[i]);
			TryResolvedOptionalData(dataStore, DataTagConfig.EntityDataSnapshotConsumedTimeConfig, EntityDataSnapshotConsumedTimeID[i]);
			TryResolvedOptionalData(dataStore, DataTagConfig.EntityDataSnapshotPrevLocationConfig, EntityDataSnapshotPrevLocationID[i]);
			TryResolvedOptionalData(dataStore, DataTagConfig.EntityDataSnapshotPrevRotationConfig, EntityDataSnapshotPrevRotationID[i]);
			TryResolvedOptionalData(dataStore, DataTagConfig.EntityDataSnapshotTargetRotationConfig, EntityDataSnapshotTargetRotationID[i]);
			if (!HasAuthority) continue;
			TryInitializedData(dataStore, DataTagConfig.EntityDataHealthConfig, EntityDataHealthID[i]);
			TryInitializedData(dataStore, DataTagConfig.EntityDataMaxSpeedConfig, EntityDataMaxSpeedID[i]);
			TryInitializedData(dataStore, DataTagConfig.EntityDataTargetIdConfig, EntityDataTargetIdID[i]);
			TryInitializedData(dataStore, DataTagConfig.EntityDataLastOptimizeTimeConfig, EntityDataLastOptimizeTimeID[i]);
			TryInitializedData(dataStore, DataTagConfig.EntityDataLastMoveTargetTimeConfig, EntityDataLastMoveTargetTimeID[i]);
			TryInitializedData(dataStore, DataTagConfig.EntityDataCountCorridorConfig, EntityDataCountCorridorID[i]);
			TryInitializedData(dataStore, DataTagConfig.EntityDataRequestNeedReplanConfig, EntityDataRequestNeedReplanID[i]);
			TryInitializedData(dataStore, DataTagConfig.EntityDataCountWaypointsConfig, EntityDataCountWaypointsID[i]);
		}
		IsInitialized = IsAllDataValid;
	}

	void SpawnNetCrowd(const FFluxPrimeCrowdsSpawnerComponentContext& context)
	{
		int32 indexDataID = INDEX_NONE;
		int8 resolvedStateID = INDEX_NONE;
		auto* dataStore = ResolveSpawnTarget(context, indexDataID, resolvedStateID);
		if (!dataStore) return;
		const int32 indexSelected = dataStore->GetActiveEntityCount();
		if (indexSelected < 0 || indexSelected >= dataStore->GetElementCount(EntityDataLocationID[indexDataID])) return;
		WriteSpawnFields(context, *dataStore, indexDataID, indexSelected, resolvedStateID);
		ResetRowForReuse(*dataStore, indexDataID, indexSelected);
		dataStore->SetActiveEntityCount(indexSelected + 1);
	}

	bool SpawnCrowd(const FFluxPrimeCrowdsSpawnerComponentContext& context)
	{
		int32 indexDataID = INDEX_NONE;
		int8 resolvedStateID = INDEX_NONE;
		auto* dataStore = ResolveSpawnTarget(context, indexDataID, resolvedStateID);
		if (!dataStore || !HasAuthority) return false;
		const int32 indexSelected = dataStore->GetActiveEntityCount();
		if (indexSelected < 0 || indexSelected >= dataStore->GetElementCount(EntityDataLocationID[indexDataID])) return false;
		const float offsetPercent = FMath::Clamp(RandomOffsetPercent, 0.0f, 1.0f);
		const float baseSpeed = static_cast<float>(context.identity->Speed);
		const int16 health = static_cast<int16>(FMath::Clamp(context.identity->Health, 1, static_cast<int32>(TNumericLimits<int16>::Max())));
		WriteSpawnFields(context, *dataStore, indexDataID, indexSelected, resolvedStateID);
		ResetRowForReuse(*dataStore, indexDataID, indexSelected);
		reinterpret_cast<FFluxPrimeWrapperInt16*>(dataStore->GetRawBufferData(EntityDataHealthID[indexDataID]))[indexSelected].ValueInt16 = health;
		reinterpret_cast<FFluxPrimeWrapperFloat*>(dataStore->GetRawBufferData(EntityDataMaxSpeedID[indexDataID]))[indexSelected].ValueFloat = FMath::FRandRange(baseSpeed * (1.0f - offsetPercent), baseSpeed * (1.0f + offsetPercent));
		reinterpret_cast<FFluxPrimeWrapperInt16*>(dataStore->GetRawBufferData(EntityDataTargetIdID[indexDataID]))[indexSelected].ValueInt16 = INDEX_NONE;
		reinterpret_cast<FFluxPrimeWrapperFloat*>(dataStore->GetRawBufferData(EntityDataLastOptimizeTimeID[indexDataID]))[indexSelected].ValueFloat = 0.0f;
		reinterpret_cast<FFluxPrimeWrapperFloat*>(dataStore->GetRawBufferData(EntityDataLastMoveTargetTimeID[indexDataID]))[indexSelected].ValueFloat = 0.0f;
		reinterpret_cast<FFluxPrimeWrapperUint8*>(dataStore->GetRawBufferData(EntityDataCountCorridorID[indexDataID]))[indexSelected].ValueUint8 = 0;
		reinterpret_cast<FFluxPrimeWrapperBool*>(dataStore->GetRawBufferData(EntityDataRequestNeedReplanID[indexDataID]))[indexSelected].ValueBool = true;
		reinterpret_cast<FFluxPrimeWrapperUint8*>(dataStore->GetRawBufferData(EntityDataCountWaypointsID[indexDataID]))[indexSelected].ValueUint8 = 0;
		dataStore->SetActiveEntityCount(indexSelected + 1);
		return true;
	}

	UPROPERTY(EditAnywhere)
	FSpawnerModuleDataTagConfig DataTagConfig;

private:
	static int32 ResolveStateID(const FFluxPrimeCrowdsSpawnerComponentContext& context)
	{
		if (!context.GlobalStateTags.IsEmpty())
		{
			return FFluxPrimeGlobalStateTable::FindStateID(context.GlobalStateTags, context.newState);
		}
		return context.getStateID ? context.getStateID(context.newState) : INDEX_NONE;
	}

	/** Resolves a row-reuse buffer. A profile without it keeps the row's stale value, by design. */
	void TryResolvedOptionalData(FFluxPrimeArchetypeDataStore& dataStore,
		const FFluxPrimeDataConfig& dataConfig, int16& dataID)
	{
		dataID = INDEX_NONE;
		if (!dataConfig.EntityDataTag.IsValid() || dataConfig.ExpectedStructType == nullptr) return;
		dataStore.TryResolveTag(dataConfig.EntityDataTag, dataConfig.ExpectedStructType, dataID);
	}

	static int16 BufferID(const TArray<int16>& IDs, int32 indexDataID)
	{
		return IDs.IsValidIndex(indexDataID) ? IDs[indexDataID] : static_cast<int16>(INDEX_NONE);
	}

	template<typename T>
	T* TryGetBuffer(FFluxPrimeArchetypeDataStore& dataStore, const TArray<int16>& IDs, int32 indexDataID) const
	{
		const int16 bufferID = BufferID(IDs, indexDataID);
		if (!dataStore.IsValidBufferIndex(bufferID)) return nullptr;
		return reinterpret_cast<T*>(dataStore.GetRawBufferData(bufferID));
	}

	/** Zeroes everything a recycled row must not inherit from its previous occupant. */
	void ResetRowForReuse(FFluxPrimeArchetypeDataStore& dataStore, int32 indexDataID, int32 indexSelected)
	{
		if (FVector* velocity = TryGetBuffer<FVector>(dataStore, EntityDataVelocityID, indexDataID))
			velocity[indexSelected] = FVector::ZeroVector;
		if (FVector* acceleration = TryGetBuffer<FVector>(dataStore, EntityDataAccelerationID, indexDataID))
			acceleration[indexSelected] = FVector::ZeroVector;
		if (FFluxPrimeWrapperInt16* damageTaken = TryGetBuffer<FFluxPrimeWrapperInt16>(dataStore, EntityDataDamageTakenID, indexDataID))
			damageTaken[indexSelected].ValueInt16 = 0;
		if (FFluxPrimeWrapperInt32* cellId = TryGetBuffer<FFluxPrimeWrapperInt32>(dataStore, EntityDataCellIdID, indexDataID))
			cellId[indexSelected].ValueInt32 = 0;

		if (FFluxPrimeWrapperFloat* sampleTime = TryGetBuffer<FFluxPrimeWrapperFloat>(dataStore, EntityDataSnapshotSampleTimeID, indexDataID))
			sampleTime[indexSelected].ValueFloat = 0.0f;
		if (FFluxPrimeWrapperFloat* interval = TryGetBuffer<FFluxPrimeWrapperFloat>(dataStore, EntityDataSnapshotIntervalID, indexDataID))
			interval[indexSelected].ValueFloat = 0.0f;
		if (FFluxPrimeWrapperFloat* consumedTime = TryGetBuffer<FFluxPrimeWrapperFloat>(dataStore, EntityDataSnapshotConsumedTimeID, indexDataID))
			consumedTime[indexSelected].ValueFloat = 0.0f;
		if (FVector* prevLocation = TryGetBuffer<FVector>(dataStore, EntityDataSnapshotPrevLocationID, indexDataID))
			prevLocation[indexSelected] = FVector::ZeroVector;
		if (FRotator* prevRotation = TryGetBuffer<FRotator>(dataStore, EntityDataSnapshotPrevRotationID, indexDataID))
			prevRotation[indexSelected] = FRotator::ZeroRotator;
		if (FRotator* targetRotation = TryGetBuffer<FRotator>(dataStore, EntityDataSnapshotTargetRotationID, indexDataID))
			targetRotation[indexSelected] = FRotator::ZeroRotator;
	}

	FFluxPrimeArchetypeDataStore* ResolveSpawnTarget(const FFluxPrimeCrowdsSpawnerComponentContext& context,
		int32& outIndexDataID, int8& outStateID)
	{
		if (!context.identity)
		{
			UE_LOG(LogFluxPrime, Error, TEXT("Spawn rejected: the spawn request has no identity."));
			return nullptr;
		}
		const bool bHasStateLookup = !context.GlobalStateTags.IsEmpty() || static_cast<bool>(context.getStateID);
		if (!context.crowdsTypes || !context.dataStores || !bHasStateLookup)
		{
			UE_LOG(LogFluxPrime, Error, TEXT("Spawn rejected: archetype map, data stores or state lookup is unavailable."));
			return nullptr;
		}
		if (!IsInitialized || !IsAllDataValid) return nullptr;

		const int32 stateID = ResolveStateID(context);
		if (stateID < 0 || stateID > TNumericLimits<int8>::Max())
		{
			UE_LOG(LogFluxPrime, Error,
				TEXT("Spawn rejected: state tag '%s' does not resolve to a valid global state id (got %d)."),
				*context.newState.ToString(), stateID);
			return nullptr;
		}

		const int8* foundIndex = context.crowdsTypes->Find(context.identity->Identity);
		if (!foundIndex || !context.dataStores->IsValidIndex(*foundIndex) || !EntityDataLocationID.IsValidIndex(*foundIndex))
		{
			UE_LOG(LogFluxPrime, Error, TEXT("Spawn rejected: identity '%s' has no initialized archetype."), *context.identity->Identity.ToString());
			return nullptr;
		}
		auto& dataStore = (*context.dataStores)[*foundIndex];
		if (dataStore.GetActiveEntityCount() >= dataStore.GetTotalEntityCount())
		{
			UE_LOG(LogFluxPrime, Warning,
				TEXT("Spawn rejected: archetype '%s' pool is full (%d of %d rows active)."),
				*context.identity->Identity.ToString(), dataStore.GetActiveEntityCount(), dataStore.GetTotalEntityCount());
			return nullptr;
		}
		outIndexDataID = *foundIndex;
		outStateID = static_cast<int8>(stateID);
		return &dataStore;
	}

	void WriteSpawnFields(const FFluxPrimeCrowdsSpawnerComponentContext& context, FFluxPrimeArchetypeDataStore& dataStore,
		const int32 indexDataID, const int32 indexSelected, const int8 resolvedStateID)
	{
		reinterpret_cast<FVector*>(dataStore.GetRawBufferData(EntityDataLocationID[indexDataID]))[indexSelected] = context.location;
		reinterpret_cast<FVector*>(dataStore.GetRawBufferData(EntityDataCurrentWaypointLocationID[indexDataID]))[indexSelected] = context.location;
		reinterpret_cast<FRotator*>(dataStore.GetRawBufferData(EntityDataRotationID[indexDataID]))[indexSelected] = FRotator(0, context.rotation.Yaw, 0);
		reinterpret_cast<FFluxPrimeWrapperInt8*>(dataStore.GetRawBufferData(EntityDataStateID[indexDataID]))[indexSelected].ValueInt8 = resolvedStateID;
		reinterpret_cast<FFluxPrimeWrapperBool*>(dataStore.GetRawBufferData(EntityDataConditionID[indexDataID]))[indexSelected].ValueBool = true;
		reinterpret_cast<FFluxPrimeWrapperBool*>(dataStore.GetRawBufferData(EntityDataRequestBackToPoolID[indexDataID]))[indexSelected].ValueBool = false;
		reinterpret_cast<FFluxPrimeWrapperBool*>(dataStore.GetRawBufferData(EntityDataRequestAbilityID[indexDataID]))[indexSelected].ValueBool = false;
		reinterpret_cast<FFluxPrimeWrapperInt32*>(dataStore.GetRawBufferData(EntityDataRequestAnimationNotifyID[indexDataID]))[indexSelected].ValueInt32 = INDEX_NONE;
		reinterpret_cast<FFluxPrimeWrapperFloat*>(dataStore.GetRawBufferData(EntityDataStartTimeAnimationID[indexDataID]))[indexSelected].ValueFloat = 0.0f;
		reinterpret_cast<FFluxPrimeWrapperFloat*>(dataStore.GetRawBufferData(EntityDataPreviousAnimationFrameID[indexDataID]))[indexSelected].ValueFloat = 0.0f;
	}

	UPROPERTY(EditAnywhere, meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float RandomOffsetPercent = 0.5f;
	bool HasAuthority = false;
	bool IsInitialized = false;
	TArray<int16> EntityDataLocationID, EntityDataRotationID, EntityDataCurrentWaypointLocationID, EntityDataHealthID, EntityDataStateID, EntityDataMaxSpeedID, EntityDataConditionID, EntityDataRequestBackToPoolID, EntityDataRequestAbilityID, EntityDataRequestAnimationNotifyID, EntityDataStartTimeAnimationID, EntityDataPreviousAnimationFrameID, EntityDataTargetIdID, EntityDataLastOptimizeTimeID, EntityDataLastMoveTargetTimeID, EntityDataCountCorridorID, EntityDataRequestNeedReplanID, EntityDataCountWaypointsID, EntityDataIdID;
	TArray<int16> EntityDataVelocityID, EntityDataAccelerationID, EntityDataDamageTakenID, EntityDataCellIdID;
	TArray<int16> EntityDataSnapshotSampleTimeID, EntityDataSnapshotIntervalID, EntityDataSnapshotConsumedTimeID,
		EntityDataSnapshotPrevLocationID, EntityDataSnapshotPrevRotationID, EntityDataSnapshotTargetRotationID;
};
