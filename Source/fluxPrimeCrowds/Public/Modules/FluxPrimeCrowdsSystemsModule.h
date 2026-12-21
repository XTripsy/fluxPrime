#pragma once

#include "CoreMinimal.h"
#include "fluxPrime.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Framework/Configurations/FluxPrimeSystemsConfiguration.h"
#include "Data/FluxPrimeCrowdsIdentity.h"
#include "Framework/Core/FluxPrimeBaseModule.h"
#include "Generics/Systems/FluxPrimeBoidsSystem.h"
#include "Generics/Systems/FluxPrimeGroundHeightSystem.h"
#include "Generics/Systems/FluxPrimeMovementSystem.h"
#include "Generics/Systems/Navigation/FluxPrimeNavigationSystem.h"
#include "Generics/Systems/Animation/FluxPrimeAnimationSystem.h"
#include "Generics/Systems/FluxPrimeRenderSystem.h"
#include "Generics/Systems/FluxPrimeHealthSystem.h"
#include "Systems/FluxPrimeCrowdsCompactSystem.h"
#include "Systems/FluxPrimeCrowdsAbilitySystem.h"
#include "Systems/FluxPrimeCrowdsAnimationNotifySystem.h"
#include "Systems/State/FluxPrimeCrowdsStateMachineSystem.h"
#include "Systems/FluxPrimeCrowdsKnockbackSystem.h"
#include "Systems/FluxPrimeCrowdsKillEventSystem.h"
#include "Systems/FluxPrimeCrowdsTargetSystem.h"
#include "Generics/Systems/FluxPrimeRaycastSystem.h"
#include "Systems/FluxPrimeCrowdsSnapshotSystem.h"
#include "Generics/Systems/FluxPrimeVisualInterpolationSystem.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "UObject/UnrealType.h"
#include "FluxPrimeCrowdsSystemsModule.generated.h"

USTRUCT()
struct FLUXPRIMECROWDS_API FFluxPrimeCrowdsSystemsModuleContext
{
	GENERATED_BODY()
	
	UPROPERTY()
	TObjectPtr<UWorld> world;
	
	TArray<TObjectPtr<UInstancedStaticMeshComponent>>* crowdsComponents = nullptr;
	TFunction<void(int32)> markCustomDataDirty;
	TFunction<void(int32, int32)> ResetClientReaction;
	TFunction<void(int32, int32, const FVector&)> OnDeathVFX;
	TFunction<void(int32, int32, int32)> OnRowRemoved;
	TArray<FFluxPrimeArchetypeEntityCatalog>* entityCatalog = nullptr;
	/** Catalog entries already resolved to UFluxPrimeCrowdsIdentity, in archetype order. */
	TArray<TObjectPtr<UFluxPrimeCrowdsIdentity>>* resolvedIdentities = nullptr;
	/** One validated animation asset per archetype, in the same order. */
	TArray<TObjectPtr<UFluxPrimeAnimationData>>* resolvedAnimationData = nullptr;
	
	FOnFluxPrimePayload* onOutboundPayload = nullptr;
	TArray<FFluxPrimeTargetCatalog>* crowdsTarget = nullptr;
	TArray<FFluxPrimeArchetypeDataStore>* dataStores = nullptr;
	
	bool hasAuthority = false;
	/** Size of the manager's global state table, shared by animation and state-machine registration. */
	int32 globalStateCount = 0;
	
	FGetStateID getStateID = nullptr;
	FGetNotifyID getNotifyID = nullptr;
};

USTRUCT(BlueprintType)
struct FLUXPRIMECROWDS_API FFluxPrimeCrowdsSystemsModule : public FFluxPrimeBaseModule
{
	GENERATED_BODY()
	
public:
	virtual FName GetDomainName() const override { return FName(TEXT("Crowds")); }

	/** Read-only access for editor validation; the serialized property stays private. */
	const UFluxPrimeSystemsConfiguration* GetSystemsConfiguration() const override { return SystemsConfiguration; }

	virtual EFluxPrimeModuleRole GetModuleRole() const override { return EFluxPrimeModuleRole::Systems; }

	/**
	 * Returns the first registered instance of T in asset order. Duplicate fragments of the same
	 * system type are allowed: every instance is registered and executes, and this accessor is
	 * deterministic rather than arbitrary. Use GetSystems<T>() when all instances matter.
	 */
	template<typename T>
	T* GetSystem()
	{
		if (const TArray<int32>* executorIndices = SystemFragmentsIndex.Find(T::StaticStruct()))
		{
			if (executorIndices->IsEmpty()) return nullptr;
			FSystemExecutor& executor = GetSystemExecutor((*executorIndices)[0]);
			return executor.Data->GetMutablePtr<T>();
		}
		
		return nullptr;
	}

	/** Returns every registered instance of T in asset order. */
	template<typename T>
	void GetSystems(TArray<T*>& outSystems)
	{
		outSystems.Reset();

		const TArray<int32>* executorIndices = SystemFragmentsIndex.Find(T::StaticStruct());
		if (!executorIndices) return;

		for (const int32 executorIndex : *executorIndices)
		{
			FSystemExecutor& executor = GetSystemExecutor(executorIndex);
			if (T* system = executor.Data->GetMutablePtr<T>()) outSystems.Add(system);
		}
	}

	/** Registration order of the first instance of T, or INDEX_NONE when it is not active. */
	template<typename T>
	int32 GetSystemOrder() const
	{
		const TArray<int32>* executorIndices = SystemFragmentsIndex.Find(T::StaticStruct());
		if (!executorIndices || executorIndices->IsEmpty()) return INDEX_NONE;
		return (*executorIndices)[0];
	}

	/**
	 * Visual interpolation currently writes the simulation position buffer, so its order is part of
	 * gameplay behavior. See Docs/DECISIONS/REF-032-visual-interpolation.md.
	 */
	void ValidateSystemOrder() const
	{
		const int32 InterpolationOrder = GetSystemOrder<FFluxPrimeVisualInterpolationSystem>();
		if (InterpolationOrder == INDEX_NONE) return;

		auto RequireBefore = [this, InterpolationOrder](int32 PrerequisiteOrder, const TCHAR* Name)
		{
			if (PrerequisiteOrder == INDEX_NONE || PrerequisiteOrder < InterpolationOrder) return;

			UE_LOG(LogFluxPrime, Error,
				TEXT("System order: %s (index %d) must run before FFluxPrimeVisualInterpolationSystem (index %d). ")
				TEXT("Interpolation writes the simulation position buffer, so this order changes gameplay. ")
				TEXT("See Docs/DECISIONS/REF-032-visual-interpolation.md."),
				Name, PrerequisiteOrder, InterpolationOrder);
		};

		RequireBefore(GetSystemOrder<FFluxPrimeMovementSystem>(), TEXT("FFluxPrimeMovementSystem"));
		RequireBefore(GetSystemOrder<FFluxPrimeGroundHeightSystem>(), TEXT("FFluxPrimeGroundHeightSystem"));
		RequireBefore(GetSystemOrder<FFluxPrimeRaycastSystem>(), TEXT("FFluxPrimeRaycastSystem"));
		RequireBefore(GetSystemOrder<FFluxPrimeCrowdsTargetSystem>(), TEXT("FFluxPrimeCrowdsTargetSystem"));
		RequireBefore(GetSystemOrder<FFluxPrimeCrowdsSnapshotSystem>(), TEXT("FFluxPrimeCrowdsSnapshotSystem"));

		const int32 RenderOrder = GetSystemOrder<FFluxPrimeRenderSystem>();
		if (RenderOrder != INDEX_NONE && RenderOrder < InterpolationOrder)
		{
			UE_LOG(LogFluxPrime, Error,
				TEXT("System order: FFluxPrimeRenderSystem (index %d) must run after FFluxPrimeVisualInterpolationSystem (index %d). ")
				TEXT("Otherwise rendering is one frame behind the interpolated position."),
				RenderOrder, InterpolationOrder);
		}
	}
	
	void InitializeSystems(FFluxPrimeCrowdsSystemsModuleContext context)
	{
		IsAllDataValid = false;
		StartInitializedSystem(0);
		SystemFragmentsIndex.Reset();
		if (!SystemsConfiguration)
		{
			UE_LOG(LogFluxPrime, Error, TEXT("Crowds systems module cannot initialize: SystemsConfiguration is not set."));
			return;
		}

		if (!context.resolvedIdentities || !context.entityCatalog || !context.resolvedAnimationData ||
			!context.dataStores ||
			context.resolvedIdentities->Num() != context.entityCatalog->Num() ||
			context.resolvedAnimationData->Num() != context.entityCatalog->Num() ||
			context.dataStores->Num() != context.entityCatalog->Num())
		{
			UE_LOG(LogFluxPrime, Error,
				TEXT("Crowds systems module cannot initialize: resolved identities (%d), animations (%d) or stores (%d) ")
				TEXT("do not match the catalog (%d)."),
				context.resolvedIdentities ? context.resolvedIdentities->Num() : 0,
				context.resolvedAnimationData ? context.resolvedAnimationData->Num() : 0,
				context.dataStores ? context.dataStores->Num() : 0,
				context.entityCatalog ? context.entityCatalog->Num() : 0);
			return;
		}
		
		SystemFragments = SystemsConfiguration->SystemFragments;
		
		SystemFragmentsIndex.Reset();
		StartInitializedSystem(SystemFragments.Num());
		
		for (int i = 0; i < SystemFragments.Num(); ++i)
		{
			FInstancedStruct& fragment = SystemFragments[i];
			// Server-side consumers share the asset-owned orientation for this module's lifetime.
			// Interpolation does not: it uses the travel yaw replicated with each row.
			if (auto* Movement = fragment.GetMutablePtr<FFluxPrimeMovementSystem>())
				Movement->MeshOrientation = &SystemsConfiguration->MeshOrientation;
			if (auto* Ability = fragment.GetMutablePtr<FFluxPrimeCrowdsAbilitySystem>())
				Ability->MeshOrientation = &SystemsConfiguration->MeshOrientation;
			
			if (auto* pairSystem = fragment.GetPtr<FFluxPrimeCrowdsAbilitySystem>())
			{
				if (!CanRunInCurrentAuthority(pairSystem, context.hasAuthority)) continue;
				
				const int32 executorIndex = RegisterSystemFragment<FFluxPrimeCrowdsAbilitySystem>(fragment);
				
				TArray<float> damageMapping;
				TArray<FGameplayTag> crowdsCatalogAbilityFragmentIdentity;

				for (const TObjectPtr<UFluxPrimeCrowdsIdentity>& identity : *context.resolvedIdentities)
				{
					crowdsCatalogAbilityFragmentIdentity.Add(identity->AbilityIdentity);
					damageMapping.Add(identity->Damage);
				}
			
				FFluxPrimeCrowdsAbilitySystemsContext tempContext;
				tempContext.world = context.world;
				tempContext.catalogAbilityFragmentIdentity = &crowdsCatalogAbilityFragmentIdentity;
				tempContext.dataStores = context.dataStores;
				tempContext.damageMapping = damageMapping;
				
				FSystemExecutor& Executor = GetSystemExecutor(executorIndex);
				FFluxPrimeCrowdsAbilitySystem& system = Executor.Data->GetMutable<FFluxPrimeCrowdsAbilitySystem>();
				system.Initialized(tempContext);
			}
			
			if (auto* pairSystem = fragment.GetPtr<FFluxPrimeHealthSystem>())
			{
				if (!CanRunInCurrentAuthority(pairSystem, context.hasAuthority)) continue;
				
				const int32 executorIndex = RegisterSystemFragment<FFluxPrimeHealthSystem>(fragment);
				
				FSystemExecutor& Executor = GetSystemExecutor(executorIndex);
				FFluxPrimeHealthSystem& system = Executor.Data->GetMutable<FFluxPrimeHealthSystem>();
				system.Initialized(*context.dataStores);
			}
			
			if (auto* pairSystem = fragment.GetPtr<FFluxPrimeBoidsSystem>())
			{
				if (!CanRunInCurrentAuthority(pairSystem, context.hasAuthority)) continue;
				
				const int32 executorIndex = RegisterSystemFragment<FFluxPrimeBoidsSystem>(fragment);
				
				FSystemExecutor& Executor = GetSystemExecutor(executorIndex);
				FFluxPrimeBoidsSystem& system = Executor.Data->GetMutable<FFluxPrimeBoidsSystem>();
				system.Initialized(*context.dataStores);
			}
			
			if (auto* pairSystem = fragment.GetPtr<FFluxPrimeAnimationSystem>())
			{
				if (!CanRunInCurrentAuthority(pairSystem, context.hasAuthority)) continue;
				
				const int32 executorIndex = RegisterSystemFragment<FFluxPrimeAnimationSystem>(fragment);
				
				FFluxPrimeAnimationSystemsContext tempContext;
				tempContext.hasAuthority = context.hasAuthority;
				tempContext.networked = context.world->GetNetMode() != NM_Standalone;
				tempContext.replicatedPlayback = tempContext.networked
					&& (!context.hasAuthority || context.onOutboundPayload)
					&& HasPlaybackOrder(true) && HasPlaybackOrder(false);
				tempContext.sessionSeed = context.world->GetUniqueID();
				// Inspect both roles before registration order or authority filtering hides a handler.
				for (const auto& Configured : SystemsConfiguration->SystemFragments)
				{
					if (const auto* Notify = Configured.GetPtr<FFluxPrimeCrowdsAnimationNotifySystem>())
					{
						Notify->GetConfigurationFacts(tempContext.notifyFacts);
					}
				}
				tempContext.world = context.world;
				tempContext.componentsISMC = context.world->GetNetMode() == NM_DedicatedServer ? nullptr : context.crowdsComponents;
				tempContext.resolvedAnimationData = context.resolvedAnimationData;
				tempContext.getStateID = context.getStateID;
				tempContext.getNotifyID = context.getNotifyID;
				tempContext.globalStateCount = context.globalStateCount;
				tempContext.dataStores = context.dataStores;
				
				FSystemExecutor& Executor = GetSystemExecutor(executorIndex);
				FFluxPrimeAnimationSystem& system = Executor.Data->GetMutable<FFluxPrimeAnimationSystem>();
				system.Initialized(tempContext);
			}
			
			if (auto* pairSystem = fragment.GetPtr<FFluxPrimeCrowdsAnimationNotifySystem>())
			{
				if (!CanRunInCurrentAuthority(pairSystem, context.hasAuthority)) continue;
				
				const int32 executorIndex = RegisterSystemFragment<FFluxPrimeCrowdsAnimationNotifySystem>(fragment);
				
				FFluxPrimeAnimationNotifySystemsContext tempContext;
				tempContext.world = context.world;
				tempContext.hasAuthority = context.hasAuthority;
				tempContext.getNotifyID = context.getNotifyID;
				tempContext.dataStores = context.dataStores;
				tempContext.OnDeathVFX = context.OnDeathVFX;
				
				FSystemExecutor& Executor = GetSystemExecutor(executorIndex);
				FFluxPrimeCrowdsAnimationNotifySystem& system = Executor.Data->GetMutable<FFluxPrimeCrowdsAnimationNotifySystem>();
				system.Initialized(tempContext);
			}
			
			if (auto* pairSystem = fragment.GetPtr<FFluxPrimeCrowdsCompactSystem>())
			{
				if (!CanRunInCurrentAuthority(pairSystem, context.hasAuthority)) continue;
				
				const int32 executorIndex = RegisterSystemFragment<FFluxPrimeCrowdsCompactSystem>(fragment);
				
				FSystemExecutor& Executor = GetSystemExecutor(executorIndex);
				FFluxPrimeCrowdsCompactSystem& system = Executor.Data->GetMutable<FFluxPrimeCrowdsCompactSystem>();
				system.Initialized(*context.dataStores);
				system.OnRowRemoved = context.OnRowRemoved;
			}
			
			if (auto* pairSystem = fragment.GetPtr<FFluxPrimeGroundHeightSystem>())
			{
				if (!CanRunInCurrentAuthority(pairSystem, context.hasAuthority)) continue;
				
				const int32 executorIndex = RegisterSystemFragment<FFluxPrimeGroundHeightSystem>(fragment);
				
				FFluxPrimeGroundHeightSystemsContext tempContext;
				tempContext.world = context.world;
				tempContext.dataStores = context.dataStores;
				
				FSystemExecutor& Executor = GetSystemExecutor(executorIndex);
				FFluxPrimeGroundHeightSystem& system = Executor.Data->GetMutable<FFluxPrimeGroundHeightSystem>();
				system.Initialized(tempContext);
			}
			
			if (auto* pairSystem = fragment.GetPtr<FFluxPrimeMovementSystem>())
	        {
				if (!CanRunInCurrentAuthority(pairSystem, context.hasAuthority)) continue;
				
	            const int32 executorIndex = RegisterSystemFragment<FFluxPrimeMovementSystem>(fragment);
				
				FSystemExecutor& Executor = GetSystemExecutor(executorIndex);
				FFluxPrimeMovementSystem& system = Executor.Data->GetMutable<FFluxPrimeMovementSystem>();
				system.Initialized(*context.dataStores);
	        }
			
			if (auto* pairSystem = fragment.GetPtr<FFluxPrimeNavigationSystem>())
			{
				if (!CanRunInCurrentAuthority(pairSystem, context.hasAuthority)) continue;
				
				const int32 executorIndex = RegisterSystemFragment<FFluxPrimeNavigationSystem>(fragment);
				
				FFluxPrimeNavigationSystemsContext tempContext;
				tempContext.world = context.world;
				tempContext.dataStores = context.dataStores;
	            
				FSystemExecutor& Executor = GetSystemExecutor(executorIndex);
				FFluxPrimeNavigationSystem& system = Executor.Data->GetMutable<FFluxPrimeNavigationSystem>();
				system.Initialized(tempContext);
			}
			
			if (auto* pairSystem = fragment.GetPtr<FFluxPrimeRenderSystem>())
			{
				if (!CanRunInCurrentAuthority(pairSystem, context.hasAuthority)) continue;
				
				const int32 executorIndex = RegisterSystemFragment<FFluxPrimeRenderSystem>(fragment);
	            
				TArray<uint16> catalogTotal;

				for (auto& pair : *context.entityCatalog)
				{
					catalogTotal.Add(pair.TotalEntityOnPool);
				}
			
				FFluxPrimeRenderSystemsContext tempContext;
				tempContext.componentsISMC = context.crowdsComponents;
				tempContext.catalogTotal = &catalogTotal;
				tempContext.dataStores = context.dataStores;
	            
				FSystemExecutor& Executor = GetSystemExecutor(executorIndex);
				FFluxPrimeRenderSystem& system = Executor.Data->GetMutable<FFluxPrimeRenderSystem>();
				system.Initialized(tempContext);
			}
			
			if (auto* pairSystem = fragment.GetPtr<FFluxPrimeCrowdsStateMachineSystem>())
			{
				if (!CanRunInCurrentAuthority(pairSystem, context.hasAuthority)) continue;
				
				const int32 executorIndex = RegisterSystemFragment<FFluxPrimeCrowdsStateMachineSystem>(fragment);
				
				FFluxPrimeCrowdsStateMachineSystemContext tempContext;
				tempContext.getStateID = context.getStateID;
				tempContext.globalStateCount = context.globalStateCount;
				tempContext.entityCatalog = context.entityCatalog;
				tempContext.dataStores = context.dataStores;
				tempContext.meshOrientation = &SystemsConfiguration->MeshOrientation;
				
				FSystemExecutor& Executor = GetSystemExecutor(executorIndex);
				FFluxPrimeCrowdsStateMachineSystem& system = Executor.Data->GetMutable<FFluxPrimeCrowdsStateMachineSystem>();
				system.Initialized(tempContext);
			}
			
			if (auto* pairSystem = fragment.GetPtr<FFluxPrimeCrowdsTargetSystem>())
			{
				if (!CanRunInCurrentAuthority(pairSystem, context.hasAuthority)) continue;
				
				const int32 executorIndex = RegisterSystemFragment<FFluxPrimeCrowdsTargetSystem>(fragment);
				
				TArray<float> aggroDistance;

				for (const TObjectPtr<UFluxPrimeCrowdsIdentity>& identity : *context.resolvedIdentities)
				{
					aggroDistance.Add(identity->AggroDistance);
				}
			
				FFluxPrimeCrowdsTargetSystemsContext tempContext;
				tempContext.targetCatalogs = context.crowdsTarget;
				tempContext.aggroDistance = &aggroDistance;
				tempContext.dataStores = context.dataStores;
				
				FSystemExecutor& Executor = GetSystemExecutor(executorIndex);
				FFluxPrimeCrowdsTargetSystem& system = Executor.Data->GetMutable<FFluxPrimeCrowdsTargetSystem>();
				system.Initialized(tempContext);
			}
			
			if (auto* pairSystem = fragment.GetPtr<FFluxPrimeVisualInterpolationSystem>())
			{
				if (!CanRunInCurrentAuthority(pairSystem, context.hasAuthority)) continue;
				
				const int32 executorIndex = RegisterSystemFragment<FFluxPrimeVisualInterpolationSystem>(fragment);
				
				FSystemExecutor& Executor = GetSystemExecutor(executorIndex);
				FFluxPrimeVisualInterpolationSystem& system = Executor.Data->GetMutable<FFluxPrimeVisualInterpolationSystem>();
				system.Initialized(*context.dataStores, context.world);
			}
			
			if (auto* pairSystem = fragment.GetPtr<FFluxPrimeCrowdsSnapshotSystem>())
			{
				if (!CanRunInCurrentAuthority(pairSystem, context.hasAuthority)) continue;
				
				const int32 executorIndex = RegisterSystemFragment<FFluxPrimeCrowdsSnapshotSystem>(fragment);
				
				FFluxPrimeSnapshotSystemContext tempContext;
				tempContext.dataStores = context.dataStores;
				tempContext.world = context.world;
				tempContext.hasAuthority = context.hasAuthority;
				tempContext.onOutboundPayload = context.onOutboundPayload;
				tempContext.ResetClientReaction = context.ResetClientReaction;
				
				FSystemExecutor& Executor = GetSystemExecutor(executorIndex);
				FFluxPrimeCrowdsSnapshotSystem& system = Executor.Data->GetMutable<FFluxPrimeCrowdsSnapshotSystem>();
				system.Initialized(tempContext);
			}
			
			if (auto* pairSystem = fragment.GetPtr<FFluxPrimeRaycastSystem>())
			{
				if (!CanRunInCurrentAuthority(pairSystem, context.hasAuthority)) continue;
				
				const int32 executorIndex = RegisterSystemFragment<FFluxPrimeRaycastSystem>(fragment);
				
				FSystemExecutor& Executor = GetSystemExecutor(executorIndex);
				FFluxPrimeRaycastSystem& system = Executor.Data->GetMutable<FFluxPrimeRaycastSystem>();
				system.Initialized(*context.dataStores);
			}
			
			if (auto* pairSystem = fragment.GetPtr<FFluxPrimeCrowdsKnockbackSystem>())
			{
				if (!CanRunInCurrentAuthority(pairSystem, context.hasAuthority)) continue;

				const int32 executorIndex = RegisterSystemFragment<FFluxPrimeCrowdsKnockbackSystem>(fragment);

				FSystemExecutor& Executor = GetSystemExecutor(executorIndex);
				FFluxPrimeCrowdsKnockbackSystem& system = Executor.Data->GetMutable<FFluxPrimeCrowdsKnockbackSystem>();
				system.Initialized(*context.dataStores);
			}

			if (auto* pairSystem = fragment.GetPtr<FFluxPrimeCrowdsKillEventSystem>())
			{
				if (!CanRunInCurrentAuthority(pairSystem, context.hasAuthority)) continue;
				
				const int32 executorIndex = RegisterSystemFragment<FFluxPrimeCrowdsKillEventSystem>(fragment);
				
				FSystemExecutor& Executor = GetSystemExecutor(executorIndex);
				FFluxPrimeCrowdsKillEventSystem& system = Executor.Data->GetMutable<FFluxPrimeCrowdsKillEventSystem>();
				system.Initialized(*context.dataStores);
			}
		}
		
		if (auto* Snapshot = GetSystem<FFluxPrimeCrowdsSnapshotSystem>())
		{
			if (const auto* Interpolation = GetSystem<FFluxPrimeVisualInterpolationSystem>())
			{
				Snapshot->SetInterpolationSampleGap(Interpolation->MaxSampleGap);
			}
		}

		// Duplicate animation fragments share the same ISM buffer; relocate it once per move.
		FFluxPrimeAnimationSystem* Animation = GetSystem<FFluxPrimeAnimationSystem>();
		if (Animation && Animation->IsAllDataValid && Animation->UsesReplicatedPlayback())
		{
			// Bind only after both fragments have initialized. A bad playback profile must
			// leave the transform snapshot path usable.
			auto* Snapshot = GetSystem<FFluxPrimeCrowdsSnapshotSystem>();
			TArray<FFluxPrimeCrowdsAnimationNotifySystem*> Dispatchers;
			GetSystems(Dispatchers);
			const bool bHandlersValid = !Dispatchers.ContainsByPredicate([Animation](const auto* Dispatcher)
			{
				return !Dispatcher->HasValidExecutors(Animation->GetNotifyRequestIDs());
			});
			if (!bHandlersValid || !Snapshot || !Snapshot->BindPlayback(*Animation, *context.dataStores))
			{
				Animation->IsAllDataValid = false;
				UE_LOG(LogFluxPrime, Error, TEXT("Animation requires replicated gameplay playback. Check notify handlers and matching snapshot and playback bindings."));
			}
		}
		TArray<FFluxPrimeCrowdsCompactSystem*> CompactSystems;
		GetSystems(CompactSystems);
		for (FFluxPrimeCrowdsCompactSystem* Compact : CompactSystems)
		{
			if (Animation)
			{
				Compact->RelocatePresentation = Animation->CreatePresentationRelocator(nullptr, context.markCustomDataDirty);
			}
			else if (context.markCustomDataDirty && context.world->GetNetMode() != NM_DedicatedServer)
			{
				Compact->RelocatePresentation = FFluxPrimeAnimationSystem::CreatePresentationRelocator(
					context.crowdsComponents, MakeShared<FFluxPrimePresentationRelocatorStats>(), context.markCustomDataDirty);
			}
			else
			{
				Compact->RelocatePresentation.Reset();
			}
		}

		BindSharedPreMovementSpatialGrid();
		ValidateSystemOrder();

		IsAllDataValid = true;
		EndInitializedSystem();
	}

private:
	/** Inspect both role projections of the asset without reordering any executors. */
	bool HasPlaybackOrder(bool bServer) const
	{
		int32 Animations = 0;
		int32 Snapshots = 0;
		int32 LastKey = INDEX_NONE;
		bool bNeedsAbility = false;
		bool bHasAbility = false;
		for (const auto& Fragment : SystemsConfiguration->SystemFragments)
		{
			const auto* System = Fragment.GetPtr<FFluxPrimeBaseSystem>();
			if (!System || !(bServer ? System->AvailableOnLocalServer : System->AvailableOnLocalClient)) continue;
			using EOrder = EFluxPrimeOrderClass;
			const EOrder Order = Fragment.GetPtr<FFluxPrimeCrowdsCompactSystem>() ? EOrder::Compact : System->GetOrderClass();
			switch (Order)
			{
			case EOrder::Animation:
				if (const auto* Config = Fragment.GetPtr<FFluxPrimeAnimationSystem>(); !Config || !Config->HasPlaybackBindings()) return false;
				++Animations;
				break;
			case EOrder::Snapshot:
				if (!Fragment.GetPtr<FFluxPrimeCrowdsSnapshotSystem>()) return false;
				++Snapshots;
				break;
			case EOrder::Ability: bHasAbility = true; break;
			case EOrder::Notify:
				if (const auto* Notify = Fragment.GetPtr<FFluxPrimeCrowdsAnimationNotifySystem>(); bServer && Notify)
				{
					bNeedsAbility |= Notify->GetNotifyFragments().ContainsByPredicate([](const FInstancedStruct& Handler)
					{
						return Handler.GetPtr<FFluxPrimeCrowdsNotifyAbility>() != nullptr;
					});
				}
				break;
			case EOrder::StateMachine:
			case EOrder::Compact:
			case EOrder::Interpolation:
			case EOrder::Render:
				break;
			default: continue;
			}
			const int32 Key = FluxPrimeCapabilities::GetOrderClassSortKey(Order);
			if (Key < LastKey) return false;
			LastKey = Key;
		}
		return Animations == 1 && Snapshots == 1 && (!bNeedsAbility || bHasAbility);
	}

	template <typename T>
	bool CanRunInCurrentAuthority(const T* SystemConfig, bool bIsAuthority)
	{
		if (!SystemConfig) return false;
		return (bIsAuthority && SystemConfig->AvailableOnLocalServer) ||
			   (!bIsAuthority && SystemConfig->AvailableOnLocalClient);
	}

	template<typename T>
	int32 RegisterSystemFragment(FInstancedStruct& fragment)
	{
		const int32 executorIndex = RegisterSystem<T>(fragment);
		SystemFragmentsIndex.FindOrAdd(T::StaticStruct()).Add(executorIndex);
		return executorIndex;
	}

	static FFluxPrimeSpatialGridSystem* FindSpatialGridProperty(const UScriptStruct* SystemStruct, void* SystemInstance)
	{
		if (!SystemStruct || !SystemInstance) return nullptr;
		FStructProperty* GridProperty = FindFProperty<FStructProperty>(SystemStruct, TEXT("SpatialGridSystem"));
		if (!GridProperty || GridProperty->Struct != FFluxPrimeSpatialGridSystem::StaticStruct())
		{
			return nullptr;
		}
		return GridProperty->ContainerPtrToValuePtr<FFluxPrimeSpatialGridSystem>(SystemInstance);
	}

	/**
	 * Shares one pre-Movement spatial grid between Navigation and Boids when Navigation runs before
	 * Boids and both run before Movement (and VisualInterpolation), with identical grid config.
	 * Resolved once at init via reflection so Navigation/Boids headers stay untouched and tick cost is zero.
	 */
	void BindSharedPreMovementSpatialGrid()
	{
		const int32 FirstMovementOrder = GetSystemOrder<FFluxPrimeMovementSystem>();
		if (FirstMovementOrder == INDEX_NONE) return;

		const int32 FirstInterpolationOrder = GetSystemOrder<FFluxPrimeVisualInterpolationSystem>();
		const int32 PreMovementCutoff = (FirstInterpolationOrder != INDEX_NONE)
			? FMath::Min(FirstMovementOrder, FirstInterpolationOrder)
			: FirstMovementOrder;

		const TArray<int32>* NavigationOrders = SystemFragmentsIndex.Find(FFluxPrimeNavigationSystem::StaticStruct());
		const TArray<int32>* BoidsOrders = SystemFragmentsIndex.Find(FFluxPrimeBoidsSystem::StaticStruct());
		if (!NavigationOrders || NavigationOrders->IsEmpty() || !BoidsOrders || BoidsOrders->IsEmpty())
		{
			return;
		}

		TMap<int32, TSharedPtr<FFluxPrimeSharedSpatialGridState>> NavSharedStates;

		for (const int32 BoidsOrder : *BoidsOrders)
		{
			if (BoidsOrder >= PreMovementCutoff) continue;

			int32 PrecedingNavOrder = INDEX_NONE;
			for (const int32 NavOrder : *NavigationOrders)
			{
				if (NavOrder < BoidsOrder)
				{
					PrecedingNavOrder = NavOrder;
				}
				else
				{
					break;
				}
			}

			if (PrecedingNavOrder == INDEX_NONE) continue;

			FFluxPrimeNavigationSystem* Navigation = GetSystemExecutor(PrecedingNavOrder).Data->GetMutablePtr<FFluxPrimeNavigationSystem>();
			FFluxPrimeBoidsSystem* Boids = GetSystemExecutor(BoidsOrder).Data->GetMutablePtr<FFluxPrimeBoidsSystem>();
			if (!Navigation || !Boids || !Navigation->IsAllDataValid || !Boids->IsAllDataValid) continue;

			FFluxPrimeSpatialGridSystem* NavGrid = FindSpatialGridProperty(FFluxPrimeNavigationSystem::StaticStruct(), Navigation);
			FFluxPrimeSpatialGridSystem* BoidsGrid = FindSpatialGridProperty(FFluxPrimeBoidsSystem::StaticStruct(), Boids);
			if (!NavGrid || !BoidsGrid || !NavGrid->IsDataValid() || !BoidsGrid->IsDataValid()) continue;

			if (!NavGrid->HasMatchingConfig(*BoidsGrid)) continue;

			TSharedPtr<FFluxPrimeSharedSpatialGridState>& SharedState = NavSharedStates.FindOrAdd(PrecedingNavOrder);
			if (!SharedState.IsValid())
			{
				SharedState = MakeShared<FFluxPrimeSharedSpatialGridState>();
				NavGrid->BindSharedGrid(SharedState, true);
			}

			BoidsGrid->BindSharedGrid(SharedState, false);
		}
	}

	UPROPERTY(EditAnywhere, meta = (BaseStruct="FluxPrimeBaseSystem", ExcludeBaseStruct, AllowPrivateAccess = true))
	TObjectPtr<UFluxPrimeSystemsConfiguration> SystemsConfiguration;

	UPROPERTY()
	TArray<FInstancedStruct> SystemFragments;

	/** Executor indices per system type, in registration (asset) order. Duplicate types are supported. */
	TMap<const UScriptStruct*, TArray<int32>> SystemFragmentsIndex;
};
