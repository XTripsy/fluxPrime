// Fill out your copyright notice in the Description page of Project Settings.

#include "Framework/Core/FluxPrimeManager.h"
#include "fluxPrime.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SceneComponent.h"
#include "Engine/AssetManager.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Framework/Configurations/FluxPrimeBaseEntityConfiguration.h"
#include "Framework/Configurations/FluxPrimeEntityCatalogConfiguration.h"
#include "Framework/Configurations/FluxPrimeModuleConfiguration.h"
#include "Framework/Configurations/FluxPrimeStateConfiguration.h"
#include "Framework/Core/FluxPrimeBaseModule.h"
#include "Framework/Modules/FluxPrimeSystemsModule.h"
#include "Framework/Systems/FluxPrimeSystemInitContext.h"
#include "GameFramework/Actor.h"
#include "Generics/Data/FluxPrimeAnimationIdentity.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"

namespace
{
	const FName FluxPrimeMeshReferenceSlot(TEXT("Mesh"));
	const FName FluxPrimeAnimationReferenceSlot(TEXT("Animation"));
}

UFluxPrimeManager::UFluxPrimeManager()
{
	PrimaryComponentTick.bCanEverTick = true;
	SetIsReplicatedByDefault(false);

	RegisterDefaultModuleInitializers();
}

void UFluxPrimeManager::SetManagerConfiguration(UFluxPrimeModuleConfiguration* InConfiguration)
{
	ManagerConfiguration = InConfiguration;
}

void UFluxPrimeManager::SetEntityCatalogIdentity(UFluxPrimeEntityCatalogConfiguration* InCatalog)
{
	EntityCatalogIdentity = InCatalog;
}

void UFluxPrimeManager::RegisterDefaultModuleInitializers()
{
	RegisterModuleInitializer(
		FFluxPrimeSystemsModule::StaticStruct(),
		[](FInstancedStruct& Fragment, const FFluxPrimeModuleInitContext& Context) -> bool
		{
			FFluxPrimeSystemsModule* SystemsModule = Fragment.GetMutablePtr<FFluxPrimeSystemsModule>();
			if (!SystemsModule)
			{
				return false;
			}

			FFluxPrimeSystemInitContext SystemContext;
			SystemContext.World = Context.World;
			SystemContext.DataStores = Context.DataStores;
			SystemContext.EntityCatalog = Context.EntityCatalog;
			SystemContext.Components = Context.Components;
			SystemContext.ResolvedAnimationData = Context.ResolvedAnimationData;
			SystemContext.Outbound = Context.OutboundPayload;
			SystemContext.GlobalStateTags = Context.GlobalStateTags;
			SystemContext.GlobalNotifyTags = Context.GlobalNotifyTags;
			SystemContext.bHasAuthority = Context.bHasAuthority;

			SystemsModule->InitializeSystems(SystemContext);
			return SystemsModule->IsAllDataValid;
		});
}

void UFluxPrimeManager::RegisterModuleInitializer(const UScriptStruct* ModuleType, FFluxPrimeModuleInitFn Initializer)
{
	if (!ModuleType || !Initializer)
	{
		return;
	}

	ModuleInitializers.Add(ModuleType, MoveTemp(Initializer));
}

void UFluxPrimeManager::UnregisterModuleInitializer(const UScriptStruct* ModuleType)
{
	if (!ModuleType)
	{
		return;
	}

	ModuleInitializers.Remove(ModuleType);
}

bool UFluxPrimeManager::HasModuleInitializer(const UScriptStruct* ModuleType) const
{
	return ModuleType != nullptr && ModuleInitializers.Contains(ModuleType);
}

void UFluxPrimeManager::RegisterActionHandler(const UScriptStruct* PayloadType, FFluxPrimePayloadHandler Handler)
{
	if (!PayloadType || !Handler)
	{
		return;
	}

	ActionHandlers.Add(PayloadType, MoveTemp(Handler));
}

void UFluxPrimeManager::RequestAction(const FInstancedStruct& Payload)
{
	if (!GetOwner() || !GetOwner()->HasAuthority())
	{
		return;
	}

	if (GetWorld() && GetWorld()->IsPaused())
	{
		return;
	}

	if (!Payload.IsValid())
	{
		return;
	}

	if (const FFluxPrimePayloadHandler* Handler = ActionHandlers.Find(Payload.GetScriptStruct()))
	{
		(*Handler)(Payload);
	}
}

bool UFluxPrimeManager::ValidateAndResolveConfiguration()
{
	ResolvedEntities.Reset();

	if (!ManagerConfiguration)
	{
		UE_LOG(LogFluxPrime, Error,
			TEXT("FluxPrime manager %s cannot initialize: ManagerConfiguration is not set."), *GetName());
		return false;
	}

	if (!EntityCatalogIdentity)
	{
		UE_LOG(LogFluxPrime, Error,
			TEXT("FluxPrime manager %s cannot initialize: EntityCatalogIdentity is not set."), *GetName());
		return false;
	}

	const TArray<FFluxPrimeArchetypeEntityCatalog>& Catalog = EntityCatalogIdentity->ArchetypeEntityCatalog;
	if (Catalog.IsEmpty())
	{
		UE_LOG(LogFluxPrime, Error,
			TEXT("FluxPrime manager %s cannot initialize: the entity catalog is empty."), *GetName());
		return false;
	}

	ResolvedEntities.Reserve(Catalog.Num());

	TSet<FName> ResolvedNames;
	ResolvedNames.Reserve(Catalog.Num());

	for (int32 Index = 0; Index < Catalog.Num(); ++Index)
	{
		UFluxPrimeBaseEntityConfiguration* Entity = Catalog[Index].EntityIdentity;
		if (!Entity)
		{
			UE_LOG(LogFluxPrime, Error,
				TEXT("FluxPrime manager %s cannot initialize: catalog index %d has a null EntityIdentity."),
				*GetName(), Index);
			ResolvedEntities.Reset();
			return false;
		}

		if (Entity->Identity.IsNone())
		{
			UE_LOG(LogFluxPrime, Error,
				TEXT("FluxPrime manager %s cannot initialize: catalog index %d (%s) has an empty Identity name."),
				*GetName(), Index, *Entity->GetName());
			ResolvedEntities.Reset();
			return false;
		}

		if (ResolvedNames.Contains(Entity->Identity))
		{
			UE_LOG(LogFluxPrime, Error,
				TEXT("FluxPrime manager %s cannot initialize: catalog index %d repeats identity name '%s'."),
				*GetName(), Index, *Entity->Identity.ToString());
			ResolvedEntities.Reset();
			return false;
		}

		ResolvedNames.Add(Entity->Identity);
		ResolvedEntities.Add(Entity);
	}

	return true;
}

void UFluxPrimeManager::PreLoading()
{
	bModulesInitialized = false;

	if (StreamingHandle.IsValid() && StreamingHandle->IsActive())
	{
		StreamingHandle->CancelHandle();
	}
	StreamingHandle.Reset();

	if (!ValidateAndResolveConfiguration())
	{
		return;
	}

	{
		TObjectPtr<UFluxPrimeModuleConfiguration> LocalManagerConfiguration =
			DuplicateObject<UFluxPrimeModuleConfiguration>(ManagerConfiguration, this);
		ManagerConfiguration = LocalManagerConfiguration;
	}

	ModuleFragments = &ManagerConfiguration->ModuleFragments;

	const int32 EntityCount = ResolvedEntities.Num();
	PendingMeshRefs.Reset();
	PendingAnimationRefs.Reset();
	bMeshRequired.Reset();
	bAnimationRequired.Reset();
	PendingMeshRefs.Reserve(EntityCount);
	PendingAnimationRefs.Reserve(EntityCount);
	bMeshRequired.Reserve(EntityCount);
	bAnimationRequired.Reserve(EntityCount);

	TArray<FSoftObjectPath> PathsToLoad;
	TArray<FFluxPrimeConfigReference> ConfigReferences;

	for (int32 Index = 0; Index < EntityCount; ++Index)
	{
		const UFluxPrimeBaseEntityConfiguration* Entity = ResolvedEntities[Index];
		ConfigReferences.Reset();
		Entity->GetConfigurationReferences(ConfigReferences);

		TSoftObjectPtr<UStaticMesh> MeshRef = Entity->Mesh;
		TSoftObjectPtr<UFluxPrimeAnimationData> AnimationRef;
		bool bHasMeshSlot = false;
		bool bRequireMesh = false;
		bool bRequireAnimation = false;

		for (const FFluxPrimeConfigReference& Reference : ConfigReferences)
		{
			if (Reference.Slot == FluxPrimeMeshReferenceSlot)
			{
				bHasMeshSlot = true;
				bRequireMesh = Reference.bRequiredForRegistration;
				if (Reference.Asset != Entity->Mesh.ToSoftObjectPath())
				{
					MeshRef = TSoftObjectPtr<UStaticMesh>(Reference.Asset);
				}
			}
			else if (Reference.Slot == FluxPrimeAnimationReferenceSlot)
			{
				bRequireAnimation = Reference.bRequiredForRegistration;
				AnimationRef = TSoftObjectPtr<UFluxPrimeAnimationData>(Reference.Asset);
			}
		}

		if (!bHasMeshSlot)
		{
			MeshRef = Entity->Mesh;
		}

		if (MeshRef.IsPending())
		{
			PathsToLoad.AddUnique(MeshRef.ToSoftObjectPath());
		}

		if (AnimationRef.IsPending())
		{
			PathsToLoad.AddUnique(AnimationRef.ToSoftObjectPath());
		}

		PendingMeshRefs.Add(MoveTemp(MeshRef));
		PendingAnimationRefs.Add(MoveTemp(AnimationRef));
		bMeshRequired.Add(bRequireMesh);
		bAnimationRequired.Add(bRequireAnimation);
	}

	if (!PathsToLoad.IsEmpty())
	{
		FStreamableManager& StreamableManager = UAssetManager::GetStreamableManager();
		StreamingHandle = StreamableManager.RequestAsyncLoad(
			PathsToLoad,
			FStreamableDelegate::CreateUObject(this, &UFluxPrimeManager::Initialize)
		);
	}
	else
	{
		Initialize();
	}
}

void UFluxPrimeManager::Initialize()
{
	StreamingHandle.Reset();

	const int32 EntityCount = ResolvedEntities.Num();
	ResolvedMeshes.Reset();
	ResolvedAnimationData.Reset();
	ResolvedMeshes.Reserve(EntityCount);
	ResolvedAnimationData.Reserve(EntityCount);

	TArray<FString> MissingAssets;

	for (int32 Index = 0; Index < EntityCount; ++Index)
	{
		const UFluxPrimeBaseEntityConfiguration* Entity = ResolvedEntities[Index];
		const TSoftObjectPtr<UStaticMesh>& MeshRef = PendingMeshRefs[Index];
		const TSoftObjectPtr<UFluxPrimeAnimationData>& AnimationRef = PendingAnimationRefs[Index];

		UStaticMesh* LoadedMesh = MeshRef.Get();
		if (LoadedMesh)
		{
			UE_LOG(LogFluxPrime, Verbose, TEXT("Loaded mesh for archetype %s"), *Entity->Identity.ToString());
		}
		else if (!MeshRef.IsNull() || bMeshRequired[Index])
		{
			MissingAssets.Add(FString::Printf(TEXT("mesh '%s'"), *Entity->Identity.ToString()));
		}
		ResolvedMeshes.Add(LoadedMesh);

		UFluxPrimeAnimationData* LoadedAnimation = AnimationRef.Get();
		if (LoadedAnimation)
		{
			UE_LOG(LogFluxPrime, Verbose, TEXT("Loaded animation for archetype %s"), *Entity->Identity.ToString());
		}
		else if (!AnimationRef.IsNull() || bAnimationRequired[Index])
		{
			MissingAssets.Add(FString::Printf(TEXT("animation '%s'"), *Entity->Identity.ToString()));
		}
		ResolvedAnimationData.Add(LoadedAnimation);
	}

	if (!MissingAssets.IsEmpty())
	{
		UE_LOG(LogFluxPrime, Error,
			TEXT("FluxPrime manager %s cannot initialize: missing assets for %s. ")
			TEXT("Check that every referenced entity Mesh and Animation asset is valid and loadable."),
			*GetName(), *FString::Join(MissingAssets, TEXT(", ")));
		ResolvedMeshes.Reset();
		ResolvedAnimationData.Reset();
		return;
	}

	if (!InitializeComponentPools())
	{
		return;
	}

	ResetStateTable();
	ResetNotifyTags();

	for (int32 Index = 0; Index < EntityCount; ++Index)
	{
		const UFluxPrimeBaseEntityConfiguration* Entity = ResolvedEntities[Index];
		if (Entity && Entity->StateIdentity)
		{
			for (const FFluxPrimeStateDataEditor& StateEntry : Entity->StateIdentity->StateData)
			{
				RegisterStateID(StateEntry.IdentityState);
			}
		}

		if (ResolvedAnimationData.IsValidIndex(Index))
		{
			if (const UFluxPrimeAnimationData* AnimData = ResolvedAnimationData[Index].Get())
			{
				for (const FFluxPrimeAnimationDefinition& AnimDef : AnimData->DataAnimations)
				{
					for (const FFluxPrimeAnimationNotify& Notify : AnimDef.Notifies)
					{
						RegisterNotifyTag(Notify.AnimationNotifyTag);
					}
				}
			}
		}
	}

	InitializeModules();
}

bool UFluxPrimeManager::InitializeComponentPools()
{
	AActor* Owner = GetOwner();
	if (!Owner)
	{
		UE_LOG(LogFluxPrime, Error,
			TEXT("FluxPrime manager %s cannot create component pools: it has no owning actor."), *GetName());
		return false;
	}

	USceneComponent* RootComponent = Owner->GetRootComponent();
	if (!RootComponent)
	{
		UE_LOG(LogFluxPrime, Error,
			TEXT("FluxPrime manager %s cannot create component pools: owning actor %s has no root component."),
			*GetName(), *Owner->GetName());
		return false;
	}

	// Re-initialization must not stack a second set of instance components on the same actor.
	for (TObjectPtr<UInstancedStaticMeshComponent>& Existing : EntityComponents)
	{
		if (IsValid(Existing))
		{
			Existing->DestroyComponent();
		}
	}
	EntityComponents.Reset();
	ArchetypeTypes.Reset();

	const FAttachmentTransformRules AttachRules(
		EAttachmentRule::KeepRelative,
		EAttachmentRule::KeepRelative,
		EAttachmentRule::KeepRelative,
		false
	);

	EntityComponents.Reserve(ResolvedEntities.Num());

	for (int32 Index = 0; Index < ResolvedEntities.Num(); ++Index)
	{
		const UFluxPrimeBaseEntityConfiguration* Entity = ResolvedEntities[Index];
		if (!Entity)
		{
			continue;
		}

		const FName ComponentName = MakeUniqueObjectName(
			Owner, UInstancedStaticMeshComponent::StaticClass(), Entity->Identity);

		UInstancedStaticMeshComponent* PoolComponent = NewObject<UInstancedStaticMeshComponent>(Owner, ComponentName);
		PoolComponent->SetIsReplicated(false);
		if (ResolvedMeshes.IsValidIndex(Index) && ResolvedMeshes[Index])
		{
			PoolComponent->SetStaticMesh(ResolvedMeshes[Index]);
		}
		PoolComponent->AttachToComponent(RootComponent, AttachRules);
		PoolComponent->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		PoolComponent->ClearInstances();
		PoolComponent->UpdateBounds();
		PoolComponent->NumCustomDataFloats = 6;
		PoolComponent->bReceivesDecals = false;
		PoolComponent->CastShadow = false;
		PoolComponent->RegisterComponent();
		PoolComponent->SetHiddenInGame(false);

		EntityComponents.Add(PoolComponent);
		ArchetypeTypes.Add(Entity->Identity, Index);

		UE_LOG(LogFluxPrime, Verbose, TEXT("Registered archetype %s at index %d"), *Entity->Identity.ToString(), Index);
	}

	return !EntityComponents.IsEmpty();
}

void UFluxPrimeManager::InitializeModules()
{
	bModulesInitialized = false;
	RegisteredModuleCount = 0;
	DataModuleIndex = INDEX_NONE;
	SystemsModuleIndex = INDEX_NONE;
	SpawnerModuleIndex = INDEX_NONE;

	if (!GetOwner())
	{
		UE_LOG(LogFluxPrime, Error,
			TEXT("FluxPrime manager %s cannot initialize modules: it has no owning actor."), *GetName());
		return;
	}

	if (!ModuleFragments)
	{
		UE_LOG(LogFluxPrime, Error,
			TEXT("FluxPrime manager %s cannot initialize modules: no module configuration."), *GetName());
		return;
	}

	if (!EntityCatalogIdentity)
	{
		UE_LOG(LogFluxPrime, Error,
			TEXT("FluxPrime manager %s cannot initialize modules: no entity catalog."), *GetName());
		return;
	}

	const bool bHasAuthority = GetOwner()->HasAuthority();
	TArray<FInstancedStruct>& Fragments = *ModuleFragments;

	InitializedModule(Fragments.Num());

	FFluxPrimeModuleInitContext Context;
	Context.Manager = this;
	Context.World = GetWorld();
	Context.DataStores = &DataStores;
	Context.EntityCatalog = &EntityCatalogIdentity->ArchetypeEntityCatalog;
	Context.ResolvedEntities = &ResolvedEntities;
	Context.Components = &EntityComponents;
	Context.ResolvedAnimationData = &ResolvedAnimationData;
	Context.ArchetypeTypes = &ArchetypeTypes;
	Context.OutboundPayload = &OutboundPayload;
	Context.GlobalStateTags = GetStateTable().View();
	Context.GlobalNotifyTags = GetNotifyTags();
	Context.bHasAuthority = bHasAuthority;

	for (int32 Index = 0; Index < Fragments.Num(); ++Index)
	{
		FInstancedStruct& Fragment = Fragments[Index];
		if (!Fragment.IsValid() || !Fragment.GetMutablePtr<FFluxPrimeBaseModule>())
		{
			UE_LOG(LogFluxPrime, Warning,
				TEXT("FluxPrime manager %s skipped module fragment at index %d: struct '%s' does not derive from FFluxPrimeBaseModule."),
				*GetName(), Index,
				Fragment.GetScriptStruct() ? *Fragment.GetScriptStruct()->GetName() : TEXT("null"));
			continue;
		}

		Context.FragmentIndex = Index;
		if (!InitializeModuleFragment(Fragment, Context))
		{
			InitializedModule(0);
			RegisteredModuleCount = 0;
			bModulesInitialized = false;
			return;
		}
	}

	if (RegisteredModuleCount == 0)
	{
		UE_LOG(LogFluxPrime, Warning,
			TEXT("FluxPrime manager %s finished module initialization with 0 registered modules."), *GetName());
	}

	bModulesInitialized = RegisteredModuleCount > 0;
}

bool UFluxPrimeManager::InitializeModuleFragment(FInstancedStruct& Fragment, const FFluxPrimeModuleInitContext& Context)
{
	FFluxPrimeBaseModule* BaseModule = Fragment.GetMutablePtr<FFluxPrimeBaseModule>();
	if (!BaseModule)
	{
		return true;
	}

	const UScriptStruct* FragmentType = Fragment.GetScriptStruct();
	const FFluxPrimeModuleInitFn* Initializer = FindModuleInitializer(FragmentType);
	if (!Initializer)
	{
		UE_LOG(LogFluxPrime, Warning,
			TEXT("FluxPrime manager %s skipped module '%s' (index %d): no module initializer registered."),
			*GetName(),
			FragmentType ? *FragmentType->GetName() : TEXT("null"),
			Context.FragmentIndex);
		return true;
	}

	const bool bInitSucceeded = (*Initializer)(Fragment, Context);
	if (!bInitSucceeded || !BaseModule->IsAllDataValid)
	{
		UE_LOG(LogFluxPrime, Error,
			TEXT("FluxPrime manager %s stopped module initialization: module '%s' (index %d) failed initialization."),
			*GetName(),
			FragmentType ? *FragmentType->GetName() : TEXT("null"),
			Context.FragmentIndex);
		return false;
	}

	RegisterModuleFragment(Fragment, Context.FragmentIndex);
	return true;
}

int32 UFluxPrimeManager::RegisterModuleFragment(FInstancedStruct& Fragment, int32 FragmentIndex)
{
	FFluxPrimeBaseModule* BaseModule = Fragment.GetMutablePtr<FFluxPrimeBaseModule>();
	if (!BaseModule)
	{
		return INDEX_NONE;
	}

	const int32 ExecutorIndex = RegisterModule<FFluxPrimeBaseModule>(Fragment);
	++RegisteredModuleCount;

	switch (BaseModule->GetModuleRole())
	{
	case EFluxPrimeModuleRole::Data:
		if (DataModuleIndex == INDEX_NONE)
		{
			DataModuleIndex = FragmentIndex;
		}
		break;
	case EFluxPrimeModuleRole::Systems:
		if (SystemsModuleIndex == INDEX_NONE)
		{
			SystemsModuleIndex = FragmentIndex;
		}
		break;
	case EFluxPrimeModuleRole::Spawner:
		if (SpawnerModuleIndex == INDEX_NONE)
		{
			SpawnerModuleIndex = FragmentIndex;
		}
		break;
	default:
		break;
	}

	return ExecutorIndex;
}

const FFluxPrimeModuleInitFn* UFluxPrimeManager::FindModuleInitializer(const UScriptStruct* ModuleType) const
{
	for (const UStruct* Current = ModuleType; Current != nullptr; Current = Current->GetSuperStruct())
	{
		const UScriptStruct* ScriptStruct = Cast<UScriptStruct>(Current);
		if (!ScriptStruct)
		{
			break;
		}

		if (const FFluxPrimeModuleInitFn* Found = ModuleInitializers.Find(ScriptStruct))
		{
			return Found;
		}

		if (ScriptStruct == FFluxPrimeBaseModule::StaticStruct())
		{
			break;
		}
	}

	return nullptr;
}

void UFluxPrimeManager::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	TRACE_CPUPROFILER_EVENT_SCOPE(FluxPrime_Manager);

	if (!bModulesInitialized || EntityComponents.IsEmpty())
	{
		return;
	}

	ExecuteModules(DeltaTime, DataStores);
}

void UFluxPrimeManager::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	bModulesInitialized = false;
	RegisteredModuleCount = 0;

	if (StreamingHandle.IsValid() && StreamingHandle->IsActive())
	{
		StreamingHandle->CancelHandle();
	}
	StreamingHandle.Reset();

	PendingMeshRefs.Reset();
	PendingAnimationRefs.Reset();
	bMeshRequired.Reset();
	bAnimationRequired.Reset();
	ResolvedMeshes.Reset();
	ResolvedAnimationData.Reset();
	ResolvedEntities.Reset();
	EntityComponents.Reset();
	ArchetypeTypes.Reset();

	for (FFluxPrimeArchetypeDataStore& DataStore : DataStores)
	{
		DataStore.FreeManualBuffer();
	}
	DataStores.Reset();

	InitializedModule(0);
	ModuleFragments = nullptr;
	DataModuleIndex = INDEX_NONE;
	SystemsModuleIndex = INDEX_NONE;
	SpawnerModuleIndex = INDEX_NONE;

	Super::EndPlay(EndPlayReason);
}

TConstArrayView<FFluxPrimeDebugArchetypeMeta> UFluxPrimeManager::GetDebugArchetypeMeta()
{
#if !UE_BUILD_SHIPPING
	DebugArchetypeMeta.Reset();
	DebugArchetypeMeta.Reserve(ResolvedEntities.Num());
	for (const TObjectPtr<UFluxPrimeBaseEntityConfiguration>& Entity : ResolvedEntities)
	{
		DebugArchetypeMeta.Add({
			Entity ? Entity->Identity : NAME_None,
			Entity ? ResolveDebugArchetypeMaxHealth(Entity.Get()) : 0
		});
	}
	return DebugArchetypeMeta;
#else
	return {};
#endif
}
