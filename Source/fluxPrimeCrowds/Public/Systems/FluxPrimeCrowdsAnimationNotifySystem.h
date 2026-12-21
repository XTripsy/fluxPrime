#pragma once

#include "CoreMinimal.h"
#include "Engine/World.h"
#include "Generics/Systems/Animation/FluxPrimeBaseAnimationNotifySystem.h"
#include "Systems/Notify/FluxPrimeCrowdsNotifyAbility.h"
#include "Systems/Notify/FluxPrimeCrowdsNotifyDead.h"
#include "Systems/Notify/FluxPrimeCrowdsNotifySpawnSFX.h"
#include "Systems/Notify/FluxPrimeCrowdsNotifySpawnVFX.h"
#include "Generics/Data/FluxPrimeAnimationData.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "FluxPrimeCrowdsAnimationNotifySystem.generated.h"

USTRUCT(BlueprintType)
struct FLUXPRIMECROWDS_API FFluxPrimeAnimationNotifySystemsContext
{
	GENERATED_BODY()

	UPROPERTY()
	TObjectPtr<UWorld> world = nullptr;
	
	FGetNotifyID getNotifyID = nullptr;
	TArray<FFluxPrimeArchetypeDataStore>* dataStores = nullptr;
	bool hasAuthority = true;
	TFunction<void(int32, int32, const FVector&)> OnDeathVFX;
};

USTRUCT(BlueprintType)
struct FLUXPRIMECROWDS_API FFluxPrimeCrowdsAnimationNotifySystem : public FFluxPrimeBaseAnimationNotifySystem
{
	GENERATED_BODY()
	
public:
	void Initialized(const FFluxPrimeAnimationNotifySystemsContext& Context)
	{
		check(Context.world);
		check(Context.getNotifyID);
		check(Context.dataStores);
		IsAllDataValid = true;
		BlockedRequests.Reset();
		RegisterAbilityExecutors(*Context.dataStores, Context.world, Context.getNotifyID,
			Context.hasAuthority && Context.world->GetNetMode() != NM_Client, Context.OnDeathVFX);
	}

	virtual void ExecuteSystem(float DeltaTime, TArray<FFluxPrimeArchetypeDataStore>& Stores) override
	{
		// Only a client profile containing gameplay handlers needs this pass. The server-only
		// ability and pool buffers need not exist on this machine.
		for (const auto& Blocked : BlockedRequests)
		{
			auto& Store = Stores[Blocked.Archetype];
			auto* Requests = reinterpret_cast<FFluxPrimeWrapperInt32*>(Store.GetRawBufferData(Blocked.Buffer));
			const int32 Count = FMath::Min(Store.GetActiveEntityCount(), Store.GetElementCount(Blocked.Buffer));
			for (int32 Row = 0; Row < Count; ++Row)
			{
				if (Requests[Row].ValueInt32 == Blocked.NotifyID) Requests[Row].ValueInt32 = INDEX_NONE;
			}
		}
		FFluxPrimeBaseAnimationNotifySystem::ExecuteSystem(DeltaTime, Stores);
	}

	bool HasValidExecutors(TConstArrayView<int16> RequestIDs) const
	{
		for (const auto& Executor : NotifyExecutors)
		{
			const auto* Handler = Executor.Data->GetPtr<FFluxPrimeNotifyBase>();
			if (!Handler || !Handler->CanSkipEmptyRequest() || !Executor.GetRequestDataID) return false;
			for (int32 Index = 0; Index < RequestIDs.Num(); ++Index)
			{
				if (Executor.GetRequestDataID(*Executor.Data, Index) != RequestIDs[Index]) return false;
			}
		}
		return true;
	}

private:
	void RegisterAbilityExecutors(TArray<FFluxPrimeArchetypeDataStore>& dataStores, const TObjectPtr<UWorld> world,
		const FGetNotifyID& getNotifyID, bool bAuthority, const TFunction<void(int32, int32, const FVector&)>& OnDeathVFX)
	{
		NotifyExecutors.Reset();
		NotifyExecutors.Reserve(NotifyFragments.Num());
		
		for (int i = 0; i < NotifyFragments.Num(); ++i)
		{
			const auto* Ability = NotifyFragments[i].GetPtr<FFluxPrimeCrowdsNotifyAbility>();
			const auto* Dead = NotifyFragments[i].GetPtr<FFluxPrimeCrowdsNotifyDead>();
			if (!bAuthority && (Ability || Dead))
			{
				const auto& Binding = Ability ? Ability->DataTagConfig.EntityDataRequestNotifyConfig
					: Dead->DataTagConfig.EntityDataRequestNotifyConfig;
				const int32 ID = getNotifyID(Ability ? Ability->GetNotifyTag() : Dead->GetNotifyTag());
				if (ID == INDEX_NONE) continue;
				for (int32 Index = 0; Index < dataStores.Num(); ++Index)
				{
					int16 Buffer;
					if (dataStores[Index].GetDataID(Binding.EntityDataTag) <= MAX_int16
						&& dataStores[Index].TryResolveTag(Binding.EntityDataTag, FFluxPrimeWrapperInt32::StaticStruct(), Buffer))
					{
						BlockedRequests.Add(FBlockedRequest{ Index, Buffer, ID });
					}
				}
				continue;
			}
			if (Ability)
			{
				const int32 executorIndex = RegisterAbility<FFluxPrimeCrowdsNotifyAbility>(NotifyFragments[i]);
				
				FFluxPrimeCrowdsNotifyAbilityContext context;
				context.getNotifyID = getNotifyID;
				context.dataStores = &dataStores;

				FNotifyExecutor& Executor = NotifyExecutors[executorIndex];
				FFluxPrimeCrowdsNotifyAbility& ability = Executor.Data->GetMutable<FFluxPrimeCrowdsNotifyAbility>();
				ability.Initialized(context);
			}
			
			if (Dead)
			{
				const int32 executorIndex = RegisterAbility<FFluxPrimeCrowdsNotifyDead>(NotifyFragments[i]);
				
				FFluxPrimeCrowdsNotifyDeadContext context;
				context.getNotifyID = getNotifyID;
				context.dataStores = &dataStores;
				context.OnDeathVFX = OnDeathVFX;

				FNotifyExecutor& Executor = NotifyExecutors[executorIndex];
				FFluxPrimeCrowdsNotifyDead& ability = Executor.Data->GetMutable<FFluxPrimeCrowdsNotifyDead>();
				ability.Initialized(context);
			}
			
			if (NotifyFragments[i].GetScriptStruct() == FFluxPrimeCrowdsNotifySpawnSFX::StaticStruct())
			{
				const int32 executorIndex = RegisterAbility<FFluxPrimeCrowdsNotifySpawnSFX>(NotifyFragments[i]);
				
				FFluxPrimeCrowdsNotifySpawnSFXContext context;
				context.world = world;
				context.getNotifyID = getNotifyID;
				context.dataStores = &dataStores;

				FNotifyExecutor& Executor = NotifyExecutors[executorIndex];
				FFluxPrimeCrowdsNotifySpawnSFX& ability = Executor.Data->GetMutable<FFluxPrimeCrowdsNotifySpawnSFX>();
				ability.Initialized(context);
			}
			
			if (NotifyFragments[i].GetScriptStruct() == FFluxPrimeCrowdsNotifySpawnVFX::StaticStruct())
			{
				const int32 executorIndex = RegisterAbility<FFluxPrimeCrowdsNotifySpawnVFX>(NotifyFragments[i]);
				
				FFluxPrimeCrowdsNotifySpawnVFXContext context;
				context.world = world;
				context.getNotifyID = getNotifyID;
				context.dataStores = &dataStores;

				FNotifyExecutor& Executor = NotifyExecutors[executorIndex];
				FFluxPrimeCrowdsNotifySpawnVFX& ability = Executor.Data->GetMutable<FFluxPrimeCrowdsNotifySpawnVFX>();
				if (bAuthority && ability.UsesDeathVFXProfile()) context.OnDeathVFX = OnDeathVFX;
				ability.Initialized(context);
			}
		}
	}

	struct FBlockedRequest
	{
		int32 Archetype;
		int16 Buffer;
		int32 NotifyID;
	};
	TArray<FBlockedRequest> BlockedRequests;

public:
	virtual void GetConfigurationFacts(FFluxPrimeSystemFacts& Out) const override
	{
		Out.bServer = AvailableOnLocalServer;
		Out.bClient = AvailableOnLocalClient;

		bool bRequiresAbilityExecutor = false;
		for (int32 Index = 0; Index < NotifyFragments.Num(); ++Index)
		{
			const FInstancedStruct& Fragment = NotifyFragments[Index];
			const FFluxPrimeNotifyBase* Handler = Fragment.GetPtr<FFluxPrimeNotifyBase>();
			if (!Handler) continue;

			const bool bAbility = Fragment.GetPtr<FFluxPrimeCrowdsNotifyAbility>() != nullptr;
			bRequiresAbilityExecutor = bRequiresAbilityExecutor || bAbility;
			const bool bGameplay = bAbility || Fragment.GetPtr<FFluxPrimeCrowdsNotifyDead>();
			const UScriptStruct* Type = Fragment.GetScriptStruct();
			// Only the known presentation handlers prove a tag cosmetic. Keep conflicts visible.
			const bool bCosmetic = Type == FFluxPrimeCrowdsNotifySpawnSFX::StaticStruct()
				|| Type == FFluxPrimeCrowdsNotifySpawnVFX::StaticStruct();
			const FGameplayTag Tag = Handler->GetNotifyTag();
			if ((!bGameplay && !bCosmetic) || !Tag.IsValid()) continue;

			FFluxPrimeTagFact Fact;
			Fact.Tag = Tag;
			Fact.Owner = Type->GetName();
			Fact.Field = FString::Printf(TEXT("NotifyFragments[%d].NotifyTag"), Index);
			if (Out.bServer)
			{
				Fact.Role = EFluxPrimeConfigRole::Server;
				(bGameplay ? Out.GameplayNotifyTags : Out.CosmeticNotifyTags).Add(Fact);
			}
			if (Out.bClient && bCosmetic)
			{
				Fact.Role = EFluxPrimeConfigRole::Client;
				Out.CosmeticNotifyTags.Add(MoveTemp(Fact));
			}
		}

		if (bRequiresAbilityExecutor)
		{
			FFluxPrimeCapabilityFact Cap;
			Cap.Capability = FName(TEXT("AbilityExecutor"));
			Cap.Field = TEXT("SystemFragments");
			Out.RequiredCapabilities.Add(MoveTemp(Cap));
		}
	}
};
