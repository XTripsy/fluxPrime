#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Data/FluxPrimeCrowdsIdentity.h"
#include "Engine/Engine.h"
#include "FluxPrimeCrowdsController.h"
#include "FluxPrimeCrowdsWorldSubsystem.h"
#include "FluxPrimeCrowdsVFXSubsystem.h"
#include "Framework/Configurations/FluxPrimeEntityCatalogConfiguration.h"
#include "Managers/FluxPrimeCrowdsManager.h"
#include "Misc/ScopeExit.h"
#include "Modules/FluxPrimeCrowdsDataModule.h"
#include "Modules/FluxPrimeCrowdsSpawnerModule.h"
#include "Framework/Core/FluxPrimeDataStore.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperBool.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperFloat.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperInt.h"
#include "NativeGameplayTags.h"
#include "Modules/FluxPrimeCrowdsSystemsModule.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/WorldSettings.h"
#include "NiagaraDataChannel_Global.h"
#include "NiagaraSystem.h"
#include "Tests/FluxPrimeCrowdsDeathEventTestReceiver.h"
#include "UObject/UnrealType.h"

#include <limits>

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SpawnTestSteering, "FluxPrime.Tests.Spawn.Steering");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SpawnTestVelocity, "FluxPrime.Tests.Spawn.Velocity");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SpawnTestDamage, "FluxPrime.Tests.Spawn.Damage");

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SpawnTestState, "FluxPrime.Tests.Spawn.State");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SpawnTestLocation, "FluxPrime.Tests.Spawn.Location");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SpawnTestRotation, "FluxPrime.Tests.Spawn.Rotation");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SpawnTestWaypoint, "FluxPrime.Tests.Spawn.Waypoint");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SpawnTestHealth, "FluxPrime.Tests.Spawn.Health");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SpawnTestStateData, "FluxPrime.Tests.Spawn.StateData");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SpawnTestMaxSpeed, "FluxPrime.Tests.Spawn.MaxSpeed");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SpawnTestCondition, "FluxPrime.Tests.Spawn.Condition");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SpawnTestRequestPool, "FluxPrime.Tests.Spawn.RequestPool");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SpawnTestRequestAbility, "FluxPrime.Tests.Spawn.RequestAbility");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SpawnTestRequestNotify, "FluxPrime.Tests.Spawn.RequestNotify");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SpawnTestStartTime, "FluxPrime.Tests.Spawn.StartTime");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SpawnTestPreviousFrame, "FluxPrime.Tests.Spawn.PreviousFrame");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SpawnTestTargetId, "FluxPrime.Tests.Spawn.TargetId");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SpawnTestLastOptimize, "FluxPrime.Tests.Spawn.LastOptimize");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SpawnTestLastMove, "FluxPrime.Tests.Spawn.LastMove");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SpawnTestCountCorridor, "FluxPrime.Tests.Spawn.CountCorridor");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SpawnTestNeedReplan, "FluxPrime.Tests.Spawn.NeedReplan");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SpawnTestCountWaypoints, "FluxPrime.Tests.Spawn.CountWaypoints");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SpawnTestId, "FluxPrime.Tests.Spawn.Id");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SpawnTestClip, "FluxPrime.Tests.Spawn.Clip");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SpawnTestSerial, "FluxPrime.Tests.Spawn.Serial");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SpawnTestCycle, "FluxPrime.Tests.Spawn.Cycle");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SpawnTestPending, "FluxPrime.Tests.Spawn.Pending");

namespace
{
class FDeathTestPlayerId final : public FUniqueNetId
{
public:
	explicit FDeathTestPlayerId(uint8 InId) : Id(InId) {}

	const uint8* GetBytes() const override { return &Id; }
	int32 GetSize() const override { return sizeof(Id); }
	bool IsValid() const override { return Id != 0; }
	FString ToString() const override { return FString::FromInt(Id); }
	FString ToDebugString() const override { return ToString(); }

private:
	uint8 Id;
};

struct FSpawnTestTags
{
	FGameplayTag Location, Rotation, Waypoint, Health, State, MaxSpeed, Condition;
	FGameplayTag RequestPool, RequestAbility, RequestNotify;
	FGameplayTag StartTime, PreviousFrame, TargetId, LastOptimize, LastMove;
	FGameplayTag CountCorridor, NeedReplan, CountWaypoints, Id;
};

FSpawnTestTags MakeTagSet()
{
	return {
		TAG_SpawnTestLocation, TAG_SpawnTestRotation, TAG_SpawnTestWaypoint, TAG_SpawnTestHealth, TAG_SpawnTestStateData,
		TAG_SpawnTestMaxSpeed, TAG_SpawnTestCondition, TAG_SpawnTestRequestPool,
		TAG_SpawnTestRequestAbility, TAG_SpawnTestRequestNotify, TAG_SpawnTestStartTime, TAG_SpawnTestPreviousFrame,
		TAG_SpawnTestTargetId, TAG_SpawnTestLastOptimize, TAG_SpawnTestLastMove, TAG_SpawnTestCountCorridor,
		TAG_SpawnTestNeedReplan, TAG_SpawnTestCountWaypoints, TAG_SpawnTestId
	};
}

void SetSpawnConfig(FFluxPrimeCrowdsSpawnerModule& Module, const FSpawnTestTags& Tags)
{
	auto set = [](FFluxPrimeDataConfig& Config, FGameplayTag Tag, UScriptStruct* Type)
	{
		Config.EntityDataTag = Tag;
		Config.ExpectedStructType = Type;
	};
	set(Module.DataTagConfig.EntityDataLocationConfig, Tags.Location, TBaseStructure<FVector>::Get());
	set(Module.DataTagConfig.EntityDataRotationConfig, Tags.Rotation, TBaseStructure<FRotator>::Get());
	set(Module.DataTagConfig.EntityDataCurrentWaypointLocationConfig, Tags.Waypoint, TBaseStructure<FVector>::Get());
	set(Module.DataTagConfig.EntityDataHealthConfig, Tags.Health, FFluxPrimeWrapperInt16::StaticStruct());
	set(Module.DataTagConfig.EntityDataStateConfig, Tags.State, FFluxPrimeWrapperInt8::StaticStruct());
	set(Module.DataTagConfig.EntityDataMaxSpeedConfig, Tags.MaxSpeed, FFluxPrimeWrapperFloat::StaticStruct());
	set(Module.DataTagConfig.EntityDataConditionConfig, Tags.Condition, FFluxPrimeWrapperBool::StaticStruct());
	set(Module.DataTagConfig.EntityDataRequestBackToPoolConfig, Tags.RequestPool, FFluxPrimeWrapperBool::StaticStruct());
	set(Module.DataTagConfig.EntityDataRequestAbilityConfig, Tags.RequestAbility, FFluxPrimeWrapperBool::StaticStruct());
	set(Module.DataTagConfig.EntityDataRequestAnimationNotifyConfig, Tags.RequestNotify, FFluxPrimeWrapperInt32::StaticStruct());
	set(Module.DataTagConfig.EntityDataStartTimeAnimationConfig, Tags.StartTime, FFluxPrimeWrapperFloat::StaticStruct());
	set(Module.DataTagConfig.EntityDataPreviousAnimationFrameConfig, Tags.PreviousFrame, FFluxPrimeWrapperFloat::StaticStruct());
	set(Module.DataTagConfig.EntityDataTargetIdConfig, Tags.TargetId, FFluxPrimeWrapperInt16::StaticStruct());
	set(Module.DataTagConfig.EntityDataLastOptimizeTimeConfig, Tags.LastOptimize, FFluxPrimeWrapperFloat::StaticStruct());
	set(Module.DataTagConfig.EntityDataLastMoveTargetTimeConfig, Tags.LastMove, FFluxPrimeWrapperFloat::StaticStruct());
	set(Module.DataTagConfig.EntityDataCountCorridorConfig, Tags.CountCorridor, FFluxPrimeWrapperUint8::StaticStruct());
	set(Module.DataTagConfig.EntityDataRequestNeedReplanConfig, Tags.NeedReplan, FFluxPrimeWrapperBool::StaticStruct());
	set(Module.DataTagConfig.EntityDataCountWaypointsConfig, Tags.CountWaypoints, FFluxPrimeWrapperUint8::StaticStruct());
	set(Module.DataTagConfig.EntityDataIdConfig, Tags.Id, FFluxPrimeWrapperInt16::StaticStruct());
}

template<typename T>
void AddSpawnBuffer(FFluxPrimeArchetypeDataStore& Store, FGameplayTag Tag, int32 Count)
{
	Store.AddBuffer(Tag, T::StaticStruct(), sizeof(T), Count);
}

void AddVectorBuffer(FFluxPrimeArchetypeDataStore& Store, FGameplayTag Tag, int32 Count)
{
	Store.AddBuffer(Tag, TBaseStructure<FVector>::Get(), sizeof(FVector), Count);
}

void AddRotatorBuffer(FFluxPrimeArchetypeDataStore& Store, FGameplayTag Tag, int32 Count)
{
	Store.AddBuffer(Tag, TBaseStructure<FRotator>::Get(), sizeof(FRotator), Count);
}

void FillSpawnStore(FFluxPrimeArchetypeDataStore& Store, const FSpawnTestTags& Tags, int32 Count)
{
	Store.SetTotalEntityCount(Count);
	Store.SetActiveEntityCount(0);

	AddVectorBuffer(Store, Tags.Location, Count);
	AddRotatorBuffer(Store, Tags.Rotation, Count);
	AddVectorBuffer(Store, Tags.Waypoint, Count);
	AddSpawnBuffer<FFluxPrimeWrapperInt16>(Store, Tags.Health, Count);
	AddSpawnBuffer<FFluxPrimeWrapperInt8>(Store, Tags.State, Count);
	AddSpawnBuffer<FFluxPrimeWrapperFloat>(Store, Tags.MaxSpeed, Count);
	AddSpawnBuffer<FFluxPrimeWrapperBool>(Store, Tags.Condition, Count);
	AddSpawnBuffer<FFluxPrimeWrapperBool>(Store, Tags.RequestPool, Count);
	AddSpawnBuffer<FFluxPrimeWrapperBool>(Store, Tags.RequestAbility, Count);
	AddSpawnBuffer<FFluxPrimeWrapperInt32>(Store, Tags.RequestNotify, Count);
	AddSpawnBuffer<FFluxPrimeWrapperFloat>(Store, Tags.StartTime, Count);
	AddSpawnBuffer<FFluxPrimeWrapperFloat>(Store, Tags.PreviousFrame, Count);
	AddSpawnBuffer<FFluxPrimeWrapperInt16>(Store, Tags.TargetId, Count);
	AddSpawnBuffer<FFluxPrimeWrapperFloat>(Store, Tags.LastOptimize, Count);
	AddSpawnBuffer<FFluxPrimeWrapperFloat>(Store, Tags.LastMove, Count);
	AddSpawnBuffer<FFluxPrimeWrapperUint8>(Store, Tags.CountCorridor, Count);
	AddSpawnBuffer<FFluxPrimeWrapperBool>(Store, Tags.NeedReplan, Count);
	AddSpawnBuffer<FFluxPrimeWrapperUint8>(Store, Tags.CountWaypoints, Count);
	AddSpawnBuffer<FFluxPrimeWrapperInt16>(Store, Tags.Id, Count);
}

FFluxPrimeCrowdsSpawnerComponentContext MakeContext(UFluxPrimeCrowdsIdentity* Identity,
	TMap<FName, int8>& Types, TArray<FFluxPrimeArchetypeDataStore>& Stores)
{
	FFluxPrimeCrowdsSpawnerComponentContext Context;
	Context.getStateID = [](FGameplayTag) { return 3; };
	Context.crowdsTypes = &Types;
	Context.identity = Identity;
	Context.location = FVector(10.0f, 20.0f, 30.0f);
	Context.rotation = FRotator(0.0f, 45.0f, 0.0f);
	Context.newState = TAG_SpawnTestState;
	Context.dataStores = &Stores;
	return Context;
}

FFluxPrimeAnimationRowConfig MakeSpawnPlaybackConfig()
{
	FFluxPrimeAnimationRowConfig Playback;
	Playback.ActiveClipIndex.EntityDataTag = TAG_SpawnTestClip;
	Playback.RestartSerial.EntityDataTag = TAG_SpawnTestSerial;
	Playback.Cycle.EntityDataTag = TAG_SpawnTestCycle;
	Playback.PendingSample.EntityDataTag = TAG_SpawnTestPending;
	return Playback;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeSpawnerPlaybackReuseTest, "FluxPrime.High.SpawnerPlaybackReuse",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeSpawnerPlaybackReuseTest::RunTest(const FString& Parameters)
{
	const auto Tags = MakeTagSet();
	auto* Identity = NewObject<UFluxPrimeCrowdsIdentity>();
	Identity->Identity = TEXT("PlaybackReuse");
	TMap<FName, int8> Types;
	Types.Add(Identity->Identity, 0);
	FFluxPrimeCrowdsSpawnerModule Module;
	SetSpawnConfig(Module, Tags);
	Module.DataTagConfig.PlaybackRows.Add(MakeSpawnPlaybackConfig());

	FluxPrimeAnimationNotifyCompile::FCompiledAnimationTable Compiled;
	Compiled.Table.GlobalStateCount = 4;
	Compiled.Table.StateClipRanges.SetNum(4);
	Compiled.Table.StateClipRanges[3].Start = 1;
	Compiled.Table.StateClipRanges[3].Count = 2;
	Compiled.Table.FlatClips.SetNum(3);

	for (const bool Authority : { true, false })
	{
		TArray<FFluxPrimeArchetypeDataStore> Stores;
		auto& Store = Stores.AddDefaulted_GetRef();
		FillSpawnStore(Store, Tags, 2);
		AddSpawnBuffer<FFluxPrimeWrapperInt32>(Store, TAG_SpawnTestClip, 2);
		AddSpawnBuffer<FFluxPrimeWrapperUint32>(Store, TAG_SpawnTestSerial, 2);
		AddSpawnBuffer<FFluxPrimeWrapperUint32>(Store, TAG_SpawnTestCycle, 2);
		AddSpawnBuffer<FFluxPrimePendingAnimationSample>(Store, TAG_SpawnTestPending, 2);
		Module.Initialized(Stores, Authority);
		if (!TestTrue(TEXT("Complete playback bindings initialize"), Module.IsAllDataValid)) return false;
		const auto Context = MakeContext(Identity, Types, Stores);
		auto Spawn = [&]()
		{
			if (Authority) TestTrue(TEXT("Local spawn accepted"), Module.SpawnCrowd(Context));
			else Module.SpawnNetCrowd(Context);
		};
		Spawn();
		Spawn();
		if (!TestEqual(TEXT("Both rows active before reuse"), Store.GetActiveEntityCount(), 2)) return false;

		auto Buffer = [&Store](FGameplayTag Tag) { return Store.GetRawBufferData(Store.GetDataID(Tag)); };
		auto* Clips = reinterpret_cast<FFluxPrimeWrapperInt32*>(Buffer(TAG_SpawnTestClip));
		auto& Serial = reinterpret_cast<FFluxPrimeWrapperUint32*>(Buffer(TAG_SpawnTestSerial))[1].ValueUint32;
		auto& Cycle = reinterpret_cast<FFluxPrimeWrapperUint32*>(Buffer(TAG_SpawnTestCycle))[1].ValueUint32;
		auto& Pending = reinterpret_cast<FFluxPrimePendingAnimationSample*>(Buffer(TAG_SpawnTestPending))[1];
		auto& Start = reinterpret_cast<FFluxPrimeWrapperFloat*>(Buffer(Tags.StartTime))[1].ValueFloat;
		auto& Cursor = reinterpret_cast<FFluxPrimeWrapperFloat*>(Buffer(Tags.PreviousFrame))[1].ValueFloat;
		auto& Request = reinterpret_cast<FFluxPrimeWrapperInt32*>(Buffer(Tags.RequestNotify))[1].ValueInt32;
		const auto& State = reinterpret_cast<FFluxPrimeWrapperInt8*>(Buffer(Tags.State))[1].ValueInt8;
		TestEqual(TEXT("First spawn enters state 3"), State, int8(3));
		Clips[0].ValueInt32 = 2;
		Clips[1].ValueInt32 = 1;
		Serial = 42;
		Cycle = 7;
		Pending.ClipIndex = 2;
		Pending.RestartSerial = 43;
		Pending.LocalStartSeconds = 11.f;
		Start = 9.f;
		Cursor = 17.f;
		Request = 6;
		Store.SetActiveEntityCount(1);
		Spawn();

		TestEqual(TEXT("Recycled tail published"), Store.GetActiveEntityCount(), 2);
		TestEqual(TEXT("Same state on reuse"), State, int8(3));
		TestEqual(TEXT("Survivor clip unchanged"), Clips[0].ValueInt32, 2);
		TestEqual(TEXT("Fresh selection required even for equal states"), Clips[1].ValueInt32, INDEX_NONE);
		TestEqual(TEXT("No old restart"), Serial, 0u);
		TestEqual(TEXT("No old cycle"), Cycle, 0u);
		TestEqual(TEXT("No pending clip"), Pending.ClipIndex, INDEX_NONE);
		TestEqual(TEXT("No pending restart"), Pending.RestartSerial, 0u);
		TestEqual(TEXT("No pending phase"), Pending.LocalStartSeconds, 0.f);
		TestEqual(TEXT("No old start time"), Start, 0.f);
		TestEqual(TEXT("First sample suppressed"), Cursor, -1.f);
		TestEqual(TEXT("No inherited notify"), Request, INDEX_NONE);

		// Exercise the selector at the handoff. A fresh draw may pick the same clip.
		if (Clips[1].ValueInt32 == INDEX_NONE)
		{
			const int32 Selected = FluxPrimeAnimationNotifyCompile::SelectClip(Compiled, 7, 0, 1, State, Serial);
			TestTrue(TEXT("Fresh draw belongs to the spawn state"), Selected == 1 || Selected == 2);
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeSpawnerPlaybackBindingTest, "FluxPrime.High.SpawnerPlaybackBindings",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeSpawnerPlaybackBindingTest::RunTest(const FString& Parameters)
{
	const auto Tags = MakeTagSet();
	TArray<FFluxPrimeArchetypeDataStore> Stores;
	auto& Store = Stores.AddDefaulted_GetRef();
	FillSpawnStore(Store, Tags, 2);
	auto* Identity = NewObject<UFluxPrimeCrowdsIdentity>();
	Identity->Identity = TEXT("PlaybackBindings");
	auto* Animation = NewObject<UFluxPrimeAnimationData>();
	Animation->DataAnimations.AddDefaulted_GetRef().Variants.SetNum(2);
	Identity->AnimationData = Animation;
	TMap<FName, int8> Types;
	Types.Add(Identity->Identity, 0);
	const auto Context = MakeContext(Identity, Types, Stores);
	FFluxPrimeCrowdsSpawnerModule Module;
	SetSpawnConfig(Module, Tags);
	auto& Rows = Module.DataTagConfig.PlaybackRows;
	auto& Request = reinterpret_cast<FFluxPrimeWrapperInt32*>(Store.GetRawBufferData(Store.GetDataID(Tags.RequestNotify)))[0].ValueInt32;
	Request = 99;
	auto Reject = [&](const TCHAR* Error, bool Authority)
	{
		AddExpectedError(Error, EAutomationExpectedErrorFlags::Contains, 1);
		Module.Initialized(Stores, Authority);
		if (Authority) TestFalse(TEXT("Invalid local spawn rejected"), Module.SpawnCrowd(Context));
		else Module.SpawnNetCrowd(Context);
		TestFalse(TEXT("Invalid playback disables spawner"), Module.IsAllDataValid);
		TestEqual(TEXT("No row published"), Store.GetActiveEntityCount(), 0);
		TestEqual(TEXT("No partial reset"), Request, 99);
	};

	Reject(TEXT("requires playback reset bindings"), true);
	Animation->DataAnimations[0].Variants.SetNum(1);
	Module.Initialized(Stores);
	TestTrue(TEXT("Legacy single clip recovers after failed binding"), Module.SpawnCrowd(Context));
	TestEqual(TEXT("Legacy spawn also clears the request"), Request, INDEX_NONE);
	Store.SetActiveEntityCount(0);
	Request = 99;
	Animation->DataAnimations[0].Variants.SetNum(2);

	Rows.Add(MakeSpawnPlaybackConfig());
	Rows[0].Cycle.EntityDataTag = {};
	Reject(TEXT("requires complete, distinct playback bindings"), false);
	Rows[0] = MakeSpawnPlaybackConfig();
	Rows[0].ActiveClipIndex.ExpectedStructType = FFluxPrimeWrapperFloat::StaticStruct();
	Reject(TEXT("requires complete, distinct playback bindings"), true);
	Rows[0] = MakeSpawnPlaybackConfig();
	AddSpawnBuffer<FFluxPrimeWrapperInt32>(Store, TAG_SpawnTestClip, 2);
	AddSpawnBuffer<FFluxPrimeWrapperUint32>(Store, TAG_SpawnTestSerial, 2);
	AddSpawnBuffer<FFluxPrimeWrapperUint32>(Store, TAG_SpawnTestCycle, 2);
	Reject(TEXT("cannot bind tag"), false);
	AddSpawnBuffer<FFluxPrimePendingAnimationSample>(Store, TAG_SpawnTestPending, 1);
	Reject(TEXT("has 1 rows, expected pool size 2"), true);
	Rows.Add(MakeSpawnPlaybackConfig());
	Reject(TEXT("at most one playback binding set"), false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeSpawnerValidationTest, "FluxPrime.High.SpawnerValidation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeSpawnerValidationTest::RunTest(const FString& Parameters)
{
	const FSpawnTestTags tags = MakeTagSet();
	UObject* outer = GetTransientPackage();

	UFluxPrimeCrowdsIdentity* identity = NewObject<UFluxPrimeCrowdsIdentity>(outer);
	identity->Identity = TEXT("SpawnTest");
	identity->Speed = 100;
	identity->Health = 50;

	TArray<FFluxPrimeArchetypeDataStore> stores;
	stores.SetNum(1);
	FillSpawnStore(stores[0], tags, 2);

	FFluxPrimeCrowdsSpawnerModule module;
	SetSpawnConfig(module, tags);
	module.Initialized(stores);

	TMap<FName, int8> types;
	types.Add(identity->Identity, 0);

	FFluxPrimeCrowdsSpawnerComponentContext context = MakeContext(identity, types, stores);

	TestTrue(TEXT("World-free authoritative spawn reports success"), module.SpawnCrowd(context));
	TestEqual(TEXT("Authoritative spawn activates one row"), stores[0].GetActiveEntityCount(), 1);
	auto* location = reinterpret_cast<FVector*>(stores[0].GetRawBufferData(stores[0].GetDataID(tags.Location)));
	auto* health = reinterpret_cast<FFluxPrimeWrapperInt16*>(stores[0].GetRawBufferData(stores[0].GetDataID(tags.Health)));
	auto* speed = reinterpret_cast<FFluxPrimeWrapperFloat*>(stores[0].GetRawBufferData(stores[0].GetDataID(tags.MaxSpeed)));
	auto* condition = reinterpret_cast<FFluxPrimeWrapperBool*>(stores[0].GetRawBufferData(stores[0].GetDataID(tags.Condition)));
	auto* needReplan = reinterpret_cast<FFluxPrimeWrapperBool*>(stores[0].GetRawBufferData(stores[0].GetDataID(tags.NeedReplan)));
	TestTrue(TEXT("Spawn writes the location"), location[0].Equals(context.location));
	TestEqual(TEXT("Spawn writes the identity health"), health[0].ValueInt16, static_cast<int16>(50));
	TestTrue(TEXT("Spawn speed stays within the configured jitter"),
		speed[0].ValueFloat >= 50.0f && speed[0].ValueFloat <= 150.0f);
	TestTrue(TEXT("Spawn marks the entity condition alive"), condition[0].ValueBool);
	TestTrue(TEXT("Spawn requests a navigation replan"), needReplan[0].ValueBool);

	TestTrue(TEXT("World-free replicated spawn reports success"), module.SpawnNetCrowd(context));
	TestEqual(TEXT("Replicated spawn activates the next row"), stores[0].GetActiveEntityCount(), 2);

	AddExpectedError(TEXT("pool is full"), EAutomationExpectedErrorFlags::Contains, 2);
	TestFalse(TEXT("World-free authoritative spawn reports a full pool"), module.SpawnCrowd(context));
	TestFalse(TEXT("World-free replicated spawn reports a full pool"), module.SpawnNetCrowd(context));
	TestEqual(TEXT("Spawn beyond the pool is rejected"), stores[0].GetActiveEntityCount(), 2);

	FFluxPrimeCrowdsSpawnerComponentContext nullIdentity = MakeContext(nullptr, types, stores);
	AddExpectedError(TEXT("the spawn request has no identity"), EAutomationExpectedErrorFlags::Contains, 2);
	TestFalse(TEXT("Authoritative spawn reports a missing identity"), module.SpawnCrowd(nullIdentity));
	TestFalse(TEXT("Replicated spawn reports a missing identity"), module.SpawnNetCrowd(nullIdentity));
	TestEqual(TEXT("Null identity does not activate a row"), stores[0].GetActiveEntityCount(), 2);

	FFluxPrimeCrowdsSpawnerModule missingTagModule;
	const FSpawnTestTags missingTags = MakeTagSet();
	SetSpawnConfig(missingTagModule, missingTags);

	TArray<FFluxPrimeArchetypeDataStore> missingStores;
	missingStores.SetNum(1);
	missingStores[0].SetTotalEntityCount(2);
	missingStores[0].SetActiveEntityCount(0);
	AddExpectedError(TEXT("owning module"), EAutomationExpectedErrorFlags::Contains, 1);
	missingTagModule.Initialized(missingStores);

	FFluxPrimeCrowdsSpawnerComponentContext missingContext = MakeContext(identity, types, missingStores);
	missingTagModule.SpawnCrowd(missingContext);
	TestEqual(TEXT("Missing tag rejects the spawn before writing"), missingStores[0].GetActiveEntityCount(), 0);

	module.DataTagConfig.EntityDataLocationConfig.ExpectedStructType = FFluxPrimeWrapperInt8::StaticStruct();
	AddExpectedError(TEXT("owning module"), EAutomationExpectedErrorFlags::Contains, 1);
	module.Initialized(stores);
	stores[0].SetActiveEntityCount(0);
	const FVector sentinel(777, 888, 999);
	location[0] = sentinel;
	module.SpawnCrowd(context);
	TestFalse(TEXT("Wrong buffer type invalidates spawner"), module.IsAllDataValid);
	TestTrue(TEXT("Invalid spawner does not write"), location[0].Equals(sentinel));
	TestEqual(TEXT("Invalid spawner does not activate"), stores[0].GetActiveEntityCount(), 0);
	SetSpawnConfig(module, tags);
	module.Initialized(stores);
	module.Initialized(stores);
	TestTrue(TEXT("Reinitialization recovers validity"), module.IsAllDataValid);
	module.SpawnCrowd(context);
	TestEqual(TEXT("Reinitialized spawner uses current indices"), stores[0].GetActiveEntityCount(), 1);

	stores[0].SetActiveEntityCount(0);
	FFluxPrimeCrowdsSpawnerComponentContext invalidState = context;
	invalidState.getStateID = [](FGameplayTag) { return static_cast<int32>(INDEX_NONE); };
	AddExpectedError(TEXT("does not resolve to a valid global state id"), EAutomationExpectedErrorFlags::Contains, 1);
	module.SpawnCrowd(invalidState);
	TestEqual(TEXT("Invalid spawn state is rejected before writing"), stores[0].GetActiveEntityCount(), 0);

	// A client has only the shared spawn buffers, not health/navigation buffers.
	TArray<FFluxPrimeArchetypeDataStore> clientStores;
	clientStores.SetNum(1);
	auto& client = clientStores[0];
	client.SetTotalEntityCount(1);
	AddVectorBuffer(client, tags.Location, 1);
	AddRotatorBuffer(client, tags.Rotation, 1);
	AddVectorBuffer(client, tags.Waypoint, 1);
	AddSpawnBuffer<FFluxPrimeWrapperInt8>(client, tags.State, 1);
	AddSpawnBuffer<FFluxPrimeWrapperBool>(client, tags.Condition, 1);
	AddSpawnBuffer<FFluxPrimeWrapperBool>(client, tags.RequestPool, 1);
	AddSpawnBuffer<FFluxPrimeWrapperBool>(client, tags.RequestAbility, 1);
	AddSpawnBuffer<FFluxPrimeWrapperInt32>(client, tags.RequestNotify, 1);
	AddSpawnBuffer<FFluxPrimeWrapperFloat>(client, tags.StartTime, 1);
	AddSpawnBuffer<FFluxPrimeWrapperFloat>(client, tags.PreviousFrame, 1);
	AddSpawnBuffer<FFluxPrimeWrapperInt16>(client, tags.Id, 1);
	module.Initialized(clientStores, false);
	TestTrue(TEXT("Client does not require server-only buffers"), module.IsAllDataValid);
	auto clientContext = MakeContext(identity, types, clientStores);
	module.SpawnCrowd(clientContext);
	TestEqual(TEXT("Client initialization disallows authoritative spawn"), client.GetActiveEntityCount(), 0);
	TestTrue(TEXT("Replicated spawn reports success with client-only buffers"), module.SpawnNetCrowd(clientContext));
	TestEqual(TEXT("Client replicated spawn succeeds"), client.GetActiveEntityCount(), 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeCrowdsSpawnVFXActivationTest, "FluxPrime.Crowds.SpawnVFX.Activation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeCrowdsSpawnVFXActivationTest::RunTest(const FString& Parameters)
{
#if WITH_EDITOR
	const auto Tags = MakeTagSet();
	const FVector Point(10.25, 20.5, 30.75);
	const FVector SecondPoint(40, 50, 60);
	const FVector Offset(0, 0, 12.5);
	for (const ENetMode Mode : { NM_Standalone, NM_ListenServer, NM_DedicatedServer, NM_Client })
	{
		UWorld* World = UWorld::CreateWorld(EWorldType::PIE, false);
		if (!TestNotNull(TEXT("Spawn VFX test world"), World)) return false;
		GEngine->CreateNewWorldContext(EWorldType::PIE).SetCurrentWorld(World);
		TArray<FInstancedStruct> Modules;
		ON_SCOPE_EXIT
		{
			World->DestroyWorld(false);
			GEngine->DestroyWorldContext(World);
		};
		World->SetPlayInEditorInitialNetMode(Mode);
		TestEqual(TEXT("World reports the requested net mode"), World->GetNetMode(), Mode);
		auto* Controller = World->SpawnActor<AFluxPrimeCrowdsController>();
		if (!TestNotNull(TEXT("Crowd controller"), Controller)) return false;
		if (Mode == NM_Client) Controller->SetRole(ROLE_SimulatedProxy);
		TestEqual(TEXT("Only the server and standalone own authority"), Controller->HasAuthority(), Mode != NM_Client);

		auto* Manager = Controller->GetCrowdsManager();
		Manager->RegisterAllComponentTickFunctions(true);
		Manager->BeginPlay();
		auto* VFX = World->GetSubsystem<UFluxPrimeCrowdsVFXSubsystem>();
		if (!TestNotNull(TEXT("World VFX subsystem"), VFX)) return false;
		VFX->SpawnRenderingOverride = true;
		auto* Asset = NewObject<UNiagaraDataChannelAsset>();
		auto* Channel = NewObject<UNiagaraDataChannel_Global>(Asset);
		FindFieldChecked<FObjectPropertyBase>(Asset->GetClass(), TEXT("DataChannel"))
			->SetObjectPropertyValue_InContainer(Asset, Channel);
		auto& Variables = *FindFieldChecked<FArrayProperty>(UNiagaraDataChannel::StaticClass(), TEXT("ChannelVariables"))
			->ContainerPtrToValuePtr<TArray<FNiagaraDataChannelVariable>>(Channel);
		auto& Variable = Variables.AddDefaulted_GetRef();
		Variable.SetName(TEXT("Position"));
		Variable.SetType(FNiagaraTypeDefinition::GetPositionDef());
		Channel->GetLayoutInfo();

		TestNull(TEXT("Spawn system defaults to null"), Manager->SpawnVFXSystem.Get());
		TestNull(TEXT("Spawn channel defaults to null"), Manager->SpawnVFXDataChannel.Get());
		TestEqual(TEXT("Default height offset"), Manager->SpawnVFXHeightOffset, 0.f);
		TestEqual(TEXT("Default world tick cap"), Manager->MaxSpawnVFXPerTick, 256);
		Manager->SpawnVFXSystem = NewObject<UNiagaraSystem>();
		Manager->SpawnVFXDataChannel = Asset;
		Manager->SpawnVFXHeightOffset = static_cast<float>(Offset.Z);

		Manager->ModuleFragments = &Modules;
		Manager->EntityCatalogIdentity = NewObject<UFluxPrimeEntityCatalogConfiguration>();
		Modules.Add(FInstancedStruct::Make(FFluxPrimeCrowdsDataModule{}));
		Modules.Add(FInstancedStruct::Make(FFluxPrimeCrowdsSystemsModule{}));
		Modules.Add(FInstancedStruct::Make(FFluxPrimeCrowdsSpawnerModule{}));
		auto& Systems = Modules[1].GetMutable<FFluxPrimeCrowdsSystemsModule>();
		FindFieldChecked<FObjectPropertyBase>(Systems.StaticStruct(), TEXT("SystemsConfiguration"))
			->SetObjectPropertyValue_InContainer(&Systems, NewObject<UFluxPrimeSystemsConfiguration>());
		auto& Spawner = Modules[2].GetMutable<FFluxPrimeCrowdsSpawnerModule>();
		SetSpawnConfig(Spawner, Tags);
		Manager->Initialize();
		if (!TestTrue(TEXT("Manager initialized the modules before pre-warming"), Manager->bModulesInitialized)) return false;
		const auto* Entry = VFX->FindListenerEntry(Asset);
		if (!TestEqual(TEXT("Manager pre-warms in each render-capable net mode"), Entry != nullptr,
			Mode != NM_DedicatedServer)) return false;
		TestEqual(TEXT("Manager pre-warm attempts zero NDC writes"), VFX->SpawnWriteAttempts, uint64(0));

		auto* Identity = NewObject<UFluxPrimeCrowdsIdentity>();
		Identity->Identity = TEXT("SpawnVFXTest");
		Manager->CrowdsTypes.Add(Identity->Identity, 0);
		Manager->RegisterStateID(TAG_SpawnTestState);
		auto& Store = Manager->DataStores.AddDefaulted_GetRef();
		FillSpawnStore(Store, Tags, 2);
		Spawner.Initialized(Manager->DataStores, Mode != NM_Client);

		FFluxPrimeCrowdsSpawnActionPayload Inbound;
		Inbound.Identity = Identity;
		Inbound.NewState = TAG_SpawnTestState;
		Inbound.Locations = { FVector_NetQuantize10(Point), FVector_NetQuantize10(SecondPoint), FVector_NetQuantize10(FVector::ZeroVector) };
		if (Mode == NM_Client)
		{
			AddExpectedError(TEXT("pool is full"), EAutomationExpectedErrorFlags::Contains, 1);
			Manager->OnNetPayload(FInstancedStruct::Make(Inbound));
		}
		else
		{
			int32 BroadcastCount = 0;
			Manager->OutboundPayload.BindLambda([this, &BroadcastCount](const FInstancedStruct& Payload)
			{
				const auto* Spawn = Payload.GetPtr<FFluxPrimeCrowdsSpawnActionPayload>();
				if (TestNotNull(TEXT("Authority dispatches a spawn action"), Spawn)) BroadcastCount += Spawn->Locations.Num();
			});
			FFluxPrimeCrowdsSpawnPayload Request;
			Request.Identity = Identity;
			Request.NewState = TAG_SpawnTestState;
			Request.Location = Point;
			Request.TotalEntityToSpawn = 1;
			Manager->RequestAction(FInstancedStruct::Make(Request));
			if (Mode == NM_ListenServer)
			{
				Manager->OnNetPayload(FInstancedStruct::Make(Inbound));
				TestEqual(TEXT("A listen host ignores inbound spawn actions"), Store.GetActiveEntityCount(), 1);
				TestEqual(TEXT("The listen host queued only its own activation"), Entry->PendingSpawnPositions.Num(), 1);
			}
			Request.Location = SecondPoint;
			Manager->RequestAction(FInstancedStruct::Make(Request));
			Manager->OutboundPayload.Unbind();
			TestEqual(TEXT("Authority dispatches both actual activations"), BroadcastCount, 2);
		}
		TestEqual(TEXT("The pool contains both actual activations"), Store.GetActiveEntityCount(), 2);
		if (Entry)
		{
			if (!TestEqual(TEXT("Two activations queued by value"), Entry->PendingSpawnPositions.Num(), 2)) return false;
			TestEqual(TEXT("First activation is captured at its Z plus the authored offset"), Entry->PendingSpawnPositions[0], Point + Offset);
			TestEqual(TEXT("Second activation is captured at its Z plus the authored offset"), Entry->PendingSpawnPositions[1], SecondPoint + Offset);
			Store.SwapManualBuffer(0, 1);
			Store.SetActiveEntityCount(1);
			if (Mode == NM_Standalone)
			{
				Manager->SpawnVFXDataChannel = nullptr;
				FFluxPrimeCrowdsSpawnPayload Reuse;
				Reuse.Identity = Identity;
				Reuse.NewState = TAG_SpawnTestState;
				Reuse.TotalEntityToSpawn = 1;
				Manager->RequestAction(FInstancedStruct::Make(Reuse));
				Manager->SpawnVFXDataChannel = Asset;
				TestEqual(TEXT("Missing VFX asset still allows gameplay activation"), Store.GetActiveEntityCount(), 2);
			}
			else
			{
				const auto Reuse = MakeContext(Identity, Manager->CrowdsTypes, Manager->DataStores);
				TestTrue(TEXT("Spawner can reuse a compacted row"), Spawner.SpawnNetCrowd(Reuse));
			}
			TestEqual(TEXT("The swap and row reuse add no cosmetic records"), Entry->PendingSpawnPositions.Num(), 2);
			TestEqual(TEXT("The swap and row reuse preserve the first pending position"), Entry->PendingSpawnPositions[0], Point + Offset);
			TestEqual(TEXT("The swap and row reuse preserve the second pending position"), Entry->PendingSpawnPositions[1], SecondPoint + Offset);
		}
		else
		{
			TestEqual(TEXT("Dedicated server keeps zero spawn listeners"), VFX->GetListenerCount(), 0);
		}
		Manager->EndPlay(EEndPlayReason::Destroyed);
		if (Entry) TestTrue(TEXT("Manager EndPlay clears pending spawn effects"), Entry->PendingSpawnPositions.IsEmpty());
		VFX->OnWorldPreActorTick(World, LEVELTICK_All, 0.016f);
		TestEqual(TEXT("Manager EndPlay leaves zero writes to flush"), VFX->SpawnWriteAttempts, uint64(0));
		Manager->ModuleFragments = nullptr;
	}
#endif
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeCrowdsDeathEventsTest, "FluxPrime.Crowds.DeathEvents",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeCrowdsDeathEventsTest::RunTest(const FString& Parameters)
{
#if WITH_EDITOR
	UWorld* World = UWorld::CreateWorld(EWorldType::PIE, false);
	UWorld* OtherWorld = UWorld::CreateWorld(EWorldType::PIE, false);
	if (!TestNotNull(TEXT("World"), World) || !TestNotNull(TEXT("Other PIE world"), OtherWorld)) return false;
	GEngine->CreateNewWorldContext(EWorldType::PIE).SetCurrentWorld(World);
	GEngine->CreateNewWorldContext(EWorldType::PIE).SetCurrentWorld(OtherWorld);
	ON_SCOPE_EXIT
	{
		if (OtherWorld)
		{
			OtherWorld->DestroyWorld(false);
			GEngine->DestroyWorldContext(OtherWorld);
		}
		World->DestroyWorld(false);
		GEngine->DestroyWorldContext(World);
	};
	World->SetPlayInEditorInitialNetMode(NM_Standalone);
	OtherWorld->SetPlayInEditorInitialNetMode(NM_ListenServer);
	auto* Subsystem = World->GetSubsystem<UFluxPrimeCrowdsWorldSubsystem>();
	auto* Controller = World->SpawnActor<AFluxPrimeCrowdsController>();
	if (!TestNotNull(TEXT("Subsystem"), Subsystem) || !TestNotNull(TEXT("Controller"), Controller)) return false;
	auto* Manager = Controller->GetCrowdsManager();
	Manager->RegisterAllComponentTickFunctions(true);
	Manager->BeginPlay();

	const FSpawnTestTags Tags = MakeTagSet();
	const FFluxPrimeDataConfig CellConfig{TAG_SpawnTestVelocity, FFluxPrimeWrapperInt32::StaticStruct()};
	const FFluxPrimeDataConfig DamageConfig{TAG_SpawnTestDamage, FFluxPrimeWrapperInt16::StaticStruct()};
	FFluxPrimeCrowdsSpawnerModule Spawner;
	SetSpawnConfig(Spawner, Tags);
	Spawner.DataTagConfig.EntityDataDamageTakenConfig = DamageConfig;
	auto& Stores = Manager->DataStores;
	Stores.SetNum(2);
	for (int32 Index = 0; Index < Stores.Num(); ++Index)
	{
		auto* Identity = NewObject<UFluxPrimeCrowdsIdentity>(Manager);
		Identity->Identity = Index == 0 ? TEXT("Swarmer") : TEXT("Ranged");
		Identity->Health = 100;
		Identity->Speed = 100;
		Manager->CrowdsTypes.Add(Identity->Identity, static_cast<int8>(Index));
		Manager->ResolvedCrowdIdentities.Add(Identity);
		FillSpawnStore(Stores[Index], Tags, 2);
		AddSpawnBuffer<FFluxPrimeWrapperInt32>(Stores[Index], CellConfig.EntityDataTag, 2);
		AddSpawnBuffer<FFluxPrimeWrapperInt16>(Stores[Index], DamageConfig.EntityDataTag, 2);
	}
	Spawner.Initialized(Stores, true);
	const auto Spawn = [&](int32 Archetype, const FVector& Point)
	{
		auto Context = MakeContext(Manager->ResolvedCrowdIdentities[Archetype], Manager->CrowdsTypes, Stores);
		Context.location = Point;
		return TestTrue(TEXT("Spawner activates row"), Spawner.SpawnCrowd(Context));
	};
	const FVector First(100, 125, 30);
	const FVector Survivor(100, 350, 45);
	const FVector Reused(100, 550, 55);
	const FVector Origin = FVector::ZeroVector;
	if (!Spawn(0, First) || !Spawn(0, Survivor) || !Spawn(1, Origin)) return false;

	FFluxPrimeRaycastSystem Raycast;
	Raycast.DataTagConfig.EntityDataLocationConfig = Spawner.DataTagConfig.EntityDataLocationConfig;
	Raycast.DataTagConfig.EntityDataConditionAliveConfig = Spawner.DataTagConfig.EntityDataConditionConfig;
	auto* GridConfig = FindFProperty<FStructProperty>(FFluxPrimeSpatialGridSystem::StaticStruct(), TEXT("DataTagConfig"))
		->ContainerPtrToValuePtr<FSpatialGridSystemDataTagConfig>(&Raycast.SpatialGridSystems);
	GridConfig->EntityDataLocationConfig.EntityDataTag = Tags.Location;
	GridConfig->EntityDataLocationConfig.ExpectedStructType = TBaseStructure<FVector>::Get();
	GridConfig->EntityDataCellIdConfig.EntityDataTag = CellConfig.EntityDataTag;
	GridConfig->EntityDataCellIdConfig.ExpectedStructType = CellConfig.ExpectedStructType;

	FFluxPrimeHealthSystem Health;
	Health.DataTagConfig.EntityDataHealthConfig = Spawner.DataTagConfig.EntityDataHealthConfig;
	Health.DataTagConfig.EntityDataConditionAliveConfig = Spawner.DataTagConfig.EntityDataConditionConfig;
	Health.DataTagConfig.EntityDataDamageTakenConfig = DamageConfig;
	FFluxPrimeCrowdsKillEventSystem KillEvent;
	auto* KillConfig = FindFProperty<FStructProperty>(KillEvent.StaticStruct(), TEXT("DataTagConfig"))
		->ContainerPtrToValuePtr<FFluxPrimeCrowdsKillEventSystemDataTagConfig>(&KillEvent);
	KillConfig->EntityDataHealthConfig = Health.DataTagConfig.EntityDataHealthConfig;
	KillConfig->EntityDataConditionAliveConfig = Health.DataTagConfig.EntityDataConditionAliveConfig;
	KillConfig->EntityDataDamageTakenConfig = DamageConfig;

	auto* Systems = NewObject<UFluxPrimeSystemsConfiguration>(Manager);
	Systems->SystemFragments = {FInstancedStruct::Make(Raycast), FInstancedStruct::Make(Health), FInstancedStruct::Make(KillEvent)};
	TArray<FInstancedStruct> Modules{FInstancedStruct::Make(FFluxPrimeCrowdsSystemsModule{})};
	auto& Module = Modules[0].GetMutable<FFluxPrimeCrowdsSystemsModule>();
	FindFProperty<FObjectPropertyBase>(Module.StaticStruct(), TEXT("SystemsConfiguration"))
		->SetObjectPropertyValue_InContainer(&Module, Systems);
	Manager->ResolvedAnimationData.SetNum(Stores.Num());
	TArray<FFluxPrimeArchetypeEntityCatalog> Catalog;
	Catalog.SetNum(Stores.Num());
	FFluxPrimeCrowdsSystemsModuleContext SystemsContext;
	SystemsContext.world = World;
	SystemsContext.resolvedIdentities = &Manager->ResolvedCrowdIdentities;
	SystemsContext.resolvedAnimationData = &Manager->ResolvedAnimationData;
	SystemsContext.entityCatalog = &Catalog;
	SystemsContext.dataStores = &Stores;
	SystemsContext.hasAuthority = true;
	Module.InitializeSystems(SystemsContext);
	Manager->ModuleFragments = &Modules;
	Manager->CrowdsSystemModuleIndex = 0;
	int32 KillPayloads = 0;
	Manager->OutboundPayload.BindLambda([&KillPayloads](const FInstancedStruct& Payload)
	{
		if (Payload.GetPtr<FFluxPrimeCrowdsKillDataPayload>()) ++KillPayloads;
	});
	const auto MakePlayerId = [](uint8 Id)
	{
		const FUniqueNetIdRef UniqueId = MakeShared<FDeathTestPlayerId>(Id);
		return FUniqueNetIdRepl(UniqueId);
	};
	const FUniqueNetIdRepl PlayerOne = MakePlayerId(1);
	const FUniqueNetIdRepl PlayerTwo = MakePlayerId(2);
	const auto Hit = [&](const FVector& Point, int32 Amount, const FUniqueNetIdRepl& Player,
		const FVector& Direction = FVector(1.0, 0.0, 0.0))
	{
		FFluxPrimeCrowdsShootRayPayload Payload;
		Payload.StartRayLocation = Point - Direction * 70;
		Payload.EndRayLocation = Point + Direction * 70;
		Payload.CrowdDamageTaken = Amount;
		Payload.UniqueId = Player;
		Manager->RequestAction(FInstancedStruct::Make(Payload));
	};
	const auto Flush = [&] { FWorldDelegates::OnWorldPostActorTick.Broadcast(World, LEVELTICK_All, 0.016f); };
	const auto SlotBuffer = [&](int32 Index, FGameplayTag Tag) { return Stores[Index].GetRawBufferData(Stores[Index].GetDataID(Tag)); };
	auto* OriginDamage = reinterpret_cast<FFluxPrimeWrapperInt16*>(SlotBuffer(1, DamageConfig.EntityDataTag));
	auto* OriginHealth = reinterpret_cast<FFluxPrimeWrapperInt16*>(SlotBuffer(1, Tags.Health));
	auto* OriginAlive = reinterpret_cast<FFluxPrimeWrapperBool*>(SlotBuffer(1, Tags.Condition));
	auto* OriginLocation = reinterpret_cast<FVector*>(SlotBuffer(1, Tags.Location));
	auto* Channel = NewObject<UFluxPrimeCrowdsDeathEventChannel>();

	TArray<FFluxPrimeCrowdsDamageEvent> DamageEvents;
	const FDelegateHandle DamageHandle = Subsystem->OnCrowdDamageReceived.AddLambda(
		[&DamageEvents](const FFluxPrimeCrowdsDamageEvent& Event) { DamageEvents.Add(Event); });
	ON_SCOPE_EXIT
	{
		Subsystem->OnCrowdDamageReceived.Remove(DamageHandle);
		Manager->OutboundPayload.Unbind();
	};
	const auto CheckDamage = [&](int32 Index, int32 Amount, const FUniqueNetIdRepl& Player)
	{
		if (!TestTrue(TEXT("Damage event exists"), DamageEvents.IsValidIndex(Index))) return;
		TestEqual(TEXT("Damage event reports HP removed"), DamageEvents[Index].ActualHealthLost, Amount);
		TestTrue(TEXT("Damage event identifies the instigator"), DamageEvents[Index].InstigatorId == Player);
	};

	OriginHealth[0].ValueInt16 = 10;
	TestNull(TEXT("Channel defaults to null"), Manager->GetDeathEventChannel());
	Hit(Origin, 100, PlayerOne);
	TestEqual(TEXT("Overkill emits one damage event"), DamageEvents.Num(), 1);
	CheckDamage(0, 10, PlayerOne);
	TestEqual(TEXT("Overkill retains the pending damage write"), OriginDamage[0].ValueInt16, int16(100));
	TestTrue(TEXT("Missing channel and no subsystem listeners enqueue nothing"), Manager->PendingDeathEvents.IsEmpty());
	OriginDamage[0].ValueInt16 = 0;
	Manager->DeathEventChannel = Channel;
	Hit(Origin, 10, PlayerTwo);
	TestEqual(TEXT("Exact lethal hit adds one damage event"), DamageEvents.Num(), 2);
	CheckDamage(1, 10, PlayerTwo);
	TestTrue(TEXT("Unbound channel enqueues nothing"), Manager->PendingDeathEvents.IsEmpty());
	OriginDamage[0].ValueInt16 = 0;
	Manager->PlayerKillsData.Reset();
	KillPayloads = 0;
	DamageEvents.Reset();

	Hit(Origin, 0, PlayerOne);
	TestEqual(TEXT("Zero damage leaves pending unchanged"), OriginDamage[0].ValueInt16, int16(0));
	Hit(Origin, -4, PlayerOne);
	TestEqual(TEXT("Negative damage retains the signed pending write"), OriginDamage[0].ValueInt16, int16(-4));
	TestTrue(TEXT("Nonpositive hits emit no damage event"), DamageEvents.IsEmpty());
	OriginDamage[0].ValueInt16 = 0;

	Stores[1].SetActiveEntityCount(0);
	Hit(Origin, 10, PlayerOne);
	TestTrue(TEXT("Inactive row emits no damage event"), DamageEvents.IsEmpty());
	TestEqual(TEXT("Inactive row pending damage stays zero"), OriginDamage[0].ValueInt16, int16(0));
	Stores[1].SetActiveEntityCount(1);

	FFluxPrimeHealthSystem* HealthSystem = Module.GetSystem<FFluxPrimeHealthSystem>();
	if (!TestNotNull(TEXT("Health system"), HealthSystem)) return false;
	for (TArray<int16>* BufferIds : {&HealthSystem->EntityDataHealthID, &HealthSystem->EntityDataDamageTakenID,
		&HealthSystem->EntityDataConditionAliveID})
	{
		TGuardValue<int16> Unbound((*BufferIds)[1], INDEX_NONE);
		Hit(Origin, 10, PlayerOne);
		TestTrue(TEXT("An unbound health, damage, or alive buffer emits no damage event"), DamageEvents.IsEmpty());
		TestEqual(TEXT("An unbound buffer leaves pending damage untouched"), OriginDamage[0].ValueInt16, int16(0));
	}

	const TArray<FInstancedStruct> ConfiguredSystems = Systems->SystemFragments;
	Raycast.DataTagConfig.EntityDataConditionAliveConfig = {};
	Systems->SystemFragments = {FInstancedStruct::Make(Raycast), FInstancedStruct::Make(Health)};
	Module.InitializeSystems(SystemsContext);
	TestNull(TEXT("Kill event system is absent"), Module.GetSystem<FFluxPrimeCrowdsKillEventSystem>());
	OriginAlive[0].ValueBool = false;
	Hit(Origin, 4, PlayerOne);
	TestEqual(TEXT("Without an alive filter the ray still selects the dead row"), OriginDamage[0].ValueInt16, int16(4));
	TestTrue(TEXT("Committed-dead row emits no damage event"), DamageEvents.IsEmpty());
	OriginAlive[0].ValueBool = true;
	OriginHealth[0].ValueInt16 = 0;
	OriginDamage[0].ValueInt16 = -4;
	Hit(Origin, 4, PlayerOne);
	TestTrue(TEXT("Zero committed HP emits no event even with prior negative pending damage"), DamageEvents.IsEmpty());
	OriginHealth[0].ValueInt16 = 10;
	OriginDamage[0].ValueInt16 = 0;
	Hit(Origin, 100, PlayerTwo);
	TestEqual(TEXT("Lethal damage emits even without a kill system"), DamageEvents.Num(), 1);
	CheckDamage(0, 10, PlayerTwo);
	TestEqual(TEXT("Missing kill system emits no kill payload"), KillPayloads, 0);
	TestTrue(TEXT("Missing kill system enqueues no death"), Manager->PendingDeathEvents.IsEmpty());
	OriginDamage[0].ValueInt16 = 0;
	DamageEvents.Reset();
	Systems->SystemFragments = ConfiguredSystems;
	Module.InitializeSystems(SystemsContext);

	auto* BlueprintReceiver = NewObject<UFluxPrimeCrowdsDeathEventTestReceiver>(World);
	auto* OtherReceiver = NewObject<UFluxPrimeCrowdsDeathEventTestReceiver>(OtherWorld);
	auto* NativeReceiver = NewObject<UFluxPrimeCrowdsDeathEventTestReceiver>(World);
	auto* BatchReceiver = NewObject<UFluxPrimeCrowdsDeathEventTestReceiver>(World);
	Channel->OnEnemyDied.AddDynamic(BlueprintReceiver, &UFluxPrimeCrowdsDeathEventTestReceiver::ReceiveDeath);
	Channel->OnEnemyDied.AddDynamic(OtherReceiver, &UFluxPrimeCrowdsDeathEventTestReceiver::ReceiveDeath);
	Channel->OnEnemyDiedNative.AddUObject(NativeReceiver, &UFluxPrimeCrowdsDeathEventTestReceiver::ReceiveDeath);
	Channel->OnEnemyDeathsBatchNative.AddUObject(BatchReceiver, &UFluxPrimeCrowdsDeathEventTestReceiver::ReceiveBatch);
	TArray<FFluxPrimeCrowdsDeathEvent> WorldEvents;
	int32 BatchCalls = 0;
	Subsystem->OnCrowdDeathsBatch.AddLambda([&](TConstArrayView<FFluxPrimeCrowdsDeathEvent> Events)
	{
		WorldEvents.Append(Events.GetData(), Events.Num());
		if (++BatchCalls == 1)
		{
			Hit(Origin, MAX_int32, PlayerTwo);
			Hit(Origin, MAX_int32, PlayerOne, FVector::RightVector);
			Flush();
		}
	});
	TestEqual(TEXT("Subsystem exposes the assigned channel"), Subsystem->GetDeathEventChannel(), Channel);
	for (const double InvalidZ : {std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity()})
	{
		FFluxPrimeCrowdsShootRayPayload InvalidRay;
		InvalidRay.StartRayLocation = Origin - FVector::ForwardVector * 70;
		InvalidRay.EndRayLocation = Origin + FVector::ForwardVector * 70;
		InvalidRay.StartRayLocation.Z = InvalidZ;
		InvalidRay.CrowdDamageTaken = 100;
		InvalidRay.UniqueId = PlayerOne;
		Manager->RequestAction(FInstancedStruct::Make(InvalidRay));
		TestEqual(TEXT("Non-finite ray does not apply damage"), OriginDamage[0].ValueInt16, int16(0));
		OriginLocation[0].Z = InvalidZ;
		Hit(Origin, 100, PlayerOne);
		Manager->EnqueueDeathEvent(OriginLocation[0], TEXT("Ranged"));
		TestEqual(TEXT("Non-finite position does not apply damage"), OriginDamage[0].ValueInt16, int16(0));
		TestTrue(TEXT("Non-finite position is never queued"), Manager->PendingDeathEvents.IsEmpty());
		TestTrue(TEXT("Non-finite ray or hit location emits no damage event"), DamageEvents.IsEmpty());
	}
	OriginLocation[0] = Origin;

	reinterpret_cast<FFluxPrimeWrapperInt16*>(SlotBuffer(0, Tags.Health))[0].ValueInt16 = 10;
	Hit(First, 4, PlayerTwo);
	TestEqual(TEXT("Nonlethal damage emits no credit"), KillPayloads, 0);
	bool bRetriedLethalHit = false;
	const FDelegateHandle RetryHandle = Subsystem->OnCrowdDamageReceived.AddLambda(
		[&](const FFluxPrimeCrowdsDamageEvent& Event)
		{
			if (bRetriedLethalHit || !(Event.InstigatorId == PlayerOne)) return;
			bRetriedLethalHit = true;
			TestEqual(TEXT("Kill credit is visible during the damage callback"), KillPayloads, 1);
			TestEqual(TEXT("Death is queued before the damage callback"), Manager->PendingDeathEvents.Num(), 1);
			Hit(First, 100, PlayerTwo, FVector::RightVector);
		});
	Hit(First, 100, PlayerOne);
	Subsystem->OnCrowdDamageReceived.Remove(RetryHandle);
	TestTrue(TEXT("Lethal callback retried the ray"), bRetriedLethalHit);
	Hit(First, 100, PlayerTwo, FVector::RightVector);
	TestEqual(TEXT("Split kill emits only two ordered damage events"), DamageEvents.Num(), 2);
	CheckDamage(0, 4, PlayerTwo);
	CheckDamage(1, 6, PlayerOne);
	TestEqual(TEXT("Only the threshold-crossing player receives credit"), Manager->GetPlayerKillsData().FindRef(PlayerOne), 1);
	TestEqual(TEXT("Other player gets no duplicate credit"), Manager->GetPlayerKillsData().FindRef(PlayerTwo), 0);
	TestEqual(TEXT("Only one kill RPC payload is dispatched"), KillPayloads, 1);
	Module.GetSystem<FFluxPrimeHealthSystem>()->ExecuteSystem(0.016f, Stores);
	Hit(First, 100, PlayerTwo);
	TestEqual(TEXT("Health tick does not allow another damage event"), DamageEvents.Num(), 2);
	TestEqual(TEXT("Health commits without a second death"), Manager->PendingDeathEvents.Num(), 1);

	FFluxPrimeCrowdsNotifyDead Notify;
	Notify.DataTagConfig.EntityDataLocationConfig = Spawner.DataTagConfig.EntityDataLocationConfig;
	Notify.DataTagConfig.EntityDataRequestNotifyConfig = Spawner.DataTagConfig.EntityDataRequestAnimationNotifyConfig;
	Notify.DataTagConfig.EntityDataRequestBackToPoolConfig = Spawner.DataTagConfig.EntityDataRequestBackToPoolConfig;
	FFluxPrimeCrowdsNotifyDeadContext NotifyContext;
	NotifyContext.dataStores = &Stores;
	NotifyContext.getNotifyID = [](FGameplayTag) { return 1; };
	Notify.Initialized(NotifyContext);
	reinterpret_cast<FFluxPrimeWrapperInt32*>(SlotBuffer(0, Tags.RequestNotify))[0].ValueInt32 = 1;
	Notify.ExecuteNotify(0, 0, Stores[0]);
	const auto* Locations = reinterpret_cast<const FVector*>(SlotBuffer(0, Tags.Location));
	TestEqual(TEXT("Notify parks the dead row before flush"), Locations[0], FVector(0, 0, -1000));
	FFluxPrimeCrowdsCompactSystem Compact;
	auto* CompactConfig = FindFProperty<FStructProperty>(Compact.StaticStruct(), TEXT("DataTagConfig"))
		->ContainerPtrToValuePtr<FCompactSystemDataTagConfig>(&Compact);
	CompactConfig->EntityDataIdConfig = Spawner.DataTagConfig.EntityDataIdConfig;
	CompactConfig->EntityDataConditionAliveConfig = Spawner.DataTagConfig.EntityDataConditionConfig;
	CompactConfig->EntityDataRequestBackToPoolConfig = Spawner.DataTagConfig.EntityDataRequestBackToPoolConfig;
	Compact.Initialized(Stores);
	Compact.ExecuteSystem(0.016f, Stores);
	TestEqual(TEXT("Non-tail compaction moves the survivor"), Locations[0], Survivor);
	if (!Spawn(0, Reused)) return false;
	TestEqual(TEXT("Spawner reuses the old tail"), Locations[1], Reused);

	FWorldDelegates::OnWorldPostActorTick.Broadcast(OtherWorld, LEVELTICK_All, 0.016f);
	TestEqual(TEXT("Another world cannot flush this batch"), BatchCalls, 0);
	World->GetWorldSettings()->SetPauserPlayerState(World->SpawnActor<APlayerState>());
	Flush();
	TestEqual(TEXT("Pause holds the pending death"), Manager->PendingDeathEvents.Num(), 1);
	World->GetWorldSettings()->SetPauserPlayerState(nullptr);
	Flush();
	if (!TestEqual(TEXT("Reentrant flush delivers only the detached batch"), WorldEvents.Num(), 1)) return false;
	TestEqual(TEXT("Compaction preserves the original location"), WorldEvents[0].Location, First);
	TestEqual(TEXT("Original archetype identity"), WorldEvents[0].Identity, FName(TEXT("Swarmer")));
	TestEqual(TEXT("Blueprint delegate delivered once"), BlueprintReceiver->Events.Num(), 1);
	TestEqual(TEXT("Native per-death delegate delivered once"), NativeReceiver->Events.Num(), 1);
	TestEqual(TEXT("Native batch delegate delivered once"), BatchReceiver->Events.Num(), 1);
	TestTrue(TEXT("Other PIE Blueprint listener did not receive the event"), OtherReceiver->Events.IsEmpty());
	Channel->OnEnemyDiedNative.AddUObject(OtherReceiver, &UFluxPrimeCrowdsDeathEventTestReceiver::ReceiveDeath);
	Channel->OnEnemyDeathsBatchNative.AddUObject(OtherReceiver, &UFluxPrimeCrowdsDeathEventTestReceiver::ReceiveBatch);
	OtherWorld->DestroyWorld(false);
	GEngine->DestroyWorldContext(OtherWorld);
	OtherWorld = nullptr;
	TestFalse(TEXT("Cleanup removes foreign Blueprint binding"), Channel->OnEnemyDied.GetAllObjects().Contains(OtherReceiver));
	TestFalse(TEXT("Cleanup removes foreign native binding"), Channel->OnEnemyDiedNative.IsBoundToObject(OtherReceiver));
	TestFalse(TEXT("Cleanup removes foreign native batch binding"), Channel->OnEnemyDeathsBatchNative.IsBoundToObject(OtherReceiver));

	Flush();
	if (!TestEqual(TEXT("Reentrant hit arrives in the next batch"), WorldEvents.Num(), 2)) return false;
	TestEqual(TEXT("Valid origin is preserved"), WorldEvents[1].Location, Origin);
	TestEqual(TEXT("Second archetype identity"), WorldEvents[1].Identity, FName(TEXT("Ranged")));
	TestEqual(TEXT("Saturated pair awards one additional kill"), KillPayloads, 2);
	TestEqual(TEXT("Saturated lethal belongs to its first player"), Manager->GetPlayerKillsData().FindRef(PlayerTwo), 1);
	TestEqual(TEXT("Saturated follow-up gives no credit"), Manager->GetPlayerKillsData().FindRef(PlayerOne), 1);
	TestEqual(TEXT("Huge hit saturates pending damage"), OriginDamage[0].ValueInt16, int16(MAX_int16));
	TestEqual(TEXT("Only the first saturated hit reports damage"), DamageEvents.Num(), 3);
	CheckDamage(2, 10, PlayerTwo);

	Manager->DeathEventChannel = nullptr;
	World->SetPlayInEditorInitialNetMode(NM_DedicatedServer);
	Hit(Reused, 200, PlayerOne);
	TestEqual(TEXT("Reused row emits one damage event"), DamageEvents.Num(), 4);
	CheckDamage(3, 100, PlayerOne);
	Flush();
	if (!TestEqual(TEXT("Dedicated server delivers reused occupant through the subsystem alone"), WorldEvents.Num(), 3)) return false;
	TestEqual(TEXT("Reuse has its own location"), WorldEvents[2].Location, Reused);
	World->SetPlayInEditorInitialNetMode(NM_Client);
	Hit(Survivor, 100, PlayerOne);
	Subsystem->BroadcastCrowdDamageReceived({10, PlayerOne});
	TestEqual(TEXT("Client request and publish helper emit no damage event"), DamageEvents.Num(), 4);
	Manager->EnqueueDeathEvent(Survivor, NAME_None);
	TestTrue(TEXT("Client cannot enqueue or credit a death"), Manager->PendingDeathEvents.IsEmpty() && KillPayloads == 3);
	World->SetPlayInEditorInitialNetMode(NM_ListenServer);
	Hit(Survivor, 100, PlayerOne);
	TestEqual(TEXT("Listen server emits damage once"), DamageEvents.Num(), 5);
	CheckDamage(4, 100, PlayerOne);
	World->SetPlayInEditorInitialNetMode(NM_Client);
	Flush();
	TestEqual(TEXT("Client cannot flush pending data"), WorldEvents.Num(), 3);
	World->SetPlayInEditorInitialNetMode(NM_ListenServer);
	Flush();
	TestEqual(TEXT("Listen server delivers locally once"), WorldEvents.Num(), 4);

	Manager->EnqueueDeathEvent(First, NAME_None);
	TestEqual(TEXT("One event pending before deinitialize"), Manager->PendingDeathEvents.Num(), 1);
	Subsystem->Deinitialize();
	TestTrue(TEXT("Subsystem teardown discards pending events"), Manager->PendingDeathEvents.IsEmpty());
	TestFalse(TEXT("Subsystem teardown clears damage bindings"), Subsystem->OnCrowdDamageReceived.IsBound());
	Manager->DeathEventChannel = Channel;
	Manager->EnqueueDeathEvent(First, NAME_None);
	TestEqual(TEXT("One event pending before EndPlay"), Manager->PendingDeathEvents.Num(), 1);
	Manager->EndPlay(EEndPlayReason::Destroyed);
	TestTrue(TEXT("Manager EndPlay clears pending events"), Manager->PendingDeathEvents.IsEmpty());
	Flush();
	TestEqual(TEXT("Teardown delivers nothing"), WorldEvents.Num(), 4);
#endif
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeKnockbackDeltaTest, "FluxPrime.Crowds.Knockback.Delta",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeKnockbackDeltaTest::RunTest(const FString& Parameters)
{
	TArray<FFluxPrimeArchetypeDataStore> Stores;
	auto& Store = Stores.AddDefaulted_GetRef();
	Store.SetTotalEntityCount(1);
	Store.SetActiveEntityCount(1);
	AddSpawnBuffer<FFluxPrimeWrapperInt16>(Store, TAG_SpawnTestHealth, 1);
	AddVectorBuffer(Store, TAG_SpawnTestVelocity, 1);

	FFluxPrimeCrowdsKnockbackSystem Knockback;
	TestEqual(TEXT("Default initial impulse"), Knockback.BaseSpeed, 1000.0f);
	TestEqual(TEXT("Default impulse cap"), Knockback.MaxKnockbackSpeed, 1600.0f);
	Knockback.DataTagConfig.EntityDataHealthConfig.EntityDataTag = TAG_SpawnTestHealth;
	Knockback.DataTagConfig.EntityDataVelocityConfig.EntityDataTag = TAG_SpawnTestVelocity;
	Knockback.Initialized(Stores);

	auto& Health = *reinterpret_cast<FFluxPrimeWrapperInt16*>(Store.GetRawBufferData(Store.GetDataID(TAG_SpawnTestHealth)));
	auto& Velocity = *reinterpret_cast<FVector*>(Store.GetRawBufferData(Store.GetDataID(TAG_SpawnTestVelocity)));
	Health.ValueInt16 = 100;
	Velocity = FVector(100.0, 0.0, 25.0);

	const auto Apply = [&](const FVector& Direction, int32 MaxHealth = 100, int32 Row = 0)
	{
		return Knockback.ApplyHitKnockback(Stores, 0, Row, Direction, MaxHealth).AppliedVelocityDelta;
	};
	TestEqual(TEXT("First hit reports its planar delta"), Apply(FVector(1.0, 0.0, 5.0)), FVector(1000, 0, 0));
	TestEqual(TEXT("Stacked hit reports the clamped delta"), Apply(FVector::ForwardVector), FVector(500, 0, 0));
	TestEqual(TEXT("Clamp preserves the existing Z"), Velocity, FVector(1600, 0, 25));
	TestTrue(TEXT("Aligned hit at cap has zero delta"), Apply(FVector::ForwardVector).IsNearlyZero());

	const FVector BeforeTurn = Velocity;
	const FVector TurnDelta = Apply(FVector::RightVector);
	TestFalse(TEXT("Turning at cap changes planar velocity"), TurnDelta.IsNearlyZero());
	TestTrue(TEXT("Turn delta equals final velocity minus baseline"), TurnDelta.Equals(Velocity - BeforeTurn));
	TestTrue(TEXT("Planar speed stays capped"), FMath::IsNearlyEqual(Velocity.Size2D(), 1600.0));
	Velocity = FVector(500, 0, 25);
	TestEqual(TEXT("Full-HP opposite hit reports the signed full delta"),
		Apply(FVector::BackwardVector, 100), FVector(-1000, 0, 0));
	Health.ValueInt16 = 1;
	Velocity = FVector(1000, 0, 25);
	TestEqual(TEXT("Low-HP opposite hit reverses direction with the capped impulse"),
		Apply(FVector::BackwardVector), FVector(-1600, 0, 0));
	TestEqual(TEXT("Opposite hit changes the direction of stored velocity"), Velocity, FVector(-600, 0, 25));

	FVector NonfiniteDirection = FVector::ForwardVector;
	NonfiniteDirection.X = NAN;
	const FVector BeforeRejected = Velocity;
	TestEqual(TEXT("Invalid row"), Apply(FVector::ForwardVector, 100, 1), FVector::ZeroVector);
	TestEqual(TEXT("Invalid max health"), Apply(FVector::ForwardVector, 0), FVector::ZeroVector);
	TestEqual(TEXT("Zero direction"), Apply(FVector::ZeroVector), FVector::ZeroVector);
	TestEqual(TEXT("Vertical direction"), Apply(FVector::UpVector), FVector::ZeroVector);
	TestEqual(TEXT("Nonfinite direction"), Apply(NonfiniteDirection), FVector::ZeroVector);
	Health.ValueInt16 = 0;
	TestEqual(TEXT("Dead row"), Apply(FVector::ForwardVector), FVector::ZeroVector);
	TestEqual(TEXT("Rejected hits leave velocity intact"), Velocity, BeforeRejected);

	Health.ValueInt16 = 100;
	Velocity = NonfiniteDirection;
	TestEqual(TEXT("Applied delta uses the sanitized zero baseline"), Apply(FVector::ForwardVector), FVector(1000, 0, 0));
	Velocity = NonfiniteDirection;
	Knockback.MaxKnockbackSpeed = UE_SMALL_NUMBER;
	TestEqual(TEXT("Repair alone reports no planar change"), Apply(FVector::ForwardVector), FVector::ZeroVector);
	TestEqual(TEXT("Nonfinite velocity was repaired"), Velocity, FVector::ZeroVector);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeKnockbackLifecycleTest, "FluxPrime.Crowds.Knockback.Lifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeKnockbackLifecycleTest::RunTest(const FString& Parameters)
{
	const auto Tags = MakeTagSet();
	TArray<FFluxPrimeArchetypeDataStore> Stores;
	auto& Store = Stores.AddDefaulted_GetRef();
	FillSpawnStore(Store, Tags, 2);
	AddSpawnBuffer<FFluxPrimeWrapperInt16>(Store, TAG_SpawnTestDamage, 2);
	Store.AddBuffer(TAG_SpawnTestSteering, TBaseStructure<FVector>::Get(), sizeof(FVector), 2);
	Store.AddBuffer(TAG_SpawnTestVelocity, TBaseStructure<FVector>::Get(), sizeof(FVector), 2);

	auto Buffer = [&Store](FGameplayTag Tag) { return Store.GetRawBufferData(Store.GetDataID(Tag)); };
	auto* Velocity = reinterpret_cast<FVector*>(Buffer(TAG_SpawnTestVelocity));
	auto* Acceleration = reinterpret_cast<FVector*>(Buffer(TAG_SpawnTestSteering));
	auto* Location = reinterpret_cast<FVector*>(Buffer(Tags.Location));
	auto* Waypoint = reinterpret_cast<FVector*>(Buffer(Tags.Waypoint));
	auto* Rotation = reinterpret_cast<FRotator*>(Buffer(Tags.Rotation));
	auto* HealthBuf = reinterpret_cast<FFluxPrimeWrapperInt16*>(Buffer(Tags.Health));
	auto* DamageBuf = reinterpret_cast<FFluxPrimeWrapperInt16*>(Buffer(TAG_SpawnTestDamage));
	auto* AliveBuf = reinterpret_cast<FFluxPrimeWrapperBool*>(Buffer(Tags.Condition));

	FFluxPrimeCrowdsSpawnerModule Spawner;
	SetSpawnConfig(Spawner, Tags);
	auto& Spawn = Spawner.DataTagConfig;
	Spawn.EntityDataVelocityConfig.EntityDataTag = TAG_SpawnTestVelocity;
	Spawn.EntityDataVelocityConfig.ExpectedStructType = TBaseStructure<FVector>::Get();
	Spawner.Initialized(Stores);

	auto* Identity = NewObject<UFluxPrimeCrowdsIdentity>();
	Identity->Identity = TEXT("KnockbackTest");
	Identity->Health = 100;
	Identity->Speed = 150;
	TMap<FName, int8> Types;
	Types.Add(Identity->Identity, 0);
	auto SpawnContext = MakeContext(Identity, Types, Stores);
	Spawner.SpawnCrowd(SpawnContext);
	Spawner.SpawnCrowd(SpawnContext);
	TestEqual(TEXT("Both slots occupied"), Store.GetActiveEntityCount(), 2);

	// 1. Standalone FFluxPrimeCrowdsKnockbackSystem with Health, Movement, and Navigation completely absent.
	FFluxPrimeCrowdsKnockbackSystem StandaloneConfig;
	StandaloneConfig.DataTagConfig.EntityDataHealthConfig = Spawn.EntityDataHealthConfig;
	StandaloneConfig.DataTagConfig.EntityDataVelocityConfig = Spawn.EntityDataVelocityConfig;

	TestTrue(TEXT("Server-only defaults"), StandaloneConfig.AvailableOnLocalServer && !StandaloneConfig.AvailableOnLocalClient);
	TArray<FFluxPrimeDataConsumer> Consumers;
	StandaloneConfig.GetDataConsumers(Consumers);
	TestEqual(TEXT("Knockback binds only Health and Velocity"), Consumers.Num(), 2);

	auto* StandaloneSystems = NewObject<UFluxPrimeSystemsConfiguration>();
	StandaloneSystems->SystemFragments.Add(FInstancedStruct::Make(StandaloneConfig));

	FFluxPrimeCrowdsSystemsModule StandaloneModule;
	FindFProperty<FObjectPropertyBase>(StandaloneModule.StaticStruct(), TEXT("SystemsConfiguration"))
		->SetObjectPropertyValue_InContainer(&StandaloneModule, StandaloneSystems);
	TArray<TObjectPtr<UFluxPrimeCrowdsIdentity>> Identities = { Identity };
	TArray<TObjectPtr<UFluxPrimeAnimationData>> Animations;
	Animations.SetNum(1);
	TArray<FFluxPrimeArchetypeEntityCatalog> Catalog;
	Catalog.SetNum(1);

	FFluxPrimeCrowdsSystemsModuleContext Context;
	Context.world = UWorld::CreateWorld(EWorldType::Game, false);
	Context.resolvedIdentities = &Identities;
	Context.resolvedAnimationData = &Animations;
	Context.entityCatalog = &Catalog;
	Context.dataStores = &Stores;

	Context.hasAuthority = false;
	StandaloneModule.InitializeSystems(Context);
	TestNull(TEXT("Client filters server-only KnockbackSystem"), StandaloneModule.GetSystem<FFluxPrimeCrowdsKnockbackSystem>());

	Context.hasAuthority = true;
	StandaloneModule.InitializeSystems(Context);
	auto* Knockback = StandaloneModule.GetSystem<FFluxPrimeCrowdsKnockbackSystem>();
	if (!TestNotNull(TEXT("Knockback initializes standalone without Health/Movement/Navigation"), Knockback)
		|| !TestTrue(TEXT("Standalone knockback data is valid"), Knockback->IsAllDataValid))
	{
		Context.world->DestroyWorld(false);
		return false;
	}
	TestNull(TEXT("Health absent in standalone module"), StandaloneModule.GetSystem<FFluxPrimeHealthSystem>());
	TestNull(TEXT("Movement absent in standalone module"), StandaloneModule.GetSystem<FFluxPrimeMovementSystem>());
	TestNull(TEXT("Navigation absent in standalone module"), StandaloneModule.GetSystem<FFluxPrimeNavigationSystem>());

	// 2. Guards: maxHealth <= 0, zero/vertical/NaN direction, out-of-bounds row/archetype.
	Velocity[1] = FVector(10.0, 20.0, 0.0);
	Knockback->ApplyHitKnockback(Stores, 0, 1, FVector::ZeroVector, 100);
	Knockback->ApplyHitKnockback(Stores, 0, 1, FVector(0.0, 0.0, 100.0), 100);
	Knockback->ApplyHitKnockback(Stores, 0, 1, FVector::ForwardVector, 0);
	Knockback->ApplyHitKnockback(Stores, 5, 1, FVector::ForwardVector, 100);
	Knockback->ApplyHitKnockback(Stores, 0, 9, FVector::ForwardVector, 100);
	TestTrue(TEXT("Invalid inputs leave Velocity untouched"), Velocity[1].Equals(FVector(10.0, 20.0, 0.0), 0.01));

	// 3. Health scaling + mutates ONLY Velocity via += (no other DataStore columns touched).
	Velocity[1] = FVector(50.0, 0.0, 0.0);
	const FVector PreHitLocation = Location[1];
	const FVector PreHitWaypoint = Waypoint[1];
	const FRotator PreHitRotation = Rotation[1];
	const FVector PreHitAcceleration = Acceleration[1];
	DamageBuf[1].ValueInt16 = 0;
	Knockback->ApplyHitKnockback(Stores, 0, 1, FVector(1.0, 0.0, 5.0), 100);
	TestTrue(TEXT("Full HP hit adds 1000 cm/s to existing 50 cm/s"), Velocity[1].Equals(FVector(1050.0, 0.0, 0.0), 0.01));
	TestTrue(TEXT("ApplyHitKnockback touches no other columns"),
		Location[1] == PreHitLocation && Waypoint[1] == PreHitWaypoint
		&& Rotation[1] == PreHitRotation && Acceleration[1] == PreHitAcceleration
		&& HealthBuf[1].ValueInt16 == 100 && DamageBuf[1].ValueInt16 == 0 && AliveBuf[1].ValueBool);

	// ExecuteSystem is a pure no-op.
	Knockback->ExecuteSystem(0.1f, Stores);
	TestTrue(TEXT("ExecuteSystem is a no-op"), Velocity[1].Equals(FVector(1050.0, 0.0, 0.0), 0.01) && Location[1] == PreHitLocation);

	// Only committed Health drives the curve, even while damage is pending.
	HealthBuf[1].ValueInt16 = 50;
	Velocity[1] = FVector::ZeroVector;
	DamageBuf[1].ValueInt16 = 10;
	Knockback->ApplyHitKnockback(Stores, 0, 1, FVector::ForwardVector, 100);
	const double HalfHpSpeed = Velocity[1].X;
	TestTrue(TEXT("50% committed HP yields 1500 cm/s"), FMath::IsNearlyEqual(HalfHpSpeed, 1500.0, 0.01));

	HealthBuf[1].ValueInt16 = 10;
	Velocity[1] = FVector::ZeroVector;
	DamageBuf[1].ValueInt16 = 0;
	Knockback->ApplyHitKnockback(Stores, 0, 1, FVector::ForwardVector, 100);
	const double LowHpSpeed = Velocity[1].X;
	TestTrue(TEXT("Lower committed HP yields a stronger impulse up to the cap"),
		LowHpSpeed > HalfHpSpeed && FMath::IsNearlyEqual(LowHpSpeed, 1600.0, 0.01));

	// 4. Repeated hits stack and clamp planar speed to MaxKnockbackSpeed.
	Knockback->ApplyHitKnockback(Stores, 0, 1, FVector::ForwardVector, 100);
	TestTrue(TEXT("Stacked hits clamp to MaxKnockbackSpeed"), Velocity[1].Equals(FVector(1600.0, 0.0, 0.0), 0.01));

	// 5. Compaction swap preserves velocity on surviving row; inactive row hit ignored.
	Store.SwapManualBuffer(0, 1);
	Store.SetActiveEntityCount(1);
	TestTrue(TEXT("Compaction retains knockback velocity on row 0"), Velocity[0].Equals(FVector(1600.0, 0.0, 0.0), 0.01));
	Velocity[1] = FVector::ZeroVector;
	Knockback->ApplyHitKnockback(Stores, 0, 1, FVector::ForwardVector, 100);
	TestTrue(TEXT("Inactive row hit ignored"), Velocity[1].IsZero());

	// 6. Committed Health can reach the full int16 range.
	HealthBuf[0].ValueInt16 = 32767;
	DamageBuf[0].ValueInt16 = 20000;
	Velocity[0] = FVector::ZeroVector;
	Knockback->ApplyHitKnockback(Stores, 0, 0, FVector::ForwardVector, 32767);
	TestTrue(TEXT("Large committed Health ignores pending damage in the speed calculation"),
		FMath::IsNearlyEqual(Velocity[0].X, 1000.0, 0.01));

	// 7. After a death is committed, a rejected hit preserves the existing velocity.
	AliveBuf[0].ValueBool = false;
	HealthBuf[0].ValueInt16 = 0;
	DamageBuf[0].ValueInt16 = 0;
	Knockback->ApplyHitKnockback(Stores, 0, 0, FVector::ForwardVector, 100);
	TestEqual(TEXT("Dead row hit preserves velocity"), Velocity[0], FVector(1000, 0, 0));

	// 8. End-to-end integration with MovementSystem on the shared Velocity column + Spawner Row Reset.
	AliveBuf[0].ValueBool = true;
	HealthBuf[0].ValueInt16 = 50;
	DamageBuf[0].ValueInt16 = 0;
	Velocity[0] = FVector::ZeroVector;
	Waypoint[0] = Location[0];
	const double InitialYaw = Rotation[0].Yaw;

	FFluxPrimeMovementSystem Movement;
	auto& Move = Movement.DataTagConfig;
	Move.EntityDataLocationConfig = Spawn.EntityDataLocationConfig;
	Move.EntityDataCurrentWaypointConfig = Spawn.EntityDataCurrentWaypointLocationConfig;
	Move.EntityDataMaxSpeedConfig = Spawn.EntityDataMaxSpeedConfig;
	Move.EntityDataRotationConfig = Spawn.EntityDataRotationConfig;
	Move.EntityDataAccelerationConfig = Move.EntityDataLocationConfig;
	Move.EntityDataAccelerationConfig.EntityDataTag = TAG_SpawnTestSteering;
	Move.EntityDataVelocityConfig = Spawn.EntityDataVelocityConfig;
	Movement.Initialized(Stores);

	Knockback->ApplyHitKnockback(Stores, 0, 0, FVector::ForwardVector, 100);
	const FVector PreMoveLocation = Location[0];
	Movement.ExecuteSystem(0.05f, Stores);
	TestTrue(TEXT("Movement executes knockback from shared EntityVelocity without yaw change"),
		FMath::IsNearlyEqual(Location[0].X, PreMoveLocation.X + 1500.0 * (1.0 - FMath::Exp(-0.8)) / 16.0, 0.1)
		&& Waypoint[0].Equals(Location[0], 0.01)
		&& FMath::IsNearlyEqual(Rotation[0].Yaw, InitialYaw));

	// ResetRowForReuse clears shared Velocity on respawn.
	Velocity[1] = FVector(750.0, 250.0, 0.0);
	Spawner.SpawnCrowd(SpawnContext);
	TestTrue(TEXT("Reused row Velocity cleared by Spawner"), Store.GetActiveEntityCount() == 2 && Velocity[1].IsZero());

	Context.world->DestroyWorld(false);
	return true;
}
#endif
