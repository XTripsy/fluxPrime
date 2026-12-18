// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "Framework/Systems/FluxPrimeSnapshotSystem.h"
#include "FluxPrimeCrowdsPayloadData.generated.h"

class UFluxPrimeCrowdsIdentity;

/**
 * One replicated crowd row.
 *
 * Lives in the crowds module because it is the crowd domain's wire format, not core's. The core
 * snapshot base treats rows as opaque bytes and never includes this header.
 */
USTRUCT()
struct FLUXPRIMECROWDS_API FFluxPrimeCrowdsSnapshotData
{
	GENERATED_BODY()
	
	UPROPERTY()
	int16 CrowdIndex = INDEX_NONE;
	
	UPROPERTY()
	int8 CrowdType = INDEX_NONE;
	
	UPROPERTY()
	int8 CrowdState = INDEX_NONE;
	
	UPROPERTY()
	bool CrowdConditionAlive = false;

	/** Only this flag signals playback presence. No state-local ordinal is reserved for absence. */
	UPROPERTY()
	bool bHasPlayback = false;

	UPROPERTY()
	uint8 VariantOrdinal = 0;

	UPROPERTY()
	FVector_NetQuantize10 CrowdNewWaypointLocation = FVector::ZeroVector;

	/** Travel yaw in degrees. Crowd movement is planar, so pitch and roll are never replicated. */
	UPROPERTY()
	float CrowdYaw = 0.0f;

	/** Finite seconds from the selected clip's start at Envelope.SampleTime. */
	UPROPERTY()
	float PhaseSeconds = 0.0f;

	/** Authority changes this on activation or restart, including a repeated ordinal. */
	UPROPERTY()
	uint32 RestartSerial = 0;
};

/**
 * One authoritative snapshot.
 *
 * Rows and the exact active counts travel together. Sending them atomically removes the old
 * "one row beyond the active count" sentinel, so the client never renders one entity less than the
 * server and never needs a row that has not been spawned yet.
 *
 * Deploy matching builds with identical ordered content (archetypes, states and variants).
 * Expected Win64 stride is 48 bytes (previously 40). Measure reflected network size separately.
 */
USTRUCT()
struct FLUXPRIMECROWDS_API FFluxPrimeCrowdsSnapshotDataPayload
{
	GENERATED_BODY()
	
	UPROPERTY()
	FFluxPrimeSnapshotEnvelope Envelope;

	UPROPERTY()
	TArray<FFluxPrimeCrowdsSnapshotData> SnapshotDatas;

	/** Exact active prefix per archetype, captured at the same instant as the rows. */
	UPROPERTY()
	TArray<int32> SnapshotActiveEntityCountDatas;
};

USTRUCT()
struct FLUXPRIMECROWDS_API FFluxPrimeCrowdsKillDataPayload
{
	GENERATED_BODY()
	
	UPROPERTY()
	FUniqueNetIdRepl PlayerId;
	
	UPROPERTY()
	int32 PlayerKillCount = INDEX_NONE;
};

USTRUCT(BlueprintType)
struct FLUXPRIMECROWDS_API FFluxPrimeCrowdsSpawnPayload
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	TObjectPtr<UFluxPrimeCrowdsIdentity> Identity = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FVector Location = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FRotator Rotation = FRotator::ZeroRotator;
	
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FVector RandomBoundingBox = FVector::ZeroVector;
	
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FGameplayTag NewState;
	
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	int32 TotalEntityToSpawn = 0;
};

USTRUCT(BlueprintType)
struct FLUXPRIMECROWDS_API FFluxPrimeCrowdsShootRayPayload
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FVector StartRayLocation = FVector::ZeroVector;
	
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FVector EndRayLocation = FVector::ZeroVector;
	
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	int32 CrowdDamageTaken = 0;
	
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FUniqueNetIdRepl UniqueId; 
};

USTRUCT()
struct FLUXPRIMECROWDS_API FFluxPrimeCrowdsSpawnActionPayload
{
	GENERATED_BODY()
	
	UPROPERTY()
	TObjectPtr<UFluxPrimeCrowdsIdentity> Identity = nullptr;
	
	UPROPERTY()
	TArray<FVector_NetQuantize10> Locations;
	
	UPROPERTY()
	FRotator Rotation = FRotator::ZeroRotator;
	
	UPROPERTY()
	FGameplayTag NewState;
};

USTRUCT()
struct FLUXPRIMECROWDS_API FFluxPrimeCrowdsUpdatePriorityActionPayload
{
	GENERATED_BODY()
	
	UPROPERTY()
	FUniqueNetIdRepl PlayerID;
	
	UPROPERTY()
	int32 NewPriority = INDEX_NONE;
};

