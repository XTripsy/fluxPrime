#pragma once

#include "CoreMinimal.h"
#include "StructUtils/InstancedStruct.h"
#include "fluxPrime.h"
#include "Framework/Capabilities/FluxPrimeCapabilities.h"
#include "Framework/Core/FluxPrimeDataStore.h"
#include "Framework/Configurations/FluxPrimeDataStoreConfiguration.h"
#include "FluxPrimeBaseModule.generated.h"

class UFluxPrimeSystemsConfiguration;

using FSystemExecute = void(*)(FInstancedStruct&, const float, TArray<FFluxPrimeArchetypeDataStore>&);

struct FSystemExecutor
{
	FInstancedStruct* Data = nullptr;
	FSystemExecute Execute = nullptr;
};

USTRUCT()
struct FLUXPRIME_API FFluxPrimeBaseModule
{
	GENERATED_BODY()
	
public:
	virtual ~FFluxPrimeBaseModule() = default;

	/** NAME_None means the module is domain-neutral. */
	virtual FName GetDomainName() const { return NAME_None; }

	/** Datastore schema for Data modules; nullptr for every other role. */
	virtual const UFluxPrimeDataStoreConfiguration* GetDataStoreIdentity() const { return nullptr; }

	/** Generic orchestration role. Concrete modules declare Data/Systems/Spawner. */
	virtual EFluxPrimeModuleRole GetModuleRole() const { return EFluxPrimeModuleRole::Other; }

	/** Systems module override; nullptr by default. */
	virtual const UFluxPrimeSystemsConfiguration* GetSystemsConfiguration() const { return nullptr; }

	/** Module invariants validated by the neutral orchestration layer. */
	virtual void ValidateConfiguration(const FFluxPrimeConfigurationView& View,
		TArray<FFluxPrimeConfigDiagnostic>& Out) const
	{
	}

	bool IsAllDataValid = true;

protected:
	void TryInitializedData(FFluxPrimeArchetypeDataStore& dataStore, FFluxPrimeDataConfig dataConfig, int16& dataID)
	{
		dataID = INDEX_NONE;
		if (!IsAllDataValid) return;
		if (dataStore.TryResolveTag(dataConfig.EntityDataTag, dataConfig.ExpectedStructType, dataID)) return;
		IsAllDataValid = false;
		UE_LOG(LogFluxPrime, Error,
			TEXT("Data tag '%s' (expected struct '%s') was not found in this archetype's data store. The owning module will not run."),
			*dataConfig.EntityDataTag.ToString(),
			dataConfig.ExpectedStructType ? *dataConfig.ExpectedStructType->GetName() : TEXT("null"));
	}
	
private:
	bool IsInitializedDone = false;
	TArray<FSystemExecutor> SystemExecutors;
	
private:
	template<typename T>
	static void ExecuteSystem(FInstancedStruct& data, const float deltaTime, 
		TArray<FFluxPrimeArchetypeDataStore>& dataStore)
	{
		T& system = data.GetMutable<T>();

		system.ExecuteSystem(deltaTime, dataStore);
	}
	
protected:
	template<typename T>
	int32 RegisterSystem(FInstancedStruct& source)
	{
		FSystemExecutor executor;
		executor.Data = &source;
		executor.Execute = &ExecuteSystem<T>;

		return SystemExecutors.Add(MoveTemp(executor));
	}
	
	FSystemExecutor& GetSystemExecutor(uint32 index)
	{
		return SystemExecutors[index];
	}
	
	void StartInitializedSystem(uint32 count)
	{
		IsInitializedDone = false;
		SystemExecutors.Reset();
		SystemExecutors.Reserve(count);
	}
	
	void EndInitializedSystem()
	{
		IsInitializedDone = true;
	}
	
public:
	void ExecuteModule(float deltaTime, TArray<FFluxPrimeArchetypeDataStore>& dataStores)
	{
		if (IsAllDataValid && !SystemExecutors.IsEmpty() && IsInitializedDone)
		{
			for (auto& pair : SystemExecutors)
			{
				pair.Execute(*pair.Data, deltaTime ,dataStores);
			}
		}
	}
};
