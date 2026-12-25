// Fill out your copyright notice in the Description page of Project Settings.


#include "Managers/FluxPrimeCrowdsManager.h"
#include "fluxPrime.h"
#include "FluxPrimeCrowdsVFXSubsystem.h"
#include "FluxPrimeCrowdsWorldSubsystem.h"

#include "Engine/AssetManager.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerState.h"
#include "Kismet/KismetMathLibrary.h"
#include "Generics/Data/FluxPrimeAnimationIdentity.h"
#include "Data/FluxPrimeCrowdsIdentity.h"
#include "Framework/Configurations/FluxPrimeModuleConfiguration.h"
#include "Managers/FluxPrimeCrowdsTargetManager.h"
#include "Modules/FluxPrimeCrowdsDataModule.h"
#include "Data/FluxPrimeCrowdsPayloadData.h"
#include "Modules/FluxPrimeCrowdsSpawnerModule.h"
#include "Misc/App.h"
#include "NiagaraDataChannel.h"
#include "NiagaraSystem.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"

namespace
{
	using ESpawnReason = EFluxPrimeSpawnVFXReason;

	struct FSpawnVFXActionLog
	{
		void RecordActivation(UFluxPrimeCrowdsVFXSubsystem* VFX, UNiagaraSystem* System, UNiagaraDataChannelAsset* Channel,
			const FVector& Raw, float HeightOffset, int32 MaxPerTick)
		{
			if (Activated++ == 0)
			{
				FirstRaw = Raw;
				FirstOffset = Raw;
				FirstOffset.Z += HeightOffset;
			}
			if (!VFX) return;
			ESpawnReason Reason = ESpawnReason::None;
			if (VFX->QueueSpawnVFX(System, Channel, Raw + FVector::UpVector * HeightOffset, MaxPerTick, &Reason)) ++Queued;
			else Rejections.AddUnique(Reason);
		}

		void Log(const TCHAR* Caller, const UWorld* World, UFluxPrimeCrowdsVFXSubsystem* VFX,
			UNiagaraSystem* System, UNiagaraDataChannelAsset* Channel, ESpawnReason LookupReason) const
		{
			if (Activated == 0) return;
			for (ESpawnReason Reason : Rejections) VFX->LogSpawnVFXRejection(TEXT("QueueSpawnVFX"), Reason, Channel, System);
			const ESpawnReason FirstReason = Rejections.IsEmpty() ? LookupReason : Rejections[0];
			UE_LOG(LogFluxPrime, Verbose, TEXT("[SpawnVFX] %s NetMode=%s Channel=%s Activated=%d Queued=%d Rejected=%d FirstRejectReason=%s RawLocation=%s -> OffsetLocation=%s"),
				Caller, World ? *ToString(World->GetNetMode()) : TEXT("None"), *GetPathNameSafe(Channel), Activated, Queued,
				Activated - Queued, LexToString(FirstReason), *FirstRaw.ToString(), *FirstOffset.ToString());
		}

		int32 Activated = 0;
		int32 Queued = 0;
		FVector FirstRaw = FVector::ZeroVector;
		FVector FirstOffset = FVector::ZeroVector;
		TArray<ESpawnReason, TInlineAllocator<4>> Rejections;
	};
}

UFluxPrimeCrowdsManager::UFluxPrimeCrowdsManager()
{
	PrimaryComponentTick.bCanEverTick = true;
	SetIsReplicatedByDefault(false);

	RegisterNetworkHandlers();
}

void UFluxPrimeCrowdsManager::RegisterNetworkHandlers()
{
	RegisterPayloadHandler(FFluxPrimeCrowdsSpawnActionPayload::StaticStruct(),
		[this](const FInstancedStruct& Payload) { HandleSpawnAction(Payload); });

	RegisterPayloadHandler(FFluxPrimeCrowdsSnapshotDataPayload::StaticStruct(),
		[this](const FInstancedStruct& Payload) { HandleSnapshotPayload(Payload); });

	RegisterPayloadHandler(FFluxPrimeCrowdsKillDataPayload::StaticStruct(),
		[this](const FInstancedStruct& Payload) { HandleKillAction(Payload); });

	RegisterPayloadHandler(FFluxPrimeCrowdsHitCosmeticBatchPayload::StaticStruct(),
		[this](const FInstancedStruct& Payload) { HandleHitCosmetic(Payload); });
}

bool UFluxPrimeCrowdsManager::ValidateAndResolveConfiguration()
{
	ResolvedCrowdIdentities.Reset();

	if (!ManagerConfiguration)
	{
		UE_LOG(LogFluxPrime, Error,
			TEXT("Crowds manager %s cannot initialize: ManagerConfiguration is not set."), *GetName());
		return false;
	}

	if (!EntityCatalogIdentity)
	{
		UE_LOG(LogFluxPrime, Error,
			TEXT("Crowds manager %s cannot initialize: EntityCatalogIdentity is not set."), *GetName());
		return false;
	}

	const TArray<FFluxPrimeArchetypeEntityCatalog>& catalog = EntityCatalogIdentity->ArchetypeEntityCatalog;

	if (catalog.IsEmpty())
	{
		UE_LOG(LogFluxPrime, Error,
			TEXT("Crowds manager %s cannot initialize: the entity catalog is empty."), *GetName());
		return false;
	}

	ResolvedCrowdIdentities.Reserve(catalog.Num());

	TSet<FName> resolvedNames;
	resolvedNames.Reserve(catalog.Num());

	for (int32 index = 0; index < catalog.Num(); ++index)
	{
		UFluxPrimeBaseEntityConfiguration* baseIdentity = catalog[index].EntityIdentity;
		UFluxPrimeCrowdsIdentity* identity = Cast<UFluxPrimeCrowdsIdentity>(baseIdentity);

		if (!identity)
		{
			UE_LOG(LogFluxPrime, Error,
				TEXT("Crowds manager %s cannot initialize: catalog index %d holds %s, expected UFluxPrimeCrowdsIdentity."),
				*GetName(), index, baseIdentity ? *baseIdentity->GetClass()->GetName() : TEXT("null"));
			ResolvedCrowdIdentities.Reset();
			return false;
		}

		if (identity->Identity.IsNone())
		{
			UE_LOG(LogFluxPrime, Error,
				TEXT("Crowds manager %s cannot initialize: catalog index %d (%s) has an empty Identity name."),
				*GetName(), index, *identity->GetName());
			ResolvedCrowdIdentities.Reset();
			return false;
		}

		if (resolvedNames.Contains(identity->Identity))
		{
			UE_LOG(LogFluxPrime, Error,
				TEXT("Crowds manager %s cannot initialize: catalog index %d repeats identity name '%s'."),
				*GetName(), index, *identity->Identity.ToString());
			ResolvedCrowdIdentities.Reset();
			return false;
		}

		if (!identity->StateIdentity)
		{
			UE_LOG(LogFluxPrime, Error,
				TEXT("Crowds manager %s cannot initialize: identity '%s' (catalog index %d) has no StateIdentity."),
				*GetName(), *identity->Identity.ToString(), index);
			ResolvedCrowdIdentities.Reset();
			return false;
		}

		resolvedNames.Add(identity->Identity);
		ResolvedCrowdIdentities.Add(identity);
	}

	return true;
}

void UFluxPrimeCrowdsManager::PreLoading()
{
	if (!ValidateAndResolveConfiguration()) return;

	{
		TObjectPtr<UFluxPrimeModuleConfiguration> LocalManagerConfiguration = DuplicateObject<UFluxPrimeModuleConfiguration>(ManagerConfiguration, this);
		ManagerConfiguration = LocalManagerConfiguration;
	}
	
	ModuleFragments = &ManagerConfiguration->ModuleFragments;
	ConfigureCombatCosmetics();
	
	TArray<FSoftObjectPath> pathsToLoad;

	for (UFluxPrimeCrowdsIdentity* identity : ResolvedCrowdIdentities)
	{
		if (identity->Mesh.IsPending()) pathsToLoad.Add(identity->Mesh.ToSoftObjectPath());
   
		if (identity->AnimationData.IsPending()) pathsToLoad.Add(identity->AnimationData.ToSoftObjectPath());
	}
	
	if (!pathsToLoad.IsEmpty())
	{
		FStreamableManager& StreamableManager = UAssetManager::GetStreamableManager();
		StreamingHandle = StreamableManager.RequestAsyncLoad(
			pathsToLoad, 
			FStreamableDelegate::CreateUObject(this, &UFluxPrimeCrowdsManager::Initialize)
		);
	}
	else Initialize();
}

void UFluxPrimeCrowdsManager::Initialize()
{
	const int32 entityCatalogCount = ResolvedCrowdIdentities.Num();

	CrowdsMeshSoftRef.Reset();
	CrowdsAnimationSoftRef.Reset();

	TArray<FString> missingAssets;

	for (int i = 0; i < entityCatalogCount; ++i)
	{
		UFluxPrimeCrowdsIdentity* identity = ResolvedCrowdIdentities[i];
		
		if (UStaticMesh* meshCached = identity->Mesh.Get())
		{
			CrowdsMeshSoftRef.Add(identity->Identity, meshCached);
			UE_LOG(LogFluxPrime, Verbose, TEXT("Loaded mesh for archetype %s"), *identity->Identity.ToString());
		}
		else
		{
			missingAssets.Add(FString::Printf(TEXT("mesh '%s'"), *identity->Identity.ToString()));
		}

		if (UFluxPrimeAnimationData* animationCached = identity->AnimationData.Get())
		{
			CrowdsAnimationSoftRef.Add(identity->Identity, animationCached);
			UE_LOG(LogFluxPrime, Verbose, TEXT("Loaded animation for archetype %s"), *identity->Identity.ToString());
		}
		else
		{
			missingAssets.Add(FString::Printf(TEXT("animation '%s'"), *identity->Identity.ToString()));
		}
	}
	
	if (!missingAssets.IsEmpty())
	{
		UE_LOG(LogFluxPrime, Error,
			TEXT("Crowds manager %s cannot initialize: missing assets for %s. ")
			TEXT("Check that every UFluxPrimeCrowdsIdentity entry references loadable mesh and animation assets."),
			*GetName(), *FString::Join(missingAssets, TEXT(", ")));
		return;
	}
	
	InitializeComponentCrowds();
	StreamingHandle.Reset();

	ResolvedAnimationData.Reset();
	ResolvedAnimationData.Reserve(entityCatalogCount);

	for (int i = 0; i < entityCatalogCount; ++i)
	{
		UFluxPrimeCrowdsIdentity* identity = ResolvedCrowdIdentities[i];
		ResolvedAnimationData.Add(CrowdsAnimationSoftRef.FindChecked(identity->Identity).Get());
	}

	FFluxPrimeGlobalTagSnapshot globalTags;
	for (int i = 0; i < entityCatalogCount; ++i)
	{
		UFluxPrimeCrowdsIdentity* identity = ResolvedCrowdIdentities[i];
		
		for (auto& pairState : identity->StateIdentity->StateData)
		{
			RegisterStateID(pairState.IdentityState);
		}
		
		identity->GetGlobalTags(globalTags);
	}
	// GetNotifyID uses the array index. Adopt the same first-seen order as profile validation.
	NotifyID = MoveTemp(globalTags.NotifyTags);
	
	InitializedModules();
	SpawnVFXLoggedSkips.Reset();
	const UWorld* SpawnWorld = GetWorld();
	const bool bSpawnCanRender = FApp::CanEverRender();
	UE_LOG(LogFluxPrime, Verbose, TEXT("[SpawnVFX] Initialize System=%s Channel=%s HeightOffset=%g MaxSpawnVFXPerTick=%d NetMode=%s CanEverRender=%d WorldPaused=%d"),
		*GetPathNameSafe(SpawnVFXSystem.Get()), *GetPathNameSafe(SpawnVFXDataChannel.Get()), SpawnVFXHeightOffset, MaxSpawnVFXPerTick,
		SpawnWorld ? *ToString(SpawnWorld->GetNetMode()) : TEXT("None"), bSpawnCanRender, SpawnWorld && SpawnWorld->IsPaused());
	ESpawnReason PreWarmReason = ESpawnReason::ModulesNotInitialized;
	if (auto* VFX = bModulesInitialized ? GetSpawnVFXSubsystem(PreWarmReason) : nullptr)
	{
		const bool bPreWarmed = VFX->PreWarmSpawnListener(SpawnVFXSystem, SpawnVFXDataChannel, &PreWarmReason);
		if (!bPreWarmed && bSpawnCanRender && PreWarmReason != ESpawnReason::DedicatedServer && PreWarmReason != ESpawnReason::CannotRender)
		{
			UE_LOG(LogFluxPrime, Warning, TEXT("[SpawnVFX] Initialize PreWarmSpawnListener=false Reason=%s Channel=%s"),
				LexToString(PreWarmReason), *GetPathNameSafe(SpawnVFXDataChannel.Get()));
		}
		else
		{
			UE_LOG(LogFluxPrime, Verbose, TEXT("[SpawnVFX] Initialize PreWarmSpawnListener=%s Reason=%s Channel=%s"),
				bPreWarmed ? TEXT("true") : TEXT("false"), LexToString(PreWarmReason), *GetPathNameSafe(SpawnVFXDataChannel.Get()));
		}
	}
	else
	{
		LogSpawnVFXSkip(TEXT("Initialize"), PreWarmReason);
	}
	if (UWorld* World = GetWorld(); bModulesInitialized && World && World->GetNetMode() != NM_DedicatedServer
		&& HitVFXSystem && HitVFXDataChannel)
	{
		if (auto* VFX = World->GetSubsystem<UFluxPrimeCrowdsVFXSubsystem>())
		{
			VFX->PreWarmHitVFXListener(HitVFXSystem, HitVFXDataChannel);
		}
	}
}

void UFluxPrimeCrowdsManager::InitializedModules()
{
	bModulesInitialized = false;
	CrowdsDataModuleIndex = INDEX_NONE;
	CrowdsSystemModuleIndex = INDEX_NONE;
	CrowdsSpawnerModuleIndex = INDEX_NONE;

	if (!GetOwner())
	{
		UE_LOG(LogFluxPrime, Error, TEXT("Crowds manager %s cannot initialize modules: it has no owning actor."), *GetName());
		return;
	}

	if (!ModuleFragments)
	{
		UE_LOG(LogFluxPrime, Error, TEXT("Crowds manager %s cannot initialize modules: no module configuration."), *GetName());
		return;
	}

	if (!EntityCatalogIdentity)
	{
		UE_LOG(LogFluxPrime, Error, TEXT("Crowds manager %s cannot initialize modules: no entity catalog."), *GetName());
		return;
	}

	const bool hasAuthority = GetOwner()->HasAuthority();
	auto& moduleFragments = *ModuleFragments;
	
	InitializedModule(moduleFragments.Num());

	for (int i = 0; i < moduleFragments.Num(); ++i)
	{
		FInstancedStruct& fragment = moduleFragments[i];
		
		if (fragment.GetPtr<FFluxPrimeCrowdsDataModule>())
		{
			CrowdsDataModuleIndex = i;
			const int32 executorIndex = RegisterModule<FFluxPrimeCrowdsDataModule>(fragment);
			
			FFluxPrimeCrowdsDataModuleContext context;
			context.crowdsComponents = &CrowdsComponents;
			context.entityCatalog = &EntityCatalogIdentity->ArchetypeEntityCatalog;
			context.dataStores = &DataStores;
			context.hasAuthority = hasAuthority;
		
			FModuleExecutor& Executor = GetModuleExecutor(executorIndex);
			FFluxPrimeCrowdsDataModule& module = Executor.Data->GetMutable<FFluxPrimeCrowdsDataModule>();
			module.Initialized(context);
			if (!module.IsAllDataValid)
			{
				UE_LOG(LogFluxPrime, Error,
					TEXT("Crowds manager %s stopped module initialization: the data module could not register its buffers."),
					*GetName());
				return;
			}
			continue;
		}
		
		if (fragment.GetPtr<FFluxPrimeCrowdsSystemsModule>())
		{
			CrowdsSystemModuleIndex = i;
			const int32 executorIndex = RegisterModule<FFluxPrimeCrowdsSystemsModule>(fragment);
			
			FFluxPrimeCrowdsSystemsModuleContext context;
		
			context.world = GetWorld();
			context.crowdsComponents = &CrowdsComponents;
			context.entityCatalog = &EntityCatalogIdentity->ArchetypeEntityCatalog;
			context.resolvedIdentities = &ResolvedCrowdIdentities;
			context.markCustomDataDirty = [WeakManager = TWeakObjectPtr<UFluxPrimeCrowdsManager>(this)](int32 Archetype)
			{
				if (auto* Manager = WeakManager.Get()) Manager->MarkCustomDataDirty(Archetype);
			};
			context.ResetClientReaction = [this](int32 Archetype, int32 Row) { ResetReactionCustomData(Archetype, Row); };
			context.OnDeathVFX = [this](int32 Archetype, int32 Row, const FVector& Position)
			{
				CaptureDeathVFX(Archetype, Row, Position);
			};
			context.OnRowRemoved = [this](int32 Archetype, int32 RemovedRow, int32 TailRow)
			{
				OnCosmeticRowRemoved(Archetype, RemovedRow, TailRow);
			};
			context.resolvedAnimationData = &ResolvedAnimationData;
			context.hasAuthority = hasAuthority;
			context.globalStateCount = GetStateCount();
			
			context.onOutboundPayload = &OutboundPayload;
			context.crowdsTarget = &CrowdsTarget;
			context.getStateID = [this](FGameplayTag Identity)
			{
				return GetStateID(Identity);
			};
			context.getNotifyID = [this](FGameplayTag Identity)
			{
				return GetNotifyID(Identity);
			};
		
			context.dataStores = &DataStores;
		
			FModuleExecutor& Executor = GetModuleExecutor(executorIndex);
			FFluxPrimeCrowdsSystemsModule& module = Executor.Data->GetMutable<FFluxPrimeCrowdsSystemsModule>();
			module.InitializeSystems(context);
			if (!module.IsAllDataValid)
			{
				UE_LOG(LogFluxPrime, Error,
					TEXT("Crowds manager %s stopped module initialization: the systems module could not resolve its fragments."),
					*GetName());
				return;
			}
			continue;
		}
		
		if (fragment.GetPtr<FFluxPrimeCrowdsSpawnerModule>())
		{
			CrowdsSpawnerModuleIndex = i;
			const int32 executorIndex = RegisterModule<FFluxPrimeCrowdsSpawnerModule>(fragment);
			
			FModuleExecutor& Executor = GetModuleExecutor(executorIndex);
			FFluxPrimeCrowdsSpawnerModule& module = Executor.Data->GetMutable<FFluxPrimeCrowdsSpawnerModule>();
			module.Initialized(DataStores, hasAuthority);
			if (!module.IsAllDataValid)
			{
				UE_LOG(LogFluxPrime, Error,
					TEXT("Crowds manager %s stopped module initialization: the spawner module could not resolve its tags."),
					*GetName());
				return;
			}
			continue;
		}
	}

	if (CrowdsDataModuleIndex == INDEX_NONE)
	{
		UE_LOG(LogFluxPrime, Error, TEXT("Crowds manager %s has no data module; no buffers will be registered."), *GetName());
	}

	if (CrowdsSystemModuleIndex == INDEX_NONE)
	{
		UE_LOG(LogFluxPrime, Error, TEXT("Crowds manager %s has no systems module; no systems will run."), *GetName());
	}

	if (CrowdsSpawnerModuleIndex == INDEX_NONE)
	{
		UE_LOG(LogFluxPrime, Error, TEXT("Crowds manager %s has no spawner module; spawn requests will be ignored."), *GetName());
	}

	bModulesInitialized = CrowdsDataModuleIndex != INDEX_NONE && CrowdsSystemModuleIndex != INDEX_NONE;
	DeathEmittedRows.Reset();
	if (bModulesInitialized && hasAuthority && GetWorld()->GetNetMode() != NM_Client)
	{
		DeathEmittedRows.SetNum(DataStores.Num());
		for (int32 Archetype = 0; Archetype < DataStores.Num(); ++Archetype)
		{
			DeathEmittedRows[Archetype].Init(false, DataStores[Archetype].GetTotalEntityCount());
		}
	}
}

void UFluxPrimeCrowdsManager::InitializeComponentCrowds()
{	
	if (!GetOwner())
	{
		UE_LOG(LogFluxPrime, Error, TEXT("Crowds manager %s cannot create crowd components: it has no owning actor."), *GetName());
		return;
	}

	USceneComponent* RootComponent = GetOwner()->GetRootComponent();
	if (!RootComponent)
	{
		UE_LOG(LogFluxPrime, Error,
			TEXT("Crowds manager %s cannot create crowd components: the owning actor %s has no root component."),
			*GetName(), *GetOwner()->GetName());
		return;
	}

	// Re-initialization must not stack a second set of instance components on the same actor.
	for (TObjectPtr<UInstancedStaticMeshComponent>& Existing : CrowdsComponents)
	{
		if (IsValid(Existing)) Existing->DestroyComponent();
	}
	CrowdsComponents.Reset();
	CrowdsTypes.Reset();

	for (int i = 0; i < ResolvedCrowdIdentities.Num(); ++i)
	{
		UFluxPrimeCrowdsIdentity* identity = ResolvedCrowdIdentities[i];
		if (!identity) continue;

		const TSoftObjectPtr<UStaticMesh>* foundMesh = CrowdsMeshSoftRef.Find(identity->Identity);
		if (!foundMesh || !foundMesh->IsValid())
		{
			UE_LOG(LogFluxPrime, Error,
				TEXT("Crowds manager %s skipped archetype '%s': no loaded static mesh."),
				*GetName(), *identity->Identity.ToString());
			continue;
		}

		FName name = identity->Identity;
    		
		FAttachmentTransformRules AttachRules(
			EAttachmentRule::KeepRelative,
			EAttachmentRule::KeepRelative,
			EAttachmentRule::KeepRelative,
			false
		);
		
		UInstancedStaticMeshComponent* tempISMC = NewObject<UInstancedStaticMeshComponent>(GetOwner(), name);
		tempISMC->SetIsReplicated(false);
		tempISMC->SetStaticMesh(foundMesh->Get());
		tempISMC->AttachToComponent(RootComponent, AttachRules);
		tempISMC->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		tempISMC->ClearInstances();
		tempISMC->UpdateBounds();
		tempISMC->bReceivesDecals = false;
		tempISMC->CastShadow = false;
		tempISMC->RegisterComponent();
		tempISMC->SetHiddenInGame(false);
		CrowdsComponents.Add(tempISMC);
		
		CrowdsTypes.Add(identity->Identity, i);
		UE_LOG(LogFluxPrime, Verbose, TEXT("Registered archetype %s at index %d"), *identity->Identity.ToString(), i);
	}
	PendingCustomDataDirtyArchetypes.Init(false, CrowdsComponents.Num());
}

void UFluxPrimeCrowdsManager::InitializedPlayer()
{
	UWorld* world = GetWorld();
	if (!world)
	{
		UE_LOG(LogFluxPrime, Error,
			TEXT("Crowds manager %s cannot register targets: no world."), *GetName());
		return;
	}

	AGameStateBase* gameState = world->GetGameState<AGameStateBase>();
	if (!gameState)
	{
		UE_LOG(LogFluxPrime, Warning,
			TEXT("Crowds manager %s cannot register targets yet: no game state. Call InitializedPlayer after the game state exists."),
			*GetName());
		return;
	}

	TArray<APlayerState*> playerStates = gameState->PlayerArray;

	playerStates.Sort([](const APlayerState& A, const APlayerState& B)
	{
		return A.GetPlayerId() < B.GetPlayerId();
	});
	
	CrowdsTarget.Reset();

	for (APlayerState* pair : playerStates)
	{
		UE_LOG(LogFluxPrime, VeryVerbose, TEXT("Evaluating player state for target registration"));
		if (!IsValid(pair)) continue;

		APawn* pawn = pair->GetPawn();
		if (!pawn) continue;

		uint16 priorityPawn = 0;
		if (UFluxPrimeCrowdsTargetManager* component = pawn->FindComponentByClass<UFluxPrimeCrowdsTargetManager>())
			priorityPawn = component->GetPriorityTarget();
		
		UE_LOG(LogFluxPrime, VeryVerbose, TEXT("Resolved target priority %u"), priorityPawn);
		
		FUniqueNetIdRepl id = pair->GetUniqueId();

		FFluxPrimeTargetCatalog catalog;
		catalog.CrowdsTarget = pawn;
		catalog.CrowdsTargetID = id;
		catalog.CrowdsTargetPriority = priorityPawn;
		
		CrowdsTarget.Add(catalog);
		PlayerKillsData.FindOrAdd(id, 0);
		
		UE_LOG(LogFluxPrime, Verbose, TEXT("Registered player target id %s"), *id.ToString());
		UE_LOG(LogFluxPrime, VeryVerbose, TEXT("Added target catalog entry for %s"), *id.ToString());
	}
}

void UFluxPrimeCrowdsManager::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	
	TRACE_CPUPROFILER_EVENT_SCOPE(FluxPrime_Manager);
	
	if (!bModulesInitialized || CrowdsComponents.IsEmpty()) return;
	
	ExecuteModules(DeltaTime, DataStores);
	FlushPendingCustomDataDirty();
	FlushOutboundCosmetics();
}

void UFluxPrimeCrowdsManager::MarkCustomDataDirty(int32 Archetype)
{
	if (PendingCustomDataDirtyArchetypes.IsValidIndex(Archetype))
	{
		PendingCustomDataDirtyArchetypes[Archetype] = true;
	}
}

int32 UFluxPrimeCrowdsManager::FlushPendingCustomDataDirty()
{
	int32 NumFlushed = 0;
	for (TConstSetBitIterator<> It(PendingCustomDataDirtyArchetypes); It; ++It)
	{
		const int32 Archetype = It.GetIndex();
		PendingCustomDataDirtyArchetypes[Archetype] = false;
		if (CrowdsComponents.IsValidIndex(Archetype) && IsValid(CrowdsComponents[Archetype]))
		{
			CrowdsComponents[Archetype]->MarkRenderStateDirty();
			++NumFlushed;
		}
	}
	return NumFlushed;
}

void UFluxPrimeCrowdsManager::ResetReactionCustomData(int32 Archetype, int32 Row)
{
	WriteReactionCustomData(Archetype, Row, FluxPrimeCustomDataLayout::DefaultReactionStartTime,
		FluxPrimeCustomDataLayout::DefaultReactionAngle);
}

void UFluxPrimeCrowdsManager::WriteReactionCustomData(int32 Archetype, int32 Row, float StartTime, float Angle)
{
	if (!CanWriteReaction() || !CrowdsComponents.IsValidIndex(Archetype)) return;

	auto* Component = CrowdsComponents[Archetype].Get();
	if (!IsValid(Component) || Row < 0 || Row >= Component->GetInstanceCount()
		|| Component->NumCustomDataFloats < FluxPrimeCustomDataLayout::TotalCustomDataFloatCount) return;

	const int64 StartIndex = int64(Row) * Component->NumCustomDataFloats + FluxPrimeCustomDataLayout::ReactionStartTimeIndex;
	if (StartIndex + 1 >= Component->PerInstanceSMCustomData.Num()) return;
	if (Component->PerInstanceSMCustomData[StartIndex] == StartTime
		&& Component->PerInstanceSMCustomData[StartIndex + 1] == Angle) return;

	if (FluxPrimeCustomDataLayout::SetReaction(*Component, Row, StartTime, Angle)) MarkCustomDataDirty(Archetype);
}

bool UFluxPrimeCrowdsManager::CanWriteReaction() const
{
	const UWorld* World = GetWorld();
	bool bCanRender = FApp::CanEverRender();
#if WITH_DEV_AUTOMATION_TESTS
	bCanRender = ReactionRenderingOverride.Get(bCanRender);
#endif
	return bCanRender && World && !World->bIsTearingDown && !IsRunningDedicatedServer()
		&& World->GetNetMode() != NM_DedicatedServer;
}

UFluxPrimeCrowdsVFXSubsystem* UFluxPrimeCrowdsManager::GetSpawnVFXSubsystem(ESpawnReason& OutReason) const
{
	UWorld* World = GetWorld();
	if (bCosmeticsShuttingDown) OutReason = ESpawnReason::CosmeticShutdown;
	else if (!World) OutReason = ESpawnReason::NoWorld;
	else if (!SpawnVFXSystem) OutReason = ESpawnReason::SystemNull;
	else if (!SpawnVFXDataChannel) OutReason = ESpawnReason::ChannelNull;
	else
	{
		auto* VFX = World->GetSubsystem<UFluxPrimeCrowdsVFXSubsystem>();
		OutReason = VFX ? ESpawnReason::None : ESpawnReason::SubsystemMissing;
		return VFX;
	}
	return nullptr;
}

void UFluxPrimeCrowdsManager::LogSpawnVFXSkip(FName Context, ESpawnReason Reason)
{
	const uint64 Bit = uint64(1) << static_cast<uint8>(Reason);
	uint64& LoggedReasons = SpawnVFXLoggedSkips.FindOrAdd(Context);
	if (LoggedReasons & Bit) return;
	LoggedReasons |= Bit;
	if (Reason == ESpawnReason::SubsystemMissing || Reason == ESpawnReason::NoWorld)
	{
		UE_LOG(LogFluxPrime, Warning, TEXT("[SpawnVFX] %s Skipped Reason=%s System=%s Channel=%s"), *Context.ToString(),
			LexToString(Reason), *GetPathNameSafe(SpawnVFXSystem.Get()), *GetPathNameSafe(SpawnVFXDataChannel.Get()));
	}
	else
	{
		UE_LOG(LogFluxPrime, Verbose, TEXT("[SpawnVFX] %s Skipped Reason=%s System=%s Channel=%s"), *Context.ToString(),
			LexToString(Reason), *GetPathNameSafe(SpawnVFXSystem.Get()), *GetPathNameSafe(SpawnVFXDataChannel.Get()));
	}
}

void UFluxPrimeCrowdsManager::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	bDeathEventsShuttingDown = true;
	ClearPendingDeathEvents();
	bCosmeticsShuttingDown = true;
	ClearPendingCosmetics();

	bModulesInitialized = false;
	PendingCustomDataDirtyArchetypes.Reset();

	if (StreamingHandle.IsValid() && StreamingHandle->IsActive())
	{
		StreamingHandle->CancelHandle();
		StreamingHandle.Reset();
	}
	
	CrowdsMeshSoftRef.Empty();
	CrowdsAnimationSoftRef.Empty();

	for (auto& data : DataStores)
	{
		data.FreeManualBuffer();
	}
	
	Super::EndPlay(EndPlayReason);
}

UFluxPrimeCrowdsDeathEventChannel* UFluxPrimeCrowdsManager::GetDeathEventChannel() const
{
	return DeathEventChannel;
}

void UFluxPrimeCrowdsManager::EnqueueDeathEvent(const FVector& Location, FName Identity)
{
	const UWorld* World = GetWorld();
	if (bDeathEventsShuttingDown || !IsValid(World) || World->bIsTearingDown || World->GetNetMode() == NM_Client
		|| !GetOwner() || !GetOwner()->HasAuthority() || Location.ContainsNaN()) return;

	const auto* Subsystem = World->GetSubsystem<UFluxPrimeCrowdsWorldSubsystem>();
	if (!(IsValid(DeathEventChannel) && DeathEventChannel->HasAnyListeners())
		&& !(Subsystem && Subsystem->OnCrowdDeathsBatch.IsBound())) return;

	PendingDeathEvents.Add({Location, Identity});
	UE_LOG(LogFluxPrime, VeryVerbose, TEXT("Queued crowd death for %s at %s."), *Identity.ToString(), *Location.ToString());
}

void UFluxPrimeCrowdsManager::FlushPendingDeathEvents(const UWorld* World)
{
	if (PendingDeathEvents.IsEmpty() || bFlushingDeathEvents || bDeathEventsShuttingDown
		|| !IsValid(World) || World != GetWorld() || World->bIsTearingDown || World->GetNetMode() == NM_Client
		|| World->IsPaused() || !GetOwner() || !GetOwner()->HasAuthority()) return;

	TGuardValue<bool> Flushing(bFlushingDeathEvents, true);
	TArray<FFluxPrimeCrowdsDeathEvent> Batch = MoveTemp(PendingDeathEvents);
	PendingDeathEvents.Reset();
	UE_LOG(LogFluxPrime, VeryVerbose, TEXT("Flushing %d crowd death events for %s."), Batch.Num(), *World->GetName());

	if (const auto* Subsystem = World->GetSubsystem<UFluxPrimeCrowdsWorldSubsystem>();
		Subsystem && Subsystem->OnCrowdDeathsBatch.IsBound())
	{
		Subsystem->OnCrowdDeathsBatch.Broadcast(Batch);
	}
	if (!bDeathEventsShuttingDown && IsValid(DeathEventChannel))
	{
		DeathEventChannel->BroadcastDeaths(World, Batch);
	}
}

void UFluxPrimeCrowdsManager::ClearPendingDeathEvents()
{
	PendingDeathEvents.Reset();
}

void UFluxPrimeCrowdsManager::RequestAction(const FInstancedStruct& payload)
{
	if (!GetOwner() || !GetOwner()->HasAuthority()) return;
	UWorld* World = GetWorld();
	if (World && (World->GetNetMode() == NM_Client || World->IsPaused())) return;
	if (payload.GetScriptStruct() == FFluxPrimeCrowdsSpawnPayload::StaticStruct())
	{
		const FFluxPrimeCrowdsSpawnPayload* pair = payload.GetPtr<FFluxPrimeCrowdsSpawnPayload>();
		if (!pair || !pair->Identity || pair->TotalEntityToSpawn <= 0) return;

		FFluxPrimeCrowdsSpawnerModule* spawnerModule = FindModule<FFluxPrimeCrowdsSpawnerModule>(CrowdsSpawnerModuleIndex);
		if (!spawnerModule) return;

		FFluxPrimeCrowdsSpawnerComponentContext context;
		context.crowdsTypes = &CrowdsTypes;
		context.dataStores = &DataStores;
		context.identity = pair->Identity;
		context.rotation = pair->Rotation;
		context.newState = pair->NewState;
		context.getStateID = [this](FGameplayTag Identity)
		{
			return GetStateID(Identity);
		};
		context.resetPresentation = [this](int32 Archetype, int32 Row) { ResetSpawnPresentation(Archetype, Row); };

		// Only locations the spawner actually activated may reach the clients.
		TArray<FVector_NetQuantize10> listSpawnLocation;
		listSpawnLocation.Reserve(FMath::Min(pair->TotalEntityToSpawn, 4096));
		ESpawnReason LookupReason;
		auto* VFX = GetSpawnVFXSubsystem(LookupReason);
		if (!VFX && (SpawnVFXSystem || SpawnVFXDataChannel)) LogSpawnVFXSkip(TEXT("RequestAction"), LookupReason);
		FSpawnVFXActionLog SpawnLog;
	
		for (int i = 0; i < pair->TotalEntityToSpawn; ++i)
		{
			const FVector resultLocation = UKismetMathLibrary::RandomPointInBoundingBox(pair->Location, pair->RandomBoundingBox);
		
			context.location = resultLocation;
			if (!spawnerModule->SpawnCrowd(context)) continue;

			SpawnLog.RecordActivation(VFX, SpawnVFXSystem, SpawnVFXDataChannel, context.location, SpawnVFXHeightOffset, MaxSpawnVFXPerTick);
			listSpawnLocation.Add(resultLocation);
		}
		SpawnLog.Log(TEXT("RequestAction"), World, VFX, SpawnVFXSystem, SpawnVFXDataChannel, LookupReason);

		if (listSpawnLocation.IsEmpty()) return;
	
		FFluxPrimeCrowdsSpawnActionPayload data;
		data.Identity = pair->Identity;
		data.Locations = MoveTemp(listSpawnLocation);
		data.Rotation = pair->Rotation;
		data.NewState = pair->NewState;
	
		DispatchPayload(FInstancedStruct::Make(data));
	}
	
	if (payload.GetScriptStruct() == FFluxPrimeCrowdsShootRayPayload::StaticStruct())
	{
		const FFluxPrimeCrowdsShootRayPayload* pair = payload.GetPtr<FFluxPrimeCrowdsShootRayPayload>();
		if (!pair) return;

		FFluxPrimeCrowdsSystemsModule* systemsModule = FindModule<FFluxPrimeCrowdsSystemsModule>(CrowdsSystemModuleIndex);
		if (!systemsModule) return;

		auto* raycastSystem = systemsModule->GetSystem<FFluxPrimeRaycastSystem>();
		auto* healthSystem = systemsModule->GetSystem<FFluxPrimeHealthSystem>();
		if (!raycastSystem || !healthSystem) return;
		
		int32 entityType = INDEX_NONE;
		int32 entityIndex = INDEX_NONE;
		FVector selectedEntityLocation = FVector::ZeroVector;
		const FVector hitDirection = pair->EndRayLocation - pair->StartRayLocation;
		if (pair->StartRayLocation.ContainsNaN() || pair->EndRayLocation.ContainsNaN() || hitDirection.ContainsNaN()) return;

		raycastSystem->ShootRay(DataStores, pair->StartRayLocation, pair->EndRayLocation, entityType, entityIndex, selectedEntityLocation);
		if (selectedEntityLocation.ContainsNaN() || !DataStores.IsValidIndex(entityType) || entityIndex < 0
			|| entityIndex >= DataStores[entityType].GetActiveEntityCount() || !healthSystem->IsAllDataValid
			|| !healthSystem->EntityDataDamageTakenID.IsValidIndex(entityType)
			|| !healthSystem->EntityDataHealthID.IsValidIndex(entityType)
			|| !healthSystem->EntityDataConditionAliveID.IsValidIndex(entityType)) return;

		FFluxPrimeArchetypeDataStore& store = DataStores[entityType];
		const int16 damageID = healthSystem->EntityDataDamageTakenID[entityType];
		const int16 healthID = healthSystem->EntityDataHealthID[entityType];
		const int16 aliveID = healthSystem->EntityDataConditionAliveID[entityType];
		if (!store.IsValidBufferIndex(damageID) || !store.IsValidBufferIndex(healthID) || !store.IsValidBufferIndex(aliveID)
			|| entityIndex >= store.GetElementCount(damageID) || entityIndex >= store.GetElementCount(healthID)
			|| entityIndex >= store.GetElementCount(aliveID)) return;

		const auto* damageTaken = reinterpret_cast<const FFluxPrimeWrapperInt16*>(store.GetRawBufferData(damageID));
		const auto* health = reinterpret_cast<const FFluxPrimeWrapperInt16*>(store.GetRawBufferData(healthID));
		const auto* alive = reinterpret_cast<const FFluxPrimeWrapperBool*>(store.GetRawBufferData(aliveID));
		if (!damageTaken || !health || !alive) return;

		const int32 committedHealth = health[entityIndex].ValueInt16;
		const int32 priorDamage = damageTaken[entityIndex].ValueInt16;
		const bool bWasAlive = alive[entityIndex].ValueBool && committedHealth > 0;
		const int64 projectedDamage = static_cast<int64>(priorDamage) + pair->CrowdDamageTaken;
		const int64 postHitHealth = committedHealth - projectedDamage;

		// Keep both the accumulated damage and the next Health tick's subtraction representable.
		const int32 minDamage = FMath::Max<int32>(MIN_int16, committedHealth - MAX_int16);
		const int32 maxDamage = FMath::Min<int32>(MAX_int16, committedHealth - MIN_int16);
		const int32 acceptedDamage = static_cast<int32>(FMath::Clamp<int64>(projectedDamage, minDamage, maxDamage)) - priorDamage;
		int32 remainingDamage = acceptedDamage;
		do
		{
			// Each step moves the int16 accumulator toward its representable target.
			const int16 step = static_cast<int16>(FMath::Clamp<int32>(remainingDamage, MIN_int16, MAX_int16));
			healthSystem->TakeDamage(store, entityType, entityIndex, step);
			remainingDamage -= step;
		}
		while (remainingDamage != 0);

		const int32 postWritePendingDamage = damageTaken[entityIndex].ValueInt16;
		const int32 EffectiveHPBefore = bWasAlive ? FMath::Max(0, committedHealth - priorDamage) : 0;
		const int32 EffectiveHPAfter = bWasAlive ? FMath::Max(0, committedHealth - postWritePendingDamage) : 0;
		const int32 ActualHealthLost = pair->CrowdDamageTaken > 0 ? FMath::Max(0, EffectiveHPBefore - EffectiveHPAfter) : 0;
		const FFluxPrimeCrowdsDamageEvent DamageEvent{ActualHealthLost, pair->UniqueId};

		if (pair->CrowdDamageTaken > 0 && postHitHealth > 0)
		{
			if (auto* knockbackSystem = systemsModule->GetSystem<FFluxPrimeCrowdsKnockbackSystem>();
				knockbackSystem && knockbackSystem->IsAllDataValid)
			{
				const int32 maxHealth = ResolvedCrowdIdentities.IsValidIndex(entityType) && ResolvedCrowdIdentities[entityType]
					? ResolvedCrowdIdentities[entityType]->Health
					: 0;
				// Hit VFX takes its planar Direction and ImpulseSpeed from ApplyHitKnockback's AppliedVelocityDelta.
				const FVector delta = knockbackSystem->ApplyHitKnockback(
					DataStores, entityType, entityIndex, hitDirection, maxHealth).AppliedVelocityDelta;
				const double impulseSpeed = delta.Size2D();
				if (World && !delta.ContainsNaN() && FMath::IsFinite(impulseSpeed)
					&& impulseSpeed > UE_KINDA_SMALL_NUMBER)
				{
					const double BoundedSpeed = FMath::Min(impulseSpeed, double(knockbackSystem->MaxKnockbackSpeed));
					if (World->GetNetMode() != NM_Standalone && OutboundPayload.IsBound())
					{
						StageHitCosmetic(entityType, entityIndex, selectedEntityLocation, delta, BoundedSpeed);
					}
					WriteReactionCustomData(entityType, entityIndex, static_cast<float>(World->GetTimeSeconds()),
						static_cast<float>(FMath::Atan2(delta.Y, delta.X)));
					if (HitVFXDataChannel)
					{
						if (auto* VFX = World->GetSubsystem<UFluxPrimeCrowdsVFXSubsystem>())
						{
							VFX->QueueHitVFX(HitVFXDataChannel,
								{ selectedEntityLocation + FVector::UpVector * HitVFXHeightOffset,
									delta.GetSafeNormal2D(), BoundedSpeed });
						}
					}
				}
			}
		}

		auto* killEventSystem = systemsModule->GetSystem<FFluxPrimeCrowdsKillEventSystem>();
		const int16 killEventDamage = static_cast<int16>(FMath::Clamp<int32>(acceptedDamage, MIN_int16, MAX_int16));
		if (killEventSystem && committedHealth - priorDamage > 0
			&& killEventSystem->CheckKillEvent(store, entityType, entityIndex, killEventDamage))
		{
			int32& valueKill = PlayerKillsData.FindOrAdd(pair->UniqueId);
			valueKill++;

			FFluxPrimeCrowdsKillDataPayload data;
			data.PlayerId = pair->UniqueId;
			data.PlayerKillCount = valueKill;

			const UFluxPrimeCrowdsIdentity* Identity = ResolvedCrowdIdentities.IsValidIndex(entityType)
				? ResolvedCrowdIdentities[entityType].Get() : nullptr;
			EnqueueDeathEvent(selectedEntityLocation, IsValid(Identity) ? Identity->Identity : NAME_None);

			DispatchPayload(FInstancedStruct::Make(data));
		}

		// Listeners may request another hit, so publish after the row writes and kill hooks.
		if (ActualHealthLost > 0 && IsValid(World))
		{
			if (auto* Subsystem = World->GetSubsystem<UFluxPrimeCrowdsWorldSubsystem>();
				IsValid(Subsystem) && Subsystem->OnCrowdDamageReceived.IsBound())
			{
				Subsystem->BroadcastCrowdDamageReceived(DamageEvent);
			}
		}
		return;
	}
	
	if (payload.GetScriptStruct() == FFluxPrimeCrowdsUpdatePriorityActionPayload::StaticStruct())
	{
		const FFluxPrimeCrowdsUpdatePriorityActionPayload* pair = payload.GetPtr<FFluxPrimeCrowdsUpdatePriorityActionPayload>();
		if (!pair) return;

		for (auto& pairTarget : CrowdsTarget)
		{
			if (pairTarget.CrowdsTargetID != pair->PlayerID) continue;
			
			pairTarget.CrowdsTargetPriority = static_cast<uint16>(FMath::Max(0, pair->NewPriority));
		}
	}
}

void UFluxPrimeCrowdsManager::HandleSpawnAction(const FInstancedStruct& payload)
{
	const UWorld* World = GetWorld();
	if (!World || World->GetNetMode() != NM_Client)
	{
		if (World && World->GetNetMode() == NM_ListenServer)
		{
			LogSpawnVFXSkip(TEXT("HandleSpawnAction receive-side emission (already handled by authority)"), ESpawnReason::ListenServerReceive);
		}
		else if (!World && (SpawnVFXSystem || SpawnVFXDataChannel)) LogSpawnVFXSkip(TEXT("HandleSpawnAction"), ESpawnReason::NoWorld);
		return;
	}

	FFluxPrimeCrowdsSpawnerModule* spawnerModule = FindModule<FFluxPrimeCrowdsSpawnerModule>(CrowdsSpawnerModuleIndex);
	if (!spawnerModule) return;

	const FFluxPrimeCrowdsSpawnActionPayload& data = payload.Get<FFluxPrimeCrowdsSpawnActionPayload>();

	FFluxPrimeCrowdsSpawnerComponentContext context;
	context.crowdsTypes = &CrowdsTypes;
	context.dataStores = &DataStores;
	context.identity = data.Identity;
	context.rotation = data.Rotation;
	context.newState = data.NewState;
	context.getStateID = [this](FGameplayTag Identity)
	{
		return GetStateID(Identity);
	};
	context.resetPresentation = [this](int32 Archetype, int32 Row) { ResetReactionCustomData(Archetype, Row); };
	ESpawnReason LookupReason;
	auto* VFX = GetSpawnVFXSubsystem(LookupReason);
	if (!VFX && (SpawnVFXSystem || SpawnVFXDataChannel)) LogSpawnVFXSkip(TEXT("HandleSpawnAction"), LookupReason);
	FSpawnVFXActionLog SpawnLog;
	
	for (auto& pairLocation : data.Locations)
	{
		context.location = pairLocation;
		if (!spawnerModule->SpawnNetCrowd(context)) continue;
		SpawnLog.RecordActivation(VFX, SpawnVFXSystem, SpawnVFXDataChannel, context.location, SpawnVFXHeightOffset, MaxSpawnVFXPerTick);
	}
	SpawnLog.Log(TEXT("HandleSpawnAction"), World, VFX, SpawnVFXSystem, SpawnVFXDataChannel, LookupReason);
}

void UFluxPrimeCrowdsManager::HandleSnapshotPayload(const FInstancedStruct& payload)
{
	FFluxPrimeCrowdsSystemsModule* systemsModule = FindModule<FFluxPrimeCrowdsSystemsModule>(CrowdsSystemModuleIndex);
	if (!systemsModule) return;

	auto* snapshotSystem = systemsModule->GetSystem<FFluxPrimeCrowdsSnapshotSystem>();
	if (!snapshotSystem) return;
	
	// Sequence filtering, bounds checks, and the apply itself all live in the snapshot system.
	snapshotSystem->ApplyPayload(DataStores, payload);
}

void UFluxPrimeCrowdsManager::HandleKillAction(const FInstancedStruct& payload)
{
	const FFluxPrimeCrowdsKillDataPayload& data = payload.Get<FFluxPrimeCrowdsKillDataPayload>();
	
	PlayerKillsData.Add(data.PlayerId, data.PlayerKillCount);
}

#if !UE_BUILD_SHIPPING
TConstArrayView<FFluxPrimeDebugArchetypeMeta> UFluxPrimeCrowdsManager::GetDebugArchetypeMeta()
{
	DebugArchetypeMeta.Reset();
	for (const auto& Identity : ResolvedCrowdIdentities)
		DebugArchetypeMeta.Add({Identity ? Identity->Identity : NAME_None, Identity ? Identity->Health : 0});
	return DebugArchetypeMeta;
}
#endif
