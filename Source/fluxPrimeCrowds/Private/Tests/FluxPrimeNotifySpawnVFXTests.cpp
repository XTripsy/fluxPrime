#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Systems/Notify/FluxPrimeCrowdsNotifySpawnVFX.h"
#include "Data/FluxPrimeCrowdsPayloadData.h"
#include "Engine/Engine.h"
#include "Engine/Level.h"
#include "Engine/World.h"
#include "FluxPrimeCrowdsController.h"
#include "FluxPrimeCrowdsWorldSubsystem.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/WorldSettings.h"
#include "Managers/FluxPrimeCrowdsManager.h"
#include "Misc/App.h"
#include "Misc/ScopeExit.h"
#include "NativeGameplayTags.h"
#include "NiagaraComponent.h"
#include "NiagaraDataChannel.h"
#include "NiagaraDataChannelCommon.h"
#include "NiagaraDataChannelHandler.h"
#include "NiagaraDataChannel_Global.h"
#include "NiagaraDataChannel_Islands.h"
#include "UObject/UnrealType.h"
#include "UObject/CoreNet.h"
#include <limits>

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

	UNiagaraDataChannelAsset* MakeHitVFXTestChannel(bool bWrongDirection = false, bool bIslands = false,
		FName SpeedName = TEXT("ImpulseSpeed"))
	{
		auto* Asset = NewObject<UNiagaraDataChannelAsset>();
		UNiagaraDataChannel* Channel = bIslands
			? static_cast<UNiagaraDataChannel*>(NewObject<UNiagaraDataChannel_Islands>(Asset))
			: NewObject<UNiagaraDataChannel_Global>(Asset);
		FindFieldChecked<FObjectPropertyBase>(Asset->GetClass(), TEXT("DataChannel"))
			->SetObjectPropertyValue_InContainer(Asset, Channel);
		auto& Variables = *FindFieldChecked<FArrayProperty>(UNiagaraDataChannel::StaticClass(), TEXT("ChannelVariables"))
			->ContainerPtrToValuePtr<TArray<FNiagaraDataChannelVariable>>(Channel);
		const auto AddVariable = [&Variables](FName Name, const FNiagaraTypeDefinition& Type)
		{
			auto& Variable = Variables.AddDefaulted_GetRef();
			Variable.SetName(Name);
			Variable.SetType(FNiagaraDataChannelVariable::ToDataChannelType(Type));
		};
		AddVariable(TEXT("Position"), FNiagaraTypeDefinition::GetPositionDef());
		AddVariable(TEXT("Direction"), bWrongDirection ? FNiagaraTypeDefinition::GetPositionDef() : FNiagaraTypeDefinition::GetVec3Def());
		AddVariable(SpeedName, FNiagaraTypeDefinition::GetFloatDef());
		FindFieldChecked<FBoolProperty>(UNiagaraDataChannel::StaticClass(), TEXT("bEnforceTickGroupReadWriteOrder"))
			->SetPropertyValue_InContainer(Channel, true);
		Channel->GetLayoutInfo();
		return Asset;
	}

	void CheckHitVFXCPUBuffer(FAutomationTestBase& Test, UWorld* World, UNiagaraDataChannelAsset* Channel,
		TConstArrayView<FFluxPrimeCrowdsHitVFXRecord> Expected, bool bPreviousFrame = false)
	{
		auto* Handler = UNiagaraDataChannelLibrary::GetNiagaraDataChannel(World, Channel);
		if (!Test.TestNotNull(TEXT("Global channel handler exists"), Handler)) return;
		const auto Data = Handler->FindData(FNiagaraDataChannelSearchParameters(), ENiagaraResourceAccess::ReadOnly);
		if (!Test.TestTrue(TEXT("Global channel data exists"), Data.IsValid())) return;
		const auto Buffer = Data->GetCPUData(bPreviousFrame);
		if (!Test.TestTrue(TEXT("CPU simulation buffer exists"), Buffer != nullptr)) return;
		if (!Test.TestEqual(TEXT("CPU rows match the published batch"), Buffer->GetNumInstances(), uint32(Expected.Num()))) return;

		const auto& Layout = Channel->Get()->GetLayoutInfo()->GetDataSetCompiledData();
		const auto* Position = Layout.FindVariableLayoutInfo({FNiagaraTypeDefinition::GetPositionDef(), TEXT("Position")});
		const auto* Direction = Layout.FindVariableLayoutInfo({FNiagaraTypeDefinition::GetVec3Def(), TEXT("Direction")});
		const auto* Speed = Layout.FindVariableLayoutInfo({FNiagaraTypeDefinition::GetFloatDef(), TEXT("ImpulseSpeed")});
		if (!Test.TestTrue(TEXT("CPU schema contains Position, Vector and float"), Position && Direction && Speed)) return;
		for (int32 Row = 0; Row < Expected.Num(); ++Row)
		{
			const float Impulse = *Buffer->GetInstancePtrFloat(Speed->GetFloatComponentStart(), Row);
			Test.TestEqual(TEXT("WriteFloat round-trips into the simulation float"), Impulse, float(Expected[Row].ImpulseSpeed));
			Test.TestTrue(TEXT("Published impulse is finite, positive and within the default ceiling"),
				FMath::IsFinite(Impulse) && Impulse > 0.0f && Impulse <= 1600.0f);
			for (int32 Axis = 0; Axis < 3; ++Axis)
			{
				Test.TestEqual(TEXT("Position component round-trips"),
					*Buffer->GetInstancePtrFloat(Position->GetFloatComponentStart() + Axis, Row), float(Expected[Row].Position[Axis]));
				Test.TestEqual(TEXT("Planar normalized direction component round-trips"),
					*Buffer->GetInstancePtrFloat(Direction->GetFloatComponentStart() + Axis, Row), float(Expected[Row].Direction[Axis]));
			}
		}
	}
}

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_NotifyVFXTestLocation, "FluxPrime.Tests.NotifyVFX.Location");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_NotifyVFXTestRequest, "FluxPrime.Tests.NotifyVFX.Request");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_KnockbackTestAlive, "FluxPrime.Tests.Knockback.Alive");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_KnockbackTestCell, "FluxPrime.Tests.Knockback.Cell");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_KnockbackTestDamage, "FluxPrime.Tests.Knockback.Damage");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_KnockbackTestHealth, "FluxPrime.Tests.Knockback.Health");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_KnockbackTestVelocity, "FluxPrime.Tests.Knockback.Velocity");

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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeCrowdsSpawnVFXBatchTest, "FluxPrime.Crowds.SpawnVFX.Batch",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeCrowdsSpawnVFXBatchTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("Spawn VFX batch world"), World)) return false;
	GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
	ON_SCOPE_EXIT
	{
		World->DestroyWorld(false);
		GEngine->DestroyWorldContext(World);
	};
	auto* VFX = World->GetSubsystem<UFluxPrimeCrowdsVFXSubsystem>();
	if (!TestNotNull(TEXT("Spawn VFX subsystem"), VFX)) return false;
	auto* System = NewObject<UNiagaraSystem>();
	auto* OtherSystem = NewObject<UNiagaraSystem>();
	auto* Channel = MakeNotifyVFXTestChannel(true, false, false);
	const FVector FirstPosition(10.25, 20.5, 30.75);
	if (!FApp::CanEverRender())
	{
		TestFalse(TEXT("Real headless render policy suppresses pre-warm"), VFX->PreWarmSpawnListener(System, Channel));
		TestFalse(TEXT("Real headless render policy suppresses enqueue"), VFX->QueueSpawnVFX(System, Channel, FirstPosition, 256));
		TestEqual(TEXT("Real headless world has no spawn listener"), VFX->GetListenerCount(), 0);
		TestEqual(TEXT("Real headless world has no spawn writes"), VFX->SpawnWriteAttempts, uint64(0));
	}
	VFX->SpawnRenderingOverride = true;
	TestFalse(TEXT("Null system is rejected"), VFX->PreWarmSpawnListener(nullptr, Channel));
	TestFalse(TEXT("Null channel is rejected"), VFX->PreWarmSpawnListener(System, nullptr));
	TestFalse(TEXT("Missing channel definition is rejected"), VFX->PreWarmSpawnListener(System, NewObject<UNiagaraDataChannelAsset>()));
	TestFalse(TEXT("Position must have Niagara Position type"), VFX->PreWarmSpawnListener(System, MakeNotifyVFXTestChannel(false, false, false)));
	TestFalse(TEXT("Islands are rejected"), VFX->PreWarmSpawnListener(System, MakeNotifyVFXTestChannel(true, true, false)));
	TestFalse(TEXT("Extra fields are rejected"), VFX->PreWarmSpawnListener(System, MakeHitVFXTestChannel()));
	TestFalse(TEXT("Duplicate fields are rejected"), VFX->PreWarmSpawnListener(System, MakeNotifyVFXTestChannel(true, false, true)));
	TestFalse(TEXT("Position field name is required"), VFX->PreWarmSpawnListener(System, MakeNotifyVFXTestChannel(true, false, false, TEXT("Location"))));
	TestFalse(TEXT("Queue requires a pre-warmed listener"), VFX->QueueSpawnVFX(System, Channel, FirstPosition, 256));

	auto* NotifyChannel = MakeNotifyVFXTestChannel(true, false, false);
	TestTrue(TEXT("A notify can pre-warm its own channel"), VFX->PreWarmListener(System, NotifyChannel, TEXT("Position")));
	TestFalse(TEXT("Spawn cannot take over a notify listener"), VFX->PreWarmSpawnListener(System, NotifyChannel));
	if (!TestTrue(TEXT("Spawn listener pre-warms"), VFX->PreWarmSpawnListener(System, Channel))) return false;
	auto* Listener = VFX->FindListener(Channel);
	TestTrue(TEXT("Repeated pre-warm reuses the listener"), VFX->PreWarmSpawnListener(System, Channel) && Listener == VFX->FindListener(Channel));
	TestFalse(TEXT("A second system cannot take over the spawn listener"), VFX->PreWarmSpawnListener(OtherSystem, Channel));
	TestFalse(TEXT("Notify cannot reuse the spawn listener"), VFX->Publish(System, Channel, TEXT("Position"), FirstPosition));
	TestFalse(TEXT("Death cannot reuse the spawn listener"), VFX->QueueDeathVFX(System, Channel, TEXT("Position"), FirstPosition));
	TestFalse(TEXT("Enqueue requires the configured listener system"), VFX->QueueSpawnVFX(OtherSystem, Channel, FirstPosition, 256));
	TestEqual(TEXT("Pre-warm writes zero rows"), VFX->GetPublishCount(), uint64(0));
	TestEqual(TEXT("Pre-warm makes zero writer calls"), VFX->SpawnWriteAttempts, uint64(0));

	for (double BadZ : {std::numeric_limits<double>::infinity(), std::numeric_limits<double>::quiet_NaN()})
	{
		FVector Position = FirstPosition;
		Position.Z = BadZ;
		TestFalse(TEXT("Non-finite coordinates are rejected"), VFX->QueueSpawnVFX(System, Channel, Position, 256));
	}
	for (int32 Index = 0; Index < 260; ++Index)
	{
		const FVector Position = FirstPosition + FVector(Index, 0, 0);
		TestEqual(TEXT("Default budget accepts the first 256 records"), VFX->QueueSpawnVFX(System, Channel, Position, 256), Index < 256);
	}
	const auto* Entry = VFX->FindListenerEntry(Channel);
	if (!TestEqual(TEXT("256 records buffered"), Entry->PendingSpawnPositions.Num(), 256)) return false;
	TestEqual(TEXT("Overflow counts discarded cosmetic records"), Entry->DroppedSpawnPositions, uint64(4));
	const int32 QueueCapacity = Entry->PendingSpawnPositions.Max();
	TestEqual(TEXT("Enqueue performs no writes"), VFX->SpawnWriteAttempts, uint64(0));
	World->Tick(LEVELTICK_All, 0.016f);
	TestEqual(TEXT("One writer call publishes the whole capped batch"), VFX->SpawnWriteAttempts, uint64(1));
	TestEqual(TEXT("The capped batch publishes 256 rows"), VFX->GetPublishCount(), uint64(256));
	TestEqual(TEXT("Flush retains queue capacity"), Entry->PendingSpawnPositions.Max(), QueueCapacity);
	TestEqual(TEXT("Flush resets overflow count"), Entry->DroppedSpawnPositions, uint64(0));

	auto* Handler = UNiagaraDataChannelLibrary::GetNiagaraDataChannel(World, Channel);
	if (!TestNotNull(TEXT("Spawn channel handler is initialized"), Handler)) return false;
	const auto Data = Handler->FindData(FNiagaraDataChannelSearchParameters(), ENiagaraResourceAccess::ReadOnly);
	if (!TestTrue(TEXT("Spawn channel data is available"), Data.IsValid())) return false;
	const auto Buffer = Data->GetCPUData(false);
	if (!TestTrue(TEXT("Spawn batch is CPU-visible in the current frame"), Buffer != nullptr)) return false;
	if (!TestEqual(TEXT("CPU buffer contains the capped number of records"), Buffer->GetNumInstances(), uint32(256))) return false;
	const auto& Layout = Channel->Get()->GetLayoutInfo()->GetDataSetCompiledData();
	const auto* PositionLayout = Layout.FindVariableLayoutInfo({ FNiagaraTypeDefinition::GetPositionDef(), TEXT("Position") });
	if (!TestNotNull(TEXT("CPU buffer contains a Position variable"), PositionLayout)) return false;
	for (int32 Row : { 0, 255 })
	{
		const int32 Component = PositionLayout->GetFloatComponentStart();
		const FVector Position(*Buffer->GetInstancePtrFloat(Component, Row), *Buffer->GetInstancePtrFloat(Component + 1, Row),
			*Buffer->GetInstancePtrFloat(Component + 2, Row));
		TestEqual(TEXT("WritePosition round-trips the queued coordinates"), Position, FirstPosition + FVector(Row, 0, 0));
	}

	for (int32 Index = 0; Index < 260; ++Index)
	{
		TestTrue(TEXT("Zero cap allows every activation"), VFX->QueueSpawnVFX(System, Channel, FirstPosition, 0));
	}
	World->Tick(LEVELTICK_All, 0.016f);
	TestEqual(TEXT("The uncapped batch still uses one writer call"), VFX->SpawnWriteAttempts, uint64(2));
	TestEqual(TEXT("The uncapped batch publishes all 260 rows"), VFX->GetPublishCount(), uint64(516));

	TestTrue(TEXT("Queue before writer failure"), VFX->QueueSpawnVFX(System, Channel, FirstPosition, 256));
	VFX->bFailNextSpawnWrite = true;
	World->Tick(LEVELTICK_All, 0.016f);
	World->Tick(LEVELTICK_All, 0.016f);
	TestEqual(TEXT("Failed write is attempted once"), VFX->SpawnWriteAttempts, uint64(3));
	TestEqual(TEXT("Failed write publishes zero rows"), VFX->GetPublishCount(), uint64(516));

	TestTrue(TEXT("Queue before pause"), VFX->QueueSpawnVFX(System, Channel, FirstPosition, 1));
	TestFalse(TEXT("Configurable small cap rejects overflow"), VFX->QueueSpawnVFX(System, Channel, FirstPosition, 1));
	auto* Pauser = World->SpawnActor<APlayerState>();
	World->GetWorldSettings()->SetPauserPlayerState(Pauser);
	TestFalse(TEXT("Paused world rejects enqueue"), VFX->QueueSpawnVFX(System, Channel, FirstPosition, 256));
	VFX->OnWorldTickStart(World, LEVELTICK_All, 0.016f);
	TestTrue(TEXT("Paused tick discards the pending batch"), Entry->PendingSpawnPositions.IsEmpty());
	TestEqual(TEXT("Paused tick discards the overflow count"), Entry->DroppedSpawnPositions, uint64(0));
	World->GetWorldSettings()->SetPauserPlayerState(nullptr);
	World->Tick(LEVELTICK_All, 0.016f);
	TestEqual(TEXT("Resume leaves zero stale writes"), VFX->SpawnWriteAttempts, uint64(3));

	TestTrue(TEXT("Queue before rendering is suppressed"), VFX->QueueSpawnVFX(System, Channel, FirstPosition, 256));
	VFX->SpawnRenderingOverride = false;
	World->Tick(LEVELTICK_All, 0.016f);
	TestTrue(TEXT("Render suppression discards a pending spawn batch"), Entry->PendingSpawnPositions.IsEmpty());
	TestEqual(TEXT("Render suppression performs zero additional writes"), VFX->SpawnWriteAttempts, uint64(3));
	VFX->SpawnRenderingOverride = true;

	TestTrue(TEXT("Queue before world teardown"), VFX->QueueSpawnVFX(System, Channel, FirstPosition, 256));
	World->bIsTearingDown = true;
	VFX->OnWorldTickStart(World, LEVELTICK_All, 0.016f);
	TestFalse(TEXT("Tearing-down world rejects enqueue"), VFX->QueueSpawnVFX(System, Channel, FirstPosition, 256));
	TestTrue(TEXT("Tearing-down world discards the pending batch"), Entry->PendingSpawnPositions.IsEmpty());
	World->bIsTearingDown = false;

	TestTrue(TEXT("Queue before subsystem deinitialization"), VFX->QueueSpawnVFX(System, Channel, FirstPosition, 256));
	VFX->Deinitialize();
	TestEqual(TEXT("Deinitialize removes the listeners and pending queues"), VFX->GetListenerCount(), 0);
	TestFalse(TEXT("Deinitialized subsystem rejects enqueue"), VFX->QueueSpawnVFX(System, Channel, FirstPosition, 256));
	VFX->OnWorldPreActorTick(World, LEVELTICK_All, 0.016f);
	TestEqual(TEXT("No pending writes survive deinitialization"), VFX->SpawnWriteAttempts, uint64(3));
	return true;
}

#if WITH_EDITOR
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeHitVFXAssetRedirectTest, "FluxPrime.Crowds.HitVFX.AssetRedirects",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeHitVFXAssetRedirectTest::RunTest(const FString& Parameters)
{
	const UClass* ManagerClass = UFluxPrimeCrowdsManager::StaticClass();
	TestEqual(TEXT("System property redirect"),
		FProperty::FindRedirectedPropertyName(ManagerClass, TEXT("KnockbackVFXSystem")), FName(TEXT("HitVFXSystem")));
	TestEqual(TEXT("Data channel property redirect"),
		FProperty::FindRedirectedPropertyName(ManagerClass, TEXT("KnockbackVFXDataChannel")), FName(TEXT("HitVFXDataChannel")));
	TestEqual(TEXT("Height offset property redirect"),
		FProperty::FindRedirectedPropertyName(ManagerClass, TEXT("KnockbackVFXHeightOffset")), FName(TEXT("HitVFXHeightOffset")));

	const auto CheckAssets = [this](const TCHAR* Context, const UFluxPrimeCrowdsManager* Manager)
	{
		if (!TestNotNull(FString::Printf(TEXT("%s crowds manager"), Context), Manager)) return;
		TestNotNull(FString::Printf(TEXT("%s HitVFXSystem"), Context), Manager->HitVFXSystem.Get());
		TestNotNull(FString::Printf(TEXT("%s HitVFXDataChannel"), Context), Manager->HitVFXDataChannel.Get());
		AddInfo(FString::Printf(TEXT("%s Hit VFX assets: %s, %s"), Context,
			*GetPathNameSafe(Manager->HitVFXSystem.Get()), *GetPathNameSafe(Manager->HitVFXDataChannel.Get())));
	};

	const UClass* BlueprintClass = LoadClass<AFluxPrimeCrowdsController>(nullptr,
		TEXT("/Game/Systems/fluxPrime/BP_FluxPrimeController.BP_FluxPrimeController_C"));
	if (TestNotNull(TEXT("BP_FluxPrimeController generated class"), BlueprintClass))
	{
		CheckAssets(TEXT("BP_FluxPrimeController defaults"),
			BlueprintClass->GetDefaultObject<AFluxPrimeCrowdsController>()->GetCrowdsManager());
	}

	const UWorld* LevelWorld = LoadObject<UWorld>(nullptr, TEXT("/Game/Level/L_Level1.L_Level1"));
	if (!TestNotNull(TEXT("L_Level1 world"), LevelWorld)
		|| !TestNotNull(TEXT("L_Level1 persistent level"), LevelWorld->PersistentLevel.Get())) return false;

	int32 ControllerCount = 0;
	for (const AActor* Actor : LevelWorld->PersistentLevel->Actors)
	{
		if (const auto* Controller = Cast<AFluxPrimeCrowdsController>(Actor))
		{
			++ControllerCount;
			CheckAssets(*Controller->GetPathName(), Controller->GetCrowdsManager());
		}
	}
	return TestTrue(TEXT("L_Level1 contains a placed crowds controller"), ControllerCount > 0);
}
#endif

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeHitVFXTest, "FluxPrime.Crowds.HitVFX.NDC",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeHitVFXTest::RunTest(const FString& Parameters)
{
	auto* System = LoadObject<UNiagaraSystem>(nullptr, TEXT("/Game/N_DummyDead.N_DummyDead"));
	if (!TestNotNull(TEXT("Niagara listener lifecycle fixture"), System)) return false;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("Game world"), World)) return false;
	GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
	ON_SCOPE_EXIT
	{
		World->DestroyWorld(false);
		GEngine->DestroyWorldContext(World);
	};
	auto* VFX = World->GetSubsystem<UFluxPrimeCrowdsVFXSubsystem>();
	if (!TestNotNull(TEXT("VFX subsystem"), VFX)) return false;
	auto* Channel = MakeHitVFXTestChannel();
	const FFluxPrimeCrowdsHitVFXRecord Record{ FVector(10, 20, 80), FVector::ForwardVector, 1000.0 };
	TestFalse(TEXT("Missing asset rejected"), VFX->PreWarmHitVFXListener(System, nullptr));
	TestFalse(TEXT("Missing listener system rejected"), VFX->PreWarmHitVFXListener(nullptr, Channel));
	TestFalse(TEXT("Position-typed direction rejected"), VFX->PreWarmHitVFXListener(System, MakeHitVFXTestChannel(true)));
	TestFalse(TEXT("Islands rejected"), VFX->PreWarmHitVFXListener(System, MakeHitVFXTestChannel(false, true)));
	TestFalse(TEXT("Duplicate field name rejected"),
		VFX->PreWarmHitVFXListener(System, MakeHitVFXTestChannel(false, false, TEXT("Direction"))));
	TestFalse(TEXT("Position-only channel rejected"), VFX->PreWarmHitVFXListener(System, MakeNotifyVFXTestChannel(true, false, false)));
	TestFalse(TEXT("Queue rejects an unregistered channel"), VFX->QueueHitVFX(Channel, Record));

	if (!TestTrue(TEXT("Pre-warm registers valid listener"), VFX->PreWarmHitVFXListener(System, Channel))) return false;
	auto* Listener = VFX->FindListener(Channel);
	TestTrue(TEXT("Repeated pre-warm succeeds"), VFX->PreWarmHitVFXListener(System, Channel));
	TestTrue(TEXT("Pre-warm reuses the same listener"), Listener && Listener == VFX->FindListener(Channel));
	TestEqual(TEXT("Pre-warm writes zero rows"), VFX->GetPublishCount(), uint64(0));
	TestEqual(TEXT("Pre-warm starts zero writes"), VFX->HitVFXWriteAttempts, uint64(0));
	TestTrue(TEXT("Channel enforces read/write groups"), Channel->Get()->ShouldEnforceTickGroupReadWriteOrder());
	TestEqual(TEXT("End Physics is the final write group"), Channel->Get()->GetFinalWriteTickGroup(), TG_EndPhysics);
	for (const double RejectedSpeed : { 0.0, 0.00001, -1.0, std::numeric_limits<double>::quiet_NaN(),
		std::numeric_limits<double>::infinity(), 2.0 * MAX_flt })
	{
		TestFalse(TEXT("Non-publishable speed rejected"), VFX->QueueHitVFX(Channel, { Record.Position, Record.Direction, RejectedSpeed }));
	}
	TestFalse(TEXT("Vertical direction rejected"), VFX->QueueHitVFX(Channel, { Record.Position, FVector::UpVector, 1000.0 }));
	TestFalse(TEXT("Zero direction rejected"), VFX->QueueHitVFX(Channel, { Record.Position, FVector::ZeroVector, 1000.0 }));
	TestTrue(TEXT("First row queued"), VFX->QueueHitVFX(Channel, Record));
	TestTrue(TEXT("Second row queued"), VFX->QueueHitVFX(Channel, { Record.Position, FVector(0, 20, 50), 120.0 }));
	TestEqual(TEXT("Queue does not write early"), VFX->HitVFXWriteAttempts, uint64(0));
	World->Tick(LEVELTICK_All, 0.016f);
	TestEqual(TEXT("One write for two rows"), VFX->HitVFXWriteAttempts, uint64(1));
	TestEqual(TEXT("Two rows published"), VFX->GetPublishCount(), uint64(2));
	const FFluxPrimeCrowdsHitVFXRecord Expected[] = { Record, { Record.Position, FVector::RightVector, 120.0 } };
	CheckHitVFXCPUBuffer(*this, World, Channel, Expected);
	World->Tick(LEVELTICK_All, 0.016f);
	CheckHitVFXCPUBuffer(*this, World, Channel, Expected, true);

	TestTrue(TEXT("Queue record before pause"), VFX->QueueHitVFX(Channel, Record));
	auto* Pauser = World->SpawnActor<APlayerState>();
	World->GetWorldSettings()->SetPauserPlayerState(Pauser);
	TestFalse(TEXT("World pause rejects records"), VFX->QueueHitVFX(Channel, Record));
	FWorldDelegates::OnWorldTickStart.Broadcast(World, LEVELTICK_All, 0.016f);
	TestTrue(TEXT("Paused tick discards pending records"), VFX->FindListenerEntry(Channel)->PendingHitVFX.IsEmpty());
	World->GetWorldSettings()->SetPauserPlayerState(nullptr);
	FWorldDelegates::OnWorldTickStart.Broadcast(World, LEVELTICK_All, 0.016f);
	FWorldDelegates::OnWorldPreActorTick.Broadcast(World, LEVELTICK_All, 0.016f);
	TestEqual(TEXT("Resume has no stale batch"), VFX->HitVFXWriteAttempts, uint64(1));

	TestTrue(TEXT("Queue record before writer failure"), VFX->QueueHitVFX(Channel, Record));
	VFX->bFailNextHitVFXWrite = true;
	FWorldDelegates::OnWorldPreActorTick.Broadcast(World, LEVELTICK_All, 0.016f);
	FWorldDelegates::OnWorldPreActorTick.Broadcast(World, LEVELTICK_All, 0.016f);
	TestEqual(TEXT("Failed write is attempted once"), VFX->HitVFXWriteAttempts, uint64(2));
	TestEqual(TEXT("Failed record was never published"), VFX->GetPublishCount(), uint64(2));

	UWorld* DedicatedWorld = UWorld::CreateWorld(EWorldType::PIE, false);
	if (!TestNotNull(TEXT("Dedicated world"), DedicatedWorld)) return false;
	ON_SCOPE_EXIT { DedicatedWorld->DestroyWorld(false); };
#if WITH_EDITOR
	DedicatedWorld->SetPlayInEditorInitialNetMode(NM_DedicatedServer);
#endif
	auto* DedicatedVFX = DedicatedWorld->GetSubsystem<UFluxPrimeCrowdsVFXSubsystem>();
	if (!TestNotNull(TEXT("Dedicated VFX subsystem"), DedicatedVFX)) return false;
	TestEqual(TEXT("Dedicated net mode"), DedicatedWorld->GetNetMode(), NM_DedicatedServer);
	TestFalse(TEXT("Dedicated pre-warm suppressed"), DedicatedVFX->PreWarmHitVFXListener(System, Channel));
	TestFalse(TEXT("Dedicated enqueue suppressed"), DedicatedVFX->QueueHitVFX(Channel, Record));
	TestEqual(TEXT("Dedicated listener count"), DedicatedVFX->GetListenerCount(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeHitVFXTriggerPolicyTest, "FluxPrime.Crowds.HitVFX.TriggerPolicy",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeHitVFXTriggerPolicyTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("Game world"), World)) return false;
	GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
	ON_SCOPE_EXIT
	{
		World->DestroyWorld(false);
		GEngine->DestroyWorldContext(World);
	};
	auto* Manager = NewObject<UFluxPrimeCrowdsManager>(World->SpawnActor<AActor>());
	auto* VFX = World->GetSubsystem<UFluxPrimeCrowdsVFXSubsystem>();
	auto* Channel = MakeHitVFXTestChannel();
	auto* System = LoadObject<UNiagaraSystem>(nullptr, TEXT("/Game/N_DummyDead.N_DummyDead"));
	if (!TestNotNull(TEXT("VFX subsystem"), VFX)
		|| !TestTrue(TEXT("Hit VFX listener pre-warms"), VFX->PreWarmHitVFXListener(System, Channel))) return false;
	Manager->HitVFXSystem = System;
	Manager->HitVFXDataChannel = Channel;
	TestEqual(TEXT("Default body offset"), Manager->HitVFXHeightOffset, 80.0f);
	auto* Component = NewObject<UInstancedStaticMeshComponent>(Manager->GetOwner());
	Component->SetNumCustomDataFloats(FluxPrimeCustomDataLayout::TotalCustomDataFloatCount);
	Component->AddInstance(FTransform::Identity);
	Component->AddInstance(FTransform::Identity);
	Manager->CrowdsComponents.Add(Component);
	Manager->PendingCustomDataDirtyArchetypes.Init(false, 1);
	const auto& CustomData = Component->PerInstanceSMCustomData;
	if (!FApp::CanEverRender())
	{
		Manager->WriteReactionCustomData(0, 0, 2.0f, 0.5f);
		TestEqual(TEXT("NullRHI guard suppresses real reaction writes"), Manager->FlushPendingCustomDataDirty(), 0);
		TestEqual(TEXT("NullRHI guard preserves instance data"), CustomData[6], 0.0f);
	}
	Manager->ReactionRenderingOverride = true;
	Manager->ResetReactionCustomData(0, 0);
	Manager->ResetReactionCustomData(0, 1);
	TestEqual(TEXT("Both reset rows use one dirty call"), Manager->FlushPendingCustomDataDirty(), 1);
	Manager->WriteReactionCustomData(0, 2, 4.0f, 1.0f);
	Manager->WriteReactionCustomData(1, 0, 4.0f, 1.0f);
	TestEqual(TEXT("Invalid instance and archetype never dirty the component"), Manager->FlushPendingCustomDataDirty(), 0);

	auto& Store = Manager->DataStores.AddDefaulted_GetRef();
	Store.SetTotalEntityCount(2);
	Store.SetActiveEntityCount(2);
	const auto BindBuffer = [&Store](FGameplayTag Tag, UScriptStruct* Type)
	{
		Store.AddBuffer(Tag, Type, Type->GetStructureSize(), 2);
		FFluxPrimeDataConfig Config;
		Config.EntityDataTag = Tag;
		Config.ExpectedStructType = Type;
		return Config;
	};
	const auto LocationConfig = BindBuffer(TAG_NotifyVFXTestLocation, TBaseStructure<FVector>::Get());
	const auto CellConfig = BindBuffer(TAG_KnockbackTestCell, FFluxPrimeWrapperInt32::StaticStruct());
	const auto HealthConfig = BindBuffer(TAG_KnockbackTestHealth, FFluxPrimeWrapperInt16::StaticStruct());
	const auto DamageConfig = BindBuffer(TAG_KnockbackTestDamage, FFluxPrimeWrapperInt16::StaticStruct());
	const auto AliveConfig = BindBuffer(TAG_KnockbackTestAlive, FFluxPrimeWrapperBool::StaticStruct());
	const auto VelocityConfig = BindBuffer(TAG_KnockbackTestVelocity, TBaseStructure<FVector>::Get());
	const auto Buffer = [&Store](const FFluxPrimeDataConfig& Config)
	{
		return Store.GetRawBufferData(Store.GetDataID(Config.EntityDataTag));
	};
	auto* Locations = reinterpret_cast<FVector*>(Buffer(LocationConfig));
	auto* Health = reinterpret_cast<FFluxPrimeWrapperInt16*>(Buffer(HealthConfig));
	auto* Damage = reinterpret_cast<FFluxPrimeWrapperInt16*>(Buffer(DamageConfig));
	auto* Alive = reinterpret_cast<FFluxPrimeWrapperBool*>(Buffer(AliveConfig));
	auto* Velocity = reinterpret_cast<FVector*>(Buffer(VelocityConfig));
	const FVector SelectedLocation(100, 10, 13);
	Locations[0] = SelectedLocation;
	Locations[1] = FVector(100, 300, 13);
	Health[0].ValueInt16 = Health[1].ValueInt16 = 100;
	Alive[0].ValueBool = Alive[1].ValueBool = true;

	FFluxPrimeRaycastSystem Raycast;
	Raycast.DataTagConfig.EntityDataLocationConfig = LocationConfig;
	Raycast.DataTagConfig.EntityDataConditionAliveConfig = AliveConfig;
	auto* GridConfig = FindFProperty<FStructProperty>(FFluxPrimeSpatialGridSystem::StaticStruct(), TEXT("DataTagConfig"))
		->ContainerPtrToValuePtr<FSpatialGridSystemDataTagConfig>(&Raycast.SpatialGridSystems);
	GridConfig->EntityDataLocationConfig.EntityDataTag = LocationConfig.EntityDataTag;
	GridConfig->EntityDataLocationConfig.ExpectedStructType = LocationConfig.ExpectedStructType;
	GridConfig->EntityDataCellIdConfig.EntityDataTag = CellConfig.EntityDataTag;
	GridConfig->EntityDataCellIdConfig.ExpectedStructType = CellConfig.ExpectedStructType;
	FFluxPrimeHealthSystem HealthSystem;
	HealthSystem.DataTagConfig.EntityDataHealthConfig = HealthConfig;
	HealthSystem.DataTagConfig.EntityDataDamageTakenConfig = DamageConfig;
	HealthSystem.DataTagConfig.EntityDataConditionAliveConfig = AliveConfig;
	FFluxPrimeCrowdsKnockbackSystem Knockback;
	Knockback.DataTagConfig.EntityDataHealthConfig = HealthConfig;
	Knockback.DataTagConfig.EntityDataVelocityConfig = VelocityConfig;
	FFluxPrimeCrowdsKillEventSystem KillEvent;
	auto* KillConfig = FindFProperty<FStructProperty>(FFluxPrimeCrowdsKillEventSystem::StaticStruct(), TEXT("DataTagConfig"))
		->ContainerPtrToValuePtr<FFluxPrimeCrowdsKillEventSystemDataTagConfig>(&KillEvent);
	KillConfig->EntityDataHealthConfig = HealthConfig;
	KillConfig->EntityDataDamageTakenConfig = DamageConfig;
	KillConfig->EntityDataConditionAliveConfig = AliveConfig;

	auto* Systems = NewObject<UFluxPrimeSystemsConfiguration>(Manager);
	Systems->SystemFragments = { FInstancedStruct::Make(Raycast), FInstancedStruct::Make(HealthSystem),
		FInstancedStruct::Make(Knockback), FInstancedStruct::Make(KillEvent) };
	TArray<FInstancedStruct> Fragments = { FInstancedStruct::Make(FFluxPrimeCrowdsSystemsModule()) };
	auto& Module = Fragments[0].GetMutable<FFluxPrimeCrowdsSystemsModule>();
	FindFProperty<FObjectPropertyBase>(Module.StaticStruct(), TEXT("SystemsConfiguration"))
		->SetObjectPropertyValue_InContainer(&Module, Systems);
	auto* Identity = NewObject<UFluxPrimeCrowdsIdentity>(Manager);
	Identity->Health = 100;
	Manager->ResolvedCrowdIdentities.Add(Identity);
	Manager->ResolvedAnimationData.SetNum(1);
	TArray<FFluxPrimeArchetypeEntityCatalog> Catalog;
	Catalog.SetNum(1);
	FFluxPrimeCrowdsSystemsModuleContext Context;
	Context.world = World;
	Context.resolvedIdentities = &Manager->ResolvedCrowdIdentities;
	Context.resolvedAnimationData = &Manager->ResolvedAnimationData;
	Context.entityCatalog = &Catalog;
	Context.dataStores = &Manager->DataStores;
	Context.hasAuthority = true;
	Module.InitializeSystems(Context);
	Manager->ModuleFragments = &Fragments;
	Manager->CrowdsSystemModuleIndex = 0;
	int32 KillEvents = 0;
	Manager->OutboundPayload.BindLambda([&KillEvents](const FInstancedStruct& Payload)
	{
		if (Payload.GetPtr<FFluxPrimeCrowdsKillDataPayload>()) ++KillEvents;
	});
	auto* Crowds = World->GetSubsystem<UFluxPrimeCrowdsWorldSubsystem>();
	if (!TestNotNull(TEXT("Crowds subsystem"), Crowds)) return false;
	TArray<int32> DamageEvents;
	const FDelegateHandle DamageHandle = Crowds->OnCrowdDamageReceived.AddLambda(
		[&DamageEvents](const FFluxPrimeCrowdsDamageEvent& Event) { DamageEvents.Add(Event.ActualHealthLost); });
	ON_SCOPE_EXIT { Crowds->OnCrowdDamageReceived.Remove(DamageHandle); };

	const auto Hit = [Manager](int32 Amount, const FVector& Start, const FVector& End)
	{
		FFluxPrimeCrowdsShootRayPayload Payload;
		Payload.StartRayLocation = Start;
		Payload.EndRayLocation = End;
		Payload.CrowdDamageTaken = Amount;
		Manager->RequestAction(FInstancedStruct::Make(Payload));
	};
	const FVector RayStart(10, 10, 13);
	const FVector RayEnd(140, 10, 13);
	auto* Pauser = World->SpawnActor<APlayerState>();
	World->GetWorldSettings()->SetPauserPlayerState(Pauser);
	Hit(25, RayStart, RayEnd);
	TestEqual(TEXT("Paused hit leaves the reaction sentinel"), CustomData[6], -100.0f);
	TestEqual(TEXT("Paused hit leaves velocity untouched"), Velocity[0], FVector::ZeroVector);
	TestEqual(TEXT("Paused hit does not dirty the component"), Manager->FlushPendingCustomDataDirty(), 0);
	TestTrue(TEXT("Paused hit emits no damage event"), DamageEvents.IsEmpty());
	World->GetWorldSettings()->SetPauserPlayerState(nullptr);
	World->TimeSeconds = 2.0;
	Hit(25, RayStart, RayEnd);
	TestEqual(TEXT("Qualifying hit writes the VAT game clock"), CustomData[6], float(World->GetTimeSeconds()));
	TestEqual(TEXT("Forward hit writes zero radians"), CustomData[7], 0.0f);
	World->TimeSeconds = 2.01;
	Hit(25, RayStart, RayEnd);
	const float BeforeZeroDelta = CustomData[6];
	World->TimeSeconds = 2.02;
	Hit(25, RayStart, RayEnd);
	TestEqual(TEXT("Zero-delta hit preserves reaction time"), CustomData[6], BeforeZeroDelta);
	TestEqual(TEXT("Three nonlethal hits accumulate damage"), Damage[0].ValueInt16, int16(75));
	TestEqual(TEXT("Committed-health impulses reach cap"), Velocity[0], FVector(1600, 0, 0));
	auto& Pending = VFX->FindListenerEntry(Channel)->PendingHitVFX;
	TestEqual(TEXT("Two hits queued and saturated aligned hit suppressed"), Pending.Num(), 2);
	TestTrue(TEXT("All three surviving hits report their damage even at the impulse cap"),
		DamageEvents == TArray<int32>{25, 25, 25});
	const FVector BeforeTurn = Velocity[0];
	Hit(1, FVector(100, -70, 13), FVector(100, 60, 13));
	TestEqual(TEXT("Direction change at cap queues a third hit"), Pending.Num(), 3);
	const FVector BeforeLethal = Velocity[0];
	const FVector TurnDelta = BeforeLethal - BeforeTurn;
	TestEqual(TEXT("Turn writes current game time"), CustomData[6], float(World->GetTimeSeconds()));
	TestEqual(TEXT("Turn angle uses applied delta"), CustomData[7], float(FMath::Atan2(TurnDelta.Y, TurnDelta.X)));
	const float BeforeLethalTime = CustomData[6];
	World->TimeSeconds = 2.03;
	Hit(44, RayStart, RayEnd);
	TestEqual(TEXT("Cumulative lethal damage is still queued"), Damage[0].ValueInt16, int16(120));
	TestEqual(TEXT("Lethal hit preserves existing velocity"), Velocity[0], BeforeLethal);
	TestEqual(TEXT("Lethal hit queues no VFX"), Pending.Num(), 3);
	TestEqual(TEXT("Lethal hit preserves reaction time"), CustomData[6], BeforeLethalTime);
	TestEqual(TEXT("Lethal hit still emits the kill payload"), KillEvents, 1);
	TestTrue(TEXT("Lethal hit reports only the remaining HP"),
		DamageEvents == TArray<int32>{25, 25, 25, 1, 24});
	TestEqual(TEXT("All qualifying hits share one archetype dirty call"), Manager->FlushPendingCustomDataDirty(), 1);
	TestEqual(TEXT("Repeated flush has no pending work"), Manager->FlushPendingCustomDataDirty(), 0);

	Manager->ResetReactionCustomData(0, 0);
	TestEqual(TEXT("Reused row clears the reaction start time"), CustomData[6], -100.0f);
	TestEqual(TEXT("Reused row clears the reaction angle"), CustomData[7], 0.0f);
	TestEqual(TEXT("Reused row defers its dirty call"), Manager->FlushPendingCustomDataDirty(), 1);

	Store.SwapManualBuffer(0, 1);
	if (Pending.Num() == 3)
	{
		TestEqual(TEXT("Queued positions survive row relocation"), Pending[0].Position, SelectedLocation + FVector(0, 0, 80));
		TestEqual(TEXT("Queued first direction"), Pending[0].Direction, FVector::ForwardVector);
		TestEqual(TEXT("Full-HP idle hit queues 1000 cm/s"), Pending[0].ImpulseSpeed, 1000.0);
		TestEqual(TEXT("Aligned hit near the cap queues only the remaining speed"), Pending[1].ImpulseSpeed, 600.0);
		TestEqual(TEXT("At-cap turn queues the applied delta magnitude"), Pending[2].ImpulseSpeed, TurnDelta.Size2D());
	}
	const auto FirstBatch = Pending;
	World->Tick(LEVELTICK_All, 0.016f);
	TestEqual(TEXT("Multiple hits on one row use one writer call"), VFX->HitVFXWriteAttempts, uint64(1));
	TestEqual(TEXT("All three qualifying hits published"), VFX->GetPublishCount(), uint64(3));
	CheckHitVFXCPUBuffer(*this, World, Channel, FirstBatch);

	Hit(MAX_int32, FVector(10, 300, 13), FVector(140, 300, 13));
	TestEqual(TEXT("Huge damage saturates the int16 accumulator"), Damage[0].ValueInt16, int16(MAX_int16));
	TestEqual(TEXT("Huge lethal hit preserves velocity"), Velocity[0], FVector::ZeroVector);
	TestTrue(TEXT("Huge lethal hit queues no VFX"), Pending.IsEmpty());
	TestEqual(TEXT("Huge hit still emits the kill payload"), KillEvents, 2);

	const auto CheckImpulse = [&](int16 HP, const FVector& StartVelocity, const FVector& Start, const FVector& End, double ExpectedSpeed)
	{
		Health[1].ValueInt16 = HP;
		Damage[1].ValueInt16 = 0;
		Velocity[1] = StartVelocity;
		Hit(1, Start, End);
		if (TestTrue(TEXT("Case queues an impulse"), !Pending.IsEmpty()))
		{
			const FVector Delta = Velocity[1] - StartVelocity;
			TestEqual(TEXT("Manager clamps the computed impulse for Niagara"),
				Pending.Last().ImpulseSpeed, FMath::Min(Delta.Size2D(), 1600.0));
			TestEqual(TEXT("Expected cm/s for this hit"), Pending.Last().ImpulseSpeed, ExpectedSpeed);
		}
	};
	CheckImpulse(50, FVector::ZeroVector, RayStart, RayEnd, 1500.0);
	CheckImpulse(2, FVector::ZeroVector, RayStart, RayEnd, 1600.0);
	CheckImpulse(2, FVector(1500, 0, 0), RayEnd, RayStart, 1600.0);
	TestEqual(TEXT("Opposite impulse reverses a near-cap row"), Velocity[1], FVector(-100, 0, 0));
	CheckImpulse(100, FVector(5000, 0, 0), RayStart, RayEnd, 1600.0);
	const auto SecondBatch = Pending;
	World->Tick(LEVELTICK_All, 0.016f);
	CheckHitVFXCPUBuffer(*this, World, Channel, SecondBatch);

#if WITH_EDITOR
	UWorld* DedicatedWorld = UWorld::CreateWorld(EWorldType::PIE, false);
	if (TestNotNull(TEXT("Dedicated reaction world"), DedicatedWorld))
	{
		ON_SCOPE_EXIT { DedicatedWorld->DestroyWorld(false); };
		DedicatedWorld->SetPlayInEditorInitialNetMode(NM_DedicatedServer);
		auto* DedicatedManager = NewObject<UFluxPrimeCrowdsManager>(DedicatedWorld->SpawnActor<AActor>());
		DedicatedManager->ReactionRenderingOverride = true;
		DedicatedManager->CrowdsComponents.Add(Component);
		DedicatedManager->PendingCustomDataDirtyArchetypes.Init(false, 1);
		DedicatedManager->WriteReactionCustomData(0, 0, 8.0f, 1.0f);
		TestEqual(TEXT("Dedicated world skips instance writes"), CustomData[6], -100.0f);
		TestEqual(TEXT("Dedicated world skips render-state flush"), DedicatedManager->FlushPendingCustomDataDirty(), 0);
	}
#endif
	Manager->OutboundPayload.Unbind();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeCrowdsCosmeticWireTest, "FluxPrime.Medium.Crowds.CosmeticWire",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeCrowdsCosmeticWireTest::RunTest(const FString& Parameters)
{
	constexpr int32 Limit = FFluxPrimeCrowdsCosmeticPosition::MaxCoordinate;
	FFluxPrimeCrowdsHitCosmeticBatchPayload Hits;
	Hits.BatchSequence = MAX_uint16;
	auto& Hit = Hits.Records.AddDefaulted_GetRef();
	Hit.Flags = Hit.HitVFX | Hit.HitReaction;
	Hit.ArchetypeIndex = 127;
	Hit.DirectionYaw = Hit.EncodeYaw(3.0 * UE_DOUBLE_PI);
	Hit.ImpulseCmPerSec = 10000;
	TestTrue(TEXT("Signed 24-bit endpoints encode"), FFluxPrimeCrowdsCosmeticPosition::TryEncode(FVector(-Limit, Limit, -1), Hit.Position));
	TestFalse(TEXT("Out-of-range positions rejected"), FFluxPrimeCrowdsCosmeticPosition::TryEncode(FVector(Limit + 1.0, 0, 0), Hit.Position));
	TestFalse(TEXT("Nonfinite positions rejected"),
		FFluxPrimeCrowdsCosmeticPosition::TryEncode(FVector(std::numeric_limits<double>::infinity(), 0, 0), Hit.Position));
	TestTrue(TEXT("Yaw wraps to the encoded range"), FMath::IsNearlyEqual(FMath::Abs(Hit.DecodeYaw()), UE_DOUBLE_PI));
	TestTrue(TEXT("Negative yaw remains negative"),
		FFluxPrimeCrowdsHitCosmeticRecord{0, 0, {}, Hit.EncodeYaw(-UE_DOUBLE_PI / 2), 0}.DecodeYaw() < 0.0);

	const auto RoundTrip = [this](auto& Source, int32 Bytes)
	{
		using FBatch = std::decay_t<decltype(Source)>;
		FNetBitWriter Writer(Bytes * 8);
		bool bSuccess = false;
		Source.NetSerialize(Writer, nullptr, bSuccess);
		TestTrue(TEXT("Native serialization succeeds"), bSuccess && !Writer.IsError());
		TestEqual(TEXT("Exact wire size in bits"), Writer.GetNumBits(), int64(Bytes * 8));
		FNetBitReader Reader(nullptr, Writer.GetData(), Writer.GetNumBits());
		FBatch Decoded;
		Decoded.NetSerialize(Reader, nullptr, bSuccess);
		TestTrue(TEXT("Native deserialization consumes the body"), bSuccess && !Reader.IsError() && Reader.AtEnd());
		TestEqual(TEXT("Batch sequence round-trips"), Decoded.BatchSequence, Source.BatchSequence);
		return Decoded;
	};

	const auto DecodedHits = RoundTrip(Hits, 19);
	if (DecodedHits.Records.Num() != 1) return false;
	TestEqual(TEXT("Position is sign-extended"), DecodedHits.Records[0].Position.Decode(), FVector(-Limit, Limit, -1));
	TestEqual(TEXT("Legacy impulse survives serialization"), DecodedHits.Records[0].ImpulseCmPerSec, uint16(10000));
	TestEqual(TEXT("Yaw and flags survive serialization"), DecodedHits.Records[0].DirectionYaw, Hit.DirectionYaw);
	TestEqual(TEXT("Flags preserve both effects"), DecodedHits.Records[0].Flags, Hit.Flags);

	FFluxPrimeCrowdsDeathVFXBatchPayload Deaths;
	Deaths.BatchSequence = 3;
	Deaths.Records.Add({0, Hit.Position});
	const auto DecodedDeaths = RoundTrip(Deaths, 14);
	if (DecodedDeaths.Records.Num() != 1) return false;
	TestEqual(TEXT("Death position round-trips"), DecodedDeaths.Records[0].Position.Decode(), Hit.Position.Decode());
	TestTrue(TEXT("Instanced struct can dispatch to the native serializer"),
		(FFluxPrimeCrowdsHitCosmeticBatchPayload::StaticStruct()->StructFlags & STRUCT_NetSerializeNative) != 0);
	const UFunction* DeathRPC = AFluxPrimeCrowdsController::StaticClass()->FindFunctionByName(
		GET_FUNCTION_NAME_CHECKED(AFluxPrimeCrowdsController, MulticastDeathVFX));
	const auto* DeathParameter = FindFProperty<FStructProperty>(DeathRPC, TEXT("Payload"));
	if (!TestNotNull(TEXT("Reliable death RPC has a reflected struct parameter"), DeathParameter)) return false;
	TestTrue(TEXT("Death RPC is multicast and reliable"), DeathRPC->HasAllFunctionFlags(FUNC_NetMulticast | FUNC_NetReliable));
	TestFalse(TEXT("Death RPC parameter is sent against the null default"), DeathParameter->Identical(&Deaths, nullptr, 0));
	FNetBitWriter DeathRPCWriter(14 * 8);
	TestTrue(TEXT("RPC property dispatches the native serializer"), DeathParameter->NetSerializeItem(DeathRPCWriter, nullptr, &Deaths));
	TestEqual(TEXT("Death RPC property writes the packed body"), DeathRPCWriter.GetNumBits(), int64(14 * 8));
	FNetBitReader DeathRPCReader(nullptr, DeathRPCWriter.GetData(), DeathRPCWriter.GetNumBits());
	FFluxPrimeCrowdsDeathVFXBatchPayload FromRPC;
	TestTrue(TEXT("RPC property reads the packed body"), DeathParameter->NetSerializeItem(DeathRPCReader, nullptr, &FromRPC));
	TestTrue(TEXT("Typed RPC preserves its record"), FromRPC.IsValid() && FromRPC.Records[0].Position.Decode() == Hit.Position.Decode());

	// Override only the object-reference operation. The outer struct writes its own presence
	// bit and invokes the actual inner native serializer for all remaining bits.
	struct FInstancedPayloadWriter : FNetBitWriter
	{
		using FNetBitWriter::operator<<;
		FInstancedPayloadWriter() : FNetBitWriter(512) {}
		FArchive& operator<<(UObject*& Object) override
		{
			uint8 Type = Object == FFluxPrimeCrowdsHitCosmeticBatchPayload::StaticStruct() ? 1 : 0;
			return *this << Type;
		}
	};
	struct FInstancedPayloadReader : FNetBitReader
	{
		using FNetBitReader::operator<<;
		explicit FInstancedPayloadReader(FNetBitWriter& Writer)
			: FNetBitReader(nullptr, Writer.GetData(), Writer.GetNumBits()) {}
		FArchive& operator<<(UObject*& Object) override
		{
			uint8 Type = 0;
			*this << Type;
			Object = Type == 1 ? FFluxPrimeCrowdsHitCosmeticBatchPayload::StaticStruct() : nullptr;
			return *this;
		}
	};
	FInstancedPayloadWriter OuterWriter;
	FInstancedStruct Outer = FInstancedStruct::Make(Hits);
	bool bSuccess = false;
	Outer.NetSerialize(OuterWriter, nullptr, bSuccess);
	TestTrue(TEXT("Instanced hit payload serializes"), bSuccess);
	TestEqual(TEXT("Outer payload contains exactly its type marker and packed body"), OuterWriter.GetNumBits(), int64(1 + 8 + 19 * 8));
	FInstancedPayloadReader OuterReader(OuterWriter);
	FInstancedStruct OuterDecoded;
	OuterDecoded.NetSerialize(OuterReader, nullptr, bSuccess);
	TestTrue(TEXT("Instanced hit payload round-trips"), bSuccess && OuterReader.AtEnd());
	const auto* OuterHits = OuterDecoded.GetPtr<FFluxPrimeCrowdsHitCosmeticBatchPayload>();
	if (TestNotNull(TEXT("Instanced hit type is recovered"), OuterHits) && OuterHits->Records.Num() == 1)
	{
		TestEqual(TEXT("Instanced hit body uses packed position"), OuterHits->Records[0].Position.Decode(), Hit.Position.Decode());
	}

	const auto RejectHeader = [this](auto& Payload, uint8 Version, uint8 Count)
	{
		FNetBitWriter Writer(32);
		uint16 Sequence = 1;
		Writer << Version << Sequence << Count;
		FNetBitReader Reader(nullptr, Writer.GetData(), Writer.GetNumBits());
		bool bAccepted = true;
		Payload.NetSerialize(Reader, nullptr, bAccepted);
		TestFalse(TEXT("Invalid or truncated batch rejected"), bAccepted);
		TestTrue(TEXT("Rejected input cannot retain records"), Payload.Records.IsEmpty());
	};
	RejectHeader(Hits, 2, 1);
	RejectHeader(Hits, 1, 56);
	RejectHeader(Hits, 1, 1);
	RejectHeader(Deaths, 2, 1);
	RejectHeader(Deaths, 1, 86);
	RejectHeader(Deaths, 1, 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeCrowdsCosmeticNDCTest, "FluxPrime.Medium.Crowds.CosmeticClientNDC",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeCrowdsCosmeticNDCTest::RunTest(const FString& Parameters)
{
#if WITH_EDITOR
	UWorld* World = UWorld::CreateWorld(EWorldType::PIE, false);
	if (!TestNotNull(TEXT("Client world"), World)) return false;
	GEngine->CreateNewWorldContext(EWorldType::PIE).SetCurrentWorld(World);
	ON_SCOPE_EXIT
	{
		World->DestroyWorld(false);
		GEngine->DestroyWorldContext(World);
	};
	World->SetPlayInEditorInitialNetMode(NM_Client);
	TestEqual(TEXT("Simulated client net mode"), World->GetNetMode(), NM_Client);

	auto* Controller = World->SpawnActor<AFluxPrimeCrowdsController>();
	auto* Manager = Controller->GetCrowdsManager();
	auto* VFX = World->GetSubsystem<UFluxPrimeCrowdsVFXSubsystem>();
	if (!TestNotNull(TEXT("Client subsystem"), VFX)) return false;
	Manager->HitVFXSystem = NewObject<UNiagaraSystem>();
	Manager->HitVFXDataChannel = MakeHitVFXTestChannel();
	Manager->HitVFXHeightOffset = 95.0f;
	Manager->HitVFXMaxImpulseSpeed = 1200.f;
	Manager->DeathVFXSystem = NewObject<UNiagaraSystem>();
	Manager->DeathVFXDataChannel = MakeNotifyVFXTestChannel(true, false, false);
	auto* Channel = Manager->HitVFXDataChannel.Get();
	if (!TestTrue(TEXT("Client Hit VFX listener pre-warms"), VFX->PreWarmHitVFXListener(Manager->HitVFXSystem, Channel))) return false;
	TestEqual(TEXT("Pre-warm performs no writes"), VFX->GetPublishCount(), uint64(0));

	FFluxPrimeCrowdsHitCosmeticBatchPayload Hits;
	Hits.BatchSequence = MAX_uint16;
	auto& Hit = Hits.Records.AddDefaulted_GetRef();
	Hit.Flags = Hit.HitVFX | Hit.HitReaction;
	Hit.ImpulseCmPerSec = 10000;
	Hit.DirectionYaw = Hit.EncodeYaw(0.5);
	const FVector Point(123, 456, 789);
	FFluxPrimeCrowdsCosmeticPosition::TryEncode(Point, Hit.Position);
	Manager->OnNetPayload(FInstancedStruct::Make(Hits));
	Manager->OnNetPayload(FInstancedStruct::Make(Hits));
	++Hits.BatchSequence;
	Manager->OnNetPayload(FInstancedStruct::Make(Hits));
	Hits.BatchSequence = MAX_uint16;
	Manager->OnNetPayload(FInstancedStruct::Make(Hits));

	const auto* Entry = VFX->FindListenerEntry(Channel);
	if (!TestEqual(TEXT("Sequence wraps and rejects repeats and older batches"), Entry->PendingHitVFX.Num(), 2)) return false;
	TestEqual(TEXT("Client applies authored offset"), Entry->PendingHitVFX[0].Position, Point + FVector(0, 0, 95));
	TestEqual(TEXT("Client applies authored impulse cap"), Entry->PendingHitVFX[0].ImpulseSpeed, 1200.0);
	const auto Expected = Entry->PendingHitVFX;

	FFluxPrimeCrowdsDeathVFXBatchPayload Deaths;
	Deaths.BatchSequence = 2;
	Deaths.Records.Add({0, Hit.Position});
	Controller->MulticastDeathVFX_Implementation(Deaths);
	Controller->MulticastDeathVFX_Implementation(Deaths);
	TestEqual(TEXT("Both channels remain queued until the pre-actor flush"), VFX->GetPublishCount(), uint64(0));
	World->Tick(LEVELTICK_All, 0.016f);
	TestEqual(TEXT("Client batches Hit VFX and writes death once"), VFX->GetPublishCount(), uint64(3));
	TestEqual(TEXT("Client issued one Hit VFX writer call"), VFX->HitVFXWriteAttempts, uint64(1));
	CheckHitVFXCPUBuffer(*this, World, Channel, Expected);

	World->SetPlayInEditorInitialNetMode(NM_ListenServer);
	++Deaths.BatchSequence;
	++Hits.BatchSequence;
	Controller->MulticastDeathVFX_Implementation(Deaths);
	Manager->OnNetPayload(FInstancedStruct::Make(Hits));
	World->Tick(LEVELTICK_All, 0.016f);
	TestEqual(TEXT("Listen host skips both receive paths"), VFX->GetPublishCount(), uint64(3));
#endif
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeCrowdsCosmeticAuthorityTest, "FluxPrime.Medium.Crowds.CosmeticAuthority",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeCrowdsCosmeticAuthorityTest::RunTest(const FString& Parameters)
{
#if WITH_EDITOR
	UWorld* World = UWorld::CreateWorld(EWorldType::PIE, false);
	if (!TestNotNull(TEXT("Authority world"), World)) return false;
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	World->SetPlayInEditorInitialNetMode(NM_DedicatedServer);
	auto* Manager = NewObject<UFluxPrimeCrowdsManager>(World->SpawnActor<AActor>());
	Manager->OutboundPayload.BindLambda([](const FInstancedStruct&) {});
	Manager->DeathEmittedRows.AddDefaulted_GetRef().Init(false, 100);
	Manager->DeathVFXHeightOffset = 20.f;

	for (int32 Row = 0; Row < 40; ++Row)
	{
		Manager->StageHitCosmetic(0, Row, FVector(Row, 0, 0), FVector::ForwardVector, 10000);
		Manager->StageHitCosmetic(0, Row, FVector(Row, 1, 0), FVector::RightVector, 9000);
	}
	auto& Hits = Manager->OutboundHitCosmetics.GetMutable<FFluxPrimeCrowdsHitCosmeticBatchPayload>();
	TestEqual(TEXT("Two rays per row coalesce to forty records"), Hits.Records.Num(), 40);
	TestEqual(TEXT("Coalesced position comes from the latest ray"), Hits.Records[0].Position.Decode(), FVector(0, 1, 0));
	TestTrue(TEXT("Coalesced direction comes from the latest ray"), FMath::IsNearlyEqual(Hits.Records[0].DecodeYaw(), UE_DOUBLE_PI / 2.0, 0.0001));
	TestEqual(TEXT("Coalesced impulse preserves the larger value"), Hits.Records[0].ImpulseCmPerSec, uint16(10000));
	for (int32 Row = 40; Row < 100; ++Row)
	{
		Manager->StageHitCosmetic(0, Row, FVector(Row, 0, 0), FVector::ForwardVector, 1000);
	}
	TestEqual(TEXT("Hit overflow stays within the record cap"), Hits.Records.Num(), Hits.MaxRecords);
	FNetBitWriter HitWriter(900 * 8);
	bool bSuccess = false;
	Hits.NetSerialize(HitWriter, nullptr, bSuccess);
	TestTrue(TEXT("Full hit batch fits its byte budget"), bSuccess && HitWriter.GetNumBytes() == 829);

	// Use the real notify handlers with the authority sink and a valid pool.
	auto& Store = Manager->DataStores.AddDefaulted_GetRef();
	Store.SetTotalEntityCount(100);
	Store.SetActiveEntityCount(100);
	const auto Add = [&Store](FGameplayTag Tag, UScriptStruct* Type)
	{
		Store.AddBuffer(Tag, Type, Type->GetStructureSize(), 100);
		return FFluxPrimeDataConfig{Tag, Type};
	};
	const auto Location = Add(TAG_NotifyVFXTestLocation, TBaseStructure<FVector>::Get());
	const auto Request = Add(TAG_NotifyVFXTestRequest, FFluxPrimeWrapperInt32::StaticStruct());
	const auto Return = Add(TAG_KnockbackTestCell, FFluxPrimeWrapperBool::StaticStruct());
	const auto AliveConfig = Add(TAG_KnockbackTestHealth, FFluxPrimeWrapperBool::StaticStruct());
	const auto IdConfig = Add(TAG_KnockbackTestVelocity, FFluxPrimeWrapperInt16::StaticStruct());
	auto* Locations = reinterpret_cast<FVector*>(Store.GetRawBufferData(Store.GetDataID(Location.EntityDataTag)));
	auto* Requests = reinterpret_cast<FFluxPrimeWrapperInt32*>(Store.GetRawBufferData(Store.GetDataID(Request.EntityDataTag)));

	const auto Capture = [Manager](int32 Archetype, int32 Row, const FVector& Position)
	{
		Manager->CaptureDeathVFX(Archetype, Row, Position);
	};
	FFluxPrimeCrowdsNotifySpawnVFX Spawn;
	Spawn.DataTagConfig.EntityDataLocationConfig = Location;
	Spawn.DataTagConfig.EntityDataRequestNotifyConfig = Request;
	Spawn.VFXSystem = NewObject<UNiagaraSystem>();
	Spawn.DataChannel = MakeNotifyVFXTestChannel(true, false, false);
	FFluxPrimeCrowdsNotifySpawnVFXContext SpawnContext;
	SpawnContext.world = World;
	SpawnContext.dataStores = &Manager->DataStores;
	SpawnContext.getNotifyID = [](FGameplayTag) { return 1; };
	SpawnContext.OnDeathVFX = Capture;
	Spawn.Initialized(SpawnContext);

	FFluxPrimeCrowdsNotifyDead Dead;
	Dead.DataTagConfig.EntityDataLocationConfig = Location;
	Dead.DataTagConfig.EntityDataRequestNotifyConfig = Request;
	Dead.DataTagConfig.EntityDataRequestBackToPoolConfig = Return;
	FFluxPrimeCrowdsNotifyDeadContext DeadContext;
	DeadContext.dataStores = &Manager->DataStores;
	DeadContext.getNotifyID = [](FGameplayTag) { return 2; };
	DeadContext.OnDeathVFX = Capture;
	Dead.Initialized(DeadContext);

	Locations[0] = FVector(10, 20, 30);
	Requests[0].ValueInt32 = 1;
	Spawn.ExecuteNotify(0, 0, Store);
	Requests[0].ValueInt32 = 2;
	Dead.ExecuteNotify(0, 0, Store);
	TestEqual(TEXT("Normal two markers emit one death"), Manager->OutboundDeathVFX.Num(), 1);

	Locations[1] = FVector(40, 50, 60);
	Requests[1].ValueInt32 = 2;
	Dead.ExecuteNotify(0, 1, Store);
	if (!TestEqual(TEXT("A skipped spawn marker emits its fallback once"), Manager->OutboundDeathVFX.Num(), 2)) return false;
	TestEqual(TEXT("Fallback captures before hiding and applies the authored offset"),
		Manager->OutboundDeathVFX[1].Position.Decode(), FVector(40, 50, 80));
	TestEqual(TEXT("Pool-return handler still hides the row"), Locations[1], FVector(0, 0, -1000));
	auto* VFX = World->GetSubsystem<UFluxPrimeCrowdsVFXSubsystem>();
	TestEqual(TEXT("Dedicated authority creates no listeners"), VFX->GetListenerCount(), 0);
	TestEqual(TEXT("Dedicated authority writes no local NDC data"), VFX->GetPublishCount(), uint64(0));

	for (int32 Row = 2; Row < 100; ++Row) Manager->CaptureDeathVFX(0, Row, FVector(Row, 0, 0));
	auto* Alive = reinterpret_cast<FFluxPrimeWrapperBool*>(Store.GetRawBufferData(Store.GetDataID(AliveConfig.EntityDataTag)));
	for (int32 Row = 1; Row < 100; ++Row) Alive[Row].ValueBool = true;
	Locations[99] = FVector(321, 654, 987);
	FFluxPrimeCrowdsCompactSystem Compact;
	auto& CompactConfig = *FindFieldChecked<FStructProperty>(Compact.StaticStruct(), TEXT("DataTagConfig"))
		->ContainerPtrToValuePtr<FCompactSystemDataTagConfig>(&Compact);
	CompactConfig.EntityDataConditionAliveConfig = AliveConfig;
	CompactConfig.EntityDataRequestBackToPoolConfig = Return;
	CompactConfig.EntityDataIdConfig = IdConfig;
	Compact.OnRowRemoved = [Manager](int32 Archetype, int32 RemovedRow, int32 TailRow)
	{
		Manager->OnCosmeticRowRemoved(Archetype, RemovedRow, TailRow);
	};
	Compact.Initialized(Manager->DataStores);
	Compact.ExecuteSystem(0.016f, Manager->DataStores);
	TestEqual(TEXT("Compaction moves the surviving tail into the vacated slot"), Locations[0], FVector(321, 654, 987));
	TestEqual(TEXT("Compaction shrinks the active prefix"), Store.GetActiveEntityCount(), 99);
	TestTrue(TEXT("Dead survivor keeps its emitted flag after compaction"), bool(Manager->DeathEmittedRows[0][0]));
	TestFalse(TEXT("Compaction clears the vacated tail"), bool(Manager->DeathEmittedRows[0][99]));
	Manager->ResetSpawnPresentation(0, 0);
	TestFalse(TEXT("Reuse clears the emitted flag"), bool(Manager->DeathEmittedRows[0][0]));

	int32 Offset = 0;
	FFluxPrimeCrowdsDeathVFXBatchPayload Batch;
	TestTrue(TEXT("First death batch available"), Manager->TakeNextDeathBatch(Offset, Batch));
	TestEqual(TEXT("First batch filled to the reliable cap"), Batch.Records.Num(), 85);
	const uint16 FirstSequence = Batch.BatchSequence;
	FNetBitWriter DeathWriter(900 * 8);
	Batch.NetSerialize(DeathWriter, nullptr, bSuccess);
	TestTrue(TEXT("Full death batch fits its byte budget"), bSuccess && DeathWriter.GetNumBytes() == 854);
	TestTrue(TEXT("Second death batch available"), Manager->TakeNextDeathBatch(Offset, Batch));
	TestEqual(TEXT("All remaining deaths are retained"), Batch.Records.Num(), 15);
	TestEqual(TEXT("Split batches advance the sequence"), Batch.BatchSequence, uint16(FirstSequence + 1));
	TestFalse(TEXT("No remaining death records"), Manager->TakeNextDeathBatch(Offset, Batch));
	TestEqual(TEXT("Every death was consumed by batching"), Offset, 100);
	Manager->OutboundPayload.Unbind();
#endif
	return true;
}
#endif
