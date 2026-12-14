#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Systems/Notify/FluxPrimeCrowdsNotifySpawnVFX.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/WorldSettings.h"
#include "NativeGameplayTags.h"
#include "NiagaraComponent.h"
#include "NiagaraDataChannel.h"
#include "NiagaraDataChannel_Global.h"
#include "NiagaraDataChannel_Islands.h"
#include "UObject/UnrealType.h"

namespace
{
	UNiagaraDataChannelAsset* MakeNotifyVFXTestChannel(bool bPosition, bool bIslands, bool bDuplicate,
		FName VariableName = TEXT("Position"))
	{
		auto* Asset = NewObject<UNiagaraDataChannelAsset>();
		UNiagaraDataChannel* Channel = bIslands
			? static_cast<UNiagaraDataChannel*>(NewObject<UNiagaraDataChannel_Islands>(Asset))
			: NewObject<UNiagaraDataChannel_Global>(Asset);
		FindFieldChecked<FObjectPropertyBase>(Asset->GetClass(), TEXT("DataChannel"))->SetObjectPropertyValue_InContainer(Asset, Channel);
		auto* Property = FindFieldChecked<FArrayProperty>(UNiagaraDataChannel::StaticClass(), TEXT("ChannelVariables"));
		auto& Variables = *Property->ContainerPtrToValuePtr<TArray<FNiagaraDataChannelVariable>>(Channel);
		FNiagaraDataChannelVariable Variable;
		Variable.SetName(VariableName);
		Variable.SetType(bPosition ? FNiagaraTypeDefinition::GetPositionDef()
			: FNiagaraDataChannelVariable::ToDataChannelType(FNiagaraTypeDefinition::GetVec3Def()));
		Variables.Add(Variable);
		if (bDuplicate) Variables.Add(Variable);
		Channel->GetLayoutInfo();
		return Asset;
	}
}

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_NotifyVFXTestLocation, "FluxPrime.Tests.NotifyVFX.Location");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_NotifyVFXTestRequest, "FluxPrime.Tests.NotifyVFX.Request");

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeNotifySpawnVFXTest, "FluxPrime.Medium.NotifySpawnVFX",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeNotifySpawnVFXTest::RunTest(const FString& Parameters)
{
	UWorld* World = nullptr;
	for (const FWorldContext& Context : GEngine->GetWorldContexts())
	{
		if (Context.WorldType == EWorldType::Editor) World = Context.World();
	}
	if (!TestNotNull(TEXT("Editor world"), World)) return false;

	TArray<FFluxPrimeArchetypeDataStore> Stores;
	Stores.SetNum(1);
	auto& Store = Stores[0];
	Store.SetTotalEntityCount(2);
	Store.SetActiveEntityCount(2);
	Store.AddBuffer(TAG_NotifyVFXTestLocation, TBaseStructure<FVector>::Get(), sizeof(FVector), 2);
	Store.AddBuffer(TAG_NotifyVFXTestRequest, FFluxPrimeWrapperInt32::StaticStruct(), sizeof(FFluxPrimeWrapperInt32), 2);
	auto* Requests = reinterpret_cast<FFluxPrimeWrapperInt32*>(Store.GetRawBufferData(Store.GetDataID(TAG_NotifyVFXTestRequest)));
	if (!TestNotNull(TEXT("Request buffer"), Requests)) return false;
	Requests[0].ValueInt32 = 7;
	Requests[1].ValueInt32 = 8;

	TestNotNull(TEXT("Notify exposes an editor-selectable Niagara system"),
		FindFProperty<FObjectPropertyBase>(FFluxPrimeCrowdsNotifySpawnVFX::StaticStruct(), TEXT("VFXSystem")));
	FFluxPrimeCrowdsNotifySpawnVFX Fragment;
	Fragment.DataTagConfig.EntityDataLocationConfig.EntityDataTag = TAG_NotifyVFXTestLocation;
	Fragment.DataTagConfig.EntityDataLocationConfig.ExpectedStructType = TBaseStructure<FVector>::Get();
	Fragment.DataTagConfig.EntityDataRequestNotifyConfig.EntityDataTag = TAG_NotifyVFXTestRequest;
	Fragment.DataTagConfig.EntityDataRequestNotifyConfig.ExpectedStructType = FFluxPrimeWrapperInt32::StaticStruct();
	FFluxPrimeCrowdsNotifySpawnVFXContext Context;
	Context.world = World;
	Context.dataStores = &Stores;
	Context.getNotifyID = [](FGameplayTag) { return static_cast<int16>(7); };
	Fragment.Initialized(Context);

	TestNull(TEXT("No implicit channel or legacy system fallback"), Fragment.DataChannel.Get());
	TestEqual(TEXT("Default position variable"), Fragment.PositionVariable, FName(TEXT("Position")));
	TestEqual(TEXT("Height offset preserved"), Fragment.TraceHeightOffset, 150.0f);
	Fragment.ExecuteNotify(0, 0, Store);
	Fragment.ExecuteNotify(0, 1, Store);
	TestEqual(TEXT("Missing channel consumes matching cosmetic event"), Requests[0].ValueInt32, INDEX_NONE);
	TestEqual(TEXT("Unrelated notify remains pending"), Requests[1].ValueInt32, 8);
	Fragment.ExecuteNotify(0, 0, Store);
	TestEqual(TEXT("Consumed event is not retried"), Requests[0].ValueInt32, INDEX_NONE);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeNotifyVFXListenerTest, "FluxPrime.Medium.NotifySpawnVFXListeners",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeNotifyVFXListenerTest::RunTest(const FString& Parameters)
{
	UWorld* World = nullptr;
	for (const FWorldContext& Context : GEngine->GetWorldContexts())
		if (Context.WorldType == EWorldType::Editor) World = Context.World();
	if (!TestNotNull(TEXT("Editor world"), World)) return false;
	auto* System = LoadObject<UNiagaraSystem>(nullptr, TEXT("/Game/N_DummyDead.N_DummyDead"));
	if (!TestNotNull(TEXT("Lifecycle fixture (not an NDC rendering test)"), System)) return false;
	auto* Subsystem = NewObject<UFluxPrimeCrowdsVFXSubsystem>(World);
	auto* Channel = MakeNotifyVFXTestChannel(true, false, false);
	TestFalse(TEXT("Missing system rejected"), Subsystem->Publish(nullptr, Channel, TEXT("Position"), FVector::ZeroVector));
	TestFalse(TEXT("Missing channel rejected"), Subsystem->Publish(System, nullptr, TEXT("Position"), FVector::ZeroVector));
	TestFalse(TEXT("Empty name rejected"), Subsystem->Publish(System, Channel, NAME_None, FVector::ZeroVector));
	TestFalse(TEXT("Vector is not Position"), Subsystem->Publish(System, MakeNotifyVFXTestChannel(false, false, false), TEXT("Position"), FVector::ZeroVector));
	TestFalse(TEXT("Islands rejected"), Subsystem->Publish(System, MakeNotifyVFXTestChannel(true, true, false), TEXT("Position"), FVector::ZeroVector));
	TestFalse(TEXT("Duplicate variable rejected"), Subsystem->Publish(System, MakeNotifyVFXTestChannel(true, false, true), TEXT("Position"), FVector::ZeroVector));
	TestNull(TEXT("Guards do not create listeners"), Subsystem->FindListener(Channel));
	for (int32 Index = 0; Index < 50; ++Index)
		TestTrue(TEXT("Valid event published"), Subsystem->Publish(System, Channel, TEXT("Position"), FVector(Index, 0, 150)));
	auto* Component = Subsystem->FindListener(Channel);
	if (!TestNotNull(TEXT("Persistent listener created"), Component)) return false;
	TestTrue(TEXT("Listener registered"), Component->IsRegistered());
	Subsystem->Publish(System, Channel, TEXT("Position"), FVector::ZeroVector);
	TestTrue(TEXT("Subsequent event reuses listener"), Component == Subsystem->FindListener(Channel));
	TestFalse(TEXT("Different system on same channel rejected"), Subsystem->Publish(NewObject<UNiagaraSystem>(), Channel, TEXT("Position"), FVector::ZeroVector));
	Component->SetPaused(true);
	TestFalse(TEXT("Custom paused listener rejects publication"), Subsystem->Publish(System, Channel, TEXT("Position"), FVector::ZeroVector));
	TestTrue(TEXT("Custom pause preserved"), Component->IsPaused());
	Component->SetPaused(false);
	Component->UnregisterComponent();
	TestFalse(TEXT("Unregistered listener is not duplicated"), Subsystem->Publish(System, Channel, TEXT("Position"), FVector::ZeroVector));
	TestTrue(TEXT("Unregistered listener identity retained"), Component == Subsystem->FindListener(Channel));
	Subsystem->ShutdownListeners();
	TestNull(TEXT("Shutdown clears listener"), Subsystem->FindListener(Channel));
	TestFalse(TEXT("Shutdown destroys component"), Component->IsRegistered());
	TestTrue(TEXT("Explicit shutdown allows new lifecycle"), Subsystem->Publish(System, Channel, TEXT("Position"), FVector::ZeroVector));
	Subsystem->Deinitialize();
	TestNull(TEXT("Deinitialize clears listener"), Subsystem->FindListener(Channel));
	TestFalse(TEXT("Deinitialized subsystem cannot recreate listener"), Subsystem->Publish(System, Channel, TEXT("Position"), FVector::ZeroVector));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeNotifyVFXPreWarmTest, "FluxPrime.Medium.NotifySpawnVFXPreWarm",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeNotifyVFXPreWarmTest::RunTest(const FString& Parameters)
{
	UWorld* World = nullptr;
	for (const FWorldContext& Context : GEngine->GetWorldContexts())
		if (Context.WorldType == EWorldType::Editor) World = Context.World();
	if (!TestNotNull(TEXT("Editor world"), World)) return false;

	auto* System = LoadObject<UNiagaraSystem>(nullptr, TEXT("/Game/N_DummyDead.N_DummyDead"));
	if (!TestNotNull(TEXT("Lifecycle fixture"), System)) return false;

	auto* Channel = MakeNotifyVFXTestChannel(true, false, false);
	auto* Subsystem = NewObject<UFluxPrimeCrowdsVFXSubsystem>(World);

	// Invalid schemas must no-op without creating listeners or writing NDC records.
	TestFalse(TEXT("PreWarm rejects missing system"), Subsystem->PreWarmListener(nullptr, Channel, TEXT("Position")));
	TestFalse(TEXT("PreWarm rejects missing channel"), Subsystem->PreWarmListener(System, nullptr, TEXT("Position")));
	TestFalse(TEXT("PreWarm rejects empty variable name"), Subsystem->PreWarmListener(System, Channel, NAME_None));
	TestFalse(TEXT("PreWarm rejects Vec3 variable"), Subsystem->PreWarmListener(System, MakeNotifyVFXTestChannel(false, false, false), TEXT("Position")));
	TestFalse(TEXT("PreWarm rejects Islands channel"), Subsystem->PreWarmListener(System, MakeNotifyVFXTestChannel(true, true, false), TEXT("Position")));
	TestFalse(TEXT("PreWarm rejects duplicate variable"), Subsystem->PreWarmListener(System, MakeNotifyVFXTestChannel(true, false, true), TEXT("Position")));
	TestEqual(TEXT("Invalid PreWarm creates 0 listeners"), Subsystem->GetListenerCount(), 0);
	TestNull(TEXT("Invalid PreWarm creates no listener"), Subsystem->FindListener(Channel));
	TestEqual(TEXT("Invalid PreWarm performs 0 writes"), Subsystem->GetPublishCount(), static_cast<uint64>(0));

	// Valid pre-warm creates exactly 1 persistent transient listener with 0 NDC writes.
	TestTrue(TEXT("PreWarm succeeds on valid config"), Subsystem->PreWarmListener(System, Channel, TEXT("Position")));
	TestEqual(TEXT("PreWarm creates exactly 1 listener"), Subsystem->GetListenerCount(), 1);
	auto* PreWarmed = Subsystem->FindListener(Channel);
	if (!TestNotNull(TEXT("PreWarm creates persistent listener"), PreWarmed)) return false;
	TestTrue(TEXT("PreWarmed listener is transient"), PreWarmed->HasAnyFlags(RF_Transient));
	TestTrue(TEXT("PreWarmed listener is registered"), PreWarmed->IsRegistered());
	TestEqual(TEXT("PreWarmed listener asset matches"), PreWarmed->GetAsset(), System);
	TestEqual(TEXT("PreWarm writes 0 NDC records"), Subsystem->GetPublishCount(), static_cast<uint64>(0));
	TestEqual(TEXT("PreWarm leaves NDC element count at 0"),
		UNiagaraDataChannelLibrary::GetDataChannelElementCount(World, Channel, FNiagaraDataChannelSearchParameters(), false), 0);

	// Repeated pre-warm is idempotent and mismatched system/variable is rejected.
	TestTrue(TEXT("Repeated PreWarm is idempotent"), Subsystem->PreWarmListener(System, Channel, TEXT("Position")));
	TestEqual(TEXT("Repeated PreWarm keeps 1 listener"), Subsystem->GetListenerCount(), 1);
	TestTrue(TEXT("Repeated PreWarm keeps same listener"), PreWarmed == Subsystem->FindListener(Channel));
	TestEqual(TEXT("Repeated PreWarm still writes 0 NDC records"), Subsystem->GetPublishCount(), static_cast<uint64>(0));
	TestFalse(TEXT("PreWarm rejects different system on same channel"),
		Subsystem->PreWarmListener(NewObject<UNiagaraSystem>(), Channel, TEXT("Position")));
	TestFalse(TEXT("PreWarm rejects mismatched variable on same channel"),
		Subsystem->PreWarmListener(System, Channel, TEXT("OtherPosition")));
	TestEqual(TEXT("Rejected PreWarm keeps 1 listener"), Subsystem->GetListenerCount(), 1);

	// Subsequent Publish() reuses the pre-warmed listener without recreating it and writes 1 record.
	TestTrue(TEXT("Publish succeeds after PreWarm"), Subsystem->Publish(System, Channel, TEXT("Position"), FVector(0, 0, 150)));
	TestEqual(TEXT("Publish keeps 1 listener"), Subsystem->GetListenerCount(), 1);
	TestTrue(TEXT("Publish reuses pre-warmed listener"), PreWarmed == Subsystem->FindListener(Channel));
	TestEqual(TEXT("Publish writes 1 NDC record"), Subsystem->GetPublishCount(), static_cast<uint64>(1));

	// ShutdownListeners cleans up cleanly and Deinitialize blocks further pre-warm.
	Subsystem->ShutdownListeners();
	TestEqual(TEXT("ShutdownListeners resets listener count"), Subsystem->GetListenerCount(), 0);
	TestNull(TEXT("ShutdownListeners clears pre-warmed listener"), Subsystem->FindListener(Channel));
	TestFalse(TEXT("ShutdownListeners destroys pre-warmed component"), PreWarmed->IsRegistered());
	Subsystem->Deinitialize();
	TestFalse(TEXT("Deinitialized subsystem skips PreWarmListener"), Subsystem->PreWarmListener(System, Channel, TEXT("Position")));
	TestEqual(TEXT("Deinitialized subsystem creates 0 listeners"), Subsystem->GetListenerCount(), 0);

	// Verify FFluxPrimeCrowdsNotifySpawnVFX::Initialized() pre-warms the world VFX subsystem with 0 writes.
	if (auto* WorldVFX = World->GetSubsystem<UFluxPrimeCrowdsVFXSubsystem>())
	{
		auto* InitChannel = MakeNotifyVFXTestChannel(true, false, false);
		const uint64 WritesBefore = WorldVFX->GetPublishCount();

		TArray<FFluxPrimeArchetypeDataStore> Stores;
		Stores.SetNum(1);
		auto& Store = Stores[0];
		Store.SetTotalEntityCount(1);
		Store.SetActiveEntityCount(1);
		Store.AddBuffer(TAG_NotifyVFXTestLocation, TBaseStructure<FVector>::Get(), sizeof(FVector), 1);
		Store.AddBuffer(TAG_NotifyVFXTestRequest, FFluxPrimeWrapperInt32::StaticStruct(), sizeof(FFluxPrimeWrapperInt32), 1);

		FFluxPrimeCrowdsNotifySpawnVFX Fragment;
		Fragment.VFXSystem = System;
		Fragment.DataChannel = InitChannel;
		Fragment.DataTagConfig.EntityDataLocationConfig.EntityDataTag = TAG_NotifyVFXTestLocation;
		Fragment.DataTagConfig.EntityDataLocationConfig.ExpectedStructType = TBaseStructure<FVector>::Get();
		Fragment.DataTagConfig.EntityDataRequestNotifyConfig.EntityDataTag = TAG_NotifyVFXTestRequest;
		Fragment.DataTagConfig.EntityDataRequestNotifyConfig.ExpectedStructType = FFluxPrimeWrapperInt32::StaticStruct();

		FFluxPrimeCrowdsNotifySpawnVFXContext Context;
		Context.world = World;
		Context.dataStores = &Stores;
		Context.getNotifyID = [](FGameplayTag) { return static_cast<int16>(1); };
		Fragment.Initialized(Context);

		auto* InitListener = WorldVFX->FindListener(InitChannel);
		TestNotNull(TEXT("NotifySpawnVFX::Initialized pre-warms world listener"), InitListener);
		TestEqual(TEXT("NotifySpawnVFX::Initialized performs 0 NDC writes"), WorldVFX->GetPublishCount(), WritesBefore);
		TestEqual(TEXT("NotifySpawnVFX::Initialized leaves NDC element count at 0"),
			UNiagaraDataChannelLibrary::GetDataChannelElementCount(World, InitChannel, FNiagaraDataChannelSearchParameters(), false), 0);
		WorldVFX->ShutdownListeners();
		TestNull(TEXT("World listener cleaned up after test"), WorldVFX->FindListener(InitChannel));
	}

	// Verify pause registration, tearing-down world skip, and world-destruction teardown.
	UWorld* GameWorld = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("Game world created"), GameWorld)) return false;
	auto* GameVFX = GameWorld->GetSubsystem<UFluxPrimeCrowdsVFXSubsystem>();
	auto* GameChannel = MakeNotifyVFXTestChannel(true, false, false);
	if (TestNotNull(TEXT("Game world VFX subsystem"), GameVFX))
	{
		TestTrue(TEXT("Game world PreWarm succeeds"), GameVFX->PreWarmListener(System, GameChannel, TEXT("Position")));
		auto* GameListener = GameVFX->FindListener(GameChannel);
		if (TestNotNull(TEXT("Game world listener created"), GameListener))
		{
			auto* Pauser = GameWorld->SpawnActor<APlayerState>();
			GameWorld->GetWorldSettings()->SetPauserPlayerState(Pauser);
			FWorldDelegates::OnWorldTickStart.Broadcast(GameWorld, LEVELTICK_All, 0.016f);
			TestTrue(TEXT("Pre-warmed listener pauses with world"), GameListener->IsPaused());
			GameWorld->GetWorldSettings()->SetPauserPlayerState(nullptr);
			FWorldDelegates::OnWorldTickStart.Broadcast(GameWorld, LEVELTICK_All, 0.016f);
			TestFalse(TEXT("Pre-warmed listener resumes with world"), GameListener->IsPaused());

			auto* TeardownChannel = MakeNotifyVFXTestChannel(true, false, false);
			GameWorld->bIsTearingDown = true;
			TestFalse(TEXT("Tearing-down world skips PreWarmListener"),
				GameVFX->PreWarmListener(System, TeardownChannel, TEXT("Position")));
			TestNull(TEXT("Tearing-down world creates no listener"), GameVFX->FindListener(TeardownChannel));
			GameWorld->bIsTearingDown = false;

			GameWorld->DestroyWorld(false);
			TestFalse(TEXT("World destruction cleans up pre-warmed component"), GameListener->IsRegistered());
		}
		else
		{
			GameWorld->DestroyWorld(false);
		}
	}
	else
	{
		GameWorld->DestroyWorld(false);
	}

	// Verify dedicated server skips pre-warm (both direct and via NotifySpawnVFX::Initialized).
	UWorld* DedicatedWorld = UWorld::CreateWorld(EWorldType::PIE, false);
	if (!TestNotNull(TEXT("Dedicated world created"), DedicatedWorld)) return false;
#if WITH_EDITOR
	DedicatedWorld->SetPlayInEditorInitialNetMode(NM_DedicatedServer);
#endif
	if (TestEqual(TEXT("Dedicated world net mode"), DedicatedWorld->GetNetMode(), NM_DedicatedServer))
	{
		auto* DedicatedChannel = MakeNotifyVFXTestChannel(true, false, false);
		auto* DedicatedSubsystem = NewObject<UFluxPrimeCrowdsVFXSubsystem>(DedicatedWorld);
		TestFalse(TEXT("Dedicated server skips PreWarmListener"),
			DedicatedSubsystem->PreWarmListener(System, DedicatedChannel, TEXT("Position")));
		TestEqual(TEXT("Dedicated server creates 0 listeners"), DedicatedSubsystem->GetListenerCount(), 0);
		TestNull(TEXT("Dedicated server creates no listener"), DedicatedSubsystem->FindListener(DedicatedChannel));

		if (auto* DedicatedWorldVFX = DedicatedWorld->GetSubsystem<UFluxPrimeCrowdsVFXSubsystem>())
		{
			TArray<FFluxPrimeArchetypeDataStore> Stores;
			FFluxPrimeCrowdsNotifySpawnVFX Fragment;
			Fragment.VFXSystem = System;
			Fragment.DataChannel = DedicatedChannel;
			FFluxPrimeCrowdsNotifySpawnVFXContext Context;
			Context.world = DedicatedWorld;
			Context.dataStores = &Stores;
			Context.getNotifyID = [](FGameplayTag) { return static_cast<int16>(1); };
			Fragment.Initialized(Context);
			TestEqual(TEXT("Dedicated server Initialized creates 0 listeners"), DedicatedWorldVFX->GetListenerCount(), 0);
			TestNull(TEXT("Dedicated server Initialized creates no listener"), DedicatedWorldVFX->FindListener(DedicatedChannel));
		}
	}
	DedicatedWorld->DestroyWorld(false);

	return true;
}
#endif
