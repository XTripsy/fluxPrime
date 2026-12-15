#pragma once

#include "CoreMinimal.h"
#include "Framework/Core/FluxPrimeBaseModule.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperInt.h"
#include "Framework/Modules/FluxPrimeSystemsModule.h"
#include "Framework/Systems/FluxPrimeBaseSystem.h"
#include "Framework/Systems/FluxPrimeSnapshotSystem.h"
#include "Framework/Systems/FluxPrimeSystemInitContext.h"
#include "Generics/Data/FluxPrimeMeshOrientationConfig.h"
#include "FluxPrimePolymorphicSystemTestTypes.generated.h"

/** Test module exposing RegisterSystemGeneric and custom GetDataConsumers for unit tests. */
USTRUCT()
struct FFluxPrimeTestGenericBaseModule : public FFluxPrimeBaseModule
{
	GENERATED_BODY()

public:
	virtual void GetDataConsumers(TArray<FFluxPrimeDataConsumer>& Out) const override
	{
		if (DeclaredConsumerTag.IsValid())
		{
			FFluxPrimeDataConsumer Consumer;
			Consumer.Config.EntityDataTag = DeclaredConsumerTag;
			Consumer.Config.ExpectedStructType = FFluxPrimeWrapperInt32::StaticStruct();
			Consumer.Field = TEXT("DeclaredConsumerTag");
			Consumer.bServer = true;
			Out.Add(MoveTemp(Consumer));
		}
	}

	void BeginTestRegistration(uint32 Count)
	{
		IsAllDataValid = true;
		StartInitializedSystem(Count);
	}

	int32 AddGenericSystem(FInstancedStruct& Source)
	{
		return RegisterSystemGeneric(Source);
	}

	void FinishTestRegistration()
	{
		EndInitializedSystem();
	}

	int32 GetRegisteredExecutorCount() const
	{
		return GetSystemExecutorCount();
	}

	FGameplayTag DeclaredConsumerTag;
};

/** Custom Tier-2 system testing polymorphic InitializeSystem, ExecuteSystem, order class, and relocator binding. */
USTRUCT()
struct FFluxPrimeTestTier2CustomSystem : public FFluxPrimeBaseSystem
{
	GENERATED_BODY()

public:
	virtual EFluxPrimeOrderClass GetOrderClass() const override { return CustomOrderClass; }

	virtual void InitializeSystem(const FFluxPrimeSystemInitContext& Context) override
	{
		++InitCallCount;
		bSawWorld = (Context.World != nullptr);
		bSawEntityCatalog = (Context.EntityCatalog != nullptr);
		bSawComponents = (Context.Components != nullptr);
		bSawAnimationData = (Context.ResolvedAnimationData != nullptr);
		bSawOutbound = (Context.Outbound != nullptr);
		bSawMeshOrientation = (Context.MeshOrientation != nullptr);
		CapturedMeshYawOffset = Context.MeshOrientation ? Context.MeshOrientation->ForwardYawOffsetDegrees : 0.0f;
		CapturedStateTagCount = Context.GlobalStateTags.Num();
		CapturedNotifyTagCount = Context.GlobalNotifyTags.Num();
		bCapturedAuthority = Context.bHasAuthority;

		IsAllDataValid = true;
		CounterDataIDs.Reset();

		if (!Context.DataStores)
		{
			IsAllDataValid = false;
			return;
		}

		if (CounterConfig.EntityDataTag.IsValid())
		{
			CounterDataIDs.Init(INDEX_NONE, Context.DataStores->Num());
			for (int32 StoreIndex = 0; StoreIndex < Context.DataStores->Num(); ++StoreIndex)
			{
				TryInitializedData((*Context.DataStores)[StoreIndex], CounterConfig, CounterDataIDs[StoreIndex]);
			}
		}
	}

	virtual void BindPresentationRelocator(const TFunction<void(int32, int32, int32)>& InRelocator) override
	{
		++BindRelocatorCallCount;
		bHasBoundRelocator = InRelocator.IsSet();
	}

	virtual void ExecuteSystem(float DeltaTime, TArray<FFluxPrimeArchetypeDataStore>& DataStores) override
	{
		if (!IsAllDataValid)
		{
			return;
		}

		++ExecuteCallCount;
		LastDeltaTime = DeltaTime;

		if (CounterDataIDs.Num() != DataStores.Num())
		{
			return;
		}

		for (int32 StoreIndex = 0; StoreIndex < DataStores.Num(); ++StoreIndex)
		{
			const int16 DataID = CounterDataIDs[StoreIndex];
			if (DataID == INDEX_NONE)
			{
				continue;
			}

			FFluxPrimeWrapperInt32* Counters = reinterpret_cast<FFluxPrimeWrapperInt32*>(DataStores[StoreIndex].GetRawBufferData(DataID));
			const int32 ActiveCount = DataStores[StoreIndex].GetActiveEntityCount();
			for (int32 Row = 0; Row < ActiveCount; ++Row)
			{
				Counters[Row].ValueInt32 += IncrementPerTick;
			}
		}
	}

	UPROPERTY()
	FFluxPrimeDataConfig CounterConfig;

	int32 IncrementPerTick = 1;
	EFluxPrimeOrderClass CustomOrderClass = EFluxPrimeOrderClass::Neutral;

	int32 InitCallCount = 0;
	int32 ExecuteCallCount = 0;
	int32 BindRelocatorCallCount = 0;
	float LastDeltaTime = 0.0f;
	float CapturedMeshYawOffset = 0.0f;
	int32 CapturedStateTagCount = 0;
	int32 CapturedNotifyTagCount = 0;
	bool bSawWorld = false;
	bool bSawEntityCatalog = false;
	bool bSawComponents = false;
	bool bSawAnimationData = false;
	bool bSawOutbound = false;
	bool bSawMeshOrientation = false;
	bool bCapturedAuthority = false;
	bool bHasBoundRelocator = false;

private:
	TArray<int16> CounterDataIDs;
};

/** Custom Tier-2 Snapshot subclass verifying both OnSnapshotInitialized and InitializeSystem fire. */
USTRUCT()
struct FFluxPrimeTestTier2SnapshotSystem : public FFluxPrimeSnapshotSystem
{
	GENERATED_BODY()

public:
	virtual void InitializeSystem(const FFluxPrimeSystemInitContext& Context) override
	{
		++PolymorphicInitCount;
		CapturedStateTags = Context.GlobalStateTags.Num();
	}

	int32 SnapshotHookInitCount = 0;
	int32 PolymorphicInitCount = 0;
	int32 SnapshotTickCount = 0;
	int32 CapturedStateTags = 0;

protected:
	virtual void OnSnapshotInitialized(const FFluxPrimeSnapshotInitContext& Context) override
	{
		++SnapshotHookInitCount;
	}

	virtual void OnSnapshotTick(TArray<FFluxPrimeArchetypeDataStore>& DataStores) override
	{
		++SnapshotTickCount;
	}
};

/** Minimal custom Render-class system for testing EFluxPrimeOrderClass validation without ISMC setup. */
USTRUCT()
struct FFluxPrimeTestOrderRenderSystem : public FFluxPrimeBaseSystem
{
	GENERATED_BODY()

public:
	virtual EFluxPrimeOrderClass GetOrderClass() const override { return EFluxPrimeOrderClass::Render; }
};

/** Minimal custom Compact-class system for testing EFluxPrimeOrderClass validation. */
USTRUCT()
struct FFluxPrimeTestOrderCompactSystem : public FFluxPrimeBaseSystem
{
	GENERATED_BODY()

public:
	virtual EFluxPrimeOrderClass GetOrderClass() const override { return EFluxPrimeOrderClass::Compact; }
};

/** Test subclass exposing protected BindSharedPreMovementSpatialGrid for headless shared-grid verification. */
USTRUCT()
struct FFluxPrimeTestSystemsModule : public FFluxPrimeSystemsModule
{
	GENERATED_BODY()

public:
	void InvokeBindSharedPreMovementSpatialGrid()
	{
		BindSharedPreMovementSpatialGrid();
	}
};
