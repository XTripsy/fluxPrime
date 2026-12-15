#pragma once

#include "CoreMinimal.h"
#include "Containers/ArrayView.h"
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
	
	/** Preferred borrowed notify tag table (index == runtime int32 notify ID). */
	TConstArrayView<FGameplayTag> GlobalNotifyTags;

	FGetNotifyID getNotifyID = nullptr;
	TArray<FFluxPrimeArchetypeDataStore>* dataStores = nullptr;
};

USTRUCT(BlueprintType)
struct FLUXPRIMECROWDS_API FFluxPrimeCrowdsAnimationNotifySystem : public FFluxPrimeBaseAnimationNotifySystem
{
	GENERATED_BODY()
	
public:
	void Initialized(FFluxPrimeAnimationNotifySystemsContext context)
	{
		check(context.world);
		check(context.dataStores);
		
		IsAllDataValid = true;
		
		RegisterAbilityExecutors(*context.dataStores, context.world, context.GlobalNotifyTags,
			context.GlobalNotifyTags.IsEmpty() ? context.getNotifyID : FGetNotifyID());
	}

	virtual void GetConfigurationFacts(FFluxPrimeSystemFacts& Out) const override
	{
		Out.bServer = AvailableOnLocalServer;
		Out.bClient = AvailableOnLocalClient;

		for (const FInstancedStruct& NotifyFragment : NotifyFragments)
		{
			if (NotifyFragment.GetPtr<FFluxPrimeCrowdsNotifyAbility>())
			{
				FFluxPrimeCapabilityFact Cap;
				Cap.Capability = FName(TEXT("AbilityExecutor"));
				Cap.Field = TEXT("SystemFragments");
				Out.RequiredCapabilities.Add(MoveTemp(Cap));
				break;
			}
		}
	}

private:
	void RegisterAbilityExecutors(TArray<FFluxPrimeArchetypeDataStore>& dataStores, const TObjectPtr<UWorld> world,
		TConstArrayView<FGameplayTag> GlobalNotifyTags, const FGetNotifyID& getNotifyID)
	{
		NotifyExecutors.Reset();
		NotifyExecutors.Reserve(NotifyFragments.Num());
		
		for (int i = 0; i < NotifyFragments.Num(); ++i)
		{
			if (NotifyFragments[i].GetPtr<FFluxPrimeCrowdsNotifyAbility>())
			{
				const int32 executorIndex = RegisterAbility<FFluxPrimeCrowdsNotifyAbility>(NotifyFragments[i]);
				
				FFluxPrimeCrowdsNotifyAbilityContext context;
				context.GlobalNotifyTags = GlobalNotifyTags;
				context.getNotifyID = getNotifyID;
				context.dataStores = &dataStores;

				FNotifyExecutor& Executor = NotifyExecutors[executorIndex];
				FFluxPrimeCrowdsNotifyAbility& ability = Executor.Data->GetMutable<FFluxPrimeCrowdsNotifyAbility>();
				ability.Initialized(context);
			}
			
			if (NotifyFragments[i].GetPtr<FFluxPrimeCrowdsNotifyDead>())
			{
				const int32 executorIndex = RegisterAbility<FFluxPrimeCrowdsNotifyDead>(NotifyFragments[i]);
				
				FFluxPrimeCrowdsNotifyDeadContext context;
				context.GlobalNotifyTags = GlobalNotifyTags;
				context.getNotifyID = getNotifyID;
				context.dataStores = &dataStores;

				FNotifyExecutor& Executor = NotifyExecutors[executorIndex];
				FFluxPrimeCrowdsNotifyDead& ability = Executor.Data->GetMutable<FFluxPrimeCrowdsNotifyDead>();
				ability.Initialized(context);
			}
			
			if (NotifyFragments[i].GetPtr<FFluxPrimeCrowdsNotifySpawnSFX>())
			{
				const int32 executorIndex = RegisterAbility<FFluxPrimeCrowdsNotifySpawnSFX>(NotifyFragments[i]);
				
				FFluxPrimeCrowdsNotifySpawnSFXContext context;
				context.world = world;
				context.GlobalNotifyTags = GlobalNotifyTags;
				context.getNotifyID = getNotifyID;
				context.dataStores = &dataStores;

				FNotifyExecutor& Executor = NotifyExecutors[executorIndex];
				FFluxPrimeCrowdsNotifySpawnSFX& ability = Executor.Data->GetMutable<FFluxPrimeCrowdsNotifySpawnSFX>();
				ability.Initialized(context);
			}
			
			if (NotifyFragments[i].GetPtr<FFluxPrimeCrowdsNotifySpawnVFX>())
			{
				const int32 executorIndex = RegisterAbility<FFluxPrimeCrowdsNotifySpawnVFX>(NotifyFragments[i]);
				
				FFluxPrimeCrowdsNotifySpawnVFXContext context;
				context.world = world;
				context.GlobalNotifyTags = GlobalNotifyTags;
				context.getNotifyID = getNotifyID;
				context.dataStores = &dataStores;

				FNotifyExecutor& Executor = NotifyExecutors[executorIndex];
				FFluxPrimeCrowdsNotifySpawnVFX& ability = Executor.Data->GetMutable<FFluxPrimeCrowdsNotifySpawnVFX>();
				ability.Initialized(context);
			}
		}
	}
};
