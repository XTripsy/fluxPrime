#pragma once

#include "CoreMinimal.h"
#include "fluxPrime.h"
#include "Framework/Systems/FluxPrimeBaseSystem.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperBool.h"
#include "Generics/Systems/Animation/FluxPrimeAnimationSystem.h"
#include "Misc/ScopeExit.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "FluxPrimeCrowdsCompactSystem.generated.h"

USTRUCT(BlueprintType)
struct FLUXPRIMECROWDS_API FCompactSystemDataTagConfig
{
	GENERATED_BODY()

public:
	bool IsValid() const
	{
		return EntityDataConditionAliveConfig.EntityDataTag.IsValid() 
		   && EntityDataRequestBackToPoolConfig.EntityDataTag.IsValid()
		   && EntityDataIdConfig.EntityDataTag.IsValid();
	}

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataIdConfig;
	
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataConditionAliveConfig;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataRequestBackToPoolConfig;
};

USTRUCT(BlueprintType)
struct FLUXPRIMECROWDS_API FFluxPrimeCrowdsCompactSystem : public FFluxPrimeBaseSystem
{
	GENERATED_BODY()

public:
	void Initialized(TArray<FFluxPrimeArchetypeDataStore>& dataStores)
	{
		IsAllDataValid = true;
		int32 countData = dataStores.Num();
		EntityDataIdID.Init(INDEX_NONE, countData);
		EntityDataConditionAliveID.Init(INDEX_NONE, countData);
		EntityDataRequestBackToPoolID.Init(INDEX_NONE, countData);
		
		int32 indexDataId = 0;
		for (auto& dataStore : dataStores)
		{
			TryInitializedData(dataStore, DataTagConfig.EntityDataIdConfig, EntityDataIdID[indexDataId]);
			TryInitializedData(dataStore, DataTagConfig.EntityDataConditionAliveConfig, EntityDataConditionAliveID[indexDataId]);
			TryInitializedData(dataStore, DataTagConfig.EntityDataRequestBackToPoolConfig, EntityDataRequestBackToPoolID[indexDataId]);
			indexDataId++;
		}
	}
	
	virtual void ExecuteSystem(float deltaTime, TArray<FFluxPrimeArchetypeDataStore>& dataStores) override
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(FluxPrime_Compact_Systems);
		
		if (!IsAllDataValid)
		{
			UE_LOG(LogFluxPrime, Verbose, TEXT("COMPACT SYSTEM :: data invalid; system skipped"));
			return;
		}

		if (dataStores.Num() > EntityDataConditionAliveID.Num()
			|| dataStores.Num() > EntityDataRequestBackToPoolID.Num())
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

		int32 indexDataID = 0;
		for (auto& dataStore : dataStores)
		{
			FFluxPrimeWrapperBool* entityDataConditionAlive = reinterpret_cast<FFluxPrimeWrapperBool*>(dataStore.GetRawBufferData(EntityDataConditionAliveID[indexDataID]));
			FFluxPrimeWrapperBool* entityDataRequestBackToPool = reinterpret_cast<FFluxPrimeWrapperBool*>(dataStore.GetRawBufferData(EntityDataRequestBackToPoolID[indexDataID]));
			
			check(entityDataConditionAlive);
			check(entityDataRequestBackToPool);
		
			int32 lastIndex = FMath::Min3(dataStore.GetActiveEntityCount(),
				dataStore.GetElementCount(EntityDataConditionAliveID[indexDataID]),
				dataStore.GetElementCount(EntityDataRequestBackToPoolID[indexDataID])) - 1;

			for (int32 index = 0; index <= lastIndex;)
			{
				if (!entityDataConditionAlive[index].ValueBool && entityDataRequestBackToPool[index].ValueBool)
				{
					SwapCrowdsData(dataStore, index, lastIndex);
					if (OnRowRemoved) OnRowRemoved(indexDataID, index, lastIndex);
					if (index != lastIndex && RelocatePresentation) RelocatePresentation(indexDataID, lastIndex, index);
					--lastIndex;
				}
				else ++index;
			}
		
			int16 tempActiveEntityCount = lastIndex + 1;
			dataStore.SetActiveEntityCount(tempActiveEntityCount);
			
			indexDataID++;
		}
	}

	/** Called synchronously after a row move: archetype, source row, destination row. */
	TFunction<void(int32, int32, int32)> RelocatePresentation;
	/** Archetype, removed slot, and previous tail (equal for tail-only removal). */
	TFunction<void(int32, int32, int32)> OnRowRemoved;

private:
	void SwapCrowdsData(FFluxPrimeArchetypeDataStore& dataStore, int32 currentIndex, int32 lastIndex)
	{
		if (currentIndex < 0 || lastIndex < 0) return;
		if (currentIndex == lastIndex) return;
	
		dataStore.SwapManualBuffer(currentIndex, lastIndex);
	}

	UPROPERTY(EditAnywhere)
	FCompactSystemDataTagConfig DataTagConfig;
	
	TArray<int16> EntityDataConditionAliveID, EntityDataRequestBackToPoolID, EntityDataIdID;
};
