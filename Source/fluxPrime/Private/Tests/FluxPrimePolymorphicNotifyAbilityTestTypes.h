#pragma once

#include "CoreMinimal.h"
#include "Framework/Configurations/FluxPrimeBaseEntityConfiguration.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperInt.h"
#include "Generics/Systems/Ability/FluxPrimeAbilitySystem.h"
#include "Generics/Systems/Ability/FluxPrimeBaseAbility.h"
#include "Generics/Systems/Ability/FluxPrimeBaseAbilitySystem.h"
#include "Generics/Systems/Animation/FluxPrimeAnimationNotifySystem.h"
#include "Generics/Systems/Animation/FluxPrimeBaseAnimationNotifySystem.h"
#include "Generics/Systems/Animation/FluxPrimeNotifyBase.h"
#include "FluxPrimePolymorphicNotifyAbilityTestTypes.generated.h"

/** Custom Tier-2 notify verifying polymorphic InitializeNotify, fast-skip GetRequestNotifyDataID, and validation hooks. */
USTRUCT()
struct FFluxPrimeTestCustomNotify : public FFluxPrimeNotifyBase
{
	GENERATED_BODY()

public:
	void SetNotifyTagForTest(FGameplayTag InTag)
	{
		NotifyTag = InTag;
	}

	virtual void InitializeNotify(const FFluxPrimeNotifyInitContext& Context) override
	{
		++InitCallCount;
		bSawWorld = (Context.World != nullptr);
		bSawAuthority = Context.bHasAuthority;
		IsAllDataValid = true;
		NotifyID = INDEX_NONE;
		RequestNotifyDataIDs.Reset();
		CounterDataIDs.Reset();

		if (!Context.DataStores)
		{
			IsAllDataValid = false;
			return;
		}

		const int32 StoreCount = Context.DataStores->Num();
		RequestNotifyDataIDs.Init(INDEX_NONE, StoreCount);
		CounterDataIDs.Init(INDEX_NONE, StoreCount);

		TryResolveNotifyID(Context.GlobalNotifyTags);

		for (int32 StoreIndex = 0; StoreIndex < StoreCount; ++StoreIndex)
		{
			TryInitializedData((*Context.DataStores)[StoreIndex], RequestNotifyConfig, RequestNotifyDataIDs[StoreIndex]);
			TryInitializedData((*Context.DataStores)[StoreIndex], CounterConfig, CounterDataIDs[StoreIndex]);
		}
	}

	virtual int16 GetRequestNotifyDataID(int32 IndexDataID) const override
	{
		if (!bExposeRequestDataID || !RequestNotifyDataIDs.IsValidIndex(IndexDataID))
		{
			return INDEX_NONE;
		}
		return RequestNotifyDataIDs[IndexDataID];
	}

	virtual void ExecuteNotify(const uint16 IndexDataID, const uint16 IndexMember, FFluxPrimeArchetypeDataStore& DataStore) override
	{
		++ExecuteCallCount;

		if (!IsAllDataValid || NotifyID == INDEX_NONE)
		{
			return;
		}
		if (!RequestNotifyDataIDs.IsValidIndex(IndexDataID) || !CounterDataIDs.IsValidIndex(IndexDataID)
			|| IndexMember >= DataStore.GetActiveEntityCount())
		{
			return;
		}

		FFluxPrimeWrapperInt32* Requests = reinterpret_cast<FFluxPrimeWrapperInt32*>(DataStore.GetRawBufferData(RequestNotifyDataIDs[IndexDataID]));
		FFluxPrimeWrapperInt32* Counters = reinterpret_cast<FFluxPrimeWrapperInt32*>(DataStore.GetRawBufferData(CounterDataIDs[IndexDataID]));
		if (!Requests || !Counters)
		{
			return;
		}

		if (Requests[IndexMember].ValueInt32 != NotifyID)
		{
			return;
		}

		++MatchedCallCount;
		Counters[IndexMember].ValueInt32 += IncrementAmount;
		Requests[IndexMember].ValueInt32 = INDEX_NONE;
	}

	virtual EFluxPrimeAnimationAuthorityPolicy GetAnimationAuthorityPolicy() const override
	{
		return PolicyOverride;
	}

	virtual void GetDataConsumers(TArray<FFluxPrimeDataConsumer>& Out) const override
	{
		if (DeclaredConsumerTag.IsValid())
		{
			FFluxPrimeDataConsumer Consumer;
			Consumer.Config.EntityDataTag = DeclaredConsumerTag;
			Consumer.Config.ExpectedStructType = FFluxPrimeWrapperInt32::StaticStruct();
			Consumer.Field = TEXT("CustomNotify.DeclaredConsumerTag");
			Out.Add(MoveTemp(Consumer));
		}
	}

	virtual void ValidateConfiguration(const FFluxPrimeConfigurationView& View,
		TArray<FFluxPrimeConfigDiagnostic>& Out) const override
	{
		if (bEmitTestDiagnostic)
		{
			FluxPrimeCapabilities::AddDiagnostic(Out, EFluxPrimeConfigSeverity::Warning,
				FName(TEXT("Test.CustomNotifyDiagnostic")), TEXT("NotifyFragments"),
				TEXT("Test diagnostic from custom notify."));
		}
	}

	UPROPERTY()
	FFluxPrimeDataConfig RequestNotifyConfig = {};

	UPROPERTY()
	FFluxPrimeDataConfig CounterConfig = {};

	FGameplayTag DeclaredConsumerTag;
	int32 IncrementAmount = 1;
	bool bExposeRequestDataID = true;
	bool bEmitTestDiagnostic = false;

	EFluxPrimeAnimationAuthorityPolicy PolicyOverride = EFluxPrimeAnimationAuthorityPolicy::Unknown;
	int32 InitCallCount = 0;
	int32 ExecuteCallCount = 0;
	int32 MatchedCallCount = 0;
	bool bSawWorld = false;
	bool bSawAuthority = false;

private:
	TArray<int16> RequestNotifyDataIDs;
	TArray<int16> CounterDataIDs;
};

/** Test subclass exposing protected RegisterNotifyGeneric and ResolveSharedRequestNotify. */
USTRUCT()
struct FFluxPrimeTestNotifySystemInspector : public FFluxPrimeAnimationNotifySystem
{
	GENERATED_BODY()

public:
	int32 AddGenericNotifyExecutor(FInstancedStruct& Source)
	{
		return RegisterNotifyGeneric(Source);
	}

	const FFluxPrimeWrapperInt32* InspectSharedRequestNotify(FFluxPrimeArchetypeDataStore& DataStore, int32 IndexDataID) const
	{
		return ResolveSharedRequestNotify(DataStore, IndexDataID);
	}
};

/** Custom Tier-2 ability verifying polymorphic InitializeAbility, Execute, and validation hooks. */
USTRUCT()
struct FFluxPrimeTestCustomAbility : public FFluxPrimeBaseAbility
{
	GENERATED_BODY()

public:
	virtual void InitializeAbility(const FFluxPrimeAbilityInitContext& Context) override
	{
		++InitCallCount;
		bSawWorld = (Context.World != nullptr);
		ObservedStoreCount = Context.DataStores ? Context.DataStores->Num() : INDEX_NONE;
	}

	virtual void Execute(FVector Location, FRotator Rotation, float Damage) override
	{
		++ExecuteCallCount;
		LastLocation = Location;
		LastRotation = Rotation;
		LastDamage = Damage;
		AccumulatedDamage += Damage;
	}

	virtual void GetDataConsumers(TArray<FFluxPrimeDataConsumer>& Out) const override
	{
		if (DeclaredConsumerTag.IsValid())
		{
			FFluxPrimeDataConsumer Consumer;
			Consumer.Config.EntityDataTag = DeclaredConsumerTag;
			Consumer.Config.ExpectedStructType = FFluxPrimeWrapperInt32::StaticStruct();
			Consumer.Field = TEXT("CustomAbility.DeclaredConsumerTag");
			Out.Add(MoveTemp(Consumer));
		}
	}

	virtual void ValidateConfiguration(const FFluxPrimeConfigurationView& View,
		TArray<FFluxPrimeConfigDiagnostic>& Out) const override
	{
		if (bEmitTestDiagnostic)
		{
			FluxPrimeCapabilities::AddDiagnostic(Out, EFluxPrimeConfigSeverity::Warning,
				FName(TEXT("Test.CustomAbilityDiagnostic")), TEXT("AbilityFragments"),
				TEXT("Test diagnostic from custom ability."));
		}
	}

	FGameplayTag DeclaredConsumerTag;
	bool bEmitTestDiagnostic = false;

	int32 InitCallCount = 0;
	int32 ExecuteCallCount = 0;
	int32 ObservedStoreCount = INDEX_NONE;
	bool bSawWorld = false;
	FVector LastLocation = FVector::ZeroVector;
	FRotator LastRotation = FRotator::ZeroRotator;
	float LastDamage = 0.0f;
	float AccumulatedDamage = 0.0f;
};

/** Test subclass exposing protected RegisterAbilityGeneric. */
USTRUCT()
struct FFluxPrimeTestAbilitySystemInspector : public FFluxPrimeAbilitySystem
{
	GENERATED_BODY()

public:
	int32 AddGenericAbilityExecutor(FInstancedStruct& Source)
	{
		return RegisterAbilityGeneric(Source);
	}
};

/** Minimal concrete entity configuration declaring a requested ability tag via GetConfigurationFacts. */
UCLASS()
class UFluxPrimeTestAbilityEntityConfig : public UFluxPrimeBaseEntityConfiguration
{
	GENERATED_BODY()

public:
	virtual void GetConfigurationFacts(FFluxPrimeEntityFacts& Out) const override
	{
		Super::GetConfigurationFacts(Out);

		if (RequestedAbilityTag.IsValid())
		{
			FFluxPrimeTagFact Fact;
			Fact.Tag = RequestedAbilityTag;
			Fact.Owner = GetName();
			Fact.Field = TEXT("RequestedAbilityTag");
			Out.RequestedAbilityTags.Add(MoveTemp(Fact));
		}
	}

	UPROPERTY()
	FGameplayTag RequestedAbilityTag;
};
