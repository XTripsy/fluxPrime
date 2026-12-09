#pragma once

#include "CoreMinimal.h"
#include "fluxPrime.h"
#include "Framework/Systems/FluxPrimeBaseSystem.h"
#include "Data/FluxPrimeCrowdsTargetData.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperInt.h"
#include "GameplayTagContainer.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "FluxPrimeCrowdsTargetSystem.generated.h"

USTRUCT(BlueprintType)
struct FLUXPRIMECROWDS_API FTargetSystemDataTagConfig
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataLocationConfig;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataTargetLocationConfig;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataTargetIdConfig;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataIdConfig;

	bool IsValid() const
	{
		return EntityDataLocationConfig.EntityDataTag.IsValid() 
			&& EntityDataTargetLocationConfig.EntityDataTag.IsValid() 
			&& EntityDataTargetIdConfig.EntityDataTag.IsValid() 
			&& EntityDataIdConfig.EntityDataTag.IsValid();
	}
};

USTRUCT()
struct FLUXPRIMECROWDS_API FFluxPrimeCrowdsTargetSystemsContext
{
	GENERATED_BODY()
	
	TArray<FFluxPrimeTargetCatalog>* targetCatalogs = nullptr;
	TArray<float>* aggroDistance = nullptr;
	TArray<FFluxPrimeArchetypeDataStore>* dataStores = nullptr;
};

USTRUCT(BlueprintType)
struct FLUXPRIMECROWDS_API FFluxPrimeCrowdsTargetSystem : public FFluxPrimeBaseSystem
{
	GENERATED_BODY()
	
public:
	virtual EFluxPrimeOrderClass GetOrderClass() const override { return EFluxPrimeOrderClass::Prerequisite; }

private:
	TArray<FFluxPrimeTargetCatalog>* TargetCatalogs = nullptr;
	
	UPROPERTY()
	TArray<float> AggroDistance;
	
	UPROPERTY(EditAnywhere)
	FTargetSystemDataTagConfig DataTagConfig;
	
	float CurrentTime = 0;
	
	UPROPERTY(EditAnywhere)
	float RandomCircleRadius = 150.0f;
	
	UPROPERTY(EditAnywhere)
	float PriorityBonusDistancePerPoint = 500.0f;
	
	UPROPERTY(EditAnywhere, meta = (ToolTip = "1s is equal 1Hz, so its mean 0.1s is equal 10Hz"))
	float CycleFrequencyBuffer = 0.1f;
	
	UPROPERTY(EditAnywhere)
	int32 MaxAttackersPerTarget = 25;

	UPROPERTY(EditAnywhere)
	float CrowdLoadPenaltyDistance = 250.0f;

	UPROPERTY(EditAnywhere)
	float TargetStickinessDistance = 300.0f;
	
	TArray<int16> EntityDataLocationID, EntityDataTargetLocationID, EntityDataTargetIdID, EntityDataIdID;
	
public:
	void Initialized(FFluxPrimeCrowdsTargetSystemsContext context)
	{
		check(context.targetCatalogs);
		check(context.dataStores);
		
		int32 countData = context.dataStores->Num();
		EntityDataLocationID.Init(0, countData);
		EntityDataTargetLocationID.Init(0, countData);
		EntityDataTargetIdID.Init(0, countData);
		EntityDataIdID.Init(0, countData);
		
		TargetCatalogs = context.targetCatalogs;
		AggroDistance = *context.aggroDistance;
		
		int32 indexDataId = 0;
		for (auto& dataStore : *context.dataStores)
		{
			TryInitializedData(dataStore, DataTagConfig.EntityDataLocationConfig, EntityDataLocationID[indexDataId]);
			TryInitializedData(dataStore, DataTagConfig.EntityDataTargetLocationConfig, EntityDataTargetLocationID[indexDataId]);
			TryInitializedData(dataStore, DataTagConfig.EntityDataTargetIdConfig, EntityDataTargetIdID[indexDataId]);
			TryInitializedData(dataStore, DataTagConfig.EntityDataIdConfig, EntityDataIdID[indexDataId]);
			indexDataId++;
		}
	}
	
	virtual void ExecuteSystem(float deltaTime, TArray<FFluxPrimeArchetypeDataStore>& dataStores) override
	{
	    TRACE_CPUPROFILER_EVENT_SCOPE(FluxPrime_Target_Systems);
	    
		if (!IsAllDataValid)
		{
			UE_LOG(LogFluxPrime, Verbose, TEXT("TARGET SYSTEM :: data invalid; system skipped"));
			return;
		}
		
	    check(TargetCatalogs);
	    if (TargetCatalogs->IsEmpty()) return;
	    
	    CurrentTime += deltaTime;
	    
	    if (CurrentTime < CycleFrequencyBuffer) return;
	    CurrentTime = 0.0f;
	    
	    auto& targetCatalogs = *TargetCatalogs;
	    const int32 numTargets = targetCatalogs.Num();

	    TArray<FVector> targetLocations;
	    TArray<uint16> targetPriority;
	    TArray<int32> targetAttackerCounts;
	    
	    targetLocations.SetNumUninitialized(numTargets);
	    targetPriority.SetNumUninitialized(numTargets);
	    targetAttackerCounts.Init(0, numTargets);

	    for (int32 i = 0; i < numTargets; ++i)
	    {
	       if (!targetCatalogs[i].CrowdsTarget.IsValid()) continue;

	       targetLocations[i] = targetCatalogs[i].CrowdsTarget->GetActorLocation();
	       targetPriority[i] = targetCatalogs[i].CrowdsTargetPriority;
	    }

	    const float crowdPenaltyPerAttackerSq = FMath::Square(CrowdLoadPenaltyDistance);
	    const float stickinessBonusSq = FMath::Square(TargetStickinessDistance);
	    
	    int16 indexDataID = 0;
	    for (auto& dataStore : dataStores)
	    {
	       FVector* entityDataLocation = reinterpret_cast<FVector*>(dataStore.GetRawBufferData(EntityDataLocationID[indexDataID]));
	       FVector* entityDataTargetLocation = reinterpret_cast<FVector*>(dataStore.GetRawBufferData(EntityDataTargetLocationID[indexDataID]));
	       FFluxPrimeWrapperInt16* entityDataTargetID = reinterpret_cast<FFluxPrimeWrapperInt16*>(dataStore.GetRawBufferData(EntityDataTargetIdID[indexDataID]));
	       
	       check(entityDataLocation);
	       check(entityDataTargetLocation);
	       check(entityDataTargetID);
	       
	       for (int32 i = 0; i < dataStore.GetActiveEntityCount(); ++i)
	       {
	          float bestEffectiveDistanceSquared = TNumericLimits<float>::Max();
	          int16 bestTargetID = INDEX_NONE;

	          const int16 currentTargetID = entityDataTargetID[i].ValueInt16;

	          for (int32 j = 0; j < numTargets; ++j)
	          {
	             if (!targetCatalogs[j].CrowdsTarget.IsValid()) continue;

	             if (MaxAttackersPerTarget > 0 && targetAttackerCounts[j] >= MaxAttackersPerTarget) continue;

	             const float rawDistanceSquared = FVector::DistSquaredXY(entityDataLocation[i], targetLocations[j]);
	             const float loadPenalty = targetAttackerCounts[j] * crowdPenaltyPerAttackerSq;
	             const float stickinessBonus = (currentTargetID == j) ? stickinessBonusSq : 0.0f;

	             const float priorityDistanceBonus = targetPriority[j] * PriorityBonusDistancePerPoint;
	             const float priorityBonusSq = FMath::Square(priorityDistanceBonus);

	             const float effectiveDistanceSquared = rawDistanceSquared + loadPenalty - stickinessBonus - priorityBonusSq;
	             
	             if (effectiveDistanceSquared < bestEffectiveDistanceSquared)
	             {
	                bestEffectiveDistanceSquared = effectiveDistanceSquared;
	                bestTargetID = j;
	             }
	          }

	          if (bestTargetID != INDEX_NONE)
	          {
	             targetAttackerCounts[bestTargetID]++;
	             entityDataTargetID[i].ValueInt16 = bestTargetID;

	             const FVector2D randomCircle = FMath::RandPointInCircle(RandomCircleRadius);
	             entityDataTargetLocation[i] = targetLocations[bestTargetID] + FVector(randomCircle.X, randomCircle.Y, 0.0f);
	          }
	          else
	          {
	             entityDataTargetID[i].ValueInt16 = INDEX_NONE;
	             entityDataTargetLocation[i] = entityDataLocation[i];
	          }
	       }
	       
	       indexDataID++;
	    }
	}
};
