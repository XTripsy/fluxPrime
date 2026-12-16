#pragma once

#include "CoreMinimal.h"
#include "fluxPrime.h"
#include "Framework/Core/FluxPrimeDataStore.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperFloat.h"
#include "Framework/Systems/StateMachine/FluxPrimeBaseState.h"
#include "FluxPrimeCoreStates.generated.h"

/** Domain-agnostic idle marker state. Animation and transition wrappers drive idle behavior. */
USTRUCT(BlueprintType)
struct FLUXPRIME_API FFluxPrimeIdleState : public FFluxPrimeBaseState
{
	GENERATED_BODY()

public:
	virtual void ExecuteState(float DeltaTime, int32 IndexDataID, int32 IndexEntity,
		FFluxPrimeArchetypeDataStore& DataStore) override
	{
		if (!IsAllDataValid)
		{
			UE_LOG(LogFluxPrime, Verbose, TEXT("CORE IDLE STATE :: data invalid; state skipped"));
			return;
		}
	}
};

/** Domain-agnostic walk marker state. Navigation and movement systems drive locomotion. */
USTRUCT(BlueprintType)
struct FLUXPRIME_API FFluxPrimeWalkState : public FFluxPrimeBaseState
{
	GENERATED_BODY()

public:
	virtual void ExecuteState(float DeltaTime, int32 IndexDataID, int32 IndexEntity,
		FFluxPrimeArchetypeDataStore& DataStore) override
	{
		if (!IsAllDataValid)
		{
			UE_LOG(LogFluxPrime, Verbose, TEXT("CORE WALK STATE :: data invalid; state skipped"));
			return;
		}
	}
};

USTRUCT(BlueprintType)
struct FLUXPRIME_API FFluxPrimeStopMovementStateDataTagConfig
{
	GENERATED_BODY()

public:
	bool IsValid() const
	{
		return EntityDataMaxSpeedConfig.EntityDataTag.IsValid();
	}

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataMaxSpeedConfig = {};
};

/**
 * Domain-agnostic state that zeroes an entity's MaxSpeed float buffer each tick,
 * halting kinematic movement cleanly (for dead, stunned, or halted ambient states).
 */
USTRUCT(BlueprintType)
struct FLUXPRIME_API FFluxPrimeStopMovementState : public FFluxPrimeBaseState
{
	GENERATED_BODY()

public:
	void Initialized(TArray<FFluxPrimeArchetypeDataStore>& DataStores)
	{
		IsAllDataValid = true;
		EntityDataMaxSpeedID.Init(INDEX_NONE, DataStores.Num());

		if (DataTagConfig.EntityDataMaxSpeedConfig.ExpectedStructType != FFluxPrimeWrapperFloat::StaticStruct())
		{
			IsAllDataValid = false;
			UE_LOG(LogFluxPrime, Error,
				TEXT("CORE STOP MOVEMENT STATE :: EntityDataMaxSpeedConfig must expect FFluxPrimeWrapperFloat."));
			return;
		}

		for (int32 StoreIndex = 0; StoreIndex < DataStores.Num(); ++StoreIndex)
		{
			TryInitializedData(DataStores[StoreIndex], DataTagConfig.EntityDataMaxSpeedConfig,
				EntityDataMaxSpeedID[StoreIndex]);
		}
	}

	virtual void ExecuteState(float DeltaTime, int32 IndexDataID, int32 IndexEntity,
		FFluxPrimeArchetypeDataStore& DataStore) override
	{
		if (!IsAllDataValid)
		{
			UE_LOG(LogFluxPrime, Verbose, TEXT("CORE STOP MOVEMENT STATE :: data invalid; state skipped"));
			return;
		}

		if (!EntityDataMaxSpeedID.IsValidIndex(IndexDataID))
		{
			return;
		}

		const int16 MaxSpeedBufferID = EntityDataMaxSpeedID[IndexDataID];
		if (!DataStore.IsValidBufferIndex(MaxSpeedBufferID))
		{
			return;
		}

		if (IndexEntity < 0 || IndexEntity >= DataStore.GetActiveEntityCount() ||
			IndexEntity >= DataStore.GetElementCount(MaxSpeedBufferID))
		{
			return;
		}

		FFluxPrimeWrapperFloat* MaxSpeedBuffer =
			reinterpret_cast<FFluxPrimeWrapperFloat*>(DataStore.GetRawBufferData(MaxSpeedBufferID));
		if (!MaxSpeedBuffer)
		{
			return;
		}

		MaxSpeedBuffer[IndexEntity].ValueFloat = 0.0f;
	}

	UPROPERTY(EditAnywhere, Category = "State")
	FFluxPrimeStopMovementStateDataTagConfig DataTagConfig;

private:
	TArray<int16> EntityDataMaxSpeedID;
};
