#pragma once

#include "CoreMinimal.h"
#include "fluxPrime.h"
#include "Framework/Capabilities/FluxPrimeCapabilities.h"
#include "Framework/Core/FluxPrimeDataStore.h"
#include "Framework/Configurations/FluxPrimeDataStoreConfiguration.h"
#include "FluxPrimeBaseSystem.generated.h"

struct FFluxPrimeSystemInitContext;

USTRUCT(BlueprintType)
struct FLUXPRIME_API FFluxPrimeBaseSystem
{
	GENERATED_BODY()

public:
	virtual ~FFluxPrimeBaseSystem() = default;

	/** Polymorphic initialization entry point overridden by generic and Tier-2 custom systems. */
	virtual void InitializeSystem(const FFluxPrimeSystemInitContext& Context)
	{
	}

	/** Optional presentation-relocation hook bound by systems modules when an animation system is active. */
	virtual void BindPresentationRelocator(const TFunction<void(int32, int32, int32)>& InRelocator)
	{
	}

	/** Tick entry point overridden by concrete runtime systems. */
	virtual void ExecuteSystem(float DeltaTime, TArray<FFluxPrimeArchetypeDataStore>& DataStores)
	{
	}

	/** Ordering class used by generic orchestration instead of concrete type ranks. */
	virtual EFluxPrimeOrderClass GetOrderClass() const { return EFluxPrimeOrderClass::Neutral; }

	/** Nested data consumers; no editor casts, field paths only. */
	virtual void GetDataConsumers(TArray<FFluxPrimeDataConsumer>& Out) const
	{
	}

	/** Notify/ability/capability facts exposed to generic orchestration. */
	virtual void GetConfigurationFacts(FFluxPrimeSystemFacts& Out) const
	{
	}

	/** Domain-specific invariants such as snapshot bandwidth or notify restrictions. */
	virtual void ValidateConfiguration(const FFluxPrimeConfigurationView& View,
		TArray<FFluxPrimeConfigDiagnostic>& Out) const
	{
	}

	UPROPERTY(EditAnywhere, meta = (ToolTip = "Is system can run on local server", AllowPrivateAccess = true))
	bool AvailableOnLocalServer = true;

	UPROPERTY(EditAnywhere, meta = (ToolTip = "Is system can run on local client", AllowPrivateAccess = true))
	bool AvailableOnLocalClient = false;

	bool IsAllDataValid = true;

protected:
	void TryInitializedData(FFluxPrimeArchetypeDataStore& dataStore, FFluxPrimeDataConfig dataConfig, int16& dataID)
	{
		dataID = INDEX_NONE;
		FGameplayTag dataTag = dataConfig.EntityDataTag;
		UScriptStruct* dataType = dataConfig.ExpectedStructType;

		if (!IsAllDataValid) return;
		if (dataStore.TryResolveTag(dataTag, dataType, dataID)) return;

		IsAllDataValid = false;
		UE_LOG(LogFluxPrime, Error,
			TEXT("Data tag '%s' (expected struct '%s') was not found in this archetype's data store. ")
			TEXT("The owning system will not run. Add the tag and its struct to UFluxPrimeDataStoreConfiguration."),
			*dataTag.ToString(),
			dataType ? *dataType->GetName() : TEXT("null"));
	}
};
