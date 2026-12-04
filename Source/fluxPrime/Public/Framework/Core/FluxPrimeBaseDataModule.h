#pragma once

#include "CoreMinimal.h"
#include "fluxPrime.h"
#include "Framework/Core/FluxPrimeBaseModule.h"
#include "Framework/Configurations/FluxPrimeDataStoreConfiguration.h"
#include "Framework/Data/FluxPrimeIdentityData.h"
#include "FluxPrimeBaseDataModule.generated.h"

USTRUCT()
struct FLUXPRIME_API FFluxPrimeBaseDataModule : public FFluxPrimeBaseModule
{
	GENERATED_BODY()
	
private:
	UPROPERTY(EditAnywhere)
	TObjectPtr<UFluxPrimeDataStoreConfiguration> DataStoreIdentity;
	
private:
	void RegisterData(FFluxPrimeArchetypeDataStore& dataStore, const int32 totalEntityCount, const bool hasAuthority)
	{
		if (!DataStoreIdentity)
		{
			IsAllDataValid = false;
			UE_LOG(LogFluxPrime, Error,
				TEXT("Data module cannot register buffers: DataStoreIdentity is not set."));
			return;
		}

		for (auto& pair : DataStoreIdentity->DataConfigEditors)
		{
			if (!hasAuthority && !pair.AvailableOnLocalClient) continue;
			
			if (!pair.StructType)
			{
				UE_LOG(LogFluxPrime, Error,
					TEXT("Data module rejected tag %s: no StructType is configured."),
					*pair.DataTag.ToString());
				IsAllDataValid = false;
				return;
			}

			const int32 structSize = pair.StructType->GetStructureSize();
			if (!dataStore.AddBuffer(pair.DataTag, pair.StructType, structSize, totalEntityCount))
			{
				UE_LOG(LogFluxPrime, Error,
					TEXT("Data module rejected tag %s: duplicate tag or invalid configuration. ")
					TEXT("Tag-to-buffer indices stay consistent because no buffer was allocated."),
					*pair.DataTag.ToString());
				IsAllDataValid = false;
				return;
			}
			
			UE_LOG(LogFluxPrime, VeryVerbose, TEXT("Allocated buffer for tag %s: %d bytes x %d entities"),
				*pair.DataTag.ToString(), structSize, totalEntityCount);
		}
	}
	
public:
	/** Read-only access for editor validation; the serialized property stays private. */
	const UFluxPrimeDataStoreConfiguration* GetDataStoreIdentity() const override { return DataStoreIdentity; }

	virtual EFluxPrimeModuleRole GetModuleRole() const override { return EFluxPrimeModuleRole::Data; }

	/** Enumerates the schema entries this data module consumes, with field paths. */
	virtual void GetDataConsumers(TArray<FFluxPrimeDataConsumer>& Out) const
	{
		if (!DataStoreIdentity)
		{
			return;
		}

		for (int32 Index = 0; Index < DataStoreIdentity->DataConfigEditors.Num(); ++Index)
		{
			const FFluxPrimeDataConfigEditor& Entry = DataStoreIdentity->DataConfigEditors[Index];
			FFluxPrimeDataConsumer Consumer;
			Consumer.Config.EntityDataTag = Entry.DataTag;
			Consumer.Config.ExpectedStructType = Entry.StructType;
			Consumer.Field = FString::Printf(TEXT("DataConfigEditors[%d]"), Index);
			Consumer.Owner = FSoftObjectPath(DataStoreIdentity);
			Consumer.bServer = true;
			Consumer.bClient = Entry.AvailableOnLocalClient;
			Out.Add(MoveTemp(Consumer));
		}
	}

protected:
	void InitializedData(FFluxPrimeArchetypeEntityCatalog& entityCatalog, FFluxPrimeArchetypeDataStore& dataStore, const bool hasAuthority)
	{
		int32 totalEntityCount = entityCatalog.TotalEntityOnPool;
		dataStore.SetTotalEntityCount(totalEntityCount);
		
		RegisterData(dataStore, totalEntityCount, hasAuthority);
	}
};