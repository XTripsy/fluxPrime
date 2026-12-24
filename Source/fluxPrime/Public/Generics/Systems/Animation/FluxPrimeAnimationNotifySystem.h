#pragma once

#include "CoreMinimal.h"
#include "Engine/World.h"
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
		BlockedNotifyIDs.Reset();
		FailedNotifyInitCount = 0;

		if (!Context.DataStores)
		{
			IsAllDataValid = false;
			UE_LOG(LogFluxPrime, Error, TEXT("ANIMATION NOTIFY SYSTEM :: cannot initialize without DataStores."));
			return;
		}

		IsAllDataValid = true;
		NotifyExecutors.Reserve(NotifyFragments.Num());

		const bool bAuthority = Context.bHasAuthority && (!Context.World || Context.World->GetNetMode() != NM_Client);

		for (int32 FragmentIndex = 0; FragmentIndex < NotifyFragments.Num(); ++FragmentIndex)
		{
			FInstancedStruct& Fragment = NotifyFragments[FragmentIndex];
			const FFluxPrimeNotifyBase* NotifyPreview = Fragment.GetPtr<FFluxPrimeNotifyBase>();
			if (!NotifyPreview)
			{
				UE_LOG(LogFluxPrime, Warning,
					TEXT("ANIMATION NOTIFY SYSTEM :: skipped fragment at index %d: struct '%s' does not derive from FFluxPrimeNotifyBase."),
					FragmentIndex,
					Fragment.GetScriptStruct() ? *Fragment.GetScriptStruct()->GetName() : TEXT("null"));
				continue;
			}

			if (!bAuthority && NotifyPreview->GetAnimationAuthorityPolicy() == EFluxPrimeAnimationAuthorityPolicy::Gameplay)
			{
				const int32 BlockedID = FFluxPrimeGlobalNotifyTable::FindNotifyID(
					Context.GlobalNotifyTags, NotifyPreview->GetNotifyTag());
				if (BlockedID != INDEX_NONE)
				{
					BlockedNotifyIDs.AddUnique(BlockedID);
				}
				continue;
			}

			const int32 ExecutorIndex = RegisterNotifyGeneric(Fragment);
			if (ExecutorIndex == INDEX_NONE)
			{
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
		NotifyContext.bHasAuthority = Context.bHasAuthority;
		Initialized(NotifyContext);
	}

	virtual void ExecuteSystem(float DeltaTime, TArray<FFluxPrimeArchetypeDataStore>& DataStores) override
	{
		if (IsAllDataValid && !BlockedNotifyIDs.IsEmpty())
		{
			for (int32 StoreIndex = 0; StoreIndex < DataStores.Num(); ++StoreIndex)
			{
				FFluxPrimeArchetypeDataStore& DataStore = DataStores[StoreIndex];
				FFluxPrimeWrapperInt32* SharedRequests =
					const_cast<FFluxPrimeWrapperInt32*>(ResolveSharedRequestNotify(DataStore, StoreIndex));
				if (!SharedRequests)
				{
					continue;
				}

				const int32 ActiveCount = DataStore.GetActiveEntityCount();
				for (int32 Row = 0; Row < ActiveCount; ++Row)
				{
					if (BlockedNotifyIDs.Contains(SharedRequests[Row].ValueInt32))
					{
						SharedRequests[Row].ValueInt32 = INDEX_NONE;
					}
				}
			}
		}

		FFluxPrimeBaseAnimationNotifySystem::ExecuteSystem(DeltaTime, DataStores);
	}

	virtual void GetConfigurationFacts(FFluxPrimeSystemFacts& Out) const override
	{
		Out.bServer = AvailableOnLocalServer;
		Out.bClient = AvailableOnLocalClient;

		for (int32 Index = 0; Index < NotifyFragments.Num(); ++Index)
		{
			const FInstancedStruct& NotifyFragment = NotifyFragments[Index];
			const FFluxPrimeNotifyBase* Notify = NotifyFragment.GetPtr<FFluxPrimeNotifyBase>();
			if (!Notify)
			{
				continue;
			}

			const FGameplayTag Tag = Notify->GetNotifyTag();
			const FString Owner = NotifyFragment.GetScriptStruct() ? NotifyFragment.GetScriptStruct()->GetName() : FString();

			FFluxPrimeTagFact ConsumedFact;
			ConsumedFact.Tag = Tag;
			ConsumedFact.Owner = Owner;
			ConsumedFact.Field = TEXT("NotifyFragments");
			Out.ConsumedNotifyTags.Add(MoveTemp(ConsumedFact));

			const EFluxPrimeAnimationAuthorityPolicy Policy = Notify->GetAnimationAuthorityPolicy();
			if (Policy == EFluxPrimeAnimationAuthorityPolicy::Unknown || !Tag.IsValid())
			{
				continue;
			}

			const bool bGameplay = Policy == EFluxPrimeAnimationAuthorityPolicy::Gameplay;
			const FString PolicyField = FString::Printf(TEXT("NotifyFragments[%d].NotifyTag"), Index);

			if (Out.bServer)
			{
				FFluxPrimeTagFact ServerFact;
				ServerFact.Tag = Tag;
				ServerFact.Owner = Owner;
				ServerFact.Field = PolicyField;
				ServerFact.Role = EFluxPrimeConfigRole::Server;
				(bGameplay ? Out.GameplayNotifyTags : Out.CosmeticNotifyTags).Add(MoveTemp(ServerFact));
			}

			if (Out.bClient && !bGameplay)
			{
				FFluxPrimeTagFact ClientFact;
				ClientFact.Tag = Tag;
				ClientFact.Owner = Owner;
				ClientFact.Field = PolicyField;
				ClientFact.Role = EFluxPrimeConfigRole::Client;
				Out.CosmeticNotifyTags.Add(MoveTemp(ClientFact));
			}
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
	TArray<int32> BlockedNotifyIDs;
	int32 FailedNotifyInitCount = 0;
};
