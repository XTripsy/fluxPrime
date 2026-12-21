#pragma once

#include "CoreMinimal.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Framework/Core/FluxPrimeDataStore.h"
#include "Framework/Core/FluxPrimeBaseDataModule.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperInt.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperFloat.h"
#include "Data/FluxPrimeCrowdsIdentity.h"
#include "Generics/Systems/Animation/FluxPrimeAnimationSystem.h"
#include "FluxPrimeCrowdsDataModule.generated.h"

USTRUCT(BlueprintType)
struct FLUXPRIMECROWDS_API FDataModuleDataTagConfig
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

	/** Empty for legacy pools. One complete set must match the animation system. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	TArray<FFluxPrimeAnimationRowConfig> PlaybackRows;
};

struct FFluxPrimeCrowdsDataModuleContext
{
	TArray<TObjectPtr<UInstancedStaticMeshComponent>>* crowdsComponents = nullptr;
	TArray<FFluxPrimeArchetypeEntityCatalog>* entityCatalog = nullptr;
	TArray<FFluxPrimeArchetypeDataStore>* dataStores = nullptr;
	bool hasAuthority = false;
};

USTRUCT()
struct FLUXPRIMECROWDS_API FFluxPrimeCrowdsDataModule : public FFluxPrimeBaseDataModule
{
	GENERATED_BODY()

public:
	virtual FName GetDomainName() const override { return FName(TEXT("Crowds")); }

	void Initialized(FFluxPrimeCrowdsDataModuleContext context)
	{
		IsAllDataValid = true;
		EntityDataLocationID.Reset();
		EntityDataRotationID.Reset();
		EntityDataIdID.Reset();
		EntityDataSizeID.Reset();
		if (!context.crowdsComponents || !context.entityCatalog || !context.dataStores ||
			context.crowdsComponents->Num() != context.entityCatalog->Num())
		{
			IsAllDataValid = false;
			UE_LOG(LogFluxPrime, Error, TEXT("Data module cannot initialize: invalid context or component count."));
			return;
		}
		auto& dataStores = *context.dataStores;
		auto& crowdsComponents = *context.crowdsComponents;
		auto& entityCatalog = *context.entityCatalog;
		const int32 count = entityCatalog.Num();
		const auto& Playback = DataTagConfig.PlaybackRows;
		const auto* Schema = GetDataStoreIdentity();
		if (Playback.Num() > 1 || (Playback.IsEmpty() && Schema &&
			Schema->DataConfigEditors.ContainsByPredicate([](const auto& Entry)
			{
				return Entry.StructType == FFluxPrimePendingAnimationSample::StaticStruct()
					|| Entry.DataTag.GetTagName() == TEXT("fluxPrime.Data.Crowds.EntityActiveClipIndex");
			})))
		{
			UE_LOG(LogFluxPrime, Error, TEXT("Crowds data module requires exactly one playback binding set for animation row storage."));
			IsAllDataValid = false;
			return;
		}
		EntityDataLocationID.Init(INDEX_NONE, count);
		EntityDataRotationID.Init(INDEX_NONE, count);
		EntityDataIdID.Init(INDEX_NONE, count);
		EntityDataSizeID.Init(INDEX_NONE, count);
		for (int32 i = 0; i < count; ++i)
		{
			if (!entityCatalog[i].EntityIdentity || !crowdsComponents[i] || entityCatalog[i].TotalEntityOnPool <= 0)
			{
				IsAllDataValid = false;
				UE_LOG(LogFluxPrime, Error, TEXT("Data module cannot initialize archetype %d: invalid identity, component or pool size."), i);
				return;
			}

			const auto* Identity = Cast<UFluxPrimeCrowdsIdentity>(entityCatalog[i].EntityIdentity);
			const auto* Animation = Identity ? Identity->AnimationData.Get() : nullptr;
			if (Playback.IsEmpty() && Animation && Animation->DataAnimations.ContainsByPredicate([](const auto& State)
				{ return UFluxPrimeAnimationData::GetEffectiveVariants(State).Num() > 1 || State.bRerollOnLoop; }))
			{
				UE_LOG(LogFluxPrime, Error, TEXT("Crowds archetype %d requires playback bindings for animation variants."), i);
				IsAllDataValid = false;
				return;
			}

			if (entityCatalog[i].TotalEntityOnPool > TNumericLimits<int16>::Max())
			{
				IsAllDataValid = false;
				UE_LOG(LogFluxPrime, Error,
					TEXT("Data module cannot initialize archetype %d: pool size %d exceeds the Int16 instance-id range. ")
					TEXT("Widen the id buffer (REF-028) before using a pool this large."),
					i, entityCatalog[i].TotalEntityOnPool);
				return;
			}

			if (entityCatalog[i].EntityIdentity->Size > TNumericLimits<int16>::Max())
			{
				IsAllDataValid = false;
				UE_LOG(LogFluxPrime, Error,
					TEXT("Data module cannot initialize archetype %d: identity size %d exceeds the Int16 size buffer."),
					i, entityCatalog[i].EntityIdentity->Size);
				return;
			}
		}
		// Build separately so failed validation leaves the existing pool untouched.
		TArray<FFluxPrimeArchetypeDataStore> pendingStores;
		pendingStores.SetNum(count);
		for (int32 i = 0; i < count; ++i)
		{
			auto& dataStore = pendingStores[i];
			InitializedData(entityCatalog[i], dataStore, context.hasAuthority);
			TryInitializedData(dataStore, DataTagConfig.EntityDataLocationConfig, EntityDataLocationID[i]);
			TryInitializedData(dataStore, DataTagConfig.EntityDataRotationConfig, EntityDataRotationID[i]);
			TryInitializedData(dataStore, DataTagConfig.EntityDataIdConfig, EntityDataIdID[i]);
			TryInitializedData(dataStore, DataTagConfig.EntityDataSizeConfig, EntityDataSizeID[i]);
			if (!IsAllDataValid) return;
			if (Playback.IsEmpty()) continue;

			FFluxPrimeAnimationRowIDs IDs;
			if (!Playback[0].Resolve(dataStore, i, IDs, Schema))
			{
				IsAllDataValid = false;
				return;
			}
			// Zero is a valid global clip. Initialize the inactive tail before publishing the pool.
			auto* Clips = reinterpret_cast<FFluxPrimeWrapperInt32*>(dataStore.GetRawBufferData(IDs.ActiveClipIndex));
			auto* Serials = reinterpret_cast<FFluxPrimeWrapperUint32*>(dataStore.GetRawBufferData(IDs.RestartSerial));
			auto* Cycles = reinterpret_cast<FFluxPrimeWrapperUint32*>(dataStore.GetRawBufferData(IDs.Cycle));
			auto* Pending = reinterpret_cast<FFluxPrimePendingAnimationSample*>(dataStore.GetRawBufferData(IDs.PendingSample));
			for (int32 Row = 0; Row < dataStore.GetTotalEntityCount(); ++Row)
			{
				Clips[Row].ValueInt32 = INDEX_NONE;
				Serials[Row].ValueUint32 = 0;
				Cycles[Row].ValueUint32 = 0;
				Pending[Row] = {};
			}
		}
		dataStores = MoveTemp(pendingStores);
		FTransform tempTransform;
		tempTransform.SetLocation(FVector::One() * -100000.0f);
		for (int32 i = 0; i < count; ++i)
		{
			auto& dataStore = dataStores[i];
			auto* entityDataLocation = reinterpret_cast<FVector*>(dataStore.GetRawBufferData(EntityDataLocationID[i]));
			auto* entityDataRotation = reinterpret_cast<FRotator*>(dataStore.GetRawBufferData(EntityDataRotationID[i]));
			auto* entityDataID = reinterpret_cast<FFluxPrimeWrapperInt16*>(dataStore.GetRawBufferData(EntityDataIdID[i]));
			auto* entityDataSize = reinterpret_cast<FFluxPrimeWrapperInt16*>(dataStore.GetRawBufferData(EntityDataSizeID[i]));
			auto& Component = *crowdsComponents[i];
			const bool bInitializeReaction = Component.GetNetMode() != NM_DedicatedServer;
			Component.ClearInstances();
			Component.SetNumCustomDataFloats(FluxPrimeCustomDataLayout::TotalCustomDataFloatCount);
			for (int32 j = 0; j < entityCatalog[i].TotalEntityOnPool; ++j)
			{
				entityDataLocation[j] = FVector::ZeroVector;
				entityDataRotation[j] = FRotator::ZeroRotator;
				const int32 InstanceIndex = Component.AddInstance(tempTransform, false);
				entityDataID[j].ValueInt16 = InstanceIndex;
				if (bInitializeReaction)
				{
					FluxPrimeCustomDataLayout::SetReaction(Component, InstanceIndex,
						FluxPrimeCustomDataLayout::DefaultReactionStartTime, FluxPrimeCustomDataLayout::DefaultReactionAngle);
				}
				entityDataSize[j].ValueInt16 = entityCatalog[i].EntityIdentity->Size;
			}
		}
	}

	UPROPERTY(EditAnywhere)
	FDataModuleDataTagConfig DataTagConfig;
	TArray<int16> EntityDataLocationID, EntityDataRotationID, EntityDataIdID, EntityDataSizeID;
};
