#pragma once

#include "CoreMinimal.h"
#include "Containers/ArrayView.h"
#include "fluxPrime.h"
#include "Generics/Data/FluxPrimeAnimationData.h"
#include "Generics/Systems/Animation/FluxPrimeNotifyBase.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperBool.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperInt.h"
#include "FluxPrimeCrowdsNotifyAbility.generated.h"

USTRUCT(BlueprintType)
struct FLUXPRIMECROWDS_API FNotifyAbilityDataTagConfig
{
	GENERATED_BODY()

	bool IsValid() const
	{
		return EntityDataRequestNotifyConfig.EntityDataTag.IsValid() 
		   && EntityDataRequestAbilityConfig.EntityDataTag.IsValid();
	}

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataRequestNotifyConfig;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataRequestAbilityConfig;
};

USTRUCT()
struct FLUXPRIMECROWDS_API FFluxPrimeCrowdsNotifyAbilityContext
{
	GENERATED_BODY()
	
	/** Preferred borrowed notify tag table (index == runtime int32 notify ID). */
	TConstArrayView<FGameplayTag> GlobalNotifyTags;

	FGetNotifyID getNotifyID = nullptr;
	TArray<FFluxPrimeArchetypeDataStore>* dataStores = nullptr;
};

USTRUCT(BlueprintType)
struct FLUXPRIMECROWDS_API FFluxPrimeCrowdsNotifyAbility : public FFluxPrimeNotifyBase
{
	GENERATED_BODY()
	
public:
	void Initialized(FFluxPrimeCrowdsNotifyAbilityContext context)
	{
		check(context.dataStores);
		
		IsAllDataValid = true;
		NotifyID = INDEX_NONE;
		
		const int32 countData = context.dataStores->Num();
		EntityDataRequestNotifyID.Init(0, countData);
		EntityDataRequestAbilityID.Init(0, countData);
		
		if (!context.GlobalNotifyTags.IsEmpty())
		{
			NotifyID = FFluxPrimeGlobalNotifyTable::FindNotifyID(context.GlobalNotifyTags, NotifyTag);
		}
		else if (context.getNotifyID)
		{
			NotifyID = context.getNotifyID(NotifyTag);
		}

		if (NotifyID < 0)
		{
			NotifyID = INDEX_NONE;
			IsAllDataValid = false;
		}
		
		int32 indexDataId = 0;
		for (auto& dataStore : *context.dataStores)
		{
			TryInitializedData(dataStore, DataTagConfig.EntityDataRequestNotifyConfig, EntityDataRequestNotifyID[indexDataId]);
			TryInitializedData(dataStore, DataTagConfig.EntityDataRequestAbilityConfig, EntityDataRequestAbilityID[indexDataId]);
			indexDataId++;
		}
	}
	
	virtual void ExecuteNotify(const uint16 indexDataID, const uint16 indexMember, FFluxPrimeArchetypeDataStore& dataStore) override
	{
		if (!IsAllDataValid || NotifyID == INDEX_NONE)
		{
			UE_LOG(LogFluxPrime, Verbose, TEXT("NOTIFY ABILITY :: data invalid; system skipped"));
			return;
		}
		if (!EntityDataRequestNotifyID.IsValidIndex(indexDataID) || !EntityDataRequestAbilityID.IsValidIndex(indexDataID) || indexMember >= dataStore.GetActiveEntityCount())
		{
			return;
		}
		
		FFluxPrimeWrapperInt32* entityDataRequestNotify = reinterpret_cast<FFluxPrimeWrapperInt32*>(dataStore.GetRawBufferData(EntityDataRequestNotifyID[indexDataID]));
		FFluxPrimeWrapperBool* entityDataRequestAbility = reinterpret_cast<FFluxPrimeWrapperBool*>(dataStore.GetRawBufferData(EntityDataRequestAbilityID[indexDataID]));
		
		check(entityDataRequestNotify);
		check(entityDataRequestAbility);
		
		if (entityDataRequestNotify[indexMember].ValueInt32 != NotifyID) return;
		
		entityDataRequestAbility[indexMember].ValueBool = true;
		entityDataRequestNotify[indexMember].ValueInt32 = INDEX_NONE;
	}

	UPROPERTY(EditAnywhere)
	FNotifyAbilityDataTagConfig DataTagConfig;

	TArray<int16> EntityDataRequestNotifyID, EntityDataRequestAbilityID;
};
