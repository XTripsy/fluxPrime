#pragma once

#include "CoreMinimal.h"
#include "fluxPrime.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperBool.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperInt.h"
#include "Framework/Systems/FluxPrimeBaseSystem.h"
#include "FluxPrimeCrowdsKillEventSystem.generated.h"

USTRUCT(BlueprintType)
struct FLUXPRIMECROWDS_API FFluxPrimeCrowdsKillEventSystemDataTagConfig
{
	GENERATED_BODY()
	
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataHealthConfig;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataDamageTakenConfig;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataConditionAliveConfig;

	bool IsValid() const
	{
		return EntityDataHealthConfig.EntityDataTag.IsValid() 
		   && EntityDataDamageTakenConfig.EntityDataTag.IsValid()
		   && EntityDataConditionAliveConfig.EntityDataTag.IsValid();
	}
};

USTRUCT(BlueprintType)
struct FLUXPRIMECROWDS_API FFluxPrimeCrowdsKillEventSystem : public FFluxPrimeBaseSystem
{
	GENERATED_BODY()
	
private:
	UPROPERTY(EditAnywhere)
	FFluxPrimeCrowdsKillEventSystemDataTagConfig DataTagConfig;

	TArray<int16> EntityDataHealthID, EntityDataDamageTakenID, EntityDataConditionAliveID;
	
public:
	void Initialized(TArray<FFluxPrimeArchetypeDataStore>& dataStores)
	{
		IsAllDataValid = true;
		int32 countData = dataStores.Num();
		EntityDataHealthID.Init(INDEX_NONE, countData);
		EntityDataDamageTakenID.Init(INDEX_NONE, countData);
		EntityDataConditionAliveID.Init(INDEX_NONE, countData);
		
		int32 indexDataId = 0;
		for (auto& dataStore : dataStores)
		{
			TryInitializedData(dataStore, DataTagConfig.EntityDataHealthConfig, EntityDataHealthID[indexDataId]);
			TryInitializedData(dataStore, DataTagConfig.EntityDataDamageTakenConfig, EntityDataDamageTakenID[indexDataId]);
			TryInitializedData(dataStore, DataTagConfig.EntityDataConditionAliveConfig, EntityDataConditionAliveID[indexDataId]);
			indexDataId++;
		}
	}
	
	bool CheckKillEvent(FFluxPrimeArchetypeDataStore& dataStore, int32 indexDataID, int32 indexData, int16 damageTaken)
	{
		if (!IsAllDataValid)
		{
			UE_LOG(LogFluxPrime, Verbose, TEXT("KILL EVENT SYSTEM :: data invalid; system skipped"));
			return false;
		}

		if (!EntityDataConditionAliveID.IsValidIndex(indexDataID) || !EntityDataHealthID.IsValidIndex(indexDataID)
			|| !EntityDataDamageTakenID.IsValidIndex(indexDataID))
		{
			return false;
		}

		const FFluxPrimeWrapperBool* entityDataConditionAlive = reinterpret_cast<const FFluxPrimeWrapperBool*>(dataStore.GetRawBufferData(EntityDataConditionAliveID[indexDataID]));
		const FFluxPrimeWrapperInt16* entityDataHealth = reinterpret_cast<const FFluxPrimeWrapperInt16*>(dataStore.GetRawBufferData(EntityDataHealthID[indexDataID]));
		const FFluxPrimeWrapperInt16* entityDataDamageTaken = reinterpret_cast<const FFluxPrimeWrapperInt16*>(dataStore.GetRawBufferData(EntityDataDamageTakenID[indexDataID]));

		if (!entityDataConditionAlive || !entityDataHealth || !entityDataDamageTaken) return false;
		if (indexData < 0 || indexData >= dataStore.GetActiveEntityCount()) return false;
		if (indexData >= dataStore.GetElementCount(EntityDataConditionAliveID[indexDataID])
			|| indexData >= dataStore.GetElementCount(EntityDataHealthID[indexDataID])
			|| indexData >= dataStore.GetElementCount(EntityDataDamageTakenID[indexDataID]))
		{
			return false;
		}

		// Already-dead rows keep their kill credit; a second hit in the same tick must not award again.
		if (!entityDataConditionAlive[indexData].ValueBool || entityDataHealth[indexData].ValueInt16 <= 0)
		{
			return false;
		}
		
		const int32 tempValue = static_cast<int32>(entityDataHealth[indexData].ValueInt16) - static_cast<int32>(entityDataDamageTaken[indexData].ValueInt16);
		return tempValue <= 0;
	}
};
