#pragma once

#include "CoreMinimal.h"
#include "Containers/ArrayView.h"
#include "fluxPrime.h"
#include "GameplayTagContainer.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperBool.h"
#include "Framework/Systems/FluxPrimeSystemInitContext.h"
#include "Generics/Data/FluxPrimeMeshOrientationConfig.h"
#include "Generics/Systems/Ability/FluxPrimeBaseAbilitySystem.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "FluxPrimeAbilitySystem.generated.h"

class UWorld;

USTRUCT(BlueprintType)
struct FLUXPRIME_API FFluxPrimeAbilitySystemDataTagConfig
{
	GENERATED_BODY()

public:
	bool IsValid() const
	{
		return EntityDataLocationConfig.EntityDataTag.IsValid()
			&& EntityDataRotationConfig.EntityDataTag.IsValid()
			&& EntityDataRequestAbilityConfig.EntityDataTag.IsValid();
	}

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataLocationConfig = {};

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataRotationConfig = {};

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataRequestAbilityConfig = {};

	/** Optional alive-flag filter. When left empty, alive filtering is skipped. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tag Config")
	FFluxPrimeDataConfig EntityDataConditionAliveConfig = {};
};

struct FLUXPRIME_API FFluxPrimeAbilitySystemsContext
{
	UWorld* World = nullptr;
	TArray<FFluxPrimeArchetypeDataStore>* DataStores = nullptr;
	TConstArrayView<FGameplayTag> CatalogAbilityFragmentIdentity;
	TConstArrayView<float> DamageMapping;
	const FFluxPrimeMeshOrientationConfig* MeshOrientation = nullptr;
};

/**
 * Domain-agnostic ability dispatcher that polymorphically initializes and executes
 * any FFluxPrimeBaseAbility USTRUCT subclass mapped by archetype identity tag.
 */
USTRUCT(BlueprintType)
struct FLUXPRIME_API FFluxPrimeAbilitySystem : public FFluxPrimeBaseAbilitySystem
{
	GENERATED_BODY()

public:
	void Initialized(const FFluxPrimeAbilitySystemsContext& Context)
	{
		AbilityExecutors.Reset();
		DamageMapping.Reset();
		EntityDataLocationID.Reset();
		EntityDataRotationID.Reset();
		EntityDataRequestAbilityID.Reset();
		EntityDataConditionAliveID.Reset();

		if (!Context.DataStores)
		{
			IsAllDataValid = false;
			UE_LOG(LogFluxPrime, Error, TEXT("ABILITY SYSTEM :: cannot initialize without DataStores."));
			return;
		}

		if (Context.MeshOrientation)
		{
			MeshOrientation = Context.MeshOrientation;
		}

		IsAllDataValid = true;
		const int32 StoreCount = Context.DataStores->Num();
		EntityDataLocationID.Init(INDEX_NONE, StoreCount);
		EntityDataRotationID.Init(INDEX_NONE, StoreCount);
		EntityDataRequestAbilityID.Init(INDEX_NONE, StoreCount);
		EntityDataConditionAliveID.Init(INDEX_NONE, StoreCount);

		const bool bHasAliveTag = DataTagConfig.EntityDataConditionAliveConfig.EntityDataTag.IsValid();

		for (int32 StoreIndex = 0; StoreIndex < StoreCount; ++StoreIndex)
		{
			FFluxPrimeArchetypeDataStore& DataStore = (*Context.DataStores)[StoreIndex];
			TryInitializedData(DataStore, DataTagConfig.EntityDataLocationConfig, EntityDataLocationID[StoreIndex]);
			TryInitializedData(DataStore, DataTagConfig.EntityDataRotationConfig, EntityDataRotationID[StoreIndex]);
			TryInitializedData(DataStore, DataTagConfig.EntityDataRequestAbilityConfig, EntityDataRequestAbilityID[StoreIndex]);
			if (bHasAliveTag)
			{
				TryInitializedData(DataStore, DataTagConfig.EntityDataConditionAliveConfig, EntityDataConditionAliveID[StoreIndex]);
			}
		}

		DamageMapping.Reserve(StoreCount);
		const TConstArrayView<float> SourceDamage = !Context.DamageMapping.IsEmpty()
			? Context.DamageMapping
			: TConstArrayView<float>(DefaultDamageMapping);
		for (int32 StoreIndex = 0; StoreIndex < StoreCount; ++StoreIndex)
		{
			DamageMapping.Add(SourceDamage.IsValidIndex(StoreIndex) ? SourceDamage[StoreIndex] : 0.0f);
		}

		RegisterAbilityExecutors(Context.World, Context.DataStores, Context.CatalogAbilityFragmentIdentity);
	}

	virtual void InitializeSystem(const FFluxPrimeSystemInitContext& Context) override
	{
		TArray<FGameplayTag> ResolvedIdentities;
		if (Context.EntityCatalog)
		{
			ResolvedIdentities.Reserve(Context.EntityCatalog->Num());
			for (const FFluxPrimeArchetypeEntityCatalog& Entry : *Context.EntityCatalog)
			{
				FGameplayTag RequestedTag;
				if (Entry.EntityIdentity)
				{
					FFluxPrimeEntityFacts EntityFacts;
					Entry.EntityIdentity->GetConfigurationFacts(EntityFacts);
					for (const FFluxPrimeTagFact& TagFact : EntityFacts.RequestedAbilityTags)
					{
						if (TagFact.Tag.IsValid())
						{
							RequestedTag = TagFact.Tag;
							break;
						}
					}
				}
				ResolvedIdentities.Add(RequestedTag);
			}
		}
		else if (!ArchetypeAbilityIdentities.IsEmpty())
		{
			ResolvedIdentities = ArchetypeAbilityIdentities;
		}

		FFluxPrimeAbilitySystemsContext AbilityContext;
		AbilityContext.World = Context.World;
		AbilityContext.DataStores = Context.DataStores;
		AbilityContext.CatalogAbilityFragmentIdentity = ResolvedIdentities;
		AbilityContext.DamageMapping = DefaultDamageMapping;
		AbilityContext.MeshOrientation = Context.MeshOrientation;
		Initialized(AbilityContext);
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
			if (!Ability)
			{
				continue;
			}

			FFluxPrimeTagFact Fact;
			Fact.Tag = Ability->Identity;
			Fact.Owner = AbilityFragment.GetScriptStruct() ? AbilityFragment.GetScriptStruct()->GetName() : FString();
			Fact.Field = TEXT("AbilityFragments");
			Out.AbilityTags.Add(MoveTemp(Fact));
		}
	}

	virtual void ExecuteSystem(float DeltaTime, TArray<FFluxPrimeArchetypeDataStore>& DataStores) override
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(FluxPrime_Ability_Systems);

		if (!IsAllDataValid)
		{
			UE_LOG(LogFluxPrime, Verbose, TEXT("ABILITY SYSTEM :: data invalid; system skipped"));
			return;
		}

		const int32 StoreCount = DataStores.Num();
		if (StoreCount != EntityDataLocationID.Num() || StoreCount != EntityDataRotationID.Num()
			|| StoreCount != EntityDataRequestAbilityID.Num() || StoreCount != EntityDataConditionAliveID.Num())
		{
			return;
		}

		const FFluxPrimeMeshOrientationConfig* Orientation = MeshOrientation
			? MeshOrientation
			: &FFluxPrimeMeshOrientationConfig::Default();

		for (int32 StoreIndex = 0; StoreIndex < StoreCount; ++StoreIndex)
		{
			if (!AbilityExecutors.IsValidIndex(StoreIndex))
			{
				continue;
			}

			FAbilityExecutor& Executor = AbilityExecutors[StoreIndex];
			FFluxPrimeArchetypeDataStore& DataStore = DataStores[StoreIndex];

			const int16 LocationBufferID = EntityDataLocationID[StoreIndex];
			const int16 RotationBufferID = EntityDataRotationID[StoreIndex];
			const int16 RequestBufferID = EntityDataRequestAbilityID[StoreIndex];
			const int16 AliveBufferID = EntityDataConditionAliveID[StoreIndex];

			if (!DataStore.IsValidBufferIndex(LocationBufferID)
				|| !DataStore.IsValidBufferIndex(RotationBufferID)
				|| !DataStore.IsValidBufferIndex(RequestBufferID))
			{
				continue;
			}

			const FVector* Locations = reinterpret_cast<const FVector*>(DataStore.GetRawBufferData(LocationBufferID));
			const FRotator* Rotations = reinterpret_cast<const FRotator*>(DataStore.GetRawBufferData(RotationBufferID));
			FFluxPrimeWrapperBool* Requests = reinterpret_cast<FFluxPrimeWrapperBool*>(DataStore.GetRawBufferData(RequestBufferID));
			const FFluxPrimeWrapperBool* AliveFlags = (AliveBufferID != INDEX_NONE && DataStore.IsValidBufferIndex(AliveBufferID))
				? reinterpret_cast<const FFluxPrimeWrapperBool*>(DataStore.GetRawBufferData(AliveBufferID))
				: nullptr;

			if (!Locations || !Rotations || !Requests)
			{
				continue;
			}

			const float Damage = DamageMapping.IsValidIndex(StoreIndex) ? DamageMapping[StoreIndex] : 0.0f;
			const int32 ActiveCount = DataStore.GetActiveEntityCount();

			for (int32 EntityIndex = 0; EntityIndex < ActiveCount; ++EntityIndex)
			{
				if (AliveFlags && !AliveFlags[EntityIndex].ValueBool)
				{
					continue;
				}
				if (!Requests[EntityIndex].ValueBool)
				{
					continue;
				}

				TRACE_CPUPROFILER_EVENT_SCOPE(FluxPrime_Ability_Dispatch);
				Requests[EntityIndex].ValueBool = false;

				if (!Executor.Execute || !Executor.Data || !Executor.Data->IsValid())
				{
					continue;
				}

				const FRotator TravelRotation(0.0, Orientation->ToTravelYaw(Rotations[EntityIndex].Yaw), 0.0);
				Executor.Execute(*Executor.Data, Locations[EntityIndex], TravelRotation, Damage);
			}
		}
	}

	void SetAbilityFragments(TArray<FInstancedStruct> InFragments)
	{
		AbilityFragments = MoveTemp(InFragments);
	}

	void AddAbilityFragment(FInstancedStruct InFragment)
	{
		AbilityFragments.Add(MoveTemp(InFragment));
	}

	int32 GetRegisteredExecutorCount() const { return AbilityExecutors.Num(); }

	UPROPERTY(EditAnywhere)
	FFluxPrimeAbilitySystemDataTagConfig DataTagConfig;

	/** Optional fallback per-archetype ability identities used when EntityCatalog is not supplied. */
	UPROPERTY(EditAnywhere, Category = "Ability")
	TArray<FGameplayTag> ArchetypeAbilityIdentities;

	/** Optional fallback per-archetype damage values used when Context.DamageMapping is empty. */
	UPROPERTY(EditAnywhere, Category = "Ability")
	TArray<float> DefaultDamageMapping;

	const FFluxPrimeMeshOrientationConfig* MeshOrientation = &FFluxPrimeMeshOrientationConfig::Default();

private:
	void RegisterAbilityExecutors(UWorld* InWorld, TArray<FFluxPrimeArchetypeDataStore>* InDataStores,
		TConstArrayView<FGameplayTag> CatalogAbilityIdentities)
	{
		const int32 Count = CatalogAbilityIdentities.Num();
		AbilityExecutors.Reset();
		AbilityExecutors.Reserve(Count);

		FFluxPrimeAbilityInitContext AbilityInitContext;
		AbilityInitContext.World = InWorld;
		AbilityInitContext.DataStores = InDataStores;

		TSet<int32> InitializedFragmentIndices;
		InitializedFragmentIndices.Reserve(AbilityFragments.Num());

		for (int32 ArchetypeIndex = 0; ArchetypeIndex < Count; ++ArchetypeIndex)
		{
			const FGameplayTag CatalogIdentity = CatalogAbilityIdentities[ArchetypeIndex];
			if (!CatalogIdentity.IsValid())
			{
				RegisterEmptyAbility();
				continue;
			}

			const int32 FragmentIndex = AbilityFragments.IndexOfByPredicate(
				[&CatalogIdentity](const FInstancedStruct& Fragment)
				{
					const FFluxPrimeBaseAbility* Ability = Fragment.GetPtr<FFluxPrimeBaseAbility>();
					return Ability && Ability->Identity == CatalogIdentity;
				});

			if (FragmentIndex == INDEX_NONE)
			{
				RegisterEmptyAbility();
				continue;
			}

			const int32 ExecutorIndex = RegisterAbilityGeneric(AbilityFragments[FragmentIndex]);
			if (ExecutorIndex == INDEX_NONE)
			{
				RegisterEmptyAbility();
				continue;
			}

			if (!InitializedFragmentIndices.Contains(FragmentIndex))
			{
				InitializedFragmentIndices.Add(FragmentIndex);
				AbilityExecutors[ExecutorIndex].Data->GetMutable<FFluxPrimeBaseAbility>().InitializeAbility(AbilityInitContext);
			}
		}
	}

	TArray<float> DamageMapping;
	TArray<int16> EntityDataLocationID;
	TArray<int16> EntityDataRotationID;
	TArray<int16> EntityDataRequestAbilityID;
	TArray<int16> EntityDataConditionAliveID;
};
