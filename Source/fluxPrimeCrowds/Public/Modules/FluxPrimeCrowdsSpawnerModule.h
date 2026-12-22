#pragma once

#include "CoreMinimal.h"
#include "Data/FluxPrimeCrowdsIdentity.h"
#include "Framework/Core/FluxPrimeDataStore.h"
#include "Framework/Core/FluxPrimeBaseModule.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperBool.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperFloat.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperInt.h"
#include "Generics/Systems/Animation/FluxPrimeAnimationSystem.h"
#include "FluxPrimeCrowdsSpawnerModule.generated.h"

USTRUCT(BlueprintType)
struct FLUXPRIMECROWDS_API FSpawnerModuleDataTagConfig
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataLocationConfig;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataRotationConfig;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataCurrentWaypointLocationConfig;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataHealthConfig;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataStateConfig;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataMaxSpeedConfig;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataConditionConfig;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataRequestBackToPoolConfig;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataRequestAbilityConfig;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataRequestAnimationNotifyConfig;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataStartTimeAnimationConfig;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataPreviousAnimationFrameConfig;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataTargetIdConfig;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataLastOptimizeTimeConfig;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataLastMoveTargetTimeConfig;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataCountCorridorConfig;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataRequestNeedReplanConfig;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataCountWaypointsConfig;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataIdConfig;

	/**
	 * Optional row-reuse resets.
	 *
	 * A recycled row keeps every buffer it had while it was dead, so a new occupant would inherit the
	 * previous one's motion, damage and (on clients) interpolation window. Each input is optional: a
	 * profile that omits it simply does not reset that buffer.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config|Row Reset")
	FFluxPrimeDataConfig EntityDataVelocityConfig;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config|Row Reset")
	FFluxPrimeDataConfig EntityDataAccelerationConfig;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config|Row Reset")
	FFluxPrimeDataConfig EntityDataDamageTakenConfig;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config|Row Reset")
	FFluxPrimeDataConfig EntityDataCellIdConfig;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config|Row Reset")
	FFluxPrimeDataConfig EntityDataSnapshotSampleTimeConfig;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config|Row Reset")
	FFluxPrimeDataConfig EntityDataSnapshotIntervalConfig;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config|Row Reset")
	FFluxPrimeDataConfig EntityDataSnapshotConsumedTimeConfig;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config|Row Reset")
	FFluxPrimeDataConfig EntityDataSnapshotPrevLocationConfig;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config|Row Reset")
	FFluxPrimeDataConfig EntityDataSnapshotPrevRotationConfig;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config|Row Reset")
	FFluxPrimeDataConfig EntityDataSnapshotTargetRotationConfig;

	/** Empty for legacy pools. Otherwise match the data and animation modules. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config|Row Reset")
	TArray<FFluxPrimeAnimationRowConfig> PlaybackRows;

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
			&& EntityDataIdConfig.EntityDataTag.IsValid()
			&& (PlaybackRows.IsEmpty() || (PlaybackRows.Num() == 1 && PlaybackRows[0].IsValid()));
	}
};

struct FFluxPrimeCrowdsSpawnerComponentContext
{
	FGetStateID getStateID = nullptr;
	TMap<FName, int8>* crowdsTypes = nullptr;
	UFluxPrimeCrowdsIdentity* identity = nullptr;
	FVector location;
	FRotator rotation;
	FGameplayTag newState;
	TArray<FFluxPrimeArchetypeDataStore>* dataStores = nullptr;
	TFunction<void(int32, int32)> resetPresentation;
};

USTRUCT(BlueprintType)
struct FLUXPRIMECROWDS_API FFluxPrimeCrowdsSpawnerModule : public FFluxPrimeBaseModule
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere)
	FSpawnerModuleDataTagConfig DataTagConfig;

	virtual EFluxPrimeModuleRole GetModuleRole() const override { return EFluxPrimeModuleRole::Spawner; }

private:
	UPROPERTY(EditAnywhere, meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float RandomOffsetPercent = 0.5f;
	bool HasAuthority = false;
	bool IsInitialized = false;
	TArray<int16> EntityDataLocationID, EntityDataRotationID, EntityDataCurrentWaypointLocationID, EntityDataHealthID, EntityDataStateID, EntityDataMaxSpeedID, EntityDataConditionID, EntityDataRequestBackToPoolID, EntityDataRequestAbilityID, EntityDataRequestAnimationNotifyID, EntityDataStartTimeAnimationID, EntityDataPreviousAnimationFrameID, EntityDataTargetIdID, EntityDataLastOptimizeTimeID, EntityDataLastMoveTargetTimeID, EntityDataCountCorridorID, EntityDataRequestNeedReplanID, EntityDataCountWaypointsID, EntityDataIdID;
	TArray<int16> EntityDataVelocityID, EntityDataAccelerationID, EntityDataDamageTakenID, EntityDataCellIdID;
	TArray<int16> EntityDataSnapshotSampleTimeID, EntityDataSnapshotIntervalID, EntityDataSnapshotConsumedTimeID,
		EntityDataSnapshotPrevLocationID, EntityDataSnapshotPrevRotationID, EntityDataSnapshotTargetRotationID;

	/** Resolves a row-reuse buffer. A profile without it keeps the row's stale value, by design. */
	void TryResolvedOptionalData(FFluxPrimeArchetypeDataStore& dataStore,
		const FFluxPrimeDataConfig& dataConfig, int16& dataID)
	{
		dataID = INDEX_NONE;
		if (!dataConfig.EntityDataTag.IsValid() || dataConfig.ExpectedStructType == nullptr) return;
		dataStore.TryResolveTag(dataConfig.EntityDataTag, dataConfig.ExpectedStructType, dataID);
	}

	bool ResolvePlayback(const FFluxPrimeArchetypeDataStore& Store, int32 Archetype)
	{
		const int32 Count = Store.GetTotalEntityCount();
		if (DataTagConfig.EntityDataRequestAnimationNotifyConfig.ExpectedStructType != FFluxPrimeWrapperInt32::StaticStruct()
			|| DataTagConfig.EntityDataStartTimeAnimationConfig.ExpectedStructType != FFluxPrimeWrapperFloat::StaticStruct()
			|| DataTagConfig.EntityDataPreviousAnimationFrameConfig.ExpectedStructType != FFluxPrimeWrapperFloat::StaticStruct()
			|| EntityDataStartTimeAnimationID[Archetype] == EntityDataPreviousAnimationFrameID[Archetype]
			|| Store.GetElementCount(EntityDataRequestAnimationNotifyID[Archetype]) != Count
			|| Store.GetElementCount(EntityDataStartTimeAnimationID[Archetype]) != Count
			|| Store.GetElementCount(EntityDataPreviousAnimationFrameID[Archetype]) != Count)
		{
			UE_LOG(LogFluxPrime, Error, TEXT("Spawner archetype %d requires separate pool-sized Int32 notify and Float start time and cursor buffers."), Archetype);
			return false;
		}

		if (DataTagConfig.PlaybackRows.IsEmpty())
		{
			for (const FName Name : { FName(TEXT("fluxPrime.Data.Crowds.EntityActiveClipIndex")),
				FName(TEXT("fluxPrime.Data.Crowds.EntityAnimationRestartSerial")), FName(TEXT("fluxPrime.Data.Crowds.EntityAnimationCycle")),
				FName(TEXT("fluxPrime.Data.Crowds.EntityPendingAnimationSample")) })
			{
				const FGameplayTag Tag = FGameplayTag::RequestGameplayTag(Name, false);
				if (Tag.IsValid() && Store.GetDataID(Tag) != INDEX_NONE)
				{
					UE_LOG(LogFluxPrime, Error, TEXT("Spawner archetype %d has '%s' but no playback reset bindings."), Archetype, *Name.ToString());
					return false;
				}
			}
			return true;
		}

		const auto& Playback = DataTagConfig.PlaybackRows[0];
		if (!Playback.Resolve(Store, Archetype, PlaybackRowIDs[Archetype])) return false;
		if (Playback.ActiveClipIndex.EntityDataTag == DataTagConfig.EntityDataRequestAnimationNotifyConfig.EntityDataTag
			|| Playback.ActiveClipIndex.EntityDataTag == DataTagConfig.EntityDataCellIdConfig.EntityDataTag)
		{
			UE_LOG(LogFluxPrime, Error, TEXT("Spawner archetype %d cannot share the active clip with the notify request or cell ID."), Archetype);
			return false;
		}
		return true;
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

		if (!PlaybackRowIDs.IsEmpty())
		{
			// An invalid clip also invalidates the serial, even when the state is unchanged.
			const auto& IDs = PlaybackRowIDs[indexDataID];
			reinterpret_cast<FFluxPrimeWrapperInt32*>(dataStore.GetRawBufferData(IDs.ActiveClipIndex))[indexSelected].ValueInt32 = INDEX_NONE;
			reinterpret_cast<FFluxPrimeWrapperUint32*>(dataStore.GetRawBufferData(IDs.RestartSerial))[indexSelected].ValueUint32 = 0;
			reinterpret_cast<FFluxPrimeWrapperUint32*>(dataStore.GetRawBufferData(IDs.Cycle))[indexSelected].ValueUint32 = 0;
			reinterpret_cast<FFluxPrimePendingAnimationSample*>(dataStore.GetRawBufferData(IDs.PendingSample))[indexSelected] = {};
		}
	}

public:
	void Initialized(TArray<FFluxPrimeArchetypeDataStore>& dataStores, const bool hasAuthority = true)
	{
		IsAllDataValid = true;
		IsInitialized = false;
		HasAuthority = hasAuthority;
		const int32 count = dataStores.Num();
		PlaybackRowIDs.Reset();
		if (DataTagConfig.PlaybackRows.Num() > 1)
		{
			UE_LOG(LogFluxPrime, Error, TEXT("Spawner accepts at most one playback binding set."));
			IsAllDataValid = false;
			return;
		}
		LegacyPlaybackChecked.Init(false, DataTagConfig.PlaybackRows.IsEmpty() ? count : 0);
		if (!DataTagConfig.PlaybackRows.IsEmpty()) PlaybackRowIDs.SetNum(count);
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
			if (!IsAllDataValid || !ResolvePlayback(dataStore, i))
			{
				IsAllDataValid = false;
				return;
			}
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

private:
	FFluxPrimeArchetypeDataStore* ResolveSpawnTarget(const FFluxPrimeCrowdsSpawnerComponentContext& context, int32& outIndexDataID)
	{
		if (!context.identity)
		{
			UE_LOG(LogFluxPrime, Error, TEXT("Spawn rejected: the spawn request has no identity."));
			return nullptr;
		}
		if (!context.crowdsTypes || !context.dataStores || !context.getStateID)
		{
			UE_LOG(LogFluxPrime, Error, TEXT("Spawn rejected: archetype map, data stores or state lookup is unavailable."));
			return nullptr;
		}
		if (!IsInitialized || !IsAllDataValid) return nullptr;

		const int32 stateID = context.getStateID(context.newState);
		if (stateID == INDEX_NONE || stateID > TNumericLimits<int8>::Max())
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
		return &dataStore;
	}

	bool WriteSpawnFields(const FFluxPrimeCrowdsSpawnerComponentContext& context, FFluxPrimeArchetypeDataStore& dataStore,
		const int32 indexDataID, const int32 indexSelected)
	{
		// The spawner first sees the identity here. Check custom-tag legacy pools once per archetype.
		if (PlaybackRowIDs.IsEmpty() && !LegacyPlaybackChecked[indexDataID])
		{
			const auto* Animation = context.identity->AnimationData.Get();
			if (Animation && Animation->DataAnimations.ContainsByPredicate([](const auto& State)
				{ return UFluxPrimeAnimationData::GetEffectiveVariants(State).Num() > 1 || State.bRerollOnLoop; }))
			{
				UE_LOG(LogFluxPrime, Error, TEXT("Spawner archetype %d requires playback reset bindings for animation variants."), indexDataID);
				IsAllDataValid = false;
				return false;
			}
			LegacyPlaybackChecked[indexDataID] = Animation || context.identity->AnimationData.IsNull();
		}
		reinterpret_cast<FVector*>(dataStore.GetRawBufferData(EntityDataLocationID[indexDataID]))[indexSelected] = context.location;
		reinterpret_cast<FVector*>(dataStore.GetRawBufferData(EntityDataCurrentWaypointLocationID[indexDataID]))[indexSelected] = context.location;
		reinterpret_cast<FRotator*>(dataStore.GetRawBufferData(EntityDataRotationID[indexDataID]))[indexSelected] = FRotator(0, context.rotation.Yaw, 0);
		reinterpret_cast<FFluxPrimeWrapperInt8*>(dataStore.GetRawBufferData(EntityDataStateID[indexDataID]))[indexSelected].ValueInt8 = context.getStateID(context.newState);
		reinterpret_cast<FFluxPrimeWrapperBool*>(dataStore.GetRawBufferData(EntityDataConditionID[indexDataID]))[indexSelected].ValueBool = true;
		reinterpret_cast<FFluxPrimeWrapperBool*>(dataStore.GetRawBufferData(EntityDataRequestBackToPoolID[indexDataID]))[indexSelected].ValueBool = false;
		reinterpret_cast<FFluxPrimeWrapperBool*>(dataStore.GetRawBufferData(EntityDataRequestAbilityID[indexDataID]))[indexSelected].ValueBool = false;
		reinterpret_cast<FFluxPrimeWrapperInt32*>(dataStore.GetRawBufferData(EntityDataRequestAnimationNotifyID[indexDataID]))[indexSelected].ValueInt32 = INDEX_NONE;
		reinterpret_cast<FFluxPrimeWrapperFloat*>(dataStore.GetRawBufferData(EntityDataStartTimeAnimationID[indexDataID]))[indexSelected].ValueFloat = 0.0f;
		reinterpret_cast<FFluxPrimeWrapperFloat*>(dataStore.GetRawBufferData(EntityDataPreviousAnimationFrameID[indexDataID]))[indexSelected].ValueFloat = -1.0f;
		ResetRowForReuse(dataStore, indexDataID, indexSelected);
		if (context.resetPresentation) context.resetPresentation(indexDataID, indexSelected);
		return true;
	}

public:
	virtual FName GetDomainName() const override { return FName(TEXT("Crowds")); }

	bool SpawnNetCrowd(FFluxPrimeCrowdsSpawnerComponentContext context)
	{
		int32 indexDataID = INDEX_NONE;
		auto* dataStore = ResolveSpawnTarget(context, indexDataID);
		if (!dataStore) return false;
		const int32 indexSelected = dataStore->GetActiveEntityCount();
		if (indexSelected < 0 || indexSelected >= dataStore->GetElementCount(EntityDataLocationID[indexDataID])) return false;
		if (!WriteSpawnFields(context, *dataStore, indexDataID, indexSelected)) return false;
		dataStore->SetActiveEntityCount(indexSelected + 1);
		return true;
	}

	bool SpawnCrowd(FFluxPrimeCrowdsSpawnerComponentContext context)
	{
		int32 indexDataID = INDEX_NONE;
		auto* dataStore = ResolveSpawnTarget(context, indexDataID);
		if (!dataStore || !HasAuthority) return false;
		const int32 indexSelected = dataStore->GetActiveEntityCount();
		if (indexSelected < 0 || indexSelected >= dataStore->GetElementCount(EntityDataLocationID[indexDataID])) return false;
		const float offsetPercent = FMath::Clamp(RandomOffsetPercent, 0.0f, 1.0f);
		const float baseSpeed = static_cast<float>(context.identity->Speed);
		const int16 health = static_cast<int16>(FMath::Clamp(context.identity->Health, 1, static_cast<int32>(TNumericLimits<int16>::Max())));
		if (!WriteSpawnFields(context, *dataStore, indexDataID, indexSelected)) return false;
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

private:
	TArray<FFluxPrimeAnimationRowIDs> PlaybackRowIDs;
	TBitArray<> LegacyPlaybackChecked;
};
