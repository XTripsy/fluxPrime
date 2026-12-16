#pragma once

#include "CoreMinimal.h"
#include "Framework/Configurations/FluxPrimeBaseEntityConfiguration.h"
#include "Framework/Core/FluxPrimeBaseModule.h"
#include "Framework/Core/FluxPrimeManager.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperInt.h"
#include "Framework/Systems/FluxPrimeBaseSystem.h"
#include "Framework/Systems/FluxPrimeSystemInitContext.h"
#include "Generics/Data/FluxPrimeAnimationIdentity.h"
#include "FluxPrimeGenericRuntimeBootTestTypes.generated.h"

/** Concrete test entity configuration exposing an optional/required Animation reference slot. */
UCLASS()
class UFluxPrimeGenericBootTestEntityConfig : public UFluxPrimeBaseEntityConfiguration
{
	GENERATED_BODY()

public:
	virtual void GetConfigurationReferences(TArray<FFluxPrimeConfigReference>& Out) const override
	{
		Super::GetConfigurationReferences(Out);

		if (bEmitAnimationSlot)
		{
			FFluxPrimeConfigReference AnimRef;
			AnimRef.Slot = FName(TEXT("Animation"));
			AnimRef.Asset = AnimationData.ToSoftObjectPath();
			AnimRef.ExpectedClass = UFluxPrimeAnimationData::StaticClass();
			AnimRef.bRequiredForRegistration = bRequireAnimation;
			Out.Add(MoveTemp(AnimRef));
		}
	}

	UPROPERTY()
	TSoftObjectPtr<UFluxPrimeAnimationData> AnimationData;

	bool bEmitAnimationSlot = true;
	bool bRequireAnimation = false;
};

/** Test data module registered via UFluxPrimeManager::RegisterModuleInitializer. */
USTRUCT()
struct FFluxPrimeBootTestDataModule : public FFluxPrimeBaseModule
{
	GENERATED_BODY()

public:
	virtual EFluxPrimeModuleRole GetModuleRole() const override { return EFluxPrimeModuleRole::Data; }

	UPROPERTY()
	FGameplayTag CounterTag;

	int32 InitCount = 0;
	int32 CapturedComponentCount = 0;
	int32 CapturedAnimationCount = 0;
	int32 CapturedStateTagCount = 0;
	int32 CapturedNotifyTagCount = 0;
};

/** Minimal test system incrementing an int32 SoA counter column per active entity on each tick. */
USTRUCT()
struct FFluxPrimeBootTestCounterSystem : public FFluxPrimeBaseSystem
{
	GENERATED_BODY()

public:
	virtual void InitializeSystem(const FFluxPrimeSystemInitContext& Context) override
	{
		IsAllDataValid = true;
		CounterDataIDs.Reset();

		if (!Context.DataStores || Context.DataStores->IsEmpty())
		{
			IsAllDataValid = false;
			return;
		}

		CounterDataIDs.Init(INDEX_NONE, Context.DataStores->Num());
		for (int32 StoreIndex = 0; StoreIndex < Context.DataStores->Num(); ++StoreIndex)
		{
			TryInitializedData((*Context.DataStores)[StoreIndex], CounterConfig, CounterDataIDs[StoreIndex]);
		}
	}

	virtual void ExecuteSystem(float DeltaTime, TArray<FFluxPrimeArchetypeDataStore>& DataStores) override
	{
		if (!IsAllDataValid || CounterDataIDs.Num() != DataStores.Num())
		{
			return;
		}

		++TickCount;
		for (int32 StoreIndex = 0; StoreIndex < DataStores.Num(); ++StoreIndex)
		{
			const int16 DataID = CounterDataIDs[StoreIndex];
			if (DataID == INDEX_NONE)
			{
				continue;
			}

			FFluxPrimeWrapperInt32* Buffer =
				reinterpret_cast<FFluxPrimeWrapperInt32*>(DataStores[StoreIndex].GetRawBufferData(DataID));
			const int32 ActiveCount = DataStores[StoreIndex].GetActiveEntityCount();
			for (int32 Row = 0; Row < ActiveCount; ++Row)
			{
				Buffer[Row].ValueInt32 += IncrementPerTick;
			}
		}
	}

	UPROPERTY()
	FFluxPrimeDataConfig CounterConfig;

	int32 IncrementPerTick = 1;
	int32 TickCount = 0;

private:
	TArray<int16> CounterDataIDs;
};

/** Zero-tag test system counting ExecuteSystem ticks for override-module tests. */
USTRUCT()
struct FFluxPrimeBootTestNoTagSystem : public FFluxPrimeBaseSystem
{
	GENERATED_BODY()

public:
	virtual void ExecuteSystem(float DeltaTime, TArray<FFluxPrimeArchetypeDataStore>& DataStores) override
	{
		if (IsAllDataValid)
		{
			++TickCount;
		}
	}

	int32 TickCount = 0;
};

/** Test module initialized via virtual InitializeModuleFragment override on a manager subclass. */
USTRUCT()
struct FFluxPrimeBootTestOverrideModule : public FFluxPrimeBaseModule
{
	GENERATED_BODY()

public:
	virtual EFluxPrimeModuleRole GetModuleRole() const override { return EFluxPrimeModuleRole::Other; }

	void SetupWithSystem(FInstancedStruct& SystemFragment)
	{
		IsAllDataValid = true;
		OwnedSystem = SystemFragment;
		StartInitializedSystem(1);
		RegisterSystemGeneric(OwnedSystem);
		EndInitializedSystem();
	}

	int32 OverrideInitCount = 0;

	UPROPERTY()
	FInstancedStruct OwnedSystem;
};

/** Test payload for verifying UFluxPrimeWorldSubsystem::RequestAction -> UFluxPrimeManager::RequestAction. */
USTRUCT()
struct FFluxPrimeBootTestActionPayload
{
	GENERATED_BODY()

	UPROPERTY()
	int32 ActionCode = 0;
};

/** Manager subclass exercising virtual InitializeModuleFragment override without RegisterModuleInitializer. */
UCLASS()
class UFluxPrimeBootTestOverrideManager : public UFluxPrimeManager
{
	GENERATED_BODY()

public:
	int32 OverrideFragmentCalls = 0;

protected:
	virtual bool InitializeModuleFragment(FInstancedStruct& Fragment, const FFluxPrimeModuleInitContext& Context) override
	{
		if (FFluxPrimeBootTestOverrideModule* Custom = Fragment.GetMutablePtr<FFluxPrimeBootTestOverrideModule>())
		{
			++OverrideFragmentCalls;
			++Custom->OverrideInitCount;

			if (Context.DataStores)
			{
				Context.DataStores->SetNum(Context.EntityCatalog ? Context.EntityCatalog->Num() : 1);
			}

			FInstancedStruct SystemFrag = FInstancedStruct::Make<FFluxPrimeBootTestNoTagSystem>();
			SystemFrag.GetMutable<FFluxPrimeBootTestNoTagSystem>().IsAllDataValid = true;
			Custom->SetupWithSystem(SystemFrag);

			RegisterModuleFragment(Fragment, Context.FragmentIndex);
			return true;
		}

		return Super::InitializeModuleFragment(Fragment, Context);
	}
};
