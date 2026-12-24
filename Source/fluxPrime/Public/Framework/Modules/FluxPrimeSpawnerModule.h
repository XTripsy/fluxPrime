#pragma once

#include "CoreMinimal.h"
#include "Containers/ArrayView.h"
#include "fluxPrime.h"
#include "Framework/Configurations/FluxPrimeBaseEntityConfiguration.h"
#include "Framework/Core/FluxPrimeBaseModule.h"
#include "Framework/Core/FluxPrimeDataStore.h"
#include "Framework/Data/FluxPrimeStateData.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperBool.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperFloat.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperInt.h"
#include "Generics/Systems/Animation/FluxPrimeAnimationSystem.h"
#include "FluxPrimeSpawnerModule.generated.h"

USTRUCT(BlueprintType)
struct FLUXPRIME_API FFluxPrimeSpawnerModuleTagConfig
{
	GENERATED_BODY()

public:
	/** Only the 6 core lifecycle tags are required; all other simulation and row-reset tags are optional. */
	bool IsValid() const
	{
		return EntityDataLocationConfig.EntityDataTag.IsValid()
			&& EntityDataRotationConfig.EntityDataTag.IsValid()
			&& EntityDataIdConfig.EntityDataTag.IsValid()
			&& EntityDataStateConfig.EntityDataTag.IsValid()
			&& EntityDataConditionAliveConfig.EntityDataTag.IsValid()
			&& EntityDataRequestBackToPoolConfig.EntityDataTag.IsValid()
			&& (PlaybackRows.IsEmpty() || (PlaybackRows.Num() == 1 && PlaybackRows[0].IsValid()));
	}

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config|Core")
	FFluxPrimeDataConfig EntityDataLocationConfig = {};

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config|Core")
	FFluxPrimeDataConfig EntityDataRotationConfig = {};

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config|Core")
	FFluxPrimeDataConfig EntityDataIdConfig = {};

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config|Core")
	FFluxPrimeDataConfig EntityDataStateConfig = {};

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config|Core")
	FFluxPrimeDataConfig EntityDataConditionAliveConfig = {};

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config|Core")
	FFluxPrimeDataConfig EntityDataRequestBackToPoolConfig = {};

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config|Optional")
	FFluxPrimeDataConfig EntityDataMaxSpeedConfig = {};

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config|Optional")
	FFluxPrimeDataConfig EntityDataHealthConfig = {};

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config|Optional")
	FFluxPrimeDataConfig EntityDataCurrentWaypointLocationConfig = {};

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config|Optional")
	FFluxPrimeDataConfig EntityDataRequestAbilityConfig = {};

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config|Animation")
	FFluxPrimeDataConfig EntityDataRequestAnimationNotifyConfig = {};

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config|Animation")
	FFluxPrimeDataConfig EntityDataStartTimeAnimationConfig = {};

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config|Animation")
	FFluxPrimeDataConfig EntityDataPreviousAnimationFrameConfig = {};

	/** Leave empty for legacy single clips. Add exactly one tiered binding set (Profile A/B/C) to reset variant columns on spawn. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config|Animation")
	TArray<FFluxPrimeAnimationRowConfig> PlaybackRows;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config|Navigation")
	FFluxPrimeDataConfig EntityDataTargetIdConfig = {};

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config|Navigation")
	FFluxPrimeDataConfig EntityDataLastOptimizeTimeConfig = {};

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config|Navigation")
	FFluxPrimeDataConfig EntityDataLastMoveTargetTimeConfig = {};

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config|Navigation")
	FFluxPrimeDataConfig EntityDataCountCorridorConfig = {};

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config|Navigation")
	FFluxPrimeDataConfig EntityDataRequestNeedReplanConfig = {};

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config|Navigation")
	FFluxPrimeDataConfig EntityDataCountWaypointsConfig = {};

	/** Optional row-reuse resets so recycled pool rows do not inherit stale motion, damage, or interpolation windows. */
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

struct FLUXPRIME_API FFluxPrimeSpawnerContext
{
	TConstArrayView<FGameplayTag> GlobalStateTags;
	const TMap<FName, int8>* EntityTypes = nullptr;
	const UFluxPrimeBaseEntityConfiguration* Identity = nullptr;
	FVector Location = FVector::ZeroVector;
	FRotator Rotation = FRotator::ZeroRotator;
	FGameplayTag InitialState;
	TArray<FFluxPrimeArchetypeDataStore>* DataStores = nullptr;
	/** Default movement speed applied when the optional MaxSpeed buffer is present. */
	float BaseSpeed = 300.0f;
	/** Default health applied when the optional Health buffer is present. */
	int32 BaseHealth = 100;
};

/**
 * Custom simulation state values for deterministic entity re-injection (e.g., AActor handover demotion).
 * Unlike SpawnEntity, RespawnWithValues never applies RandomOffsetPercent speed jitter.
 */
struct FLUXPRIME_API FFluxPrimeRespawnValues
{
	bool bOverrideHealth = false;
	int32 Health = 100;

	bool bOverrideMaxSpeed = false;
	float MaxSpeed = 0.0f;

	bool bOverrideVelocity = false;
	FVector Velocity = FVector::ZeroVector;

	bool bOverrideCurrentWaypoint = false;
	FVector CurrentWaypointLocation = FVector::ZeroVector;

	bool bOverrideConditionAlive = false;
	bool bConditionAlive = true;

	bool bRequestNeedReplan = true;
};

/**
 * Modular, domain-neutral spawner module requiring only core lifecycle tags
 * (Location, Rotation, Id, State, ConditionAlive, RequestBackToPool).
 * Optional stats, animation, navigation, and row-reset columns resolve silently so minimal
 * profiles (e.g., Pedestrians without Health or Ability) initialize and spawn cleanly.
 */
USTRUCT(BlueprintType)
struct FLUXPRIME_API FFluxPrimeSpawnerModule : public FFluxPrimeBaseModule
{
	GENERATED_BODY()

public:
	virtual FName GetDomainName() const override { return NAME_None; }

	virtual EFluxPrimeModuleRole GetModuleRole() const override { return EFluxPrimeModuleRole::Spawner; }

	void Initialized(TArray<FFluxPrimeArchetypeDataStore>& DataStores, const bool bHasAuthority = true)
	{
		IsAllDataValid = true;
		bIsInitialized = false;
		bHasAuthorityState = bHasAuthority;
		PlaybackRowIDs.Reset();

		if (DataTagConfig.PlaybackRows.Num() > 1)
		{
			IsAllDataValid = false;
			UE_LOG(LogFluxPrime, Error,
				TEXT("Spawner module rejected %d PlaybackRows entries; expected 0 (legacy) or 1 (tiered profile)."),
				DataTagConfig.PlaybackRows.Num());
			return;
		}

		const int32 Count = DataStores.Num();
		EntityDataLocationID.Init(INDEX_NONE, Count);
		EntityDataRotationID.Init(INDEX_NONE, Count);
		EntityDataIdID.Init(INDEX_NONE, Count);
		EntityDataStateID.Init(INDEX_NONE, Count);
		EntityDataConditionAliveID.Init(INDEX_NONE, Count);
		EntityDataRequestBackToPoolID.Init(INDEX_NONE, Count);

		EntityDataMaxSpeedID.Init(INDEX_NONE, Count);
		EntityDataHealthID.Init(INDEX_NONE, Count);
		EntityDataCurrentWaypointLocationID.Init(INDEX_NONE, Count);
		EntityDataRequestAbilityID.Init(INDEX_NONE, Count);

		EntityDataRequestAnimationNotifyID.Init(INDEX_NONE, Count);
		EntityDataStartTimeAnimationID.Init(INDEX_NONE, Count);
		EntityDataPreviousAnimationFrameID.Init(INDEX_NONE, Count);

		EntityDataTargetIdID.Init(INDEX_NONE, Count);
		EntityDataLastOptimizeTimeID.Init(INDEX_NONE, Count);
		EntityDataLastMoveTargetTimeID.Init(INDEX_NONE, Count);
		EntityDataCountCorridorID.Init(INDEX_NONE, Count);
		EntityDataRequestNeedReplanID.Init(INDEX_NONE, Count);
		EntityDataCountWaypointsID.Init(INDEX_NONE, Count);

		EntityDataVelocityID.Init(INDEX_NONE, Count);
		EntityDataAccelerationID.Init(INDEX_NONE, Count);
		EntityDataDamageTakenID.Init(INDEX_NONE, Count);
		EntityDataCellIdID.Init(INDEX_NONE, Count);
		EntityDataSnapshotSampleTimeID.Init(INDEX_NONE, Count);
		EntityDataSnapshotIntervalID.Init(INDEX_NONE, Count);
		EntityDataSnapshotConsumedTimeID.Init(INDEX_NONE, Count);
		EntityDataSnapshotPrevLocationID.Init(INDEX_NONE, Count);
		EntityDataSnapshotPrevRotationID.Init(INDEX_NONE, Count);
		EntityDataSnapshotTargetRotationID.Init(INDEX_NONE, Count);

		for (int32 Index = 0; Index < Count; ++Index)
		{
			FFluxPrimeArchetypeDataStore& Store = DataStores[Index];

			// Required core lifecycle tags.
			TryInitializedTypedData(Store, DataTagConfig.EntityDataLocationConfig,
				TBaseStructure<FVector>::Get(), EntityDataLocationID[Index]);
			TryInitializedTypedData(Store, DataTagConfig.EntityDataRotationConfig,
				TBaseStructure<FRotator>::Get(), EntityDataRotationID[Index]);
			TryInitializedTypedData(Store, DataTagConfig.EntityDataIdConfig,
				FFluxPrimeWrapperInt16::StaticStruct(), EntityDataIdID[Index]);
			TryInitializedTypedData(Store, DataTagConfig.EntityDataStateConfig,
				FFluxPrimeWrapperInt8::StaticStruct(), EntityDataStateID[Index]);
			TryInitializedTypedData(Store, DataTagConfig.EntityDataConditionAliveConfig,
				FFluxPrimeWrapperBool::StaticStruct(), EntityDataConditionAliveID[Index]);
			TryInitializedTypedData(Store, DataTagConfig.EntityDataRequestBackToPoolConfig,
				FFluxPrimeWrapperBool::StaticStruct(), EntityDataRequestBackToPoolID[Index]);

			// Optional stats / waypoint / ability tags.
			TryResolvedOptionalData(Store, DataTagConfig.EntityDataMaxSpeedConfig,
				FFluxPrimeWrapperFloat::StaticStruct(), EntityDataMaxSpeedID[Index]);
			TryResolvedOptionalData(Store, DataTagConfig.EntityDataHealthConfig,
				FFluxPrimeWrapperInt16::StaticStruct(), EntityDataHealthID[Index]);
			TryResolvedOptionalData(Store, DataTagConfig.EntityDataCurrentWaypointLocationConfig,
				TBaseStructure<FVector>::Get(), EntityDataCurrentWaypointLocationID[Index]);
			TryResolvedOptionalData(Store, DataTagConfig.EntityDataRequestAbilityConfig,
				FFluxPrimeWrapperBool::StaticStruct(), EntityDataRequestAbilityID[Index]);

			// Optional animation tags.
			TryResolvedOptionalData(Store, DataTagConfig.EntityDataRequestAnimationNotifyConfig,
				FFluxPrimeWrapperInt32::StaticStruct(), EntityDataRequestAnimationNotifyID[Index]);
			TryResolvedOptionalData(Store, DataTagConfig.EntityDataStartTimeAnimationConfig,
				FFluxPrimeWrapperFloat::StaticStruct(), EntityDataStartTimeAnimationID[Index]);
			TryResolvedOptionalData(Store, DataTagConfig.EntityDataPreviousAnimationFrameConfig,
				FFluxPrimeWrapperFloat::StaticStruct(), EntityDataPreviousAnimationFrameID[Index]);

			// Optional navigation tags.
			TryResolvedOptionalData(Store, DataTagConfig.EntityDataTargetIdConfig,
				FFluxPrimeWrapperInt16::StaticStruct(), EntityDataTargetIdID[Index]);
			TryResolvedOptionalData(Store, DataTagConfig.EntityDataLastOptimizeTimeConfig,
				FFluxPrimeWrapperFloat::StaticStruct(), EntityDataLastOptimizeTimeID[Index]);
			TryResolvedOptionalData(Store, DataTagConfig.EntityDataLastMoveTargetTimeConfig,
				FFluxPrimeWrapperFloat::StaticStruct(), EntityDataLastMoveTargetTimeID[Index]);
			TryResolvedOptionalData(Store, DataTagConfig.EntityDataCountCorridorConfig,
				FFluxPrimeWrapperUint8::StaticStruct(), EntityDataCountCorridorID[Index]);
			TryResolvedOptionalData(Store, DataTagConfig.EntityDataRequestNeedReplanConfig,
				FFluxPrimeWrapperBool::StaticStruct(), EntityDataRequestNeedReplanID[Index]);
			TryResolvedOptionalData(Store, DataTagConfig.EntityDataCountWaypointsConfig,
				FFluxPrimeWrapperUint8::StaticStruct(), EntityDataCountWaypointsID[Index]);

			// Optional row-reuse reset tags.
			TryResolvedOptionalData(Store, DataTagConfig.EntityDataVelocityConfig,
				TBaseStructure<FVector>::Get(), EntityDataVelocityID[Index]);
			TryResolvedOptionalData(Store, DataTagConfig.EntityDataAccelerationConfig,
				TBaseStructure<FVector>::Get(), EntityDataAccelerationID[Index]);
			TryResolvedOptionalData(Store, DataTagConfig.EntityDataDamageTakenConfig,
				FFluxPrimeWrapperInt16::StaticStruct(), EntityDataDamageTakenID[Index]);
			TryResolvedOptionalData(Store, DataTagConfig.EntityDataCellIdConfig,
				FFluxPrimeWrapperInt32::StaticStruct(), EntityDataCellIdID[Index]);
			TryResolvedOptionalData(Store, DataTagConfig.EntityDataSnapshotSampleTimeConfig,
				FFluxPrimeWrapperFloat::StaticStruct(), EntityDataSnapshotSampleTimeID[Index]);
			TryResolvedOptionalData(Store, DataTagConfig.EntityDataSnapshotIntervalConfig,
				FFluxPrimeWrapperFloat::StaticStruct(), EntityDataSnapshotIntervalID[Index]);
			TryResolvedOptionalData(Store, DataTagConfig.EntityDataSnapshotConsumedTimeConfig,
				FFluxPrimeWrapperFloat::StaticStruct(), EntityDataSnapshotConsumedTimeID[Index]);
			TryResolvedOptionalData(Store, DataTagConfig.EntityDataSnapshotPrevLocationConfig,
				TBaseStructure<FVector>::Get(), EntityDataSnapshotPrevLocationID[Index]);
			TryResolvedOptionalData(Store, DataTagConfig.EntityDataSnapshotPrevRotationConfig,
				TBaseStructure<FRotator>::Get(), EntityDataSnapshotPrevRotationID[Index]);
			TryResolvedOptionalData(Store, DataTagConfig.EntityDataSnapshotTargetRotationConfig,
				TBaseStructure<FRotator>::Get(), EntityDataSnapshotTargetRotationID[Index]);
		}

		if (IsAllDataValid && DataTagConfig.PlaybackRows.Num() == 1)
		{
			TArray<FFluxPrimeAnimationRowIDs> PendingPlaybackRowIDs;
			PendingPlaybackRowIDs.SetNum(Count);
			for (int32 Index = 0; Index < Count; ++Index)
			{
				if (!DataTagConfig.PlaybackRows[0].Resolve(DataStores[Index], Index, PendingPlaybackRowIDs[Index]))
				{
					IsAllDataValid = false;
					break;
				}
			}
			if (IsAllDataValid)
			{
				PlaybackRowIDs = MoveTemp(PendingPlaybackRowIDs);
			}
		}

		bIsInitialized = IsAllDataValid;
	}

	/** Authoritative spawn writing core fields, optional stats (with speed jitter), and optional resets. */
	bool SpawnEntity(const FFluxPrimeSpawnerContext& Context, int32* OutRowIndex = nullptr)
	{
		if (OutRowIndex)
		{
			*OutRowIndex = INDEX_NONE;
		}

		int32 IndexDataID = INDEX_NONE;
		int8 ResolvedStateID = INDEX_NONE;
		FFluxPrimeArchetypeDataStore* DataStore = ResolveSpawnTarget(Context, IndexDataID, ResolvedStateID);
		if (!DataStore || !bHasAuthorityState)
		{
			return false;
		}

		const int32 IndexSelected = DataStore->GetActiveEntityCount();
		if (IndexSelected < 0 || IndexSelected >= DataStore->GetElementCount(EntityDataLocationID[IndexDataID]))
		{
			return false;
		}

		WriteCoreSpawnFields(Context, *DataStore, IndexDataID, IndexSelected, ResolvedStateID, true);
		WriteOptionalSharedFields(*DataStore, IndexDataID, IndexSelected, Context.Location, true);
		ResetRowForReuse(*DataStore, IndexDataID, IndexSelected);

		if (FFluxPrimeWrapperInt16* Health = TryGetBuffer<FFluxPrimeWrapperInt16>(*DataStore, EntityDataHealthID, IndexDataID))
		{
			Health[IndexSelected].ValueInt16 = static_cast<int16>(
				FMath::Clamp(Context.BaseHealth, 1, static_cast<int32>(TNumericLimits<int16>::Max())));
		}

		if (FFluxPrimeWrapperFloat* MaxSpeed = TryGetBuffer<FFluxPrimeWrapperFloat>(*DataStore, EntityDataMaxSpeedID, IndexDataID))
		{
			const float OffsetPercent = FMath::Clamp(RandomOffsetPercent, 0.0f, 1.0f);
			const float BaseSpeed = FMath::Max(0.0f, Context.BaseSpeed);
			MaxSpeed[IndexSelected].ValueFloat = FMath::FRandRange(
				BaseSpeed * (1.0f - OffsetPercent),
				BaseSpeed * (1.0f + OffsetPercent));
		}

		DataStore->SetActiveEntityCount(IndexSelected + 1);
		if (OutRowIndex)
		{
			*OutRowIndex = IndexSelected;
		}
		return true;
	}

	/** Replicated / non-authority spawn writing core fields and optional client-present resets. */
	bool SpawnNetEntity(const FFluxPrimeSpawnerContext& Context, int32* OutRowIndex = nullptr)
	{
		if (OutRowIndex)
		{
			*OutRowIndex = INDEX_NONE;
		}

		int32 IndexDataID = INDEX_NONE;
		int8 ResolvedStateID = INDEX_NONE;
		FFluxPrimeArchetypeDataStore* DataStore = ResolveSpawnTarget(Context, IndexDataID, ResolvedStateID);
		if (!DataStore)
		{
			return false;
		}

		const int32 IndexSelected = DataStore->GetActiveEntityCount();
		if (IndexSelected < 0 || IndexSelected >= DataStore->GetElementCount(EntityDataLocationID[IndexDataID]))
		{
			return false;
		}

		WriteCoreSpawnFields(Context, *DataStore, IndexDataID, IndexSelected, ResolvedStateID, true);
		WriteOptionalSharedFields(*DataStore, IndexDataID, IndexSelected, Context.Location, true);
		ResetRowForReuse(*DataStore, IndexDataID, IndexSelected);

		DataStore->SetActiveEntityCount(IndexSelected + 1);
		if (OutRowIndex)
		{
			*OutRowIndex = IndexSelected;
		}
		return true;
	}

	/**
	 * Deterministic custom-state re-injection for Wave 2 AActor handover demotion (server or client).
	 * Restores exact Health, MaxSpeed, Velocity, CurrentWaypoint, and ConditionAlive without speed jitter.
	 */
	bool RespawnWithValues(const FFluxPrimeSpawnerContext& Context, const FFluxPrimeRespawnValues& Values,
		int32* OutRowIndex = nullptr)
	{
		if (OutRowIndex)
		{
			*OutRowIndex = INDEX_NONE;
		}

		int32 IndexDataID = INDEX_NONE;
		int8 ResolvedStateID = INDEX_NONE;
		FFluxPrimeArchetypeDataStore* DataStore = ResolveSpawnTarget(Context, IndexDataID, ResolvedStateID);
		if (!DataStore)
		{
			return false;
		}

		const int32 IndexSelected = DataStore->GetActiveEntityCount();
		if (IndexSelected < 0 || IndexSelected >= DataStore->GetElementCount(EntityDataLocationID[IndexDataID]))
		{
			return false;
		}

		const bool bAlive = Values.bOverrideConditionAlive ? Values.bConditionAlive : true;
		const FVector WaypointLocation = Values.bOverrideCurrentWaypoint ? Values.CurrentWaypointLocation : Context.Location;

		WriteCoreSpawnFields(Context, *DataStore, IndexDataID, IndexSelected, ResolvedStateID, bAlive);
		WriteOptionalSharedFields(*DataStore, IndexDataID, IndexSelected, WaypointLocation, Values.bRequestNeedReplan);
		ResetRowForReuse(*DataStore, IndexDataID, IndexSelected);

		if (FFluxPrimeWrapperInt16* Health = TryGetBuffer<FFluxPrimeWrapperInt16>(*DataStore, EntityDataHealthID, IndexDataID))
		{
			if (Values.bOverrideHealth)
			{
				Health[IndexSelected].ValueInt16 = static_cast<int16>(
					FMath::Clamp(Values.Health, 0, static_cast<int32>(TNumericLimits<int16>::Max())));
			}
			else
			{
				Health[IndexSelected].ValueInt16 = static_cast<int16>(
					FMath::Clamp(Context.BaseHealth, 1, static_cast<int32>(TNumericLimits<int16>::Max())));
			}
		}

		if (FFluxPrimeWrapperFloat* MaxSpeed = TryGetBuffer<FFluxPrimeWrapperFloat>(*DataStore, EntityDataMaxSpeedID, IndexDataID))
		{
			const float ExactSpeed = Values.bOverrideMaxSpeed ? Values.MaxSpeed : Context.BaseSpeed;
			MaxSpeed[IndexSelected].ValueFloat = FMath::Max(0.0f, ExactSpeed);
		}

		if (Values.bOverrideVelocity)
		{
			if (FVector* Velocity = TryGetBuffer<FVector>(*DataStore, EntityDataVelocityID, IndexDataID))
			{
				Velocity[IndexSelected] = Values.Velocity;
			}
		}

		DataStore->SetActiveEntityCount(IndexSelected + 1);
		if (OutRowIndex)
		{
			*OutRowIndex = IndexSelected;
		}
		return true;
	}

	void SetRandomOffsetPercent(const float InPercent)
	{
		RandomOffsetPercent = FMath::Clamp(InPercent, 0.0f, 1.0f);
	}

	float GetRandomOffsetPercent() const { return RandomOffsetPercent; }

	bool IsInitializedReady() const { return bIsInitialized && IsAllDataValid; }

	UPROPERTY(EditAnywhere)
	FFluxPrimeSpawnerModuleTagConfig DataTagConfig;

private:
	void TryInitializedTypedData(FFluxPrimeArchetypeDataStore& DataStore,
		const FFluxPrimeDataConfig& DataConfig, const UScriptStruct* RequiredType, int16& OutDataID)
	{
		OutDataID = INDEX_NONE;
		if (!IsAllDataValid)
		{
			return;
		}

		if (DataConfig.ExpectedStructType != RequiredType)
		{
			IsAllDataValid = false;
			UE_LOG(LogFluxPrime, Error,
				TEXT("Spawner module rejected required tag '%s': expected struct '%s' does not match required '%s'."),
				*DataConfig.EntityDataTag.ToString(),
				DataConfig.ExpectedStructType ? *DataConfig.ExpectedStructType->GetName() : TEXT("null"),
				RequiredType ? *RequiredType->GetName() : TEXT("null"));
			return;
		}

		TryInitializedData(DataStore, DataConfig, OutDataID);
	}

	/** Resolves an optional buffer without ever failing IsAllDataValid when unconfigured or absent. */
	void TryResolvedOptionalData(FFluxPrimeArchetypeDataStore& DataStore,
		const FFluxPrimeDataConfig& DataConfig, const UScriptStruct* RequiredType, int16& OutDataID)
	{
		OutDataID = INDEX_NONE;
		if (!DataConfig.EntityDataTag.IsValid() || DataConfig.ExpectedStructType == nullptr)
		{
			return;
		}

		if (RequiredType != nullptr && DataConfig.ExpectedStructType != RequiredType)
		{
			return;
		}

		DataStore.TryResolveTag(DataConfig.EntityDataTag, DataConfig.ExpectedStructType, OutDataID);
	}

	static int16 BufferID(const TArray<int16>& IDs, const int32 IndexDataID)
	{
		return IDs.IsValidIndex(IndexDataID) ? IDs[IndexDataID] : static_cast<int16>(INDEX_NONE);
	}

	template<typename T>
	T* TryGetBuffer(FFluxPrimeArchetypeDataStore& DataStore, const TArray<int16>& IDs, const int32 IndexDataID) const
	{
		const int16 ResolvedID = BufferID(IDs, IndexDataID);
		if (!DataStore.IsValidBufferIndex(ResolvedID))
		{
			return nullptr;
		}
		return reinterpret_cast<T*>(DataStore.GetRawBufferData(ResolvedID));
	}

	FFluxPrimeArchetypeDataStore* ResolveSpawnTarget(const FFluxPrimeSpawnerContext& Context,
		int32& OutIndexDataID, int8& OutStateID) const
	{
		if (!Context.Identity)
		{
			UE_LOG(LogFluxPrime, Error, TEXT("Spawn rejected: the spawn request has no identity."));
			return nullptr;
		}

		if (!Context.EntityTypes || !Context.DataStores || Context.GlobalStateTags.IsEmpty())
		{
			UE_LOG(LogFluxPrime, Error,
				TEXT("Spawn rejected: archetype map, data stores, or GlobalStateTags is unavailable."));
			return nullptr;
		}

		if (!bIsInitialized || !IsAllDataValid)
		{
			return nullptr;
		}

		const int32 StateID = FFluxPrimeGlobalStateTable::FindStateID(Context.GlobalStateTags, Context.InitialState);
		if (StateID < 0 || StateID > TNumericLimits<int8>::Max())
		{
			UE_LOG(LogFluxPrime, Error,
				TEXT("Spawn rejected: state tag '%s' does not resolve to a valid global state id (got %d)."),
				*Context.InitialState.ToString(), StateID);
			return nullptr;
		}

		const int8* FoundIndex = Context.EntityTypes->Find(Context.Identity->Identity);
		if (!FoundIndex || !Context.DataStores->IsValidIndex(*FoundIndex) || !EntityDataLocationID.IsValidIndex(*FoundIndex))
		{
			UE_LOG(LogFluxPrime, Error,
				TEXT("Spawn rejected: identity '%s' has no initialized archetype."),
				*Context.Identity->Identity.ToString());
			return nullptr;
		}

		FFluxPrimeArchetypeDataStore& DataStore = (*Context.DataStores)[*FoundIndex];
		if (DataStore.GetActiveEntityCount() >= DataStore.GetTotalEntityCount())
		{
			UE_LOG(LogFluxPrime, Warning,
				TEXT("Spawn rejected: archetype '%s' pool is full (%d of %d rows active)."),
				*Context.Identity->Identity.ToString(), DataStore.GetActiveEntityCount(), DataStore.GetTotalEntityCount());
			return nullptr;
		}

		OutIndexDataID = *FoundIndex;
		OutStateID = static_cast<int8>(StateID);
		return &DataStore;
	}

	void WriteCoreSpawnFields(const FFluxPrimeSpawnerContext& Context, FFluxPrimeArchetypeDataStore& DataStore,
		const int32 IndexDataID, const int32 IndexSelected, const int8 ResolvedStateID, const bool bConditionAlive) const
	{
		reinterpret_cast<FVector*>(DataStore.GetRawBufferData(EntityDataLocationID[IndexDataID]))[IndexSelected] = Context.Location;
		reinterpret_cast<FRotator*>(DataStore.GetRawBufferData(EntityDataRotationID[IndexDataID]))[IndexSelected] = FRotator(0.0, Context.Rotation.Yaw, 0.0);
		reinterpret_cast<FFluxPrimeWrapperInt8*>(DataStore.GetRawBufferData(EntityDataStateID[IndexDataID]))[IndexSelected].ValueInt8 = ResolvedStateID;
		reinterpret_cast<FFluxPrimeWrapperBool*>(DataStore.GetRawBufferData(EntityDataConditionAliveID[IndexDataID]))[IndexSelected].ValueBool = bConditionAlive;
		reinterpret_cast<FFluxPrimeWrapperBool*>(DataStore.GetRawBufferData(EntityDataRequestBackToPoolID[IndexDataID]))[IndexSelected].ValueBool = false;
	}

	void WriteOptionalSharedFields(FFluxPrimeArchetypeDataStore& DataStore, const int32 IndexDataID,
		const int32 IndexSelected, const FVector& WaypointLocation, const bool bRequestNeedReplan) const
	{
		if (FVector* Waypoint = TryGetBuffer<FVector>(DataStore, EntityDataCurrentWaypointLocationID, IndexDataID))
		{
			Waypoint[IndexSelected] = WaypointLocation;
		}
		if (FFluxPrimeWrapperBool* RequestAbility = TryGetBuffer<FFluxPrimeWrapperBool>(DataStore, EntityDataRequestAbilityID, IndexDataID))
		{
			RequestAbility[IndexSelected].ValueBool = false;
		}

		// Optional animation buffers.
		if (FFluxPrimeWrapperInt32* RequestNotify = TryGetBuffer<FFluxPrimeWrapperInt32>(DataStore, EntityDataRequestAnimationNotifyID, IndexDataID))
		{
			RequestNotify[IndexSelected].ValueInt32 = INDEX_NONE;
		}
		if (FFluxPrimeWrapperFloat* StartTime = TryGetBuffer<FFluxPrimeWrapperFloat>(DataStore, EntityDataStartTimeAnimationID, IndexDataID))
		{
			StartTime[IndexSelected].ValueFloat = 0.0f;
		}
		if (FFluxPrimeWrapperFloat* PrevFrame = TryGetBuffer<FFluxPrimeWrapperFloat>(DataStore, EntityDataPreviousAnimationFrameID, IndexDataID))
		{
			PrevFrame[IndexSelected].ValueFloat = -1.0f;
		}

		// Optional navigation buffers.
		if (FFluxPrimeWrapperInt16* TargetId = TryGetBuffer<FFluxPrimeWrapperInt16>(DataStore, EntityDataTargetIdID, IndexDataID))
		{
			TargetId[IndexSelected].ValueInt16 = static_cast<int16>(INDEX_NONE);
		}
		if (FFluxPrimeWrapperFloat* LastOptimizeTime = TryGetBuffer<FFluxPrimeWrapperFloat>(DataStore, EntityDataLastOptimizeTimeID, IndexDataID))
		{
			LastOptimizeTime[IndexSelected].ValueFloat = 0.0f;
		}
		if (FFluxPrimeWrapperFloat* LastMoveTargetTime = TryGetBuffer<FFluxPrimeWrapperFloat>(DataStore, EntityDataLastMoveTargetTimeID, IndexDataID))
		{
			LastMoveTargetTime[IndexSelected].ValueFloat = 0.0f;
		}
		if (FFluxPrimeWrapperUint8* CountCorridor = TryGetBuffer<FFluxPrimeWrapperUint8>(DataStore, EntityDataCountCorridorID, IndexDataID))
		{
			CountCorridor[IndexSelected].ValueUint8 = 0;
		}
		if (FFluxPrimeWrapperBool* NeedReplan = TryGetBuffer<FFluxPrimeWrapperBool>(DataStore, EntityDataRequestNeedReplanID, IndexDataID))
		{
			NeedReplan[IndexSelected].ValueBool = bRequestNeedReplan;
		}
		if (FFluxPrimeWrapperUint8* CountWaypoints = TryGetBuffer<FFluxPrimeWrapperUint8>(DataStore, EntityDataCountWaypointsID, IndexDataID))
		{
			CountWaypoints[IndexSelected].ValueUint8 = 0;
		}
	}

	/** Zeroes recycled row-reset buffers so a new occupant never inherits stale state. */
	void ResetRowForReuse(FFluxPrimeArchetypeDataStore& DataStore, const int32 IndexDataID, const int32 IndexSelected) const
	{
		if (FVector* Velocity = TryGetBuffer<FVector>(DataStore, EntityDataVelocityID, IndexDataID))
		{
			Velocity[IndexSelected] = FVector::ZeroVector;
		}
		if (FVector* Acceleration = TryGetBuffer<FVector>(DataStore, EntityDataAccelerationID, IndexDataID))
		{
			Acceleration[IndexSelected] = FVector::ZeroVector;
		}
		if (FFluxPrimeWrapperInt16* DamageTaken = TryGetBuffer<FFluxPrimeWrapperInt16>(DataStore, EntityDataDamageTakenID, IndexDataID))
		{
			DamageTaken[IndexSelected].ValueInt16 = 0;
		}
		if (FFluxPrimeWrapperInt32* CellId = TryGetBuffer<FFluxPrimeWrapperInt32>(DataStore, EntityDataCellIdID, IndexDataID))
		{
			CellId[IndexSelected].ValueInt32 = 0;
		}
		if (FFluxPrimeWrapperFloat* SampleTime = TryGetBuffer<FFluxPrimeWrapperFloat>(DataStore, EntityDataSnapshotSampleTimeID, IndexDataID))
		{
			SampleTime[IndexSelected].ValueFloat = 0.0f;
		}
		if (FFluxPrimeWrapperFloat* Interval = TryGetBuffer<FFluxPrimeWrapperFloat>(DataStore, EntityDataSnapshotIntervalID, IndexDataID))
		{
			Interval[IndexSelected].ValueFloat = 0.0f;
		}
		if (FFluxPrimeWrapperFloat* ConsumedTime = TryGetBuffer<FFluxPrimeWrapperFloat>(DataStore, EntityDataSnapshotConsumedTimeID, IndexDataID))
		{
			ConsumedTime[IndexSelected].ValueFloat = 0.0f;
		}
		if (FVector* PrevLocation = TryGetBuffer<FVector>(DataStore, EntityDataSnapshotPrevLocationID, IndexDataID))
		{
			PrevLocation[IndexSelected] = FVector::ZeroVector;
		}
		if (FRotator* PrevRotation = TryGetBuffer<FRotator>(DataStore, EntityDataSnapshotPrevRotationID, IndexDataID))
		{
			PrevRotation[IndexSelected] = FRotator::ZeroRotator;
		}
		if (FRotator* TargetRotation = TryGetBuffer<FRotator>(DataStore, EntityDataSnapshotTargetRotationID, IndexDataID))
		{
			TargetRotation[IndexSelected] = FRotator::ZeroRotator;
		}
		if (PlaybackRowIDs.IsValidIndex(IndexDataID))
		{
			FFluxPrimeAnimationRowConfig::ResetRow(DataStore, PlaybackRowIDs[IndexDataID], IndexSelected);
		}
	}

	UPROPERTY(EditAnywhere, meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float RandomOffsetPercent = 0.5f;

	bool bHasAuthorityState = false;
	bool bIsInitialized = false;

	TArray<int16> EntityDataLocationID;
	TArray<int16> EntityDataRotationID;
	TArray<int16> EntityDataIdID;
	TArray<int16> EntityDataStateID;
	TArray<int16> EntityDataConditionAliveID;
	TArray<int16> EntityDataRequestBackToPoolID;

	TArray<int16> EntityDataMaxSpeedID;
	TArray<int16> EntityDataHealthID;
	TArray<int16> EntityDataCurrentWaypointLocationID;
	TArray<int16> EntityDataRequestAbilityID;

	TArray<int16> EntityDataRequestAnimationNotifyID;
	TArray<int16> EntityDataStartTimeAnimationID;
	TArray<int16> EntityDataPreviousAnimationFrameID;

	TArray<int16> EntityDataTargetIdID;
	TArray<int16> EntityDataLastOptimizeTimeID;
	TArray<int16> EntityDataLastMoveTargetTimeID;
	TArray<int16> EntityDataCountCorridorID;
	TArray<int16> EntityDataRequestNeedReplanID;
	TArray<int16> EntityDataCountWaypointsID;

	TArray<int16> EntityDataVelocityID;
	TArray<int16> EntityDataAccelerationID;
	TArray<int16> EntityDataDamageTakenID;
	TArray<int16> EntityDataCellIdID;
	TArray<int16> EntityDataSnapshotSampleTimeID;
	TArray<int16> EntityDataSnapshotIntervalID;
	TArray<int16> EntityDataSnapshotConsumedTimeID;
	TArray<int16> EntityDataSnapshotPrevLocationID;
	TArray<int16> EntityDataSnapshotPrevRotationID;
	TArray<int16> EntityDataSnapshotTargetRotationID;
	TArray<FFluxPrimeAnimationRowIDs> PlaybackRowIDs;
};
