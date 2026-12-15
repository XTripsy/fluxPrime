#pragma once

#include "CoreMinimal.h"
#include "Containers/ArrayView.h"
#include "fluxPrime.h"
#include "NiagaraDataChannel.h"
#include "FluxPrimeCrowdsVFXSubsystem.h"
#include "NiagaraSystem.h"
#include "Generics/Systems/Animation/FluxPrimeNotifyBase.h"
#include "NiagaraDataChannelPublic.h"
#include "Framework/Core/FluxPrimePauseWorldSubsystem.h"
#include "Framework/Core/FluxPrimeDataStore.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperInt.h"
#include "Generics/Data/FluxPrimeAnimationData.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "FluxPrimeCrowdsNotifySpawnVFX.generated.h"

USTRUCT(BlueprintType)
struct FLUXPRIMECROWDS_API FNotifySpawnVfxDataTagConfig
{
	GENERATED_BODY()

	bool IsValid() const
	{
		return EntityDataRequestNotifyConfig.EntityDataTag.IsValid()
			&& EntityDataLocationConfig.EntityDataTag.IsValid();
	}

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataRequestNotifyConfig;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataLocationConfig;
};

USTRUCT()
struct FLUXPRIMECROWDS_API FFluxPrimeCrowdsNotifySpawnVFXContext
{
	GENERATED_BODY()
	
	UPROPERTY()
	TObjectPtr<UWorld> world = nullptr;
	
	/** Preferred borrowed notify tag table (index == runtime int32 notify ID). */
	TConstArrayView<FGameplayTag> GlobalNotifyTags;

	FGetNotifyID getNotifyID = nullptr;
	TArray<FFluxPrimeArchetypeDataStore>* dataStores = nullptr;
};

USTRUCT(BlueprintType)
struct FLUXPRIMECROWDS_API FFluxPrimeCrowdsNotifySpawnVFX : public FFluxPrimeNotifyBase
{
	GENERATED_BODY()
	
public:
	void Initialized(FFluxPrimeCrowdsNotifySpawnVFXContext context)
	{
		check(context.world);
		check(context.dataStores);
		
		IsAllDataValid = true;
		NotifyID = INDEX_NONE;
		
		const int32 countData = context.dataStores->Num();
		EntityDataLocationID.Init(0, countData);
		EntityDataRequestNotifyID.Init(0, countData);
		
		World = context.world;
		if (!context.GlobalNotifyTags.IsEmpty())
		{
			NotifyID = FFluxPrimeGlobalNotifyTable::FindNotifyID(context.GlobalNotifyTags, NotifyTag);
		}
		else if (context.getNotifyID)
		{
			NotifyID = context.getNotifyID(NotifyTag);
		}

		if (NotifyID < 0)
		{
			NotifyID = INDEX_NONE;
			IsAllDataValid = false;
		}

		int32 indexDataId = 0;
		for (auto& dataStore : *context.dataStores)
		{
			TryInitializedData(dataStore, DataTagConfig.EntityDataLocationConfig, EntityDataLocationID[indexDataId]);
			TryInitializedData(dataStore, DataTagConfig.EntityDataRequestNotifyConfig, EntityDataRequestNotifyID[indexDataId]);
			indexDataId++;
		}

		if (!HasValidChannelSchema())
		{
			UE_LOG(LogFluxPrime, Warning, TEXT("NOTIFY SPAWN VFX :: assign an NDC listener VFXSystem and a Global Data Channel with one Position-typed '%s' variable."), *PositionVariable.ToString());
		}
		else if (IsValid(World))
		{
			if (auto* VFX = World->GetSubsystem<UFluxPrimeCrowdsVFXSubsystem>())
			{
				VFX->PreWarmListener(VFXSystem, DataChannel, PositionVariable);
			}
		}
	}
	
	virtual void ExecuteNotify(const uint16 indexDataID, const uint16 indexMember, FFluxPrimeArchetypeDataStore& dataStore) override
	{
		if (UFluxPrimePauseWorldSubsystem::IsWorldPaused(World)) return;
		if (!IsAllDataValid || NotifyID == INDEX_NONE)
		{
			UE_LOG(LogFluxPrime, Verbose, TEXT("NOTIFY SPAWN VFX :: data invalid; system skipped"));
			return;
		}
		if (!EntityDataLocationID.IsValidIndex(indexDataID) || !EntityDataRequestNotifyID.IsValidIndex(indexDataID) || indexMember >= dataStore.GetActiveEntityCount())
		{
			return;
		}
		
		FVector* entityDataLocation = reinterpret_cast<FVector*>(dataStore.GetRawBufferData(EntityDataLocationID[indexDataID]));
		FFluxPrimeWrapperInt32* entityDataRequestNotify = reinterpret_cast<FFluxPrimeWrapperInt32*>(dataStore.GetRawBufferData(EntityDataRequestNotifyID[indexDataID]));
		
		check(entityDataLocation);
		check(entityDataRequestNotify);
		
		if (entityDataRequestNotify[indexMember].ValueInt32 != NotifyID) return;
		
		// Consume even when publication fails: cosmetic events must not replay on later frames.
		entityDataRequestNotify[indexMember].ValueInt32 = INDEX_NONE;
		if (!HasValidChannelSchema()) return;

		TRACE_CPUPROFILER_EVENT_SCOPE(FluxPrime_NotifyVFX_WriteDataChannel);
		const FVector Position = entityDataLocation[indexMember] + FVector::UpVector * TraceHeightOffset;
		if (IsValid(World))
		{
			if (auto* VFX = World->GetSubsystem<UFluxPrimeCrowdsVFXSubsystem>())
				VFX->Publish(VFXSystem, DataChannel, PositionVariable, Position);
		}
	}

	UPROPERTY(EditAnywhere)
	FNotifySpawnVfxDataTagConfig DataTagConfig;
	
	/** Persistent NDC listener, not a per-notify burst system. Must read DataChannel. */
	UPROPERTY(EditAnywhere, Category = "VFX")
	TObjectPtr<UNiagaraSystem> VFXSystem = nullptr;

	/** Global channel with a Position-typed variable. Owned listener is shared across notifies. */
	UPROPERTY(EditAnywhere, Category = "VFX")
	TObjectPtr<UNiagaraDataChannelAsset> DataChannel = nullptr;

	UPROPERTY(EditAnywhere, Category = "VFX")
	FName PositionVariable = TEXT("Position");
	
	UPROPERTY()
	TObjectPtr<UWorld> World = nullptr;
	
	UPROPERTY(EditAnywhere, Category = "VFX", meta = (Units = "cm"))
	float TraceHeightOffset = 150.0f;

	TArray<int16> EntityDataRequestNotifyID, EntityDataLocationID;

private:
	bool HasValidChannelSchema() const
	{
		return UFluxPrimeCrowdsVFXSubsystem::IsConfigurationValid(VFXSystem, DataChannel, PositionVariable);
	}
};
