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

public:
	bool IsValid() const
	{
		return EntityDataLocationConfig.EntityDataTag.IsValid()
			&& EntityDataRotationConfig.EntityDataTag.IsValid()
			&& EntityDataIdConfig.EntityDataTag.IsValid();
	}

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataLocationConfig;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataRotationConfig;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataIdConfig;
};

struct FLUXPRIME_API FFluxPrimeRenderUploadStats
{
public:
	void Reset()
	{
		LastBatchUpdateCallCount = 0;
		LastSkippedComponentCount = 0;
		LastUploadedInstanceCount = 0;
		TotalBatchUpdateCallCount = 0;
		TotalSkippedComponentCount = 0;
		TotalUploadedInstanceCount = 0;
	}

	int32 LastBatchUpdateCallCount = 0;
	int32 LastSkippedComponentCount = 0;
	int32 LastUploadedInstanceCount = 0;
	int32 TotalBatchUpdateCallCount = 0;
	int32 TotalSkippedComponentCount = 0;
	int32 TotalUploadedInstanceCount = 0;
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
	static FVector GetParkedLocation()
	{
		return FVector::One() * -100000.0f;
	}

	static FTransform GetParkedTransform()
	{
		FTransform Parked;
		Parked.SetLocation(GetParkedLocation());
		return Parked;
	}

	virtual EFluxPrimeOrderClass GetOrderClass() const override { return EFluxPrimeOrderClass::Render; }

	const FFluxPrimeRenderUploadStats& GetUploadStats() const { return UploadStats; }
	const TArray<int32>& GetLastUploadCounts() const { return LastUploadCounts; }
	const TArray<int32>& GetPrevActiveCounts() const { return PrevActiveCounts; }
	bool NeedsInitialFullUpload() const { return bNeedsInitialFullUpload; }

	void ResetUploadStats()
	{
		UploadStats.Reset();
		for (int32& Count : LastUploadCounts)
		{
			Count = 0;
		}
	}

	void Initialized(FFluxPrimeRenderSystemsContext context)
	{
		check(context.componentsISMC);
		check(context.catalogTotal);
		check(context.dataStores);

		IsAllDataValid = true;

		const int32 countData = context.dataStores->Num();
		EntityDataLocationID.Init(INDEX_NONE, countData);
		EntityDataRotationID.Init(INDEX_NONE, countData);
		EntityDataIdID.Init(INDEX_NONE, countData);
		PrevActiveCounts.Init(0, countData);
		LastUploadCounts.Init(0, countData);
		UploadStats.Reset();
		bNeedsInitialFullUpload = true;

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

		UploadStats.LastBatchUpdateCallCount = 0;
		UploadStats.LastSkippedComponentCount = 0;
		UploadStats.LastUploadedInstanceCount = 0;

		auto& componentsISMC = *ComponentsISMC;
		const int32 totalComponents = componentsISMC.Num();
		const FTransform ParkedTransform = GetParkedTransform();

		int32 indexDataID = 0;
		for (auto& dataStore : dataStores)
		{
			check(indexDataID >= 0);
			check(indexDataID < totalComponents);
			check(TransformsPerComponent.IsValidIndex(indexDataID));
			check(PrevActiveCounts.IsValidIndex(indexDataID));

			FVector* entityDataLocation = reinterpret_cast<FVector*>(dataStore.GetRawBufferData(EntityDataLocationID[indexDataID]));
			FRotator* entityDataRotation = reinterpret_cast<FRotator*>(dataStore.GetRawBufferData(EntityDataRotationID[indexDataID]));

			check(entityDataLocation);
			check(entityDataRotation);

			const int32 transformSlotCount = TransformsPerComponent[indexDataID].Num();
			const int32 activeCount = FMath::Clamp(dataStore.GetActiveEntityCount(), 0, transformSlotCount);
			const int32 totalCount = FMath::Clamp(dataStore.GetTotalEntityCount(), activeCount, transformSlotCount);
			const int32 prevActiveCount = FMath::Clamp(PrevActiveCounts[indexDataID], 0, transformSlotCount);
			const int32 uploadCount = bNeedsInitialFullUpload ? totalCount : FMath::Max(activeCount, prevActiveCount);

			FTransform* transforms = TransformsPerComponent[indexDataID].GetData();
			for (int32 i = 0; i < activeCount; ++i)
			{
				FTransform transform;
				transform.SetLocation(entityDataLocation[i]);
				FRotator rot(0.0f, entityDataRotation[i].Yaw, 0.0f);
				transform.SetRotation(rot.Quaternion());
				transforms[i] = transform;
			}

			for (int32 i = activeCount; i < uploadCount; ++i)
			{
				transforms[i] = ParkedTransform;
			}

			int32 uploadedCount = 0;
			if (uploadCount > 0)
			{
				if (UInstancedStaticMeshComponent* component = componentsISMC[indexDataID])
				{
					component->BatchUpdateInstancesTransforms(
						0,
						TArrayView<const FTransform>(transforms, uploadCount),
						false,
						false,
						false);
					uploadedCount = uploadCount;
					++UploadStats.LastBatchUpdateCallCount;
					++UploadStats.TotalBatchUpdateCallCount;
					UploadStats.LastUploadedInstanceCount += uploadCount;
					UploadStats.TotalUploadedInstanceCount += uploadCount;
				}
			}
			else
			{
				++UploadStats.LastSkippedComponentCount;
				++UploadStats.TotalSkippedComponentCount;
			}

			if (LastUploadCounts.IsValidIndex(indexDataID))
			{
				LastUploadCounts[indexDataID] = uploadedCount;
			}

			PrevActiveCounts[indexDataID] = activeCount;
			indexDataID++;
		}

		if (dataStores.Num() > 0)
		{
			bNeedsInitialFullUpload = false;
		}
	}

	UPROPERTY(EditAnywhere)
	FRenderSystemDataTagConfig DataTagConfig;

	TArray<int16> EntityDataLocationID, EntityDataRotationID, EntityDataIdID;

private:
	void InitializedTransformData(const TArray<uint16>* catalogTotal)
	{
		TransformsPerComponent.Init(TArray<FTransform>(), catalogTotal->Num());
		const FTransform ParkedTransform = GetParkedTransform();

		for (int32 i = 0; i < TransformsPerComponent.Num(); ++i)
		{
			TransformsPerComponent[i].Init(ParkedTransform, (*catalogTotal)[i]);
		}
	}

	TArray<TArray<FTransform>> TransformsPerComponent;
	TArray<int32> PrevActiveCounts;
	TArray<int32> LastUploadCounts;
	FFluxPrimeRenderUploadStats UploadStats;
	TArray<TObjectPtr<UInstancedStaticMeshComponent>>* ComponentsISMC = nullptr;
	bool bNeedsInitialFullUpload = true;
};