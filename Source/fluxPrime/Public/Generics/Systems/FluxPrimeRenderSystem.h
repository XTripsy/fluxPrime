#pragma once

#include "CoreMinimal.h"
#include "fluxPrime.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Framework/Systems/FluxPrimeBaseSystem.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "FluxPrimeRenderSystem.generated.h"

USTRUCT(BlueprintType)
struct FLUXPRIME_API FRenderSystemDataTagConfig
{
	GENERATED_BODY()
	
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataLocationConfig;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataRotationConfig;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataIdConfig;

	bool IsValid() const
	{
		return EntityDataLocationConfig.EntityDataTag.IsValid() 
		   && EntityDataRotationConfig.EntityDataTag.IsValid() 
		   && EntityDataIdConfig.EntityDataTag.IsValid();
	}
};

USTRUCT(BlueprintType)
struct FLUXPRIME_API FFluxPrimeRenderSystemsContext
{
	GENERATED_BODY()

	TArray<TObjectPtr<UInstancedStaticMeshComponent>>* componentsISMC = nullptr;
	TArray<uint16>* catalogTotal = nullptr;
	TArray<FFluxPrimeArchetypeDataStore>* dataStores = nullptr;
};

USTRUCT(BlueprintType)
struct FLUXPRIME_API FFluxPrimeRenderSystem : public FFluxPrimeBaseSystem
{
	GENERATED_BODY()

public:
	virtual EFluxPrimeOrderClass GetOrderClass() const override { return EFluxPrimeOrderClass::Render; }

	void Initialized(FFluxPrimeRenderSystemsContext context)
	{
		check(context.componentsISMC);
		check(context.catalogTotal);
		check(context.dataStores);

		IsAllDataValid = true;
		
		int32 countData = context.dataStores->Num();
		EntityDataLocationID.Init(INDEX_NONE, countData);
		EntityDataRotationID.Init(INDEX_NONE, countData);
		EntityDataIdID.Init(INDEX_NONE, countData);
	
		ComponentsISMC = context.componentsISMC;
		InitializedTransformData(context.catalogTotal);
		
		int32 indexDataId = 0;
		for (auto& dataStore : *context.dataStores)
		{
			TryInitializedData(dataStore, DataTagConfig.EntityDataLocationConfig, EntityDataLocationID[indexDataId]);
			TryInitializedData(dataStore, DataTagConfig.EntityDataRotationConfig, EntityDataRotationID[indexDataId]);
			TryInitializedData(dataStore, DataTagConfig.EntityDataIdConfig, EntityDataIdID[indexDataId]);
			indexDataId++;
		}
	}

	virtual void ExecuteSystem(float deltaTime, TArray<FFluxPrimeArchetypeDataStore>& dataStores) override
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(FluxPrime_Render_Systems);
		
		if (!IsAllDataValid || !ComponentsISMC)
		{
			UE_LOG(LogFluxPrime, Verbose, TEXT("RENDER SYSTEM :: data invalid; system skipped"));
			return;
		}
		
		auto& componentsISMC = *ComponentsISMC;
		int32 totalComponents = componentsISMC.Num();
		
		int16 indexDataID = 0;
		for (auto& dataStore : dataStores)
		{
			check(indexDataID >= 0);
			check(indexDataID < totalComponents);
			check(TransformsPerComponent.IsValidIndex(indexDataID));

			FVector* entityDataLocation = reinterpret_cast<FVector*>(dataStore.GetRawBufferData(EntityDataLocationID[indexDataID]));
			FRotator* entityDataRotation = reinterpret_cast<FRotator*>(dataStore.GetRawBufferData(EntityDataRotationID[indexDataID]));
			
			check(entityDataLocation);
			check(entityDataRotation);

			const int32 transformSlotCount = TransformsPerComponent[indexDataID].Num();
			const int32 activeCount = FMath::Clamp(dataStore.GetActiveEntityCount(), 0, transformSlotCount);
			const int32 totalCount = FMath::Clamp(dataStore.GetTotalEntityCount(), activeCount, transformSlotCount);

			for (int32 i = 0; i < activeCount; ++i)
			{
				FTransform transform;
				transform.SetLocation(entityDataLocation[i]);
				FRotator rot(0.0f, entityDataRotation[i].Yaw, 0.0f);
				transform.SetRotation(rot.Quaternion());
				TransformsPerComponent[indexDataID][i] = transform;
			}

			for (int32 i = activeCount; i < totalCount; ++i)
			{
				FTransform transform;
				transform.SetLocation(FVector::One() * -100000.0f);
				TransformsPerComponent[indexDataID][i] = transform;
			}
			
			indexDataID++;
		}
		
		for (int32 i = 0; i < totalComponents; ++i)
		{
			if (componentsISMC[i] && TransformsPerComponent.IsValidIndex(i))
			{
				componentsISMC[i]->BatchUpdateInstancesTransforms(0, TransformsPerComponent[i], false, false, false);
			}
		}
	}

	UPROPERTY(EditAnywhere)
	FRenderSystemDataTagConfig DataTagConfig;
	
	TArray<int16> EntityDataLocationID, EntityDataRotationID, EntityDataIdID;

private:
	void InitializedTransformData(const TArray<uint16>* catalogTotal)
	{
		TransformsPerComponent.Init(TArray<FTransform>(), catalogTotal->Num());
		FTransform transform;
		transform.SetLocation(FVector::One() * -100000.0f);
	
		for (int i = 0; i < TransformsPerComponent.Num(); ++i)
		{
			TransformsPerComponent[i].Init(transform, (*catalogTotal)[i]);
		}
	}

	TArray<TArray<FTransform>> TransformsPerComponent;
	TArray<TObjectPtr<UInstancedStaticMeshComponent>>* ComponentsISMC = nullptr;
};