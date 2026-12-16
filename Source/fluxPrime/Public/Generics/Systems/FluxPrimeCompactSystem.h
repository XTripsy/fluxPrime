#pragma once

#include "CoreMinimal.h"
#include "fluxPrime.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperBool.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperInt.h"
#include "Framework/Systems/FluxPrimeBaseSystem.h"
#include "Framework/Systems/FluxPrimeSystemInitContext.h"
#include "Generics/Systems/Animation/FluxPrimeAnimationSystem.h"
#include "Misc/ScopeExit.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "FluxPrimeCompactSystem.generated.h"

USTRUCT(BlueprintType)
struct FLUXPRIME_API FFluxPrimeCompactSystemTagConfig
{
	GENERATED_BODY()

public:
	bool IsValid() const
	{
		return EntityDataIdConfig.EntityDataTag.IsValid()
			&& EntityDataConditionAliveConfig.EntityDataTag.IsValid()
			&& EntityDataRequestBackToPoolConfig.EntityDataTag.IsValid();
	}

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataIdConfig;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataConditionAliveConfig;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataRequestBackToPoolConfig;
};

/**
 * Domain-neutral compaction system that reclaims inactive rows flagged for pool return
 * using swap-and-pop (SwapManualBuffer) and coalesced presentation relocation batches.
 */
USTRUCT(BlueprintType)
struct FLUXPRIME_API FFluxPrimeCompactSystem : public FFluxPrimeBaseSystem
{
	GENERATED_BODY()

public:
	virtual EFluxPrimeOrderClass GetOrderClass() const override { return EFluxPrimeOrderClass::Compact; }

	virtual void InitializeSystem(const FFluxPrimeSystemInitContext& Context) override
	{
		if (!Context.DataStores)
		{
			IsAllDataValid = false;
			EntityDataIdID.Reset();
			EntityDataConditionAliveID.Reset();
			EntityDataRequestBackToPoolID.Reset();
			UE_LOG(LogFluxPrime, Error,
				TEXT("Compact system cannot initialize: DataStores is null."));
			return;
		}

		Initialized(*Context.DataStores);
	}

	virtual void BindPresentationRelocator(const TFunction<void(int32, int32, int32)>& InRelocator) override
	{
		RelocatePresentation = InRelocator;
	}

	void Initialized(TArray<FFluxPrimeArchetypeDataStore>& DataStores)
	{
		IsAllDataValid = true;
		const int32 CountData = DataStores.Num();
		EntityDataIdID.Init(INDEX_NONE, CountData);
		EntityDataConditionAliveID.Init(INDEX_NONE, CountData);
		EntityDataRequestBackToPoolID.Init(INDEX_NONE, CountData);

		for (int32 IndexDataID = 0; IndexDataID < CountData; ++IndexDataID)
		{
			FFluxPrimeArchetypeDataStore& DataStore = DataStores[IndexDataID];
			TryInitializedData(DataStore, DataTagConfig.EntityDataIdConfig, EntityDataIdID[IndexDataID]);
			TryInitializedBoolData(DataStore, DataTagConfig.EntityDataConditionAliveConfig, EntityDataConditionAliveID[IndexDataID]);
			TryInitializedBoolData(DataStore, DataTagConfig.EntityDataRequestBackToPoolConfig, EntityDataRequestBackToPoolID[IndexDataID]);
		}
	}

	virtual void ExecuteSystem(float DeltaTime, TArray<FFluxPrimeArchetypeDataStore>& DataStores) override
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(FluxPrime_Compact_Systems);

		if (!IsAllDataValid)
		{
			UE_LOG(LogFluxPrime, Verbose, TEXT("COMPACT SYSTEM :: data invalid; system skipped"));
			return;
		}

		if (DataStores.Num() > EntityDataConditionAliveID.Num()
			|| DataStores.Num() > EntityDataRequestBackToPoolID.Num())
		{
			return;
		}

		const bool bHasRelocator = static_cast<bool>(RelocatePresentation);
		if (bHasRelocator)
		{
			RelocatePresentation(INDEX_NONE, FluxPrimeRelocatorBatch::Begin, 0);
		}
		ON_SCOPE_EXIT
		{
			if (bHasRelocator && RelocatePresentation)
			{
				RelocatePresentation(INDEX_NONE, FluxPrimeRelocatorBatch::End, 0);
			}
		};

		for (int32 IndexDataID = 0; IndexDataID < DataStores.Num(); ++IndexDataID)
		{
			FFluxPrimeArchetypeDataStore& DataStore = DataStores[IndexDataID];
			FFluxPrimeWrapperBool* ConditionAlive = reinterpret_cast<FFluxPrimeWrapperBool*>(
				DataStore.GetRawBufferData(EntityDataConditionAliveID[IndexDataID]));
			FFluxPrimeWrapperBool* RequestBackToPool = reinterpret_cast<FFluxPrimeWrapperBool*>(
				DataStore.GetRawBufferData(EntityDataRequestBackToPoolID[IndexDataID]));

			check(ConditionAlive);
			check(RequestBackToPool);

			int32 LastIndex = FMath::Min3(
				DataStore.GetActiveEntityCount(),
				DataStore.GetElementCount(EntityDataConditionAliveID[IndexDataID]),
				DataStore.GetElementCount(EntityDataRequestBackToPoolID[IndexDataID])) - 1;

			bool bRemovedAny = false;
			bool bSwappedAny = false;
			for (int32 Index = 0; Index <= LastIndex;)
			{
				if (!ConditionAlive[Index].ValueBool && RequestBackToPool[Index].ValueBool)
				{
					bRemovedAny = true;
					if (Index != LastIndex)
					{
						SwapEntityData(DataStore, Index, LastIndex);
						bSwappedAny = true;
						if (RelocatePresentation)
						{
							RelocatePresentation(IndexDataID, LastIndex, Index);
						}
					}
					--LastIndex;
				}
				else
				{
					++Index;
				}
			}

			const int32 NewActiveEntityCount = FMath::Max(0, LastIndex + 1);
			DataStore.SetActiveEntityCount(NewActiveEntityCount);
			if (bRemovedAny && !bSwappedAny)
			{
				// Tail-only pops skip SwapManualBuffer, so bump CompactionGeneration explicitly.
				DataStore.NotifyCompaction();
			}
		}
	}

	UPROPERTY(EditAnywhere)
	FFluxPrimeCompactSystemTagConfig DataTagConfig;

	/** Called synchronously after a row move: archetype, source row, destination row. */
	TFunction<void(int32, int32, int32)> RelocatePresentation;

private:
	void TryInitializedBoolData(FFluxPrimeArchetypeDataStore& DataStore,
		const FFluxPrimeDataConfig& DataConfig, int16& OutDataID)
	{
		OutDataID = INDEX_NONE;
		if (!IsAllDataValid)
		{
			return;
		}

		if (DataConfig.ExpectedStructType != FFluxPrimeWrapperBool::StaticStruct())
		{
			IsAllDataValid = false;
			UE_LOG(LogFluxPrime, Error,
				TEXT("Compact system rejected tag '%s': expected struct '%s' must be FFluxPrimeWrapperBool."),
				*DataConfig.EntityDataTag.ToString(),
				DataConfig.ExpectedStructType ? *DataConfig.ExpectedStructType->GetName() : TEXT("null"));
			return;
		}

		TryInitializedData(DataStore, DataConfig, OutDataID);
	}

	static void SwapEntityData(FFluxPrimeArchetypeDataStore& DataStore, const int32 CurrentIndex, const int32 LastIndex)
	{
		if (CurrentIndex < 0 || LastIndex < 0 || CurrentIndex == LastIndex)
		{
			return;
		}

		DataStore.SwapManualBuffer(CurrentIndex, LastIndex);
	}

	TArray<int16> EntityDataConditionAliveID;
	TArray<int16> EntityDataRequestBackToPoolID;
	TArray<int16> EntityDataIdID;
};
