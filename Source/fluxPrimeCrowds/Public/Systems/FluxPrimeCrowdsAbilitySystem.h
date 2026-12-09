#pragma once

#include "CoreMinimal.h"
#include "fluxPrime.h"
#include "GameplayTagContainer.h"
#include "Generics/Systems/Ability/FluxPrimeBaseAbilitySystem.h"
#include "StructUtils/InstancedStruct.h"
#include "Systems/Ability/FluxPrimeCrowdsMeleAbility.h"
#include "Systems/Ability/FluxPrimeCrowdsProjectileAbility.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperBool.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Generics/Data/FluxPrimeMeshOrientationConfig.h"
#include "FluxPrimeCrowdsAbilitySystem.generated.h"

USTRUCT(BlueprintType)
struct FLUXPRIMECROWDS_API FAbilitySystemDataTagConfig
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataLocationConfig;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataRotationConfig;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataRequestAbilityConfig;

	bool IsValid() const
	{
		return EntityDataLocationConfig.EntityDataTag.IsValid() 
		   && EntityDataRotationConfig.EntityDataTag.IsValid()
		   && EntityDataRequestAbilityConfig.EntityDataTag.IsValid();
	}
};

USTRUCT(BlueprintType)
struct FLUXPRIMECROWDS_API FFluxPrimeCrowdsAbilitySystemsContext
{
	GENERATED_BODY()
	
	UPROPERTY()
	TObjectPtr<UWorld> world;
	
	TArray<FGameplayTag>* catalogAbilityFragmentIdentity = nullptr;
	TArray<FFluxPrimeArchetypeDataStore>* dataStores = nullptr;
	TArray<float> damageMapping;
};

USTRUCT(BlueprintType)
struct FLUXPRIMECROWDS_API FFluxPrimeCrowdsAbilitySystem : public FFluxPrimeBaseAbilitySystem
{
	GENERATED_BODY()
	
public:
	UPROPERTY(EditAnywhere)
	FAbilitySystemDataTagConfig DataTagConfig;

	const FFluxPrimeMeshOrientationConfig* MeshOrientation = &FFluxPrimeMeshOrientationConfig::Default();
	
	TArray<float> DamageMapping;
	TArray<int16> EntityDataLocationID, EntityDataRotationID, EntityDataRequestAbilityID;
	
private:
	void RegisterAbilityExecutors(const FFluxPrimeCrowdsAbilitySystemsContext& context)
	{
		int32 count = context.catalogAbilityFragmentIdentity->Num();
		
		AbilityExecutors.Reset();
		AbilityExecutors.Reserve(count);
		
		for (int i = 0; i < count; ++i)
		{
			FGameplayTag catalogIdentity = (*context.catalogAbilityFragmentIdentity)[i];
			
			int32 index = AbilityFragments.IndexOfByPredicate(
			[&](const FInstancedStruct& fragment)
				{
					if (const FFluxPrimeCrowdsMeleAbility* Mele = fragment.GetPtr<FFluxPrimeCrowdsMeleAbility>())
						return Mele->Identity == catalogIdentity;

					if (const FFluxPrimeCrowdsProjectileAbility* Projectile = fragment.GetPtr<FFluxPrimeCrowdsProjectileAbility>())
						return Projectile->Identity == catalogIdentity;

					return false;
				}
			);

			if (index == INDEX_NONE)
			{
				RegisterEmptyAbility();
				continue;
			}
			
			if (AbilityFragments[index].GetPtr<FFluxPrimeCrowdsMeleAbility>() &&
				AbilityFragments[index].GetPtr<FFluxPrimeCrowdsMeleAbility>()->Identity == catalogIdentity)
			{
				const int32 executorIndex = RegisterAbility<FFluxPrimeCrowdsMeleAbility>(AbilityFragments[index]);
				
				FFluxPrimeCrowdsMeleAbilitySystemsContext tempContext;
				tempContext.world = context.world;

				FAbilityExecutor& Executor = AbilityExecutors[executorIndex];
				FFluxPrimeCrowdsMeleAbility& ability = Executor.Data->GetMutable<FFluxPrimeCrowdsMeleAbility>();
				ability.InitializedMeleAbilitySystems(tempContext);
				continue;
			}
			
			if (AbilityFragments[index].GetPtr<FFluxPrimeCrowdsProjectileAbility>() &&
				AbilityFragments[index].GetPtr<FFluxPrimeCrowdsProjectileAbility>()->Identity == catalogIdentity)
			{
				const int32 executorIndex = RegisterAbility<FFluxPrimeCrowdsProjectileAbility>(AbilityFragments[index]);
				
				FFluxPrimeCrowdsProjectileAbilitySystemsContext tempContext;
				tempContext.world = context.world;
				
				FAbilityExecutor& Executor = AbilityExecutors[executorIndex];
				FFluxPrimeCrowdsProjectileAbility& ability = Executor.Data->GetMutable<FFluxPrimeCrowdsProjectileAbility>();
				ability.InitializedProjectileAbilitySystems(tempContext);
				continue;
			}
			
			RegisterEmptyAbility();
		}
	}
	
public:
	void Initialized(FFluxPrimeCrowdsAbilitySystemsContext context)
	{
		check(context.world);
		check(context.catalogAbilityFragmentIdentity);
		check(context.dataStores);
		
		int32 countData = context.dataStores->Num();
		EntityDataLocationID.Init(0, countData);
		EntityDataRotationID.Init(0, countData);
		EntityDataRequestAbilityID.Init(0, countData);

		DamageMapping = context.damageMapping;
		
		int32 indexDataId = 0;
		for (auto& dataStore : *context.dataStores)
		{
			TryInitializedData(dataStore, DataTagConfig.EntityDataLocationConfig, EntityDataLocationID[indexDataId]);
			TryInitializedData(dataStore, DataTagConfig.EntityDataRotationConfig, EntityDataRotationID[indexDataId]);
			TryInitializedData(dataStore, DataTagConfig.EntityDataRequestAbilityConfig, EntityDataRequestAbilityID[indexDataId]);
			indexDataId++;
		}
		
		if (DamageMapping.IsEmpty()) DamageMapping.Init(0, context.dataStores->Num());
		
		RegisterAbilityExecutors(context);
	}
	
	virtual void GetConfigurationFacts(FFluxPrimeSystemFacts& Out) const override
	{
		Out.bServer = AvailableOnLocalServer;
		Out.bClient = AvailableOnLocalClient;

		FFluxPrimeCapabilityFact Cap;
		Cap.Capability = FName(TEXT("AbilityExecutor"));
		Cap.Field = TEXT("SystemFragments");
		Out.ProvidedCapabilities.Add(MoveTemp(Cap));

		for (const FInstancedStruct& AbilityFragment : AbilityFragments)
		{
			FGameplayTag Tag;
			if (const FFluxPrimeCrowdsMeleAbility* Mele = AbilityFragment.GetPtr<FFluxPrimeCrowdsMeleAbility>())
			{
				Tag = Mele->Identity;
			}
			else if (const FFluxPrimeCrowdsProjectileAbility* Projectile =
				AbilityFragment.GetPtr<FFluxPrimeCrowdsProjectileAbility>())
			{
				Tag = Projectile->Identity;
			}
			else
			{
				continue;
			}

			FFluxPrimeTagFact Fact;
			Fact.Tag = Tag;
			Fact.Owner = AbilityFragment.GetScriptStruct() ? AbilityFragment.GetScriptStruct()->GetName() : FString();
			Fact.Field = TEXT("SystemFragments");
			Out.AbilityTags.Add(MoveTemp(Fact));
		}
	}

	virtual void ExecuteSystem(float deltaTime, TArray<FFluxPrimeArchetypeDataStore>& dataStores) override
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(FluxPrime_Ability_Systems);
		
		if (!IsAllDataValid)
		{
			UE_LOG(LogFluxPrime, Verbose, TEXT("ABILITY SYSTEM :: data invalid; system skipped"));
			return;
		}
		
		int16 indexDataID = 0;
		for (auto& dataStore : dataStores)
		{
			FVector* entityDataLocation = reinterpret_cast<FVector*>(dataStore.GetRawBufferData(EntityDataLocationID[indexDataID]));
			FRotator* entityDataRotation = reinterpret_cast<FRotator*>(dataStore.GetRawBufferData(EntityDataRotationID[indexDataID]));
			FFluxPrimeWrapperBool* entityDataRequestAbility = reinterpret_cast<FFluxPrimeWrapperBool*>(dataStore.GetRawBufferData(EntityDataRequestAbilityID[indexDataID]));
			
			check(entityDataLocation);
			check(entityDataRotation);
			check(entityDataRequestAbility);
			
			FRotator rotationEntity = FRotator::ZeroRotator;
			
			for (int i = 0; i < dataStore.GetActiveEntityCount(); ++i)
			{
				if (!entityDataRequestAbility[i].ValueBool) continue;

				TRACE_CPUPROFILER_EVENT_SCOPE(FluxPrime_Ability_Dispatch);
				entityDataRequestAbility[i].ValueBool = false;
				
				check(indexDataID < AbilityExecutors.Num());
				
				FAbilityExecutor& executor = AbilityExecutors[indexDataID];

				check(executor.Execute != nullptr);

				rotationEntity = FRotator(0, MeshOrientation->ToTravelYaw(entityDataRotation[i].Yaw), 0);
				executor.Execute(
					*executor.Data,
					entityDataLocation[i],
					rotationEntity,
					DamageMapping[indexDataID]
				);
			}
			
			indexDataID++;
		}
	}
};
