#pragma once

#include "CoreMinimal.h"
#include "Framework/Capabilities/FluxPrimeCapabilities.h"
#include "Framework/Core/FluxPrimeDataStore.h"
#include "Framework/Configurations/FluxPrimeDataStoreConfiguration.h"
#include "FluxPrimeNotifyBase.generated.h"

USTRUCT(BlueprintType)
struct FLUXPRIME_API FFluxPrimeNotifyBase
{
	GENERATED_BODY()

public:
	virtual ~FFluxPrimeNotifyBase() = default;

	virtual void ExecuteNotify(const uint16 indexDataID, const uint16 indexMember, FFluxPrimeArchetypeDataStore& dataStore)
	{
	}

	/** Read-only access for editor validation; the serialized property stays protected. */
	FGameplayTag GetNotifyTag() const { return NotifyTag; }

	int32 GetNotifyID() const { return NotifyID; }

	bool IsDataValid() const { return IsAllDataValid; }

	bool CanSkipEmptyRequest() const { return IsAllDataValid && NotifyID != INDEX_NONE; }

	/** Nested data consumers declared by this notify fragment. */
	virtual void GetDataConsumers(TArray<FFluxPrimeDataConsumer>& Out) const
	{
	}

	/** Domain/fragment configuration invariants for authoring validation. */
	virtual void ValidateConfiguration(const FFluxPrimeConfigurationView& View,
		TArray<FFluxPrimeConfigDiagnostic>& Out) const
	{
	}
	
protected:
	void TryInitializedData(FFluxPrimeArchetypeDataStore& dataStore, FFluxPrimeDataConfig dataConfig, int16& dataID)
	{
		dataID = INDEX_NONE;
		FGameplayTag dataTag = dataConfig.EntityDataTag;
		UScriptStruct* dataType = dataConfig.ExpectedStructType;
		
		if (!IsAllDataValid) return;
		IsAllDataValid = dataStore.TryResolveTag(dataTag, dataType, dataID);
	}

	UPROPERTY(EditAnywhere, meta = (AllowPrivateAccess = true))
	FGameplayTag NotifyTag;
	
	int32 NotifyID = INDEX_NONE;
	bool IsAllDataValid = true;
};
