// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Containers/ArrayView.h"
#include "Engine/StreamableManager.h"
#include "Framework/Core/FluxPrimeBaseManager.h"
#include "FluxPrimeManager.generated.h"

class UFluxPrimeAnimationData;
class UFluxPrimeBaseEntityConfiguration;
class UFluxPrimeEntityCatalogConfiguration;
class UFluxPrimeManager;
class UFluxPrimeModuleConfiguration;
class UInstancedStaticMeshComponent;
class UStaticMesh;
class UWorld;

/**
 * Borrowed initialization inputs passed to registered module initializers.
 *
 * Initializers must resolve buffer IDs and copy any needed state during
 * initialization rather than retaining pointers to this context.
 */
struct FLUXPRIME_API FFluxPrimeModuleInitContext
{
	UFluxPrimeManager* Manager = nullptr;
	UWorld* World = nullptr;
	TArray<FFluxPrimeArchetypeDataStore>* DataStores = nullptr;
	TArray<FFluxPrimeArchetypeEntityCatalog>* EntityCatalog = nullptr;
	const TArray<TObjectPtr<UFluxPrimeBaseEntityConfiguration>>* ResolvedEntities = nullptr;
	TArray<TObjectPtr<UInstancedStaticMeshComponent>>* Components = nullptr;
	const TArray<TObjectPtr<UFluxPrimeAnimationData>>* ResolvedAnimationData = nullptr;
	const TMap<FName, int32>* ArchetypeTypes = nullptr;
	FOnFluxPrimeManagerPayload* OutboundPayload = nullptr;
	TConstArrayView<FGameplayTag> GlobalStateTags;
	TConstArrayView<FGameplayTag> GlobalNotifyTags;
	bool bHasAuthority = false;
	int32 FragmentIndex = INDEX_NONE;
};

/** Callback invoked to initialize one module fragment stored inside ManagerConfiguration. */
using FFluxPrimeModuleInitFn = TFunction<bool(FInstancedStruct& Fragment, const FFluxPrimeModuleInitContext& Context)>;

/**
 * Concrete domain-agnostic runtime manager component.
 *
 * Handles configuration validation and duplication, asynchronous streaming of
 * archetype Mesh and Animation references, plain ISMC pool creation, global
 * State/Notify table construction, extensible module initialization, ticking
 * through ExecuteModules, debug metadata inspection, and EndPlay cleanup.
 */
UCLASS(BlueprintType, ClassGroup=(Custom), meta=(BlueprintSpawnableComponent),
	HideCategories=(Tags, Activation, Cooking, AssetUserData, Navigation))
class FLUXPRIME_API UFluxPrimeManager : public UFluxPrimeBaseManager
{
	GENERATED_BODY()

public:
	UFluxPrimeManager();

	/** Assigns the module configuration asset before PreLoading. */
	void SetManagerConfiguration(UFluxPrimeModuleConfiguration* InConfiguration);

	/** Assigns the archetype catalog asset before PreLoading. */
	void SetEntityCatalogIdentity(UFluxPrimeEntityCatalogConfiguration* InCatalog);

	/** Validates configuration, duplicates ManagerConfiguration, and streams soft entity assets. */
	void PreLoading();

	/** Registers an initializer callback for a concrete FFluxPrimeBaseModule struct type. */
	void RegisterModuleInitializer(const UScriptStruct* ModuleType, FFluxPrimeModuleInitFn Initializer);

	/** Removes a previously registered module initializer. */
	void UnregisterModuleInitializer(const UScriptStruct* ModuleType);

	/** True when an initializer is explicitly registered for ModuleType. */
	bool HasModuleInitializer(const UScriptStruct* ModuleType) const;

	/** Registers an authoritative action handler dispatched by RequestAction(). */
	void RegisterActionHandler(const UScriptStruct* PayloadType, FFluxPrimePayloadHandler Handler);

	/** Dispatches an authoritative action payload to the handler registered for its struct type. */
	UFUNCTION(BlueprintCallable, Category = "FluxPrime")
	virtual void RequestAction(const FInstancedStruct& Payload);

	/** Resolves a cached module fragment index to the expected module type, or null when absent/mismatched. */
	template<typename T>
	T* FindModule(int32 CachedIndex) const
	{
		if (!ModuleFragments || !ModuleFragments->IsValidIndex(CachedIndex))
		{
			return nullptr;
		}
		return (*ModuleFragments)[CachedIndex].GetMutablePtr<T>();
	}

	/** Finds the first duplicated module fragment matching T, or null when absent. */
	template<typename T>
	T* FindModuleByType() const
	{
		if (!ModuleFragments)
		{
			return nullptr;
		}

		for (FInstancedStruct& Fragment : *ModuleFragments)
		{
			if (T* Resolved = Fragment.GetMutablePtr<T>())
			{
				return Resolved;
			}
		}

		return nullptr;
	}

	bool IsInitialized() const { return bModulesInitialized; }
	bool HasPendingStreaming() const { return StreamingHandle.IsValid() && StreamingHandle->IsActive(); }

	int32 GetDataModuleIndex() const { return DataModuleIndex; }
	int32 GetSystemsModuleIndex() const { return SystemsModuleIndex; }
	int32 GetSpawnerModuleIndex() const { return SpawnerModuleIndex; }

	const TArray<TObjectPtr<UInstancedStaticMeshComponent>>& GetEntityComponents() const { return EntityComponents; }
	const TArray<TObjectPtr<UFluxPrimeBaseEntityConfiguration>>& GetResolvedEntities() const { return ResolvedEntities; }
	const TArray<TObjectPtr<UFluxPrimeAnimationData>>& GetResolvedAnimationData() const { return ResolvedAnimationData; }
	const TMap<FName, int32>& GetArchetypeTypes() const { return ArchetypeTypes; }

	/** Read-only archetype inspection metadata for the debug layer. Valid for the current pass only. */
	virtual TConstArrayView<FFluxPrimeDebugArchetypeMeta> GetDebugArchetypeMeta() override;

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

protected:
	/** Validates and resolves the catalog before any asset is loaded. Exposed for tests and subclasses. */
	virtual bool ValidateAndResolveConfiguration();

	/** Creates one plain NoCollision ISMC pool per resolved archetype. Returns false if owner/root is missing. */
	virtual bool InitializeComponentPools();

	/**
	 * Initializes one FFluxPrimeBaseModule fragment using registered initializers.
	 * Subclasses may override to handle domain-specific modules before falling back to Super.
	 * Returning false aborts module initialization.
	 */
	virtual bool InitializeModuleFragment(FInstancedStruct& Fragment, const FFluxPrimeModuleInitContext& Context);

	/** Registers an initialized FFluxPrimeBaseModule fragment for ExecuteModules dispatch and role tracking. */
	int32 RegisterModuleFragment(FInstancedStruct& Fragment, int32 FragmentIndex);

	/** Resolves debug MaxHealth metadata for an archetype; neutral core defaults to 0. */
	virtual int32 ResolveDebugArchetypeMaxHealth(const UFluxPrimeBaseEntityConfiguration* Entity) const { return 0; }

	/** Module fragments owned by the duplicated ManagerConfiguration. */
	TArray<FInstancedStruct>* ModuleFragments = nullptr;

private:
	void RegisterDefaultModuleInitializers();
	void Initialize();
	void InitializeModules();
	const FFluxPrimeModuleInitFn* FindModuleInitializer(const UScriptStruct* ModuleType) const;

	UPROPERTY()
	TArray<TObjectPtr<UInstancedStaticMeshComponent>> EntityComponents;

	UPROPERTY()
	TArray<TObjectPtr<UFluxPrimeBaseEntityConfiguration>> ResolvedEntities;

	UPROPERTY()
	TArray<TObjectPtr<UStaticMesh>> ResolvedMeshes;

	UPROPERTY()
	TArray<TObjectPtr<UFluxPrimeAnimationData>> ResolvedAnimationData;

	TArray<TSoftObjectPtr<UStaticMesh>> PendingMeshRefs;
	TArray<TSoftObjectPtr<UFluxPrimeAnimationData>> PendingAnimationRefs;
	TArray<bool> bMeshRequired;
	TArray<bool> bAnimationRequired;
	TSharedPtr<FStreamableHandle> StreamingHandle;

	TMap<FName, int32> ArchetypeTypes;
	TMap<const UScriptStruct*, FFluxPrimeModuleInitFn> ModuleInitializers;
	TMap<const UScriptStruct*, FFluxPrimePayloadHandler> ActionHandlers;

	int32 DataModuleIndex = INDEX_NONE;
	int32 SystemsModuleIndex = INDEX_NONE;
	int32 SpawnerModuleIndex = INDEX_NONE;
	int32 RegisteredModuleCount = 0;
	bool bModulesInitialized = false;

#if !UE_BUILD_SHIPPING
	TArray<FFluxPrimeDebugArchetypeMeta> DebugArchetypeMeta;
#endif
};
