#pragma once

#include "CoreMinimal.h"
#include "Framework/Systems/FluxPrimeBaseSystem.h"
#include "StructUtils/InstancedStruct.h"
#include "Framework/Core/FluxPrimeDataStore.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperInt.h"
#include "Generics/Systems/Animation/FluxPrimeNotifyBase.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "FluxPrimeBaseAnimationNotifySystem.generated.h"

using FNotifyExecute = void(*)(FInstancedStruct&, const int32, const int32, FFluxPrimeArchetypeDataStore&);
using FNotifyGetRequestID = int16(*)(const FInstancedStruct&, const int32);

USTRUCT()
struct FLUXPRIME_API FNotifyExecutor
{
	GENERATED_BODY()
	
	FInstancedStruct* Data = nullptr;
	FNotifyExecute Execute = nullptr;
	FNotifyGetRequestID GetRequestDataID = nullptr;
};

USTRUCT(BlueprintType)
struct FLUXPRIME_API FFluxPrimeBaseAnimationNotifySystem : public FFluxPrimeBaseSystem
{
	GENERATED_BODY()
	
public:
	virtual EFluxPrimeOrderClass GetOrderClass() const override { return EFluxPrimeOrderClass::Notify; }

	/** Read-only access for editor validation; the serialized array stays protected. */
	const TArray<FInstancedStruct>& GetNotifyFragments() const { return NotifyFragments; }

	virtual void GetDataConsumers(TArray<FFluxPrimeDataConsumer>& Out) const override
	{
		for (const FInstancedStruct& Fragment : NotifyFragments)
		{
			if (const FFluxPrimeNotifyBase* Notify = Fragment.GetPtr<FFluxPrimeNotifyBase>())
			{
				Notify->GetDataConsumers(Out);
			}
		}
	}

	virtual void ValidateConfiguration(const FFluxPrimeConfigurationView& View,
		TArray<FFluxPrimeConfigDiagnostic>& Out) const override
	{
		for (const FInstancedStruct& Fragment : NotifyFragments)
		{
			if (const FFluxPrimeNotifyBase* Notify = Fragment.GetPtr<FFluxPrimeNotifyBase>())
			{
				Notify->ValidateConfiguration(View, Out);
			}
		}
	}

	virtual void ExecuteSystem(float deltaTime, TArray<FFluxPrimeArchetypeDataStore>& dataStores) override
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(FluxPrime_Animation_Notify_Systems);

		if (!IsAllDataValid)
		{
			UE_LOG(LogFluxPrime, Verbose, TEXT("ANIMATION NOTIFY SYSTEM :: data invalid; system skipped"));
			return;
		}

		if (NotifyExecutors.IsEmpty()) return;

		int32 indexDataID = 0;
		for (auto& dataStore : dataStores)
		{
			const int32 activeEntityCount = dataStore.GetActiveEntityCount();
			const FFluxPrimeWrapperInt32* sharedRequestNotify = ResolveSharedRequestNotify(dataStore, indexDataID);

			for (int32 indexEntity = 0; indexEntity < activeEntityCount; ++indexEntity)
			{
				if (sharedRequestNotify && sharedRequestNotify[indexEntity].ValueInt32 == INDEX_NONE) continue;

				for (auto& pair : NotifyExecutors)
				{
					if (!pair.Data || !pair.Execute) continue;
					if (const FFluxPrimeNotifyBase* baseNotify = pair.Data->GetPtr<FFluxPrimeNotifyBase>())
					{
						if (!baseNotify->IsDataValid() || baseNotify->GetNotifyID() == INDEX_NONE) continue;
					}

					pair.Execute(*pair.Data, indexDataID, indexEntity, dataStore);
				}
			}

			indexDataID++;
		}
	}

protected:
	template<typename T>
	int32 RegisterAbility(FInstancedStruct& source)
	{
		FNotifyExecutor executor;
		executor.Data = &source;
		executor.Execute = &ExecuteNotify<T>;
		executor.GetRequestDataID = &GetRequestNotifyID<T>;

		return NotifyExecutors.Add(MoveTemp(executor));
	}

	/**
	 * Registers any FFluxPrimeNotifyBase subclass polymorphically without compile-time type switching.
	 * Preserves the ResolveSharedRequestNotify fast-skip path when the notify overrides GetRequestNotifyDataID().
	 */
	int32 RegisterNotifyGeneric(FInstancedStruct& source)
	{
		if (!source.IsValid() || !source.GetPtr<FFluxPrimeNotifyBase>())
		{
			return INDEX_NONE;
		}

		FNotifyExecutor executor;
		executor.Data = &source;
		executor.Execute = &ExecuteNotifyGeneric;
		executor.GetRequestDataID = &GetRequestNotifyIDGeneric;

		return NotifyExecutors.Add(MoveTemp(executor));
	}

	/**
	 * Resolves the shared request-notify buffer for one archetype when every executor points at the
	 * same tag. Returns nullptr when the executors disagree, so the caller falls back to the full scan.
	 * The request id is INDEX_NONE for entities with no pending notify.
	 */
	const FFluxPrimeWrapperInt32* ResolveSharedRequestNotify(FFluxPrimeArchetypeDataStore& dataStore, const int32 indexDataID) const
	{
		if (NotifyExecutors.IsEmpty()) return nullptr;

		int16 sharedRequestID = INDEX_NONE;
		for (const FNotifyExecutor& pair : NotifyExecutors)
		{
			if (!pair.Data || !pair.GetRequestDataID) return nullptr;

			const int16 requestID = pair.GetRequestDataID(*pair.Data, indexDataID);
			if (requestID == INDEX_NONE || !dataStore.IsValidBufferIndex(requestID)) return nullptr;

			if (sharedRequestID == INDEX_NONE)
			{
				sharedRequestID = requestID;
			}
			else if (sharedRequestID != requestID)
			{
				return nullptr;
			}
		}

		return reinterpret_cast<const FFluxPrimeWrapperInt32*>(dataStore.GetRawBufferData(sharedRequestID));
	}

	UPROPERTY(EditAnywhere, meta = (BaseStruct="FluxPrimeNotifyBase", ExcludeBaseStruct, AllowPrivateAccess = true))
	TArray<FInstancedStruct> NotifyFragments;

	UPROPERTY()
	TArray<FNotifyExecutor> NotifyExecutors;

private:
	template<typename T>
	static void ExecuteNotify(FInstancedStruct& data, const int32 indexDataID, const int32 index, FFluxPrimeArchetypeDataStore& dataStore)
	{
		T& notify = data.GetMutable<T>();
		if (!notify.CanSkipEmptyRequest()) return;

		notify.ExecuteNotify(indexDataID, index, dataStore);
	}

	template<typename T>
	static int16 GetRequestNotifyID(const FInstancedStruct& data, const int32 indexDataID)
	{
		const T& notify = data.Get<T>();
		if (!notify.CanSkipEmptyRequest() || !notify.EntityDataRequestNotifyID.IsValidIndex(indexDataID)) return INDEX_NONE;
		return notify.EntityDataRequestNotifyID[indexDataID];
	}

	static void ExecuteNotifyGeneric(FInstancedStruct& data, const int32 indexDataID, const int32 index, FFluxPrimeArchetypeDataStore& dataStore)
	{
		FFluxPrimeNotifyBase* notify = data.GetMutablePtr<FFluxPrimeNotifyBase>();
		if (!notify || !notify->CanSkipEmptyRequest()) return;

		notify->ExecuteNotify(indexDataID, index, dataStore);
	}

	static int16 GetRequestNotifyIDGeneric(const FInstancedStruct& data, const int32 indexDataID)
	{
		const FFluxPrimeNotifyBase* notify = data.GetPtr<FFluxPrimeNotifyBase>();
		if (!notify || !notify->CanSkipEmptyRequest()) return INDEX_NONE;

		return notify->GetRequestNotifyDataID(indexDataID);
	}
};