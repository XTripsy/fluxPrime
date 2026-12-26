#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SceneComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Framework/Configurations/FluxPrimeEntityCatalogConfiguration.h"
#include "Framework/Configurations/FluxPrimeModuleConfiguration.h"
#include "Framework/Configurations/FluxPrimeStateConfiguration.h"
#include "Framework/Configurations/FluxPrimeSystemsConfiguration.h"
#include "Framework/Core/FluxPrimeController.h"
#include "Framework/Core/FluxPrimeManager.h"
#include "Framework/Core/FluxPrimeWorldSubsystem.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperInt.h"
#include "Framework/Modules/FluxPrimeSystemsModule.h"
#include "Misc/ScopeExit.h"
#include "NativeGameplayTags.h"
#include "Tests/FluxPrimeGenericRuntimeBootTestTypes.h"

UE_DEFINE_GAMEPLAY_TAG_STATIC(TagBootCounter, "FluxPrime.Test.GenericBoot.Counter");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagBootStateIdle, "FluxPrime.Test.GenericBoot.State.Idle");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagBootStateWalk, "FluxPrime.Test.GenericBoot.State.Walk");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagBootStateWait, "FluxPrime.Test.GenericBoot.State.Wait");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagBootNotifyStep, "FluxPrime.Test.GenericBoot.Notify.Step");

namespace
{
void RegisterBootTestDataModuleInitializer(UFluxPrimeManager& Manager)
{
	Manager.RegisterModuleInitializer(
		FFluxPrimeBootTestDataModule::StaticStruct(),
		[](FInstancedStruct& Fragment, const FFluxPrimeModuleInitContext& Context) -> bool
		{
			FFluxPrimeBootTestDataModule* DataModule = Fragment.GetMutablePtr<FFluxPrimeBootTestDataModule>();
			if (!DataModule || !Context.DataStores || !Context.EntityCatalog)
			{
				return false;
			}

			++DataModule->InitCount;
			DataModule->CapturedComponentCount = Context.Components ? Context.Components->Num() : 0;
			DataModule->CapturedAnimationCount = Context.ResolvedAnimationData ? Context.ResolvedAnimationData->Num() : 0;
			DataModule->CapturedStateTagCount = Context.GlobalStateTags.Num();
			DataModule->CapturedNotifyTagCount = Context.GlobalNotifyTags.Num();

			const int32 ArchetypeCount = Context.EntityCatalog->Num();
			Context.DataStores->Reset();
			Context.DataStores->SetNum(ArchetypeCount);

			for (int32 Index = 0; Index < ArchetypeCount; ++Index)
			{
				const int32 PoolTotal = (*Context.EntityCatalog)[Index].TotalEntityOnPool;
				FFluxPrimeArchetypeDataStore& Store = (*Context.DataStores)[Index];
				Store.SetTotalEntityCount(PoolTotal);
				Store.SetActiveEntityCount(FMath::Min(Index == 0 ? 2 : 1, PoolTotal));
				if (!Store.AddBuffer(DataModule->CounterTag, FFluxPrimeWrapperInt32::StaticStruct(),
					sizeof(FFluxPrimeWrapperInt32), PoolTotal))
				{
					DataModule->IsAllDataValid = false;
					return false;
				}
			}

			DataModule->IsAllDataValid = true;
			return true;
		});
}
} // namespace

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FFluxPrimeGenericRuntimeBootAndTeardownTest,
	"FluxPrime.Core.GenericRuntime.BootExecuteAndTeardown",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeGenericRuntimeBootAndTeardownTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("Transient game world created"), World))
	{
		return false;
	}
	ON_SCOPE_EXIT
	{
		World->DestroyWorld(false);
	};

	UFluxPrimeWorldSubsystem* WorldSubsystem = World->GetSubsystem<UFluxPrimeWorldSubsystem>();
	if (!TestNotNull(TEXT("World owns UFluxPrimeWorldSubsystem"), WorldSubsystem))
	{
		return false;
	}

	AFluxPrimeController* Controller = World->SpawnActor<AFluxPrimeController>();
	if (!TestNotNull(TEXT("AFluxPrimeController spawned"), Controller))
	{
		return false;
	}

	UFluxPrimeManager* Manager = Controller->GetEntityManager();
	if (!TestNotNull(TEXT("Controller owns UFluxPrimeManager"), Manager))
	{
		return false;
	}

	// Verify WorldSubsystem discovery and OnWorldInitializedActors caching.
	TestEqual(TEXT("WorldSubsystem resolves controller before broadcast"),
		WorldSubsystem->GetPrimaryController(), Controller);
	TestEqual(TEXT("WorldSubsystem resolves primary manager before broadcast"),
		WorldSubsystem->GetPrimaryManager(), Manager);

	FWorldDelegates::OnWorldInitializedActors.Broadcast(UWorld::FActorsInitializedParams(World, false));
	TestEqual(TEXT("WorldSubsystem caches controller on OnWorldInitializedActors"),
		WorldSubsystem->GetPrimaryController(), Controller);
	TestEqual(TEXT("WorldSubsystem caches primary manager on OnWorldInitializedActors"),
		WorldSubsystem->GetPrimaryManager(), Manager);

	// Build two domain-neutral entity configs (no fluxPrimeCrowds dependency).
	UStaticMesh* MeshA = NewObject<UStaticMesh>(Controller);
	UStaticMesh* MeshB = NewObject<UStaticMesh>(Controller);

	UFluxPrimeStateConfiguration* StateConfigA = NewObject<UFluxPrimeStateConfiguration>(Controller);
	{
		FFluxPrimeStateDataEditor Idle;
		Idle.IdentityState = TagBootStateIdle;
		StateConfigA->StateData.Add(Idle);

		FFluxPrimeStateDataEditor Walk;
		Walk.IdentityState = TagBootStateWalk;
		StateConfigA->StateData.Add(Walk);
	}

	UFluxPrimeStateConfiguration* StateConfigB = NewObject<UFluxPrimeStateConfiguration>(Controller);
	{
		FFluxPrimeStateDataEditor WalkDup;
		WalkDup.IdentityState = TagBootStateWalk;
		StateConfigB->StateData.Add(WalkDup);

		FFluxPrimeStateDataEditor Wait;
		Wait.IdentityState = TagBootStateWait;
		StateConfigB->StateData.Add(Wait);
	}

	UFluxPrimeAnimationData* AnimDataA = NewObject<UFluxPrimeAnimationData>(Controller);
	{
		FFluxPrimeAnimationDefinition Def;
		Def.StateTag = TagBootStateWalk;
		FFluxPrimeAnimationNotify Notify;
		Notify.AnimationNotifyTag = TagBootNotifyStep;
		Notify.AnimationNotifyFrame = 3;
		Def.Notifies.Add(Notify);
		AnimDataA->DataAnimations.Add(Def);
	}

	UFluxPrimeGenericBootTestEntityConfig* EntityA = NewObject<UFluxPrimeGenericBootTestEntityConfig>(Controller);
	EntityA->Identity = FName(TEXT("PedestrianA"));
	EntityA->Size = FFluxPrimeIntRange(35);
	EntityA->Mesh = MeshA;
	EntityA->StateIdentity = StateConfigA;
	EntityA->AnimationData = AnimDataA;
	EntityA->bEmitAnimationSlot = true;
	EntityA->bRequireAnimation = true;

	UFluxPrimeGenericBootTestEntityConfig* EntityB = NewObject<UFluxPrimeGenericBootTestEntityConfig>(Controller);
	EntityB->Identity = FName(TEXT("PedestrianB"));
	EntityB->Size = FFluxPrimeIntRange(40);
	EntityB->Mesh = MeshB;
	EntityB->StateIdentity = StateConfigB;
	EntityB->bEmitAnimationSlot = true;
	EntityB->bRequireAnimation = false;

	UFluxPrimeEntityCatalogConfiguration* Catalog = NewObject<UFluxPrimeEntityCatalogConfiguration>(Controller);
	{
		FFluxPrimeArchetypeEntityCatalog EntryA;
		EntryA.EntityIdentity = EntityA;
		EntryA.TotalEntityOnPool = 6;
		Catalog->ArchetypeEntityCatalog.Add(EntryA);

		FFluxPrimeArchetypeEntityCatalog EntryB;
		EntryB.EntityIdentity = EntityB;
		EntryB.TotalEntityOnPool = 4;
		Catalog->ArchetypeEntityCatalog.Add(EntryB);
	}

	// Build SystemsConfiguration with a custom counter system executed via FFluxPrimeSystemsModule.
	UFluxPrimeSystemsConfiguration* SystemsConfig = NewObject<UFluxPrimeSystemsConfiguration>(Controller);
	{
		FInstancedStruct CounterFrag = FInstancedStruct::Make<FFluxPrimeBootTestCounterSystem>();
		auto& CounterSys = CounterFrag.GetMutable<FFluxPrimeBootTestCounterSystem>();
		CounterSys.AvailableOnLocalServer = true;
		CounterSys.AvailableOnLocalClient = false;
		CounterSys.CounterConfig.EntityDataTag = TagBootCounter;
		CounterSys.CounterConfig.ExpectedStructType = FFluxPrimeWrapperInt32::StaticStruct();
		CounterSys.IncrementPerTick = 5;
		SystemsConfig->SystemFragments.Add(MoveTemp(CounterFrag));
	}

	UFluxPrimeModuleConfiguration* OriginalModuleConfig = NewObject<UFluxPrimeModuleConfiguration>(Controller);
	{
		FFluxPrimeBootTestDataModule DataModule;
		DataModule.CounterTag = TagBootCounter;
		OriginalModuleConfig->ModuleFragments.Add(FInstancedStruct::Make(DataModule));

		FFluxPrimeSystemsModule SystemsModule;
		SystemsModule.SetSystemsConfiguration(SystemsConfig);
		OriginalModuleConfig->ModuleFragments.Add(FInstancedStruct::Make(SystemsModule));
	}

	RegisterBootTestDataModuleInitializer(*Manager);
	Manager->SetManagerConfiguration(OriginalModuleConfig);
	Manager->SetEntityCatalogIdentity(Catalog);

	// DispatchBeginPlay triggers AFluxPrimeController::BeginPlay -> PreLoading + EntityDebug->BindManager.
	Controller->DispatchBeginPlay();

	// 1. Unconditional DuplicateObject isolation.
	TestTrue(TEXT("ManagerConfiguration was duplicated unconditionally"),
		Manager->GetManagerConfiguration() != nullptr && Manager->GetManagerConfiguration() != OriginalModuleConfig);
	TestEqual(TEXT("Duplicated ManagerConfiguration is outered to Manager"),
		Manager->GetManagerConfiguration()->GetOuter(), static_cast<UObject*>(Manager));
	TestEqual(TEXT("Original ModuleConfiguration asset remained unmutated"),
		OriginalModuleConfig->ModuleFragments[0].Get<FFluxPrimeBootTestDataModule>().InitCount, 0);

	// 2. Runtime initialized cleanly with zero pending streaming.
	TestTrue(TEXT("Manager finished initialization"), Manager->IsInitialized());
	TestFalse(TEXT("No streaming handle left active"), Manager->HasPendingStreaming());

	// 3. Plain NoCollision ISMC pool creation per archetype.
	const TArray<TObjectPtr<UInstancedStaticMeshComponent>>& Components = Manager->GetEntityComponents();
	TestEqual(TEXT("One ISMC created per archetype"), Components.Num(), 2);
	if (Components.Num() == 2)
	{
		for (int32 Index = 0; Index < 2; ++Index)
		{
			UInstancedStaticMeshComponent* Pool = Components[Index];
			TestNotNull(TEXT("ISMC pool is non-null"), Pool);
			if (!Pool)
			{
				continue;
			}

			TestEqual(TEXT("Pool is plain UInstancedStaticMeshComponent"),
				Pool->GetClass(), UInstancedStaticMeshComponent::StaticClass());
			TestEqual(TEXT("Pool has NoCollision"), Pool->GetCollisionEnabled(), ECollisionEnabled::NoCollision);
			TestEqual(TEXT("Pool NumCustomDataFloats == 6"), Pool->NumCustomDataFloats, 6);
			TestFalse(TEXT("Pool CastShadow == false"), Pool->CastShadow != 0);
			TestFalse(TEXT("Pool bReceivesDecals == false"), Pool->bReceivesDecals != 0);
			TestTrue(TEXT("Pool is registered"), Pool->IsRegistered());
		}

		TestEqual(TEXT("Archetype 0 mesh assigned"), Components[0]->GetStaticMesh().Get(), MeshA);
		TestEqual(TEXT("Archetype 1 mesh assigned"), Components[1]->GetStaticMesh().Get(), MeshB);
	}

	// 4. Global StateID and NotifyTags tables populated and deduplicated.
	TestEqual(TEXT("StateTable contains 3 unique states"), Manager->GetStateTable().Num(), 3);
	TestEqual(TEXT("State Idle == 0"), Manager->GetStateTable().FindStateID(TagBootStateIdle), 0);
	TestEqual(TEXT("State Walk == 1"), Manager->GetStateTable().FindStateID(TagBootStateWalk), 1);
	TestEqual(TEXT("State Wait == 2"), Manager->GetStateTable().FindStateID(TagBootStateWait), 2);
	TestEqual(TEXT("NotifyTags contains 1 unique notify"), Manager->GetNotifyTags().Num(), 1);
	if (Manager->GetNotifyTags().Num() == 1)
	{
		TestEqual(TEXT("Notify Step registered"), Manager->GetNotifyTags()[0], TagBootNotifyStep.GetTag());
	}

	// 5. Role indices and FindModule / FindModuleByType.
	TestEqual(TEXT("DataModuleIndex == 0"), Manager->GetDataModuleIndex(), 0);
	TestEqual(TEXT("SystemsModuleIndex == 1"), Manager->GetSystemsModuleIndex(), 1);
	TestEqual(TEXT("SpawnerModuleIndex == INDEX_NONE"), Manager->GetSpawnerModuleIndex(), INDEX_NONE);

	FFluxPrimeBootTestDataModule* ResolvedDataModule = Manager->FindModule<FFluxPrimeBootTestDataModule>(0);
	FFluxPrimeSystemsModule* ResolvedSystemsModule = Manager->FindModule<FFluxPrimeSystemsModule>(1);
	TestNotNull(TEXT("FindModule resolves Data module"), ResolvedDataModule);
	TestNotNull(TEXT("FindModule resolves Systems module"), ResolvedSystemsModule);
	TestEqual(TEXT("FindModuleByType matches cached index"),
		Manager->FindModuleByType<FFluxPrimeSystemsModule>(), ResolvedSystemsModule);
	if (ResolvedDataModule)
	{
		TestEqual(TEXT("Data module initializer ran once"), ResolvedDataModule->InitCount, 1);
		TestEqual(TEXT("Data module saw 2 ISMCs"), ResolvedDataModule->CapturedComponentCount, 2);
		TestEqual(TEXT("Data module saw 2 animation slots"), ResolvedDataModule->CapturedAnimationCount, 2);
		TestEqual(TEXT("Data module saw 3 state tags"), ResolvedDataModule->CapturedStateTagCount, 3);
		TestEqual(TEXT("Data module saw 1 notify tag"), ResolvedDataModule->CapturedNotifyTagCount, 1);
	}

	// 6. Debug archetype metadata.
#if !UE_BUILD_SHIPPING
	const TConstArrayView<FFluxPrimeDebugArchetypeMeta> DebugMeta = Manager->GetDebugArchetypeMeta();
	TestEqual(TEXT("DebugArchetypeMeta has 2 entries"), DebugMeta.Num(), 2);
	if (DebugMeta.Num() == 2)
	{
		TestEqual(TEXT("Archetype 0 debug name"), DebugMeta[0].Name, FName(TEXT("PedestrianA")));
		TestEqual(TEXT("Archetype 1 debug name"), DebugMeta[1].Name, FName(TEXT("PedestrianB")));
	}
#endif

	// 7. ExecuteModules runs registered modules through TickComponent.
	Manager->TickComponent(0.016f, LEVELTICK_All, nullptr);
	Manager->TickComponent(0.016f, LEVELTICK_All, nullptr);

	const TArray<FFluxPrimeArchetypeDataStore>& Stores = Manager->GetDataStores();
	TestEqual(TEXT("Two archetype DataStores allocated"), Stores.Num(), 2);
	if (Stores.Num() == 2)
	{
		int16 CounterId0 = INDEX_NONE;
		int16 CounterId1 = INDEX_NONE;
		TestTrue(TEXT("Store 0 counter resolves"),
			Stores[0].TryResolveTag(TagBootCounter, FFluxPrimeWrapperInt32::StaticStruct(), CounterId0));
		TestTrue(TEXT("Store 1 counter resolves"),
			Stores[1].TryResolveTag(TagBootCounter, FFluxPrimeWrapperInt32::StaticStruct(), CounterId1));

		const auto* Buf0 = reinterpret_cast<const FFluxPrimeWrapperInt32*>(Stores[0].GetRawBufferData(CounterId0));
		const auto* Buf1 = reinterpret_cast<const FFluxPrimeWrapperInt32*>(Stores[1].GetRawBufferData(CounterId1));
		TestEqual(TEXT("Store 0 row 0 incremented twice (+10)"), Buf0[0].ValueInt32, 10);
		TestEqual(TEXT("Store 0 row 1 incremented twice (+10)"), Buf0[1].ValueInt32, 10);
		TestEqual(TEXT("Store 0 inactive row 2 untouched"), Buf0[2].ValueInt32, 0);
		TestEqual(TEXT("Store 1 row 0 incremented twice (+10)"), Buf1[0].ValueInt32, 10);
		TestEqual(TEXT("Store 1 inactive row 1 untouched"), Buf1[1].ValueInt32, 0);
	}

	// 8. WorldSubsystem::RequestAction dispatches to UFluxPrimeManager::RequestAction.
	int32 ReceivedActionCode = 0;
	Manager->RegisterActionHandler(
		FFluxPrimeBootTestActionPayload::StaticStruct(),
		[&ReceivedActionCode](const FInstancedStruct& Payload)
		{
			if (const FFluxPrimeBootTestActionPayload* Action = Payload.GetPtr<FFluxPrimeBootTestActionPayload>())
			{
				ReceivedActionCode = Action->ActionCode;
			}
		});

	FFluxPrimeBootTestActionPayload ActionPayload;
	ActionPayload.ActionCode = 42;
	WorldSubsystem->RequestAction(FInstancedStruct::Make(ActionPayload));
	TestEqual(TEXT("WorldSubsystem RequestAction routed payload to Manager"), ReceivedActionCode, 42);

	// 9. Re-initialization does not stack ISMCs or duplicate global tags.
	Manager->PreLoading();
	TestTrue(TEXT("Re-init succeeded"), Manager->IsInitialized());
	TestEqual(TEXT("Re-init preserves exactly 2 ISMCs"), Manager->GetEntityComponents().Num(), 2);
	TestEqual(TEXT("Re-init preserves 3 unique states"), Manager->GetStateTable().Num(), 3);
	TestEqual(TEXT("Re-init preserves 1 unique notify"), Manager->GetNotifyTags().Num(), 1);

	// 10. EndPlay cleanup frees SoA buffers, cancels streaming, and disables ticking.
	Manager->EndPlay(EEndPlayReason::EndPlayInEditor);
	TestFalse(TEXT("EndPlay clears bModulesInitialized"), Manager->IsInitialized());
	TestFalse(TEXT("EndPlay leaves no active streaming handle"), Manager->HasPendingStreaming());
	TestEqual(TEXT("EndPlay frees and clears DataStores"), Manager->GetDataStores().Num(), 0);
	TestEqual(TEXT("EndPlay clears EntityComponents"), Manager->GetEntityComponents().Num(), 0);

	// Ticking after EndPlay must be a safe no-op.
	Manager->TickComponent(0.016f, LEVELTICK_All, nullptr);
	TestEqual(TEXT("Tick after EndPlay leaves DataStores empty"), Manager->GetDataStores().Num(), 0);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FFluxPrimeGenericRuntimeValidationAndOverrideTest,
	"FluxPrime.Core.GenericRuntime.ValidationFailureAndVirtualOverride",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeGenericRuntimeValidationAndOverrideTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("Transient game world created"), World))
	{
		return false;
	}
	ON_SCOPE_EXIT
	{
		World->DestroyWorld(false);
	};

	// 1. WorldSubsystem RequestAction warns gracefully when no AFluxPrimeController exists.
	UFluxPrimeWorldSubsystem* Subsystem = World->GetSubsystem<UFluxPrimeWorldSubsystem>();
	TestNotNull(TEXT("WorldSubsystem exists without controller"), Subsystem);
	if (Subsystem)
	{
		TestNull(TEXT("No primary controller when none spawned"), Subsystem->GetPrimaryController());
		TestNull(TEXT("No primary manager when none spawned"), Subsystem->GetPrimaryManager());
		Subsystem->RequestAction(FInstancedStruct::Make<FFluxPrimeBootTestActionPayload>());
	}

	// 2. Validation error paths on UFluxPrimeManager.
	AActor* Owner = World->SpawnActor<AActor>();
	USceneComponent* Root = NewObject<USceneComponent>(Owner);
	Root->RegisterComponent();
	Owner->SetRootComponent(Root);

	UFluxPrimeManager* Manager = NewObject<UFluxPrimeManager>(Owner);
	Manager->RegisterComponent();

	AddExpectedError(TEXT("ManagerConfiguration is not set"), EAutomationExpectedErrorFlags::Contains, 1);
	Manager->PreLoading();
	TestFalse(TEXT("Missing ManagerConfiguration leaves manager uninitialized"), Manager->IsInitialized());

	UFluxPrimeModuleConfiguration* ModuleConfig = NewObject<UFluxPrimeModuleConfiguration>(Owner);
	Manager->SetManagerConfiguration(ModuleConfig);
	AddExpectedError(TEXT("EntityCatalogIdentity is not set"), EAutomationExpectedErrorFlags::Contains, 1);
	Manager->PreLoading();
	TestFalse(TEXT("Missing EntityCatalogIdentity leaves manager uninitialized"), Manager->IsInitialized());

	UFluxPrimeEntityCatalogConfiguration* Catalog = NewObject<UFluxPrimeEntityCatalogConfiguration>(Owner);
	Manager->SetEntityCatalogIdentity(Catalog);
	AddExpectedError(TEXT("the entity catalog is empty"), EAutomationExpectedErrorFlags::Contains, 1);
	Manager->PreLoading();
	TestFalse(TEXT("Empty catalog leaves manager uninitialized"), Manager->IsInitialized());

	// Required Animation slot missing -> aborts before module initialization.
	UFluxPrimeGenericBootTestEntityConfig* MissingAnimEntity = NewObject<UFluxPrimeGenericBootTestEntityConfig>(Owner);
	MissingAnimEntity->Identity = FName(TEXT("MissingAnim"));
	MissingAnimEntity->Mesh = NewObject<UStaticMesh>(Owner);
	MissingAnimEntity->bEmitAnimationSlot = true;
	MissingAnimEntity->bRequireAnimation = true;
	{
		FFluxPrimeArchetypeEntityCatalog Entry;
		Entry.EntityIdentity = MissingAnimEntity;
		Entry.TotalEntityOnPool = 2;
		Catalog->ArchetypeEntityCatalog.Add(Entry);
	}
	AddExpectedError(TEXT("missing assets for animation 'MissingAnim'"), EAutomationExpectedErrorFlags::Contains, 1);
	Manager->PreLoading();
	TestFalse(TEXT("Missing required Animation asset aborts initialization"), Manager->IsInitialized());

	// Failing module initializer aborts and clears bModulesInitialized.
	MissingAnimEntity->bRequireAnimation = false;
	ModuleConfig->ModuleFragments.Add(FInstancedStruct::Make<FFluxPrimeBootTestDataModule>());
	Manager->SetManagerConfiguration(ModuleConfig);
	Manager->RegisterModuleInitializer(
		FFluxPrimeBootTestDataModule::StaticStruct(),
		[](FInstancedStruct&, const FFluxPrimeModuleInitContext&) -> bool
		{
			return false;
		});
	AddExpectedError(TEXT("stopped module initialization"), EAutomationExpectedErrorFlags::Contains, 1);
	Manager->PreLoading();
	TestFalse(TEXT("Failing module initializer leaves manager uninitialized"), Manager->IsInitialized());

	// 3. Subclass overriding virtual InitializeModuleFragment without RegisterModuleInitializer.
	UFluxPrimeBootTestOverrideManager* OverrideManager = NewObject<UFluxPrimeBootTestOverrideManager>(Owner);
	OverrideManager->RegisterComponent();
	OverrideManager->BeginPlay();

	UFluxPrimeModuleConfiguration* OverrideModuleConfig = NewObject<UFluxPrimeModuleConfiguration>(Owner);
	OverrideModuleConfig->ModuleFragments.Add(FInstancedStruct::Make<FFluxPrimeBootTestOverrideModule>());

	OverrideManager->SetManagerConfiguration(OverrideModuleConfig);
	OverrideManager->SetEntityCatalogIdentity(Catalog);
	OverrideManager->PreLoading();

	TestTrue(TEXT("Subclass virtual InitializeModuleFragment initialized manager"), OverrideManager->IsInitialized());
	TestEqual(TEXT("Override fragment handler called once"), OverrideManager->OverrideFragmentCalls, 1);

	FFluxPrimeBootTestOverrideModule* OverrideModule =
		OverrideManager->FindModuleByType<FFluxPrimeBootTestOverrideModule>();
	TestNotNull(TEXT("FindModuleByType resolves override module"), OverrideModule);
	if (OverrideModule)
	{
		TestEqual(TEXT("Override module init count == 1"), OverrideModule->OverrideInitCount, 1);
	}

	OverrideManager->TickComponent(0.016f, LEVELTICK_All, nullptr);
	if (OverrideModule)
	{
		const FFluxPrimeBootTestNoTagSystem* RanSys =
			OverrideModule->OwnedSystem.GetPtr<FFluxPrimeBootTestNoTagSystem>();
		TestNotNull(TEXT("Override module system present"), RanSys);
		if (RanSys)
		{
			TestEqual(TEXT("Override module executed through ExecuteModules"), RanSys->TickCount, 1);
		}
	}

	OverrideManager->EndPlay(EEndPlayReason::EndPlayInEditor);
	TestFalse(TEXT("Override manager cleaned up on EndPlay"), OverrideManager->IsInitialized());

	return true;
}

#endif
