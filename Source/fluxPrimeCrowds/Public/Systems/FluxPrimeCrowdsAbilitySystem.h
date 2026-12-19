#pragma once

#include "CoreMinimal.h"
#include "fluxPrime.h"
#include "GameplayTagContainer.h"
#include "Generics/Systems/Ability/FluxPrimeBaseAbilitySystem.h"
#include "StructUtils/InstancedStruct.h"
#include "Systems/Ability/FluxPrimeCrowdsMeleeAbility.h"
#include "Systems/Ability/FluxPrimeCrowdsProjectileAbility.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperBool.h"
#include "Misc/ScopeExit.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Generics/Data/FluxPrimeMeshOrientationConfig.h"
#include "UObject/ReflectedTypeAccessors.h"
#include "FluxPrimeCrowdsAbilitySystem.generated.h"

USTRUCT(BlueprintType)
struct FLUXPRIMECROWDS_API FAbilitySystemDataTagConfig
{
	GENERATED_BODY()

public:
	FAbilitySystemDataTagConfig()
	{
		EntityDataTargetLocationConfig.ExpectedStructType = TBaseStructure<FVector>::Get();
	}

	bool IsValid() const
	{
		return EntityDataLocationConfig.EntityDataTag.IsValid()
		   && EntityDataRotationConfig.EntityDataTag.IsValid()
		   && EntityDataRequestAbilityConfig.EntityDataTag.IsValid()
		   && EntityDataConditionAliveConfig.EntityDataTag.IsValid();
	}

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataLocationConfig;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataRotationConfig;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataRequestAbilityConfig;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataConditionAliveConfig;

	/** Optional. When bound, supplies snapshot target locations for ballistic/analytic projectile arcs. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataTargetLocationConfig;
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
	void Initialized(FFluxPrimeCrowdsAbilitySystemsContext context)
	{
		check(context.world);
		check(context.catalogAbilityFragmentIdentity);
		check(context.dataStores);

		CachedWorld = context.world;
		CachedProjectileBatch = context.world->GetSubsystem<UFluxPrimeCrowdsProjectileBatchSubsystem>();
		bHasProjectileAbility = false;

		IsAllDataValid = true;
		int32 countData = context.dataStores->Num();
		EntityDataLocationID.Init(INDEX_NONE, countData);
		EntityDataRotationID.Init(INDEX_NONE, countData);
		EntityDataRequestAbilityID.Init(INDEX_NONE, countData);
		EntityDataConditionAliveID.Init(INDEX_NONE, countData);
		EntityDataTargetLocationID.Init(INDEX_NONE, countData);

		DamageMapping = context.damageMapping;

		int32 indexDataId = 0;
		for (auto& dataStore : *context.dataStores)
		{
			TryInitializedData(dataStore, DataTagConfig.EntityDataLocationConfig, EntityDataLocationID[indexDataId]);
			TryInitializedData(dataStore, DataTagConfig.EntityDataRotationConfig, EntityDataRotationID[indexDataId]);
			TryInitializedData(dataStore, DataTagConfig.EntityDataRequestAbilityConfig, EntityDataRequestAbilityID[indexDataId]);
			TryInitializedData(dataStore, DataTagConfig.EntityDataConditionAliveConfig, EntityDataConditionAliveID[indexDataId]);
			TryResolvedOptionalData(dataStore, DataTagConfig.EntityDataTargetLocationConfig, EntityDataTargetLocationID[indexDataId]);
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
			const FFluxPrimeBaseAbility* Ability = AbilityFragment.GetPtr<FFluxPrimeBaseAbility>();
			if (!Ability) continue;

			FFluxPrimeTagFact Fact;
			Fact.Tag = Ability->Identity;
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

		if (dataStores.Num() != EntityDataLocationID.Num() || dataStores.Num() != EntityDataRotationID.Num()
			|| dataStores.Num() != EntityDataRequestAbilityID.Num() || dataStores.Num() != EntityDataConditionAliveID.Num())
		{
			return;
		}

		UFluxPrimeCrowdsProjectileBatchSubsystem* ProjectileBatch = nullptr;
		if (bHasProjectileAbility)
		{
			ProjectileBatch = CachedProjectileBatch.Get();
			if (ProjectileBatch == nullptr && CachedWorld.IsValid())
			{
				ProjectileBatch = CachedWorld->GetSubsystem<UFluxPrimeCrowdsProjectileBatchSubsystem>();
				CachedProjectileBatch = ProjectileBatch;
			}
			if (ProjectileBatch != nullptr)
			{
				ProjectileBatch->BeginFrameBatch();
			}
		}
		ON_SCOPE_EXIT
		{
			if (ProjectileBatch != nullptr)
			{
				ProjectileBatch->FlushPendingShots();
			}
		};

		const FFluxPrimeMeshOrientationConfig* orientation = MeshOrientation
			? MeshOrientation : &FFluxPrimeMeshOrientationConfig::Default();

		int16 indexDataID = 0;
		for (auto& dataStore : dataStores)
		{
			FVector* entityDataLocation = reinterpret_cast<FVector*>(dataStore.GetRawBufferData(EntityDataLocationID[indexDataID]));
			FRotator* entityDataRotation = reinterpret_cast<FRotator*>(dataStore.GetRawBufferData(EntityDataRotationID[indexDataID]));
			FFluxPrimeWrapperBool* entityDataRequestAbility = reinterpret_cast<FFluxPrimeWrapperBool*>(dataStore.GetRawBufferData(EntityDataRequestAbilityID[indexDataID]));
			FFluxPrimeWrapperBool* entityDataConditionAlive = reinterpret_cast<FFluxPrimeWrapperBool*>(dataStore.GetRawBufferData(EntityDataConditionAliveID[indexDataID]));
			const FVector* entityDataTargetLocation = (EntityDataTargetLocationID.IsValidIndex(indexDataID)
				&& EntityDataTargetLocationID[indexDataID] != INDEX_NONE)
				? reinterpret_cast<const FVector*>(dataStore.GetRawBufferData(EntityDataTargetLocationID[indexDataID]))
				: nullptr;

			check(entityDataLocation);
			check(entityDataRotation);
			check(entityDataRequestAbility);
			check(entityDataConditionAlive);

			const float damage = DamageMapping.IsValidIndex(indexDataID) ? DamageMapping[indexDataID] : 0.0f;
			FRotator rotationEntity = FRotator::ZeroRotator;

			for (int i = 0; i < dataStore.GetActiveEntityCount(); ++i)
			{
				if (!entityDataConditionAlive[i].ValueBool) continue;
				if (!entityDataRequestAbility[i].ValueBool) continue;

				TRACE_CPUPROFILER_EVENT_SCOPE(FluxPrime_Ability_Dispatch);
				entityDataRequestAbility[i].ValueBool = false;

				if (!AbilityExecutors.IsValidIndex(indexDataID)) continue;

				FAbilityExecutor& executor = AbilityExecutors[indexDataID];

				if (executor.Execute == nullptr || executor.Data == nullptr || !executor.Data->IsValid()) continue;

				rotationEntity = FRotator(0, orientation->ToTravelYaw(entityDataRotation[i].Yaw), 0);
				if (FFluxPrimeCrowdsProjectileAbility* Projectile = executor.Data->GetMutablePtr<FFluxPrimeCrowdsProjectileAbility>())
				{
					const bool bHasTarget = (entityDataTargetLocation != nullptr);
					const FVector Target = bHasTarget ? entityDataTargetLocation[i] : FVector::ZeroVector;
					Projectile->ExecuteWithTarget(entityDataLocation[i], rotationEntity, Target, bHasTarget, damage);
				}
				else
				{
					executor.Execute(
						*executor.Data,
						entityDataLocation[i],
						rotationEntity,
						damage
					);
				}
			}

			indexDataID++;
		}
	}

	UPROPERTY(EditAnywhere)
	FAbilitySystemDataTagConfig DataTagConfig;

	const FFluxPrimeMeshOrientationConfig* MeshOrientation = &FFluxPrimeMeshOrientationConfig::Default();

	TArray<float> DamageMapping;
	TArray<int16> EntityDataLocationID, EntityDataRotationID, EntityDataRequestAbilityID, EntityDataConditionAliveID, EntityDataTargetLocationID;

private:
	/** Resolves an optional input tag without invalidating the ability system when absent or mistyped. */
	static void TryResolvedOptionalData(FFluxPrimeArchetypeDataStore& dataStore, const FFluxPrimeDataConfig& dataConfig, int16& dataID)
	{
		dataID = INDEX_NONE;
		if (!dataConfig.EntityDataTag.IsValid() || dataConfig.ExpectedStructType == nullptr) return;
		dataStore.TryResolveTag(dataConfig.EntityDataTag, dataConfig.ExpectedStructType, dataID);
	}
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
					if (const FFluxPrimeCrowdsMeleeAbility* Melee = fragment.GetPtr<FFluxPrimeCrowdsMeleeAbility>())
						return Melee->Identity == catalogIdentity;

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

			if (AbilityFragments[index].GetPtr<FFluxPrimeCrowdsMeleeAbility>() &&
				AbilityFragments[index].GetPtr<FFluxPrimeCrowdsMeleeAbility>()->Identity == catalogIdentity)
			{
				const int32 executorIndex = RegisterAbility<FFluxPrimeCrowdsMeleeAbility>(AbilityFragments[index]);

				FFluxPrimeCrowdsMeleeAbilitySystemsContext tempContext;
				tempContext.world = context.world;

				FAbilityExecutor& Executor = AbilityExecutors[executorIndex];
				FFluxPrimeCrowdsMeleeAbility& ability = Executor.Data->GetMutable<FFluxPrimeCrowdsMeleeAbility>();
				ability.InitializedMeleeAbilitySystems(tempContext);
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
				bHasProjectileAbility = true;
				continue;
			}

			RegisterEmptyAbility();
		}
	}

	TWeakObjectPtr<UWorld> CachedWorld;
	TWeakObjectPtr<UFluxPrimeCrowdsProjectileBatchSubsystem> CachedProjectileBatch;
	bool bHasProjectileAbility = false;
};
