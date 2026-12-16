#pragma once

#include "CoreMinimal.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "fluxPrime.h"
#include "Framework/Core/FluxPrimeBaseDataModule.h"
#include "Framework/Core/FluxPrimeDataStore.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperInt.h"
#include "FluxPrimeDataModule.generated.h"

USTRUCT(BlueprintType)
struct FLUXPRIME_API FFluxPrimeDataModuleTagConfig
{
	GENERATED_BODY()

public:
	bool IsValid() const
	{
		return EntityDataLocationConfig.EntityDataTag.IsValid()
			&& EntityDataRotationConfig.EntityDataTag.IsValid()
			&& EntityDataIdConfig.EntityDataTag.IsValid()
			&& EntityDataSizeConfig.EntityDataTag.IsValid();
	}

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataLocationConfig;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataRotationConfig;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataIdConfig;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataSizeConfig;
};

struct FLUXPRIME_API FFluxPrimeDataModuleContext
{
	TArray<TObjectPtr<UInstancedStaticMeshComponent>>* Components = nullptr;
	TArray<FFluxPrimeArchetypeEntityCatalog>* EntityCatalog = nullptr;
	TArray<FFluxPrimeArchetypeDataStore>* DataStores = nullptr;
	bool bHasAuthority = false;
};

/**
 * Domain-neutral data module that validates archetype pool capacities and sizes,
 * allocates SoA buffers into a staging array, publishes via MoveTemp on success,
 * and pre-allocates parked ISMC instances matching FFluxPrimeRenderSystem.
 */
USTRUCT(BlueprintType)
struct FLUXPRIME_API FFluxPrimeDataModule : public FFluxPrimeBaseDataModule
{
	GENERATED_BODY()

public:
	virtual FName GetDomainName() const override { return NAME_None; }

	static FVector GetParkedLocation()
	{
		return FVector::One() * -100000.0f;
	}

	bool Initialized(const FFluxPrimeDataModuleContext& Context)
	{
		IsAllDataValid = true;
		EntityDataLocationID.Reset();
		EntityDataRotationID.Reset();
		EntityDataIdID.Reset();
		EntityDataSizeID.Reset();

		if (!Context.Components || !Context.EntityCatalog || !Context.DataStores ||
			Context.Components->Num() != Context.EntityCatalog->Num())
		{
			IsAllDataValid = false;
			UE_LOG(LogFluxPrime, Error,
				TEXT("Data module cannot initialize: invalid context or component count."));
			return false;
		}

		TArray<FFluxPrimeArchetypeDataStore>& DataStores = *Context.DataStores;
		TArray<TObjectPtr<UInstancedStaticMeshComponent>>& Components = *Context.Components;
		TArray<FFluxPrimeArchetypeEntityCatalog>& EntityCatalog = *Context.EntityCatalog;
		const int32 Count = EntityCatalog.Num();

		EntityDataLocationID.Init(INDEX_NONE, Count);
		EntityDataRotationID.Init(INDEX_NONE, Count);
		EntityDataIdID.Init(INDEX_NONE, Count);
		EntityDataSizeID.Init(INDEX_NONE, Count);

		for (int32 Index = 0; Index < Count; ++Index)
		{
			if (!EntityCatalog[Index].EntityIdentity || !Components[Index] || EntityCatalog[Index].TotalEntityOnPool <= 0)
			{
				IsAllDataValid = false;
				UE_LOG(LogFluxPrime, Error,
					TEXT("Data module cannot initialize archetype %d: invalid identity, component or pool size."),
					Index);
				return false;
			}

			if (EntityCatalog[Index].TotalEntityOnPool > TNumericLimits<int16>::Max())
			{
				IsAllDataValid = false;
				UE_LOG(LogFluxPrime, Error,
					TEXT("Data module cannot initialize archetype %d: pool size %d exceeds the Int16 instance-id range (%d)."),
					Index, EntityCatalog[Index].TotalEntityOnPool, TNumericLimits<int16>::Max());
				return false;
			}

			const int32 EntitySize = EntityCatalog[Index].EntityIdentity->Size;
			if (EntitySize < 0 || EntitySize > TNumericLimits<int16>::Max())
			{
				IsAllDataValid = false;
				UE_LOG(LogFluxPrime, Error,
					TEXT("Data module cannot initialize archetype %d: identity size %d is outside the valid Int16 range [0, %d]."),
					Index, EntitySize, TNumericLimits<int16>::Max());
				return false;
			}
		}

		// Build separately so failed validation leaves the existing pool and ISMCs untouched.
		TArray<FFluxPrimeArchetypeDataStore> PendingStores;
		PendingStores.SetNum(Count);
		for (int32 Index = 0; Index < Count; ++Index)
		{
			FFluxPrimeArchetypeDataStore& PendingStore = PendingStores[Index];
			InitializedData(EntityCatalog[Index], PendingStore, Context.bHasAuthority);
			TryInitializedTypedData(PendingStore, DataTagConfig.EntityDataLocationConfig,
				TBaseStructure<FVector>::Get(), EntityDataLocationID[Index]);
			TryInitializedTypedData(PendingStore, DataTagConfig.EntityDataRotationConfig,
				TBaseStructure<FRotator>::Get(), EntityDataRotationID[Index]);
			TryInitializedTypedData(PendingStore, DataTagConfig.EntityDataIdConfig,
				FFluxPrimeWrapperInt16::StaticStruct(), EntityDataIdID[Index]);
			TryInitializedTypedData(PendingStore, DataTagConfig.EntityDataSizeConfig,
				FFluxPrimeWrapperInt16::StaticStruct(), EntityDataSizeID[Index]);
		}

		if (!IsAllDataValid)
		{
			return false;
		}

		DataStores = MoveTemp(PendingStores);

		FTransform ParkedTransform;
		ParkedTransform.SetLocation(GetParkedLocation());

		for (int32 Index = 0; Index < Count; ++Index)
		{
			FFluxPrimeArchetypeDataStore& Store = DataStores[Index];
			FVector* Locations = reinterpret_cast<FVector*>(Store.GetRawBufferData(EntityDataLocationID[Index]));
			FRotator* Rotations = reinterpret_cast<FRotator*>(Store.GetRawBufferData(EntityDataRotationID[Index]));
			FFluxPrimeWrapperInt16* InstanceIDs = reinterpret_cast<FFluxPrimeWrapperInt16*>(Store.GetRawBufferData(EntityDataIdID[Index]));
			FFluxPrimeWrapperInt16* Sizes = reinterpret_cast<FFluxPrimeWrapperInt16*>(Store.GetRawBufferData(EntityDataSizeID[Index]));

			const int16 EntitySize = static_cast<int16>(EntityCatalog[Index].EntityIdentity->Size);
			const int32 PoolCount = EntityCatalog[Index].TotalEntityOnPool;

			Components[Index]->ClearInstances();
			for (int32 Row = 0; Row < PoolCount; ++Row)
			{
				Locations[Row] = FVector::ZeroVector;
				Rotations[Row] = FRotator::ZeroRotator;
				InstanceIDs[Row].ValueInt16 = static_cast<int16>(Components[Index]->AddInstance(ParkedTransform, false));
				Sizes[Row].ValueInt16 = EntitySize;
			}
		}

		return true;
	}

	UPROPERTY(EditAnywhere)
	FFluxPrimeDataModuleTagConfig DataTagConfig;

	TArray<int16> EntityDataLocationID;
	TArray<int16> EntityDataRotationID;
	TArray<int16> EntityDataIdID;
	TArray<int16> EntityDataSizeID;

private:
	void TryInitializedTypedData(FFluxPrimeArchetypeDataStore& DataStore,
		const FFluxPrimeDataConfig& DataConfig, const UScriptStruct* RequiredType, int16& OutDataID)
	{
		OutDataID = INDEX_NONE;
		if (!IsAllDataValid)
		{
			return;
		}

		if (DataConfig.ExpectedStructType != RequiredType)
		{
			IsAllDataValid = false;
			UE_LOG(LogFluxPrime, Error,
				TEXT("Data module rejected tag '%s': expected struct '%s' does not match required '%s'."),
				*DataConfig.EntityDataTag.ToString(),
				DataConfig.ExpectedStructType ? *DataConfig.ExpectedStructType->GetName() : TEXT("null"),
				RequiredType ? *RequiredType->GetName() : TEXT("null"));
			return;
		}

		TryInitializedData(DataStore, DataConfig, OutDataID);
	}
};
