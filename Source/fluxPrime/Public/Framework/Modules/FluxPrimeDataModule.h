#pragma once

#include "CoreMinimal.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "fluxPrime.h"
#include "Framework/Core/FluxPrimeBaseDataModule.h"
#include "Framework/Core/FluxPrimeDataStore.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperInt.h"
#include "Generics/Systems/Animation/FluxPrimeAnimationSystem.h"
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
			&& EntityDataSizeConfig.EntityDataTag.IsValid()
			&& (PlaybackRows.IsEmpty() || (PlaybackRows.Num() == 1 && PlaybackRows[0].IsValid()));
	}

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataLocationConfig;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataRotationConfig;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataIdConfig;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataSizeConfig;

	/** Leave empty for legacy single clips. Add exactly one tiered binding set (Profile A/B/C) for variant playback. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	TArray<FFluxPrimeAnimationRowConfig> PlaybackRows;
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
		PlaybackRowIDs.Reset();

		if (DataTagConfig.PlaybackRows.Num() > 1)
		{
			IsAllDataValid = false;
			UE_LOG(LogFluxPrime, Error,
				TEXT("Data module rejected %d PlaybackRows entries; expected 0 (legacy) or 1 (tiered profile)."),
				DataTagConfig.PlaybackRows.Num());
			return false;
		}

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

			const FFluxPrimeIntRange& EntitySizeRange = EntityCatalog[Index].EntityIdentity->Size;
			if (EntitySizeRange.Min > EntitySizeRange.Max
				|| EntitySizeRange.Min < 0
				|| EntitySizeRange.Max > TNumericLimits<int16>::Max())
			{
				IsAllDataValid = false;
				UE_LOG(LogFluxPrime, Error,
					TEXT("Data module cannot initialize archetype %d: identity size range [%d..%d] is outside the valid Int16 range [0, %d] or inverted."),
					Index, EntitySizeRange.Min, EntitySizeRange.Max, TNumericLimits<int16>::Max());
				return false;
			}
		}

		// Build separately so failed validation leaves the existing pool and ISMCs untouched.
		TArray<FFluxPrimeArchetypeDataStore> PendingStores;
		PendingStores.SetNum(Count);
		TArray<FFluxPrimeAnimationRowIDs> PendingPlaybackRowIDs;
		if (DataTagConfig.PlaybackRows.Num() == 1)
		{
			PendingPlaybackRowIDs.SetNum(Count);
		}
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
			if (IsAllDataValid && DataTagConfig.PlaybackRows.Num() == 1
				&& !DataTagConfig.PlaybackRows[0].Resolve(PendingStore, Index, PendingPlaybackRowIDs[Index], GetDataStoreIdentity()))
			{
				IsAllDataValid = false;
			}
		}

		if (!IsAllDataValid)
		{
			return false;
		}

		DataStores = MoveTemp(PendingStores);
		PlaybackRowIDs = MoveTemp(PendingPlaybackRowIDs);

		FTransform ParkedTransform;
		ParkedTransform.SetLocation(GetParkedLocation());

		for (int32 Index = 0; Index < Count; ++Index)
		{
			FFluxPrimeArchetypeDataStore& Store = DataStores[Index];
			FVector* Locations = reinterpret_cast<FVector*>(Store.GetRawBufferData(EntityDataLocationID[Index]));
			FRotator* Rotations = reinterpret_cast<FRotator*>(Store.GetRawBufferData(EntityDataRotationID[Index]));
			FFluxPrimeWrapperInt16* InstanceIDs = reinterpret_cast<FFluxPrimeWrapperInt16*>(Store.GetRawBufferData(EntityDataIdID[Index]));
			FFluxPrimeWrapperInt16* Sizes = reinterpret_cast<FFluxPrimeWrapperInt16*>(Store.GetRawBufferData(EntityDataSizeID[Index]));

			const int16 EntitySize = static_cast<int16>(EntityCatalog[Index].EntityIdentity->Size.Min);
			const int32 PoolCount = EntityCatalog[Index].TotalEntityOnPool;

			Components[Index]->ClearInstances();
			for (int32 Row = 0; Row < PoolCount; ++Row)
			{
				Locations[Row] = FVector::ZeroVector;
				Rotations[Row] = FRotator::ZeroRotator;
				InstanceIDs[Row].ValueInt16 = static_cast<int16>(Components[Index]->AddInstance(ParkedTransform, false));
				Sizes[Row].ValueInt16 = EntitySize;
			}

			if (PlaybackRowIDs.IsValidIndex(Index))
			{
				FFluxPrimeAnimationRowConfig::InitializePoolRows(Store, PlaybackRowIDs[Index]);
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
	TArray<FFluxPrimeAnimationRowIDs> PlaybackRowIDs;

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
