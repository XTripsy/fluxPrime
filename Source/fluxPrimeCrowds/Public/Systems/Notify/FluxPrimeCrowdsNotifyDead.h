#pragma once

#include "CoreMinimal.h"
#include "fluxPrime.h"
#include "Generics/Data/FluxPrimeAnimationData.h"
#include "Generics/Systems/Animation/FluxPrimeNotifyBase.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperBool.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperInt.h"
#include "FluxPrimeCrowdsNotifyDead.generated.h"

USTRUCT(BlueprintType)
struct FLUXPRIMECROWDS_API FNotifyDeadDataTagConfig
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataRequestNotifyConfig;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataLocationConfig;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataRequestBackToPoolConfig;

	bool IsValid() const
	{
		return EntityDataRequestNotifyConfig.EntityDataTag.IsValid() 
		   && EntityDataLocationConfig.EntityDataTag.IsValid() 
		   && EntityDataRequestBackToPoolConfig.EntityDataTag.IsValid();
	}
};

USTRUCT()
struct FLUXPRIMECROWDS_API FFluxPrimeCrowdsNotifyDeadContext
{
	GENERATED_BODY()
	
	FGetNotifyID getNotifyID = nullptr;
	TArray<FFluxPrimeArchetypeDataStore>* dataStores = nullptr;
	TFunction<void(int32, int32, const FVector&)> OnDeathVFX;
};

USTRUCT(BlueprintType)
struct FLUXPRIMECROWDS_API FFluxPrimeCrowdsNotifyDead : public FFluxPrimeNotifyBase
{
	GENERATED_BODY()
	
public:
	void Initialized(FFluxPrimeCrowdsNotifyDeadContext context)
	{
		check(context.getNotifyID);
		check(context.dataStores);
		OnDeathVFX = MoveTemp(context.OnDeathVFX);
		
		IsAllDataValid = true;
		NotifyID = INDEX_NONE;
		
		int32 countData = context.dataStores->Num();
		EntityDataRequestNotifyID.Init(0, countData);
		EntityDataLocationID.Init(0, countData);
		EntityDataRequestBackToPoolID.Init(0, countData);
		
		NotifyID = context.getNotifyID(NotifyTag);
		if (NotifyID == INDEX_NONE)
		{
			IsAllDataValid = false;
		}
		
		int32 indexDataId = 0;
		for (auto& dataStore : *context.dataStores)
		{
			TryInitializedData(dataStore, DataTagConfig.EntityDataRequestNotifyConfig, EntityDataRequestNotifyID[indexDataId]);
			TryInitializedData(dataStore, DataTagConfig.EntityDataLocationConfig, EntityDataLocationID[indexDataId]);
			TryInitializedData(dataStore, DataTagConfig.EntityDataRequestBackToPoolConfig, EntityDataRequestBackToPoolID[indexDataId]);
			indexDataId++;
		}
	}
	
	virtual void ExecuteNotify(const uint16 indexDataID, const uint16 indexMember, FFluxPrimeArchetypeDataStore& dataStore) override
	{
		if (!IsAllDataValid || NotifyID == INDEX_NONE)
		{
			UE_LOG(LogFluxPrime, Verbose, TEXT("NOTIFY DEAD :: data invalid; system skipped"));
			return;
		}
		if (!EntityDataRequestNotifyID.IsValidIndex(indexDataID) || !EntityDataLocationID.IsValidIndex(indexDataID) || !EntityDataRequestBackToPoolID.IsValidIndex(indexDataID) || indexMember >= dataStore.GetActiveEntityCount())
		{
			return;
		}
		
		FVector* entityDataLocation = reinterpret_cast<FVector*>(dataStore.GetRawBufferData(EntityDataLocationID[indexDataID]));
		FFluxPrimeWrapperInt32* entityDataRequestNotify = reinterpret_cast<FFluxPrimeWrapperInt32*>(dataStore.GetRawBufferData(EntityDataRequestNotifyID[indexDataID]));
		FFluxPrimeWrapperBool* entityDataRequestBackToPool = reinterpret_cast<FFluxPrimeWrapperBool*>(dataStore.GetRawBufferData(EntityDataRequestBackToPoolID[indexDataID]));
		
		check(entityDataLocation);
		check(entityDataRequestNotify);
		check(entityDataRequestBackToPool);
		
		if (entityDataRequestNotify[indexMember].ValueInt32 != NotifyID) return;
		
		if (OnDeathVFX) OnDeathVFX(indexDataID, indexMember, entityDataLocation[indexMember]);
		entityDataLocation[indexMember] = FVector::DownVector * 1000.0f;
		entityDataRequestBackToPool[indexMember].ValueBool = true;
		entityDataRequestNotify[indexMember].ValueInt32 = INDEX_NONE;
	}

	UPROPERTY(EditAnywhere)
	FNotifyDeadDataTagConfig DataTagConfig;

	TArray<int16> EntityDataRequestNotifyID, EntityDataLocationID, EntityDataRequestBackToPoolID;

private:
	TFunction<void(int32, int32, const FVector&)> OnDeathVFX;
};
