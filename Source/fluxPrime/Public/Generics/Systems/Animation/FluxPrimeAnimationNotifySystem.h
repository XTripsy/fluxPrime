#pragma once

#include "CoreMinimal.h"
#include "fluxPrime.h"
#include "Framework/Systems/FluxPrimeSystemInitContext.h"
#include "Generics/Systems/Animation/FluxPrimeBaseAnimationNotifySystem.h"
#include "FluxPrimeAnimationNotifySystem.generated.h"

/**
 * Domain-agnostic animation notify dispatcher that polymorphically initializes and executes
 * any FFluxPrimeNotifyBase USTRUCT subclass without hardcoded type branches.
 */
USTRUCT(BlueprintType)
struct FLUXPRIME_API FFluxPrimeAnimationNotifySystem : public FFluxPrimeBaseAnimationNotifySystem
{
	GENERATED_BODY()

public:
	void Initialized(const FFluxPrimeNotifyInitContext& Context)
	{
		NotifyExecutors.Reset();
		FailedNotifyInitCount = 0;

		if (!Context.DataStores)
		{
			IsAllDataValid = false;
			UE_LOG(LogFluxPrime, Error, TEXT("ANIMATION NOTIFY SYSTEM :: cannot initialize without DataStores."));
			return;
		}

		IsAllDataValid = true;
		NotifyExecutors.Reserve(NotifyFragments.Num());

		for (int32 FragmentIndex = 0; FragmentIndex < NotifyFragments.Num(); ++FragmentIndex)
		{
			FInstancedStruct& Fragment = NotifyFragments[FragmentIndex];
			const int32 ExecutorIndex = RegisterNotifyGeneric(Fragment);
			if (ExecutorIndex == INDEX_NONE)
			{
				UE_LOG(LogFluxPrime, Warning,
					TEXT("ANIMATION NOTIFY SYSTEM :: skipped fragment at index %d: struct '%s' does not derive from FFluxPrimeNotifyBase."),
					FragmentIndex,
					Fragment.GetScriptStruct() ? *Fragment.GetScriptStruct()->GetName() : TEXT("null"));
				continue;
			}

			FFluxPrimeNotifyBase& Notify = NotifyExecutors[ExecutorIndex].Data->GetMutable<FFluxPrimeNotifyBase>();
			Notify.InitializeNotify(Context);

			if (!Notify.IsDataValid() || Notify.GetNotifyID() == INDEX_NONE)
			{
				++FailedNotifyInitCount;
				UE_LOG(LogFluxPrime, Warning,
					TEXT("ANIMATION NOTIFY SYSTEM :: notify '%s' (tag '%s') failed initialization (IsDataValid=%s, NotifyID=%d) and will skip execution."),
					Fragment.GetScriptStruct() ? *Fragment.GetScriptStruct()->GetStructCPPName() : TEXT("UnknownNotify"),
					*Notify.GetNotifyTag().ToString(),
					Notify.IsDataValid() ? TEXT("true") : TEXT("false"),
					Notify.GetNotifyID());
			}
		}
	}

	virtual void InitializeSystem(const FFluxPrimeSystemInitContext& Context) override
	{
		FFluxPrimeNotifyInitContext NotifyContext;
		NotifyContext.World = Context.World;
		NotifyContext.DataStores = Context.DataStores;
		NotifyContext.GlobalNotifyTags = Context.GlobalNotifyTags;
		Initialized(NotifyContext);
	}

	virtual void GetConfigurationFacts(FFluxPrimeSystemFacts& Out) const override
	{
		Out.bServer = AvailableOnLocalServer;
		Out.bClient = AvailableOnLocalClient;

		for (const FInstancedStruct& NotifyFragment : NotifyFragments)
		{
			const FFluxPrimeNotifyBase* Notify = NotifyFragment.GetPtr<FFluxPrimeNotifyBase>();
			if (!Notify)
			{
				continue;
			}

			FFluxPrimeTagFact Fact;
			Fact.Tag = Notify->GetNotifyTag();
			Fact.Owner = NotifyFragment.GetScriptStruct() ? NotifyFragment.GetScriptStruct()->GetName() : FString();
			Fact.Field = TEXT("NotifyFragments");
			Out.ConsumedNotifyTags.Add(MoveTemp(Fact));
		}
	}

	void SetNotifyFragments(TArray<FInstancedStruct> InFragments)
	{
		NotifyFragments = MoveTemp(InFragments);
	}

	void AddNotifyFragment(FInstancedStruct InFragment)
	{
		NotifyFragments.Add(MoveTemp(InFragment));
	}

	int32 GetRegisteredNotifyCount() const { return NotifyExecutors.Num(); }

	int32 GetFailedNotifyInitCount() const { return FailedNotifyInitCount; }

	bool HasFailedNotifyInit() const { return FailedNotifyInitCount > 0; }

private:
	int32 FailedNotifyInitCount = 0;
};
