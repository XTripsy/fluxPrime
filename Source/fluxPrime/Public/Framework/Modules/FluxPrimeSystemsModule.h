#pragma once

#include "CoreMinimal.h"
#include "fluxPrime.h"
#include "Framework/Capabilities/FluxPrimeCapabilities.h"
#include "Framework/Configurations/FluxPrimeSystemsConfiguration.h"
#include "Framework/Core/FluxPrimeBaseModule.h"
#include "Framework/Systems/FluxPrimeBaseSystem.h"
#include "Framework/Systems/FluxPrimeSnapshotSystem.h"
#include "Framework/Systems/FluxPrimeSystemInitContext.h"
#include "Generics/Systems/Animation/FluxPrimeAnimationSystem.h"
#include "Generics/Systems/FluxPrimeBoidsSystem.h"
#include "Generics/Systems/FluxPrimeGroundHeightSystem.h"
#include "Generics/Systems/FluxPrimeHealthSystem.h"
#include "Generics/Systems/FluxPrimeMovementSystem.h"
#include "Generics/Systems/FluxPrimeRaycastSystem.h"
#include "Generics/Systems/FluxPrimeRenderSystem.h"
#include "Generics/Systems/FluxPrimeSpatialGridSystem.h"
#include "Generics/Systems/FluxPrimeVisualInterpolationSystem.h"
#include "Generics/Systems/Navigation/FluxPrimeNavigationSystem.h"
#include "UObject/UnrealType.h"
#include "FluxPrimeSystemsModule.generated.h"

/**
 * Domain-agnostic systems module that adapts shipped core generic systems and
 * polymorphically initializes/executes any Tier-2 custom FFluxPrimeBaseSystem USTRUCT.
 */
USTRUCT(BlueprintType)
struct FLUXPRIME_API FFluxPrimeSystemsModule : public FFluxPrimeBaseModule
{
	GENERATED_BODY()

public:
	virtual FName GetDomainName() const override { return NAME_None; }

	virtual EFluxPrimeModuleRole GetModuleRole() const override { return EFluxPrimeModuleRole::Systems; }

	virtual const UFluxPrimeSystemsConfiguration* GetSystemsConfiguration() const override { return SystemsConfiguration; }

	void SetSystemsConfiguration(UFluxPrimeSystemsConfiguration* InConfiguration)
	{
		SystemsConfiguration = InConfiguration;
	}

	/**
	 * Returns the first registered instance matching T (exact or derived) in asset order.
	 * Duplicate fragments of the same system type are supported; use GetSystems<T>() for all.
	 */
	template<typename T>
	T* GetSystem()
	{
		for (int32 ExecutorIndex = 0; ExecutorIndex < RegisteredSystemFragments.Num(); ++ExecutorIndex)
		{
			FSystemExecutor& Executor = GetSystemExecutor(ExecutorIndex);
			if (Executor.Data)
			{
				if (T* System = Executor.Data->GetMutablePtr<T>())
				{
					return System;
				}
			}
		}

		return nullptr;
	}

	/** Returns every registered instance matching T (exact or derived) in asset order. */
	template<typename T>
	void GetSystems(TArray<T*>& OutSystems)
	{
		OutSystems.Reset();

		for (int32 ExecutorIndex = 0; ExecutorIndex < RegisteredSystemFragments.Num(); ++ExecutorIndex)
		{
			FSystemExecutor& Executor = GetSystemExecutor(ExecutorIndex);
			if (Executor.Data)
			{
				if (T* System = Executor.Data->GetMutablePtr<T>())
				{
					OutSystems.Add(System);
				}
			}
		}
	}

	/** Registration order of the first instance matching T (exact or derived), or INDEX_NONE when inactive. */
	template<typename T>
	int32 GetSystemOrder() const
	{
		for (int32 ExecutorIndex = 0; ExecutorIndex < RegisteredSystemFragments.Num(); ++ExecutorIndex)
		{
			const FInstancedStruct* Fragment = RegisteredSystemFragments[ExecutorIndex];
			if (Fragment && Fragment->GetPtr<T>())
			{
				return ExecutorIndex;
			}
		}

		return INDEX_NONE;
	}

	/** Number of systems currently registered and scheduled to execute. */
	int32 GetRegisteredSystemCount() const { return RegisteredSystemFragments.Num(); }

	/** Number of registered child systems whose IsAllDataValid was false on the last InitializeSystems call. */
	int32 GetFailedSystemInitCount() const { return FailedSystemInitCount; }

	/** True when at least one registered child system failed initialization on the last InitializeSystems call. */
	bool HasFailedSystemInit() const { return FailedSystemInitCount > 0; }

	/** Number of EFluxPrimeOrderClass violations detected on the last ValidateSystemOrder / InitializeSystems call. */
	int32 GetOrderViolationCount() const { return OrderViolationCount; }

	/** True when at least one EFluxPrimeOrderClass violation was detected on the last validation pass. */
	bool HasOrderViolations() const { return OrderViolationCount > 0; }

	/**
	 * Validates registered system order strictly via EFluxPrimeOrderClass without mutating
	 * authored SystemFragments order. Returns true when no order violations are detected.
	 */
	bool ValidateSystemOrder() const
	{
		int32 ViolationCount = 0;

		TArray<int32> SnapshotIndices;
		TArray<int32> InterpolationIndices;
		TArray<int32> RenderIndices;

		for (int32 ExecutorIndex = 0; ExecutorIndex < RegisteredSystemFragments.Num(); ++ExecutorIndex)
		{
			const FInstancedStruct* Fragment = RegisteredSystemFragments[ExecutorIndex];
			const FFluxPrimeBaseSystem* BaseSystem = Fragment ? Fragment->GetPtr<FFluxPrimeBaseSystem>() : nullptr;
			if (!BaseSystem)
			{
				continue;
			}

			switch (BaseSystem->GetOrderClass())
			{
			case EFluxPrimeOrderClass::Snapshot:
				SnapshotIndices.Add(ExecutorIndex);
				break;
			case EFluxPrimeOrderClass::Interpolation:
				InterpolationIndices.Add(ExecutorIndex);
				break;
			case EFluxPrimeOrderClass::Render:
				RenderIndices.Add(ExecutorIndex);
				break;
			default:
				break;
			}
		}

		for (const int32 SnapshotOrder : SnapshotIndices)
		{
			const FString SnapshotName = GetFragmentDisplayName(RegisteredSystemFragments[SnapshotOrder], TEXT("FFluxPrimeSnapshotSystem"));
			for (int32 ExecutorIndex = SnapshotOrder + 1; ExecutorIndex < RegisteredSystemFragments.Num(); ++ExecutorIndex)
			{
				const FInstancedStruct* Fragment = RegisteredSystemFragments[ExecutorIndex];
				const FFluxPrimeBaseSystem* BaseSystem = Fragment ? Fragment->GetPtr<FFluxPrimeBaseSystem>() : nullptr;
				if (!BaseSystem)
				{
					continue;
				}

				if (FluxPrimeCapabilities::MustRunBeforeSnapshot(BaseSystem->GetOrderClass()))
				{
					++ViolationCount;
					const FString SystemName = GetFragmentDisplayName(Fragment, TEXT("UnknownSystem"));
					UE_LOG(LogFluxPrime, Error,
						TEXT("System order: %s (index %d) must run before %s (index %d). ")
						TEXT("Snapshot captures authoritative simulation state."),
						*SystemName, ExecutorIndex, *SnapshotName, SnapshotOrder);
				}
			}
		}

		for (const int32 InterpolationOrder : InterpolationIndices)
		{
			const FString InterpName = GetFragmentDisplayName(RegisteredSystemFragments[InterpolationOrder], TEXT("FFluxPrimeVisualInterpolationSystem"));
			for (int32 ExecutorIndex = 0; ExecutorIndex < RegisteredSystemFragments.Num(); ++ExecutorIndex)
			{
				if (ExecutorIndex == InterpolationOrder)
				{
					continue;
				}

				const FInstancedStruct* Fragment = RegisteredSystemFragments[ExecutorIndex];
				const FFluxPrimeBaseSystem* BaseSystem = Fragment ? Fragment->GetPtr<FFluxPrimeBaseSystem>() : nullptr;
				if (!BaseSystem)
				{
					continue;
				}

				const EFluxPrimeOrderClass OrderClass = BaseSystem->GetOrderClass();
				const FString SystemName = GetFragmentDisplayName(Fragment, TEXT("UnknownSystem"));

				if (FluxPrimeCapabilities::MustRunBeforeInterpolation(OrderClass))
				{
					if (ExecutorIndex > InterpolationOrder)
					{
						++ViolationCount;
						UE_LOG(LogFluxPrime, Error,
							TEXT("System order: %s (index %d) must run before %s (index %d). ")
							TEXT("Interpolation writes the simulation position buffer, so this order changes gameplay. ")
							TEXT("See Docs/DECISIONS/REF-032-visual-interpolation.md."),
							*SystemName, ExecutorIndex, *InterpName, InterpolationOrder);
					}
				}
				else if (OrderClass == EFluxPrimeOrderClass::Render && ExecutorIndex < InterpolationOrder)
				{
					++ViolationCount;
					UE_LOG(LogFluxPrime, Error,
						TEXT("System order: %s (index %d) must run after %s (index %d). ")
						TEXT("Otherwise rendering is one frame behind the interpolated position."),
						*SystemName, ExecutorIndex, *InterpName, InterpolationOrder);
				}
			}
		}

		for (const int32 RenderOrder : RenderIndices)
		{
			const FString RenderName = GetFragmentDisplayName(RegisteredSystemFragments[RenderOrder], TEXT("FFluxPrimeRenderSystem"));
			for (int32 ExecutorIndex = RenderOrder + 1; ExecutorIndex < RegisteredSystemFragments.Num(); ++ExecutorIndex)
			{
				const FInstancedStruct* Fragment = RegisteredSystemFragments[ExecutorIndex];
				const FFluxPrimeBaseSystem* BaseSystem = Fragment ? Fragment->GetPtr<FFluxPrimeBaseSystem>() : nullptr;
				if (!BaseSystem)
				{
					continue;
				}

				const EFluxPrimeOrderClass OrderClass = BaseSystem->GetOrderClass();
				if (FluxPrimeCapabilities::MustRunBeforeSnapshot(OrderClass) || OrderClass == EFluxPrimeOrderClass::Snapshot)
				{
					++ViolationCount;
					const FString SystemName = GetFragmentDisplayName(Fragment, TEXT("UnknownSystem"));
					UE_LOG(LogFluxPrime, Error,
						TEXT("System order: %s (index %d) must run after %s (index %d). ")
						TEXT("Render must execute after simulation and snapshot systems."),
						*RenderName, RenderOrder, *SystemName, ExecutorIndex);
				}
			}
		}

		OrderViolationCount = ViolationCount;
		return ViolationCount == 0;
	}

	void InitializeSystems(const FFluxPrimeSystemInitContext& Context)
	{
		IsAllDataValid = false;
		FailedSystemInitCount = 0;
		OrderViolationCount = 0;
		StartInitializedSystem(0);
		SystemFragmentsIndex.Reset();
		RegisteredSystemFragments.Reset();

		if (!SystemsConfiguration)
		{
			UE_LOG(LogFluxPrime, Error, TEXT("Systems module cannot initialize: SystemsConfiguration is not set."));
			return;
		}

		if (!Context.DataStores)
		{
			UE_LOG(LogFluxPrime, Error, TEXT("Systems module cannot initialize: DataStores is null."));
			return;
		}

		const int32 StoreCount = Context.DataStores->Num();
		if (Context.EntityCatalog && Context.EntityCatalog->Num() != StoreCount)
		{
			UE_LOG(LogFluxPrime, Error,
				TEXT("Systems module cannot initialize: EntityCatalog count (%d) does not match DataStores count (%d)."),
				Context.EntityCatalog->Num(), StoreCount);
			return;
		}

		if (Context.ResolvedAnimationData && Context.ResolvedAnimationData->Num() != StoreCount)
		{
			UE_LOG(LogFluxPrime, Error,
				TEXT("Systems module cannot initialize: ResolvedAnimationData count (%d) does not match DataStores count (%d)."),
				Context.ResolvedAnimationData->Num(), StoreCount);
			return;
		}

		if (Context.Components && Context.Components->Num() != StoreCount)
		{
			UE_LOG(LogFluxPrime, Error,
				TEXT("Systems module cannot initialize: Components count (%d) does not match DataStores count (%d)."),
				Context.Components->Num(), StoreCount);
			return;
		}

		FFluxPrimeSystemInitContext EffectiveContext = Context;
		if (!EffectiveContext.MeshOrientation)
		{
			EffectiveContext.MeshOrientation = &SystemsConfiguration->MeshOrientation;
		}

		SystemFragments = SystemsConfiguration->SystemFragments;
		RegisteredSystemFragments.Reserve(SystemFragments.Num());
		StartInitializedSystem(SystemFragments.Num());

		// Aggregate neutral notify role facts across configured systems before initializing AnimationSystem.
		for (const FInstancedStruct& Fragment : SystemFragments)
		{
			if (const FFluxPrimeBaseSystem* BaseSystem = Fragment.GetPtr<FFluxPrimeBaseSystem>())
			{
				FFluxPrimeSystemFacts FragmentFacts;
				BaseSystem->GetConfigurationFacts(FragmentFacts);
				EffectiveContext.NotifyFacts.GameplayNotifyTags.Append(MoveTemp(FragmentFacts.GameplayNotifyTags));
				EffectiveContext.NotifyFacts.CosmeticNotifyTags.Append(MoveTemp(FragmentFacts.CosmeticNotifyTags));
			}
		}

		for (int32 FragmentIndex = 0; FragmentIndex < SystemFragments.Num(); ++FragmentIndex)
		{
			FInstancedStruct& Fragment = SystemFragments[FragmentIndex];
			FFluxPrimeBaseSystem* BaseSystem = Fragment.GetMutablePtr<FFluxPrimeBaseSystem>();
			if (!BaseSystem)
			{
				UE_LOG(LogFluxPrime, Warning,
					TEXT("Systems module skipped fragment at index %d: struct '%s' does not derive from FFluxPrimeBaseSystem."),
					FragmentIndex,
					Fragment.GetScriptStruct() ? *Fragment.GetScriptStruct()->GetName() : TEXT("null"));
				continue;
			}

			if (!CanRunInCurrentAuthority(BaseSystem, EffectiveContext.bHasAuthority))
			{
				continue;
			}

			if (auto* Navigation = Fragment.GetMutablePtr<FFluxPrimeNavigationSystem>())
			{
				RegisterSystemFragment<FFluxPrimeNavigationSystem>(Fragment);
				if (!EffectiveContext.World)
				{
					Navigation->IsAllDataValid = false;
					UE_LOG(LogFluxPrime, Error,
						TEXT("Systems module cannot initialize FFluxPrimeNavigationSystem: World is null."));
				}
				else
				{
					UNavigationSystemV1* NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(EffectiveContext.World);
					if (!NavSys || !NavSys->GetDefaultNavDataInstance())
					{
						Navigation->IsAllDataValid = false;
						UE_LOG(LogFluxPrime, Error,
							TEXT("Systems module cannot initialize FFluxPrimeNavigationSystem: world has no active NavigationSystem or default NavData."));
					}
					else
					{
						FFluxPrimeNavigationSystemsContext NavContext;
						NavContext.world = EffectiveContext.World;
						NavContext.dataStores = EffectiveContext.DataStores;
						Navigation->Initialized(NavContext);
						Navigation->InitializeSystem(EffectiveContext);
					}
				}
			}
			else if (auto* Boids = Fragment.GetMutablePtr<FFluxPrimeBoidsSystem>())
			{
				RegisterSystemFragment<FFluxPrimeBoidsSystem>(Fragment);
				Boids->Initialized(*EffectiveContext.DataStores);
				Boids->InitializeSystem(EffectiveContext);
			}
			else if (auto* Movement = Fragment.GetMutablePtr<FFluxPrimeMovementSystem>())
			{
				RegisterSystemFragment<FFluxPrimeMovementSystem>(Fragment);
				Movement->MeshOrientation = EffectiveContext.MeshOrientation
					? EffectiveContext.MeshOrientation
					: &FFluxPrimeMeshOrientationConfig::Default();
				Movement->Initialized(*EffectiveContext.DataStores);
				Movement->InitializeSystem(EffectiveContext);
			}
			else if (auto* GroundHeight = Fragment.GetMutablePtr<FFluxPrimeGroundHeightSystem>())
			{
				RegisterSystemFragment<FFluxPrimeGroundHeightSystem>(Fragment);
				if (!EffectiveContext.World)
				{
					GroundHeight->IsAllDataValid = false;
					UE_LOG(LogFluxPrime, Error,
						TEXT("Systems module cannot initialize FFluxPrimeGroundHeightSystem: World is null."));
				}
				else
				{
					FFluxPrimeGroundHeightSystemsContext GroundContext;
					GroundContext.world = EffectiveContext.World;
					GroundContext.dataStores = EffectiveContext.DataStores;
					GroundHeight->Initialized(GroundContext);
					GroundHeight->InitializeSystem(EffectiveContext);
				}
			}
			else if (auto* Health = Fragment.GetMutablePtr<FFluxPrimeHealthSystem>())
			{
				RegisterSystemFragment<FFluxPrimeHealthSystem>(Fragment);
				Health->Initialized(*EffectiveContext.DataStores);
				Health->InitializeSystem(EffectiveContext);
			}
			else if (auto* Raycast = Fragment.GetMutablePtr<FFluxPrimeRaycastSystem>())
			{
				RegisterSystemFragment<FFluxPrimeRaycastSystem>(Fragment);
				Raycast->Initialized(*EffectiveContext.DataStores);
				Raycast->InitializeSystem(EffectiveContext);
			}
			else if (auto* Animation = Fragment.GetMutablePtr<FFluxPrimeAnimationSystem>())
			{
				RegisterSystemFragment<FFluxPrimeAnimationSystem>(Fragment);
				if (!EffectiveContext.World || !EffectiveContext.Components || !EffectiveContext.ResolvedAnimationData)
				{
					Animation->IsAllDataValid = false;
					UE_LOG(LogFluxPrime, Error,
						TEXT("Systems module cannot initialize FFluxPrimeAnimationSystem: World, Components, or ResolvedAnimationData is null."));
				}
				else
				{
					FFluxPrimeAnimationSystemsContext AnimContext;
					AnimContext.world = EffectiveContext.World;
					AnimContext.componentsISMC = EffectiveContext.Components;
					AnimContext.resolvedAnimationData = EffectiveContext.ResolvedAnimationData;
					AnimContext.GlobalStateTags = EffectiveContext.GlobalStateTags;
					AnimContext.GlobalNotifyTags = EffectiveContext.GlobalNotifyTags;
					AnimContext.globalStateCount = EffectiveContext.GlobalStateTags.Num();
					AnimContext.dataStores = EffectiveContext.DataStores;
					AnimContext.hasAuthority = EffectiveContext.bHasAuthority;
					AnimContext.networked = EffectiveContext.bNetworked;
					AnimContext.replicatedPlayback = EffectiveContext.bReplicatedPlayback;
					AnimContext.sessionSeed = EffectiveContext.SessionSeed;
					AnimContext.notifyFacts = EffectiveContext.NotifyFacts;
					Animation->Initialized(AnimContext);
					Animation->InitializeSystem(EffectiveContext);
				}
			}
			else if (auto* Interpolation = Fragment.GetMutablePtr<FFluxPrimeVisualInterpolationSystem>())
			{
				RegisterSystemFragment<FFluxPrimeVisualInterpolationSystem>(Fragment);
				Interpolation->Initialized(*EffectiveContext.DataStores, EffectiveContext.World);
				Interpolation->InitializeSystem(EffectiveContext);
			}
			else if (auto* Render = Fragment.GetMutablePtr<FFluxPrimeRenderSystem>())
			{
				RegisterSystemFragment<FFluxPrimeRenderSystem>(Fragment);
				if (!EffectiveContext.Components)
				{
					Render->IsAllDataValid = false;
					UE_LOG(LogFluxPrime, Error,
						TEXT("Systems module cannot initialize FFluxPrimeRenderSystem: Components is null."));
				}
				else
				{
					TArray<uint16> CatalogTotal;
					CatalogTotal.Reserve(StoreCount);
					bool bCatalogTotalsValid = true;
					if (EffectiveContext.EntityCatalog)
					{
						for (const FFluxPrimeArchetypeEntityCatalog& Entry : *EffectiveContext.EntityCatalog)
						{
							CatalogTotal.Add(Entry.TotalEntityOnPool);
						}
					}
					else
					{
						for (const FFluxPrimeArchetypeDataStore& Store : *EffectiveContext.DataStores)
						{
							const int32 TotalCount = Store.GetTotalEntityCount();
							if (TotalCount < 0 || TotalCount > TNumericLimits<uint16>::Max())
							{
								bCatalogTotalsValid = false;
								break;
							}
							CatalogTotal.Add(static_cast<uint16>(TotalCount));
						}
					}

					if (!bCatalogTotalsValid)
					{
						Render->IsAllDataValid = false;
						UE_LOG(LogFluxPrime, Error,
							TEXT("Systems module cannot initialize FFluxPrimeRenderSystem: DataStore pool count exceeds uint16 range."));
					}
					else
					{
						FFluxPrimeRenderSystemsContext RenderContext;
						RenderContext.componentsISMC = EffectiveContext.Components;
						RenderContext.catalogTotal = &CatalogTotal;
						RenderContext.dataStores = EffectiveContext.DataStores;
						Render->Initialized(RenderContext);
						Render->InitializeSystem(EffectiveContext);
					}
				}
			}
			else if (auto* Snapshot = Fragment.GetMutablePtr<FFluxPrimeSnapshotSystem>())
			{
				if (RegisterGenericSystemFragment(Fragment) != INDEX_NONE)
				{
					FFluxPrimeSnapshotInitContext SnapshotContext;
					SnapshotContext.World = EffectiveContext.World;
					SnapshotContext.DataStores = EffectiveContext.DataStores;
					SnapshotContext.Outbound = EffectiveContext.Outbound;
					SnapshotContext.HasAuthority = EffectiveContext.bHasAuthority;
					Snapshot->Initialized(SnapshotContext);
					Snapshot->InitializeSystem(EffectiveContext);
				}
			}
			else
			{
				const int32 ExecutorIndex = RegisterGenericSystemFragment(Fragment);
				if (ExecutorIndex != INDEX_NONE)
				{
					GetSystemExecutor(ExecutorIndex).Data->GetMutable<FFluxPrimeBaseSystem>().InitializeSystem(EffectiveContext);
				}
			}
		}

		// Bind animation presentation relocation to any system that opts in (e.g., Compact systems).
		FFluxPrimeAnimationSystem* Animation = GetSystem<FFluxPrimeAnimationSystem>();
		const TFunction<void(int32, int32, int32)> Relocator = (Animation && Animation->IsAllDataValid)
			? Animation->CreatePresentationRelocator()
			: TFunction<void(int32, int32, int32)>();
		for (int32 ExecutorIndex = 0; ExecutorIndex < RegisteredSystemFragments.Num(); ++ExecutorIndex)
		{
			FSystemExecutor& Executor = GetSystemExecutor(ExecutorIndex);
			if (Executor.Data)
			{
				if (FFluxPrimeBaseSystem* System = Executor.Data->GetMutablePtr<FFluxPrimeBaseSystem>())
				{
					System->BindPresentationRelocator(Relocator);
				}
			}
		}

		BindSharedPreMovementSpatialGrid();
		ValidateSystemOrder();

		FailedSystemInitCount = 0;
		for (int32 ExecutorIndex = 0; ExecutorIndex < RegisteredSystemFragments.Num(); ++ExecutorIndex)
		{
			const FInstancedStruct* Fragment = RegisteredSystemFragments[ExecutorIndex];
			const FFluxPrimeBaseSystem* BaseSystem = Fragment ? Fragment->GetPtr<FFluxPrimeBaseSystem>() : nullptr;
			if (!BaseSystem || BaseSystem->IsAllDataValid)
			{
				continue;
			}

			++FailedSystemInitCount;
			const FString SystemName = GetFragmentDisplayName(Fragment, TEXT("UnknownSystem"));
			UE_LOG(LogFluxPrime, Warning,
				TEXT("Systems module: child system %s (executor index %d) failed initialization ")
				TEXT("(IsAllDataValid == false) and will skip execution."),
				*SystemName, ExecutorIndex);
		}

		if (FailedSystemInitCount > 0)
		{
			UE_LOG(LogFluxPrime, Warning,
				TEXT("Systems module initialized with %d of %d registered child system(s) invalid."),
				FailedSystemInitCount, RegisteredSystemFragments.Num());
		}

		IsAllDataValid = true;
		EndInitializedSystem();
	}

protected:
	template<typename T>
	int32 RegisterSystemFragment(FInstancedStruct& Fragment)
	{
		const int32 ExecutorIndex = RegisterSystem<T>(Fragment);
		RecordRegisteredFragment(Fragment, ExecutorIndex);
		return ExecutorIndex;
	}

	int32 RegisterGenericSystemFragment(FInstancedStruct& Fragment)
	{
		const int32 ExecutorIndex = RegisterSystemGeneric(Fragment);
		RecordRegisteredFragment(Fragment, ExecutorIndex);
		return ExecutorIndex;
	}

	/**
	 * Shares one pre-Movement spatial grid between Navigation and Boids when Navigation runs before
	 * Boids and both run before Movement (and VisualInterpolation), with identical grid config.
	 */
	void BindSharedPreMovementSpatialGrid()
	{
		const int32 FirstMovementOrder = GetSystemOrder<FFluxPrimeMovementSystem>();
		if (FirstMovementOrder == INDEX_NONE)
		{
			return;
		}

		const int32 FirstInterpolationOrder = GetSystemOrder<FFluxPrimeVisualInterpolationSystem>();
		const int32 PreMovementCutoff = (FirstInterpolationOrder != INDEX_NONE)
			? FMath::Min(FirstMovementOrder, FirstInterpolationOrder)
			: FirstMovementOrder;

		TArray<int32> NavigationOrders;
		TArray<int32> BoidsOrders;
		for (int32 ExecutorIndex = 0; ExecutorIndex < RegisteredSystemFragments.Num(); ++ExecutorIndex)
		{
			const FInstancedStruct* Fragment = RegisteredSystemFragments[ExecutorIndex];
			if (!Fragment)
			{
				continue;
			}
			if (Fragment->GetPtr<FFluxPrimeNavigationSystem>())
			{
				NavigationOrders.Add(ExecutorIndex);
			}
			else if (Fragment->GetPtr<FFluxPrimeBoidsSystem>())
			{
				BoidsOrders.Add(ExecutorIndex);
			}
		}

		if (NavigationOrders.IsEmpty() || BoidsOrders.IsEmpty())
		{
			return;
		}

		TMap<int32, TSharedPtr<FFluxPrimeSharedSpatialGridState>> NavSharedStates;

		for (const int32 BoidsOrder : BoidsOrders)
		{
			if (BoidsOrder >= PreMovementCutoff)
			{
				continue;
			}

			int32 PrecedingNavOrder = INDEX_NONE;
			for (const int32 NavOrder : NavigationOrders)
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

			if (PrecedingNavOrder == INDEX_NONE)
			{
				continue;
			}

			FFluxPrimeNavigationSystem* Navigation = GetSystemExecutor(PrecedingNavOrder).Data->GetMutablePtr<FFluxPrimeNavigationSystem>();
			FFluxPrimeBoidsSystem* Boids = GetSystemExecutor(BoidsOrder).Data->GetMutablePtr<FFluxPrimeBoidsSystem>();
			if (!Navigation || !Boids || !Navigation->IsAllDataValid || !Boids->IsAllDataValid)
			{
				continue;
			}

			FFluxPrimeSpatialGridSystem* NavGrid = FindSpatialGridProperty(FFluxPrimeNavigationSystem::StaticStruct(), Navigation);
			FFluxPrimeSpatialGridSystem* BoidsGrid = FindSpatialGridProperty(FFluxPrimeBoidsSystem::StaticStruct(), Boids);
			if (!NavGrid || !BoidsGrid || !NavGrid->IsDataValid() || !BoidsGrid->IsDataValid())
			{
				continue;
			}

			if (!NavGrid->HasMatchingConfig(*BoidsGrid))
			{
				continue;
			}

			TSharedPtr<FFluxPrimeSharedSpatialGridState>& SharedState = NavSharedStates.FindOrAdd(PrecedingNavOrder);
			if (!SharedState.IsValid())
			{
				SharedState = MakeShared<FFluxPrimeSharedSpatialGridState>();
				NavGrid->BindSharedGrid(SharedState, true);
			}

			BoidsGrid->BindSharedGrid(SharedState, false);
		}
	}

private:
	void RecordRegisteredFragment(FInstancedStruct& Fragment, int32 ExecutorIndex)
	{
		if (ExecutorIndex == INDEX_NONE)
		{
			return;
		}

		if (const UScriptStruct* ScriptStruct = Fragment.GetScriptStruct())
		{
			SystemFragmentsIndex.FindOrAdd(ScriptStruct).Add(ExecutorIndex);
		}

		if (RegisteredSystemFragments.Num() <= ExecutorIndex)
		{
			RegisteredSystemFragments.SetNumZeroed(ExecutorIndex + 1);
		}
		RegisteredSystemFragments[ExecutorIndex] = &Fragment;
	}

	static bool CanRunInCurrentAuthority(const FFluxPrimeBaseSystem* SystemConfig, bool bIsAuthority)
	{
		if (!SystemConfig)
		{
			return false;
		}
		return (bIsAuthority && SystemConfig->AvailableOnLocalServer) ||
			   (!bIsAuthority && SystemConfig->AvailableOnLocalClient);
	}

	static FString GetFragmentDisplayName(const FInstancedStruct* Fragment, const TCHAR* Fallback)
	{
		return (Fragment && Fragment->GetScriptStruct())
			? Fragment->GetScriptStruct()->GetStructCPPName()
			: FString(Fallback);
	}

	static FFluxPrimeSpatialGridSystem* FindSpatialGridProperty(const UScriptStruct* SystemStruct, void* SystemInstance)
	{
		if (!SystemStruct || !SystemInstance)
		{
			return nullptr;
		}

		FStructProperty* GridProperty = FindFProperty<FStructProperty>(SystemStruct, TEXT("SpatialGridSystem"));
		if (!GridProperty || GridProperty->Struct != FFluxPrimeSpatialGridSystem::StaticStruct())
		{
			return nullptr;
		}

		return GridProperty->ContainerPtrToValuePtr<FFluxPrimeSpatialGridSystem>(SystemInstance);
	}

	UPROPERTY(EditAnywhere, meta = (AllowPrivateAccess = true))
	TObjectPtr<UFluxPrimeSystemsConfiguration> SystemsConfiguration;

	UPROPERTY()
	TArray<FInstancedStruct> SystemFragments;

	/** Executor indices per concrete system type, in registration (asset) order. Duplicate types are supported. */
	TMap<const UScriptStruct*, TArray<int32>> SystemFragmentsIndex;

	/** Registered system fragments in execution (executorIndex) order, mirrored alongside SystemExecutors. */
	TArray<const FInstancedStruct*> RegisteredSystemFragments;

	/** Count of registered child systems whose IsAllDataValid evaluated to false on the last InitializeSystems call. */
	int32 FailedSystemInitCount = 0;

	/** Count of EFluxPrimeOrderClass violations observed on the last ValidateSystemOrder call. */
	mutable int32 OrderViolationCount = 0;
};
