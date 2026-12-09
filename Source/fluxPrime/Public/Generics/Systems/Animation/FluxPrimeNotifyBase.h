#pragma once

#include "CoreMinimal.h"
#include "Framework/Core/FluxPrimeDataStore.h"
#include "Framework/Configurations/FluxPrimeDataStoreConfiguration.h"
#include "FluxPrimeNotifyBase.generated.h"

USTRUCT(BlueprintType)
struct FLUXPRIME_API FFluxPrimeNotifyBase
{
	GENERATED_BODY()
	
protected:
	UPROPERTY(EditAnywhere, meta = (AllowPrivateAccess = true))
	FGameplayTag NotifyTag;
	
	int32 NotifyID = INDEX_NONE;
	bool IsAllDataValid = true;

public:
	virtual ~FFluxPrimeNotifyBase() = default;
	
	/** Read-only access for editor validation; the serialized property stays protected. */
	FGameplayTag GetNotifyTag() const { return NotifyTag; }

	bool CanSkipEmptyRequest() const { return IsAllDataValid && NotifyID != INDEX_NONE; }
	
	virtual void ExecuteNotify(const uint16 indexDataID, const uint16 indexMember, FFluxPrimeArchetypeDataStore& dataStore) {}
	
protected:
	void TryInitializedData(FFluxPrimeArchetypeDataStore& dataStore, FFluxPrimeDataConfig dataConfig, int16& dataID)
	{
		dataID = INDEX_NONE;
		FGameplayTag dataTag = dataConfig.EntityDataTag;
		UScriptStruct* dataType = dataConfig.ExpectedStructType;
		
		if (!IsAllDataValid) return;
		IsAllDataValid = dataStore.TryResolveTag(dataTag, dataType, dataID);
	}
};
