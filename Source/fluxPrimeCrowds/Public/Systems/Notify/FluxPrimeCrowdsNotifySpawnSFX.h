#pragma once

#include "CoreMinimal.h"
#include "Containers/ArrayView.h"
#include "fluxPrime.h"
#include "Generics/Systems/Animation/FluxPrimeNotifyBase.h"
#include "Generics/Data/FluxPrimeAnimationData.h"
#include "Framework/Core/FluxPrimePauseWorldSubsystem.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperInt.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "FluxPrimeCrowdsNotifySpawnSFX.generated.h"

USTRUCT(BlueprintType)
struct FLUXPRIMECROWDS_API FNotifySpawnSfxDataTagConfig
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
struct FLUXPRIMECROWDS_API FFluxPrimeCrowdsNotifySpawnSFXContext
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
struct FLUXPRIMECROWDS_API FFluxPrimeCrowdsNotifySpawnSFX : public FFluxPrimeNotifyBase
{
	GENERATED_BODY()
	
public:
	void Initialized(FFluxPrimeCrowdsNotifySpawnSFXContext context)
	{
		check(context.world);
		check(context.dataStores);
		
		IsAllDataValid = true;
		NotifyID = INDEX_NONE;
		LastSoundFrame = 0;
		SoundsPlayedThisFrame = 0;
		
		const int32 countData = context.dataStores->Num();
		EntityDataRequestNotifyID.Init(0, countData);
		EntityDataLocationID.Init(0, countData);
		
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
			TryInitializedData(dataStore, DataTagConfig.EntityDataRequestNotifyConfig, EntityDataRequestNotifyID[indexDataId]);
			TryInitializedData(dataStore, DataTagConfig.EntityDataLocationConfig, EntityDataLocationID[indexDataId]);
			indexDataId++;
		}
	}
	
	virtual void ExecuteNotify(const uint16 indexDataID, const uint16 indexMember, FFluxPrimeArchetypeDataStore& dataStore) override
	{
		if (UFluxPrimePauseWorldSubsystem::IsWorldPaused(World)) return;
		if (!IsAllDataValid || NotifyID == INDEX_NONE)
		{
			UE_LOG(LogFluxPrime, Verbose, TEXT("NOTIFY SPAWN SFX :: data invalid; system skipped"));
			return;
		}
		if (!EntityDataRequestNotifyID.IsValidIndex(indexDataID) || !EntityDataLocationID.IsValidIndex(indexDataID) || indexMember >= dataStore.GetActiveEntityCount())
		{
			return;
		}
		
		FFluxPrimeWrapperInt32* entityDataRequestNotify = reinterpret_cast<FFluxPrimeWrapperInt32*>(dataStore.GetRawBufferData(EntityDataRequestNotifyID[indexDataID]));
		FVector* entityDataLocation = reinterpret_cast<FVector*>(dataStore.GetRawBufferData(EntityDataLocationID[indexDataID]));
		
		check(entityDataRequestNotify);
		check(entityDataLocation);
		
		if (entityDataRequestNotify[indexMember].ValueInt32 != NotifyID) return;
		
		entityDataRequestNotify[indexMember].ValueInt32 = INDEX_NONE;

		if (!IsValid(World) || !IsValid(SFXSystem) || World->GetNetMode() == NM_DedicatedServer)
		{
			return;
		}

		if (LastSoundFrame != GFrameCounter)
		{
			LastSoundFrame = GFrameCounter;
			SoundsPlayedThisFrame = 0;
		}
		if (SoundsPlayedThisFrame >= MaxSoundsPerFrame)
		{
			return;
		}

		const FVector Location = entityDataLocation[indexMember];
		if (MaxDistance > 0.0f)
		{
			if (const APlayerController* PC = World->GetFirstPlayerController())
			{
				if (FVector::DistSquared(Location, PC->GetFocalLocation()) > FMath::Square(MaxDistance))
				{
					return;
				}
			}
		}

		++SoundsPlayedThisFrame;
		UGameplayStatics::PlaySoundAtLocation(World, SFXSystem, Location);
	}

	UPROPERTY(EditAnywhere)
	FNotifySpawnSfxDataTagConfig DataTagConfig;
	
	UPROPERTY(EditAnywhere)
	TObjectPtr<USoundBase> SFXSystem = nullptr;

	UPROPERTY(EditAnywhere, Category = "SFX", meta = (ClampMin = "0.0", Units = "cm"))
	float MaxDistance = 5000.0f;

	UPROPERTY(EditAnywhere, Category = "SFX", meta = (ClampMin = "1"))
	int32 MaxSoundsPerFrame = 4;
	
	UPROPERTY()
	TObjectPtr<UWorld> World = nullptr;

	TArray<int16> EntityDataRequestNotifyID, EntityDataLocationID;

private:
	uint64 LastSoundFrame = 0;
	int32 SoundsPlayedThisFrame = 0;
};
