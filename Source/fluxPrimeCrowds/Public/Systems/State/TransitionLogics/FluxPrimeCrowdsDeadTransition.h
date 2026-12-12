#pragma once

#include "CoreMinimal.h"
#include "Framework/Systems/StateMachine/FluxPrimeBaseTransition.h"
#include "Framework/Core/FluxPrimeDataStore.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperInt.h"
#include "FluxPrimeCrowdsDeadTransition.generated.h"

USTRUCT(BlueprintType)
struct FLUXPRIMECROWDS_API FDeadTransitionDataTagConfig
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataHealthConfig;
	
	bool IsValid() const
	{
		return EntityDataHealthConfig.EntityDataTag.IsValid();
	}
};

USTRUCT(BlueprintType)
struct FLUXPRIMECROWDS_API FFluxPrimeCrowdsDeadTransition : public FFluxPrimeBaseTransition
{
	GENERATED_BODY()
	
private:
	UPROPERTY(EditAnywhere)
	FDeadTransitionDataTagConfig DataTagConfig;
	
	TArray<int16> EntityDataHealthID;
	
	bool IsAllDataValid = true;
	
	void TryInitializedData(FFluxPrimeArchetypeDataStore& dataStore, FFluxPrimeDataConfig dataConfig, int16& dataID)
	{
		dataID = INDEX_NONE;
		if (!IsAllDataValid) return;
		IsAllDataValid = dataStore.TryResolveTag(dataConfig.EntityDataTag, dataConfig.ExpectedStructType, dataID);
	}
	
public:
	void Initialized(TArray<FFluxPrimeArchetypeDataStore>& dataStores)
	{
		IsAllDataValid = true;
		EntityDataHealthID.Init(INDEX_NONE, dataStores.Num());

		int32 indexDataId = 0;
		for (auto& dataStore : dataStores)
		{
			TryInitializedData(dataStore, DataTagConfig.EntityDataHealthConfig, EntityDataHealthID[indexDataId]);
			indexDataId++;
		}
	}
	
	virtual bool ExecuteTransition(int32 indexDataID, int32 indexEntity, FFluxPrimeArchetypeDataStore& dataStore) override
	{
		if (!IsAllDataValid)
		{
			return false;
		}
		if (!EntityDataHealthID.IsValidIndex(indexDataID)) return false;
		if (!dataStore.IsValidBufferIndex(EntityDataHealthID[indexDataID])) return false;
		if (indexEntity < 0 || indexEntity >= dataStore.GetActiveEntityCount()) return false;
		
		FFluxPrimeWrapperInt16* entityDataHealth = reinterpret_cast<FFluxPrimeWrapperInt16*>(dataStore.GetRawBufferData(EntityDataHealthID[indexDataID]));
		if (!entityDataHealth) return false;
		
		if (entityDataHealth[indexEntity].ValueInt16 > 0) return false;
		
		return true;
	}
};
