// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Containers/ArrayView.h"
#include "FluxPrimeDataStore.h"
#include "GameplayTagContainer.h"
#include "Components/ActorComponent.h"
#include "Framework/Capabilities/FluxPrimeCapabilities.h"
#include "Framework/Configurations/FluxPrimeEntityCatalogConfiguration.h"
#include "StructUtils/InstancedStruct.h"
#include "Framework/Core/FluxPrimeDebugReadView.h"
#include "Framework/Data/FluxPrimeDebugData.h"
#include "Framework/Data/FluxPrimeStateData.h"
#include "FluxPrimeBaseManager.generated.h"

class UFluxPrimeModuleConfiguration;

using FModuleExecute = void(*)(FInstancedStruct&, const float, TArray<FFluxPrimeArchetypeDataStore>&);

USTRUCT()
struct FLUXPRIME_API FModuleExecutor
{
	GENERATED_BODY()
	
	FInstancedStruct* Data = nullptr;
	FModuleExecute Execute = nullptr;
};

/** Server-side outbound payload sink. The base controller binds it to the net manager. */
DECLARE_DELEGATE_OneParam(FOnFluxPrimeManagerPayload, const FInstancedStruct&);

using FFluxPrimePayloadHandler = TFunction<void(const FInstancedStruct&)>;

UCLASS(Abstract, ClassGroup=(Custom), meta=(BlueprintSpawnableComponent))
class FLUXPRIME_API UFluxPrimeBaseManager : public UActorComponent
{
	GENERATED_BODY()

public:
	UFluxPrimeBaseManager();
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/** Read-only access for editor context resolution; the serialized properties stay protected. */
	const UFluxPrimeModuleConfiguration* GetManagerConfiguration() const { return ManagerConfiguration; }
	const UFluxPrimeEntityCatalogConfiguration* GetEntityCatalogIdentity() const { return EntityCatalogIdentity; }

	/** Read-only access to the manager's global state and notify tables. */
	const FFluxPrimeGlobalStateTable& GetStateTable() const { return StateTable; }
	const TArray<FGameplayTag>& GetNotifyTags() const { return NotifyTags; }

	/** Read-only and mutable access to runtime archetype SoA stores. */
	const TArray<FFluxPrimeArchetypeDataStore>& GetDataStores() const { return DataStores; }
	TArray<FFluxPrimeArchetypeDataStore>& GetMutableDataStores() { return DataStores; }

	/** True while ExecuteModules is actively ticking modules; guards re-entrant structural mutations. */
	bool IsExecutingModules() const { return bIsExecutingModules; }

	/** Sends a payload through the bound transport. No-op when unbound (single-player). */
	void DispatchPayload(const FInstancedStruct& Payload) { OutboundPayload.ExecuteIfBound(Payload); }

	/**
	 * Registers the inbound handler for one payload struct type.
	 *
	 * Registration is the single source of truth for routing: the controller reads
	 * GetConsumedPayloadStructs to build its type map, and OnNetPayload dispatches by type. This
	 * replaces per-domain if-chains and keeps each manager owning only its own payloads.
	 */
	void RegisterPayloadHandler(const UScriptStruct* PayloadType, FFluxPrimePayloadHandler Handler);

	/** Payload struct types this manager can receive. Used by the controller's routing map. */
	virtual void GetConsumedPayloadStructs(TArray<const UScriptStruct*>& Out) const;

	/** Default dispatch: invokes the handler registered for the payload type. Unknown types are ignored. */
	virtual void OnNetPayload(const FInstancedStruct& Payload);

	/** Configuration references used by manager resolution, with explicit optionality. */
	virtual void GetConfigurationAssets(FFluxPrimeManagerConfigurationAssets& Out) const
	{
		Out.ManagerConfiguration = ManagerConfiguration;
		Out.EntityCatalog = EntityCatalogIdentity;
		Out.DebugConfiguration = nullptr;
		Out.bManagerRequired = true;
		Out.bCatalogRequired = true;
		Out.bDebugOptional = true;
	}

	FFluxPrimeDebugReadView CreateDebugReadView() const { return FFluxPrimeDebugReadView(DataStores); }
	virtual TConstArrayView<FFluxPrimeDebugArchetypeMeta> GetDebugArchetypeMeta() { return {}; }

	/**
	 * Server-side sink. The controller binds this to the net manager, so a manager never needs to
	 * know which transport carries its payloads.
	 */
	FOnFluxPrimeManagerPayload OutboundPayload;

protected:
	template<typename T>
	int32 RegisterModule(FInstancedStruct& source)
	{
		FModuleExecutor executor;
		executor.Data = &source;
		executor.Execute = &ExecuteModule<T>;

		return ModuleExecutors.Add(MoveTemp(executor));
	}
	
	inline FModuleExecutor& GetModuleExecutor(uint32 index)
	{
		return ModuleExecutors[index];
	}
	
	void InitializedModule(uint32 count);
	void ExecuteModules(float deltaTime, TArray<FFluxPrimeArchetypeDataStore>& dataStores);
	
	inline void RegisterStateID(FGameplayTag identity)
	{
		StateTable.RegisterState(identity);
	}
	
	inline int32 GetStateID(FGameplayTag identity) const
	{
		return StateTable.FindStateID(identity);
	}

	/** Number of globally registered state ids, including sparse gaps in per-archetype assets. */
	inline int32 GetStateCount() const { return StateTable.Num(); }

	inline void ResetStateTable() { StateTable.Reset(); }

	inline int32 RegisterNotifyTag(FGameplayTag identity)
	{
		if (!identity.IsValid())
		{
			return INDEX_NONE;
		}

		const int32 Existing = FindNotifyTagID(identity);
		if (Existing != INDEX_NONE)
		{
			return Existing;
		}

		return NotifyTags.Add(identity);
	}

	inline int32 FindNotifyTagID(FGameplayTag identity) const
	{
		if (!identity.IsValid())
		{
			return INDEX_NONE;
		}

		for (int32 Index = 0; Index < NotifyTags.Num(); ++Index)
		{
			if (NotifyTags[Index] == identity)
			{
				return Index;
			}
		}

		return INDEX_NONE;
	}

	inline void ResetNotifyTags() { NotifyTags.Reset(); }

	UPROPERTY(EditAnywhere, Category = "Entity Manager | Configuration", meta = (AllowPrivateAccess = true))
	TObjectPtr<UFluxPrimeModuleConfiguration> ManagerConfiguration;
	
	UPROPERTY(EditAnywhere, Category = "Entity Manager | Catalogs", meta = (AllowPrivateAccess = true))
	TObjectPtr<UFluxPrimeEntityCatalogConfiguration> EntityCatalogIdentity;
	
	TArray<FFluxPrimeArchetypeDataStore> DataStores;

private:
	template<typename T>
	static void ExecuteModule(FInstancedStruct& data, const float deltatime,
		TArray<FFluxPrimeArchetypeDataStore>& dataStore)
	{
		T& module = data.GetMutable<T>();
		module.ExecuteModule(deltatime, dataStore);
	}

	UPROPERTY()
	TArray<FModuleExecutor> ModuleExecutors;
	
	UPROPERTY()
	FFluxPrimeGlobalStateTable StateTable;

	UPROPERTY()
	TArray<FGameplayTag> NotifyTags;

	TMap<const UScriptStruct*, FFluxPrimePayloadHandler> PayloadHandlers;

	bool bIsExecutingModules = false;
};