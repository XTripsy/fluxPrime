#pragma once

#include "CoreMinimal.h"
#include "fluxPrime.h"
#include "Framework/Systems/StateMachine/FluxPrimeBaseState.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperFloat.h"
#include "Framework/Core/FluxPrimeDataStore.h"
#include "FluxPrimeCrowdsDeadState.generated.h"

USTRUCT(BlueprintType)
struct FLUXPRIMECROWDS_API FDeadStateDataTagConfig
{
	GENERATED_BODY()
	
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataMaxSpeedConfig;
	
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FGameplayTag EntityDataMaxSpeedTag;
	
	bool IsValid() const
	{
		return EntityDataMaxSpeedConfig.EntityDataTag.IsValid();
	}
	
};

USTRUCT(BlueprintType)
struct FLUXPRIMECROWDS_API FFluxPrimeCrowdsDeadState : public FFluxPrimeBaseState
{
	GENERATED_BODY()
	
private:
	UPROPERTY(EditAnywhere)
	FDeadStateDataTagConfig DataTagConfig;
	
	TArray<int16> EntityDataMaxSpeedID;
	
public:
	void Initialized(TArray<FFluxPrimeArchetypeDataStore>& dataStores)
	{
		EntityDataMaxSpeedID.Init(0, dataStores.Num());
		
		int32 indexDataId = 0;
		for (auto& dataStore : dataStores)
		{
			TryInitializedData(dataStore, DataTagConfig.EntityDataMaxSpeedConfig, EntityDataMaxSpeedID[indexDataId]);
			indexDataId++;
		}
	}
	
	virtual void ExecuteState(float deltaTime, int32 indexDataID, int32 indexEntity, FFluxPrimeArchetypeDataStore& dataStore) override
	{
		if (!IsAllDataValid)
		{
			UE_LOG(LogFluxPrime, Verbose, TEXT("DEAD STATE :: data invalid; system skipped"));
			return;
		}
		
		FFluxPrimeWrapperFloat* entityDataMaxSpeed = reinterpret_cast<FFluxPrimeWrapperFloat*>(dataStore.GetRawBufferData(EntityDataMaxSpeedID[indexDataID]));
		
		entityDataMaxSpeed[indexEntity].ValueFloat = 0;
	}
};
