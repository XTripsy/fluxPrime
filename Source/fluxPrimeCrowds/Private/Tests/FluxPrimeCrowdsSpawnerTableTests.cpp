#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Components/SceneComponent.h"
#include "Data/FluxPrimeCrowdsIdentity.h"
#include "Data/FluxPrimeCrowdsPayloadData.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Framework/Capabilities/FluxPrimeCapabilities.h"
#include "Framework/Configurations/FluxPrimeDataStoreConfiguration.h"
#include "Framework/Configurations/FluxPrimeEntityCatalogConfiguration.h"
#include "Framework/Configurations/FluxPrimeModuleConfiguration.h"
#include "Framework/Configurations/FluxPrimeStateConfiguration.h"
#include "Framework/Configurations/FluxPrimeSystemsConfiguration.h"
#include "Framework/Core/FluxPrimeBaseDataModule.h"
#include "Framework/Core/FluxPrimeDataStore.h"
#include "Framework/Data/FluxPrimeStateData.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperBool.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperFloat.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperInt.h"
#include "GameFramework/Actor.h"
#include "Generics/Data/FluxPrimeAnimationData.h"
#include "Generics/Data/FluxPrimeAnimationIdentity.h"
#include "Managers/FluxPrimeCrowdsManager.h"
#include "Misc/ScopeExit.h"
#include "Modules/FluxPrimeCrowdsDataModule.h"
#include "Modules/FluxPrimeCrowdsSpawnerModule.h"
#include "Modules/FluxPrimeCrowdsSystemsModule.h"
#include "NativeGameplayTags.h"
#include "Systems/FluxPrimeCrowdsCompactSystem.h"
#include "UObject/UnrealType.h"

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SpawnerTableStateIdle, "FluxPrime.Tests.SpawnerTable.State.Idle");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SpawnerTableStateWalk, "FluxPrime.Tests.SpawnerTable.State.Walk");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SpawnerTableStateAttack, "FluxPrime.Tests.SpawnerTable.State.Attack");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SpawnerTableStateOverflow, "FluxPrime.Tests.SpawnerTable.State.Overflow");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SpawnerTableStateUnregistered, "FluxPrime.Tests.SpawnerTable.State.Unregistered");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SpawnerTableNotifyHit, "FluxPrime.Tests.SpawnerTable.Notify.Hit");

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SpawnerTableLocation, "FluxPrime.Tests.SpawnerTable.Location");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SpawnerTableRotation, "FluxPrime.Tests.SpawnerTable.Rotation");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SpawnerTableWaypoint, "FluxPrime.Tests.SpawnerTable.Waypoint");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SpawnerTableHealth, "FluxPrime.Tests.SpawnerTable.Health");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SpawnerTableStateData, "FluxPrime.Tests.SpawnerTable.StateData");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SpawnerTableMaxSpeed, "FluxPrime.Tests.SpawnerTable.MaxSpeed");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SpawnerTableCondition, "FluxPrime.Tests.SpawnerTable.Condition");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SpawnerTableRequestPool, "FluxPrime.Tests.SpawnerTable.RequestPool");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SpawnerTableRequestAbility, "FluxPrime.Tests.SpawnerTable.RequestAbility");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SpawnerTableRequestNotify, "FluxPrime.Tests.SpawnerTable.RequestNotify");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SpawnerTableStartTime, "FluxPrime.Tests.SpawnerTable.StartTime");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SpawnerTablePreviousFrame, "FluxPrime.Tests.SpawnerTable.PreviousFrame");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SpawnerTableTargetId, "FluxPrime.Tests.SpawnerTable.TargetId");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SpawnerTableLastOptimize, "FluxPrime.Tests.SpawnerTable.LastOptimize");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SpawnerTableLastMove, "FluxPrime.Tests.SpawnerTable.LastMove");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SpawnerTableCountCorridor, "FluxPrime.Tests.SpawnerTable.CountCorridor");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SpawnerTableNeedReplan, "FluxPrime.Tests.SpawnerTable.NeedReplan");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SpawnerTableCountWaypoints, "FluxPrime.Tests.SpawnerTable.CountWaypoints");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SpawnerTableId, "FluxPrime.Tests.SpawnerTable.Id");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SpawnerTableSize, "FluxPrime.Tests.SpawnerTable.Size");

namespace
{
struct FSpawnerTableTagSet
{
public:
	static FSpawnerTableTagSet Make()
	{
		return {
			TAG_SpawnerTableLocation, TAG_SpawnerTableRotation, TAG_SpawnerTableWaypoint,
			TAG_SpawnerTableHealth, TAG_SpawnerTableStateData, TAG_SpawnerTableMaxSpeed,
			TAG_SpawnerTableCondition, TAG_SpawnerTableRequestPool, TAG_SpawnerTableRequestAbility,
			TAG_SpawnerTableRequestNotify, TAG_SpawnerTableStartTime, TAG_SpawnerTablePreviousFrame,
			TAG_SpawnerTableTargetId, TAG_SpawnerTableLastOptimize, TAG_SpawnerTableLastMove,
			TAG_SpawnerTableCountCorridor, TAG_SpawnerTableNeedReplan, TAG_SpawnerTableCountWaypoints,
			TAG_SpawnerTableId, TAG_SpawnerTableSize
		};
	}

	FGameplayTag Location, Rotation, Waypoint, Health, State, MaxSpeed, Condition;
	FGameplayTag RequestPool, RequestAbility, RequestNotify;
	FGameplayTag StartTime, PreviousFrame, TargetId, LastOptimize, LastMove;
	FGameplayTag CountCorridor, NeedReplan, CountWaypoints, Id, Size;
};

void ConfigureSpawnerTags(FFluxPrimeCrowdsSpawnerModule& Module, const FSpawnerTableTagSet& Tags)
{
	auto Set = [](FFluxPrimeDataConfig& Config, FGameplayTag Tag, UScriptStruct* Type)
	{
		Config.EntityDataTag = Tag;
		Config.ExpectedStructType = Type;
	};
	Set(Module.DataTagConfig.EntityDataLocationConfig, Tags.Location, TBaseStructure<FVector>::Get());
	Set(Module.DataTagConfig.EntityDataRotationConfig, Tags.Rotation, TBaseStructure<FRotator>::Get());
	Set(Module.DataTagConfig.EntityDataCurrentWaypointLocationConfig, Tags.Waypoint, TBaseStructure<FVector>::Get());
	Set(Module.DataTagConfig.EntityDataHealthConfig, Tags.Health, FFluxPrimeWrapperInt16::StaticStruct());
	Set(Module.DataTagConfig.EntityDataStateConfig, Tags.State, FFluxPrimeWrapperInt8::StaticStruct());
	Set(Module.DataTagConfig.EntityDataMaxSpeedConfig, Tags.MaxSpeed, FFluxPrimeWrapperFloat::StaticStruct());
	Set(Module.DataTagConfig.EntityDataConditionConfig, Tags.Condition, FFluxPrimeWrapperBool::StaticStruct());
	Set(Module.DataTagConfig.EntityDataRequestBackToPoolConfig, Tags.RequestPool, FFluxPrimeWrapperBool::StaticStruct());
	Set(Module.DataTagConfig.EntityDataRequestAbilityConfig, Tags.RequestAbility, FFluxPrimeWrapperBool::StaticStruct());
	Set(Module.DataTagConfig.EntityDataRequestAnimationNotifyConfig, Tags.RequestNotify, FFluxPrimeWrapperInt32::StaticStruct());
	Set(Module.DataTagConfig.EntityDataStartTimeAnimationConfig, Tags.StartTime, FFluxPrimeWrapperFloat::StaticStruct());
	Set(Module.DataTagConfig.EntityDataPreviousAnimationFrameConfig, Tags.PreviousFrame, FFluxPrimeWrapperFloat::StaticStruct());
	Set(Module.DataTagConfig.EntityDataTargetIdConfig, Tags.TargetId, FFluxPrimeWrapperInt16::StaticStruct());
	Set(Module.DataTagConfig.EntityDataLastOptimizeTimeConfig, Tags.LastOptimize, FFluxPrimeWrapperFloat::StaticStruct());
	Set(Module.DataTagConfig.EntityDataLastMoveTargetTimeConfig, Tags.LastMove, FFluxPrimeWrapperFloat::StaticStruct());
	Set(Module.DataTagConfig.EntityDataCountCorridorConfig, Tags.CountCorridor, FFluxPrimeWrapperUint8::StaticStruct());
	Set(Module.DataTagConfig.EntityDataRequestNeedReplanConfig, Tags.NeedReplan, FFluxPrimeWrapperBool::StaticStruct());
	Set(Module.DataTagConfig.EntityDataCountWaypointsConfig, Tags.CountWaypoints, FFluxPrimeWrapperUint8::StaticStruct());
	Set(Module.DataTagConfig.EntityDataIdConfig, Tags.Id, FFluxPrimeWrapperInt16::StaticStruct());
}

void FillSpawnerTableStore(FFluxPrimeArchetypeDataStore& Store, const FSpawnerTableTagSet& Tags, const int32 Capacity)
{
	Store.SetTotalEntityCount(Capacity);
	Store.SetActiveEntityCount(0);

	Store.AddBuffer(Tags.Location, TBaseStructure<FVector>::Get(), sizeof(FVector), Capacity);
	Store.AddBuffer(Tags.Rotation, TBaseStructure<FRotator>::Get(), sizeof(FRotator), Capacity);
	Store.AddBuffer(Tags.Waypoint, TBaseStructure<FVector>::Get(), sizeof(FVector), Capacity);
	Store.AddBuffer(Tags.Health, FFluxPrimeWrapperInt16::StaticStruct(), sizeof(FFluxPrimeWrapperInt16), Capacity);
	Store.AddBuffer(Tags.State, FFluxPrimeWrapperInt8::StaticStruct(), sizeof(FFluxPrimeWrapperInt8), Capacity);
	Store.AddBuffer(Tags.MaxSpeed, FFluxPrimeWrapperFloat::StaticStruct(), sizeof(FFluxPrimeWrapperFloat), Capacity);
	Store.AddBuffer(Tags.Condition, FFluxPrimeWrapperBool::StaticStruct(), sizeof(FFluxPrimeWrapperBool), Capacity);
	Store.AddBuffer(Tags.RequestPool, FFluxPrimeWrapperBool::StaticStruct(), sizeof(FFluxPrimeWrapperBool), Capacity);
	Store.AddBuffer(Tags.RequestAbility, FFluxPrimeWrapperBool::StaticStruct(), sizeof(FFluxPrimeWrapperBool), Capacity);
	Store.AddBuffer(Tags.RequestNotify, FFluxPrimeWrapperInt32::StaticStruct(), sizeof(FFluxPrimeWrapperInt32), Capacity);
	Store.AddBuffer(Tags.StartTime, FFluxPrimeWrapperFloat::StaticStruct(), sizeof(FFluxPrimeWrapperFloat), Capacity);
	Store.AddBuffer(Tags.PreviousFrame, FFluxPrimeWrapperFloat::StaticStruct(), sizeof(FFluxPrimeWrapperFloat), Capacity);
	Store.AddBuffer(Tags.TargetId, FFluxPrimeWrapperInt16::StaticStruct(), sizeof(FFluxPrimeWrapperInt16), Capacity);
	Store.AddBuffer(Tags.LastOptimize, FFluxPrimeWrapperFloat::StaticStruct(), sizeof(FFluxPrimeWrapperFloat), Capacity);
	Store.AddBuffer(Tags.LastMove, FFluxPrimeWrapperFloat::StaticStruct(), sizeof(FFluxPrimeWrapperFloat), Capacity);
	Store.AddBuffer(Tags.CountCorridor, FFluxPrimeWrapperUint8::StaticStruct(), sizeof(FFluxPrimeWrapperUint8), Capacity);
	Store.AddBuffer(Tags.NeedReplan, FFluxPrimeWrapperBool::StaticStruct(), sizeof(FFluxPrimeWrapperBool), Capacity);
	Store.AddBuffer(Tags.CountWaypoints, FFluxPrimeWrapperUint8::StaticStruct(), sizeof(FFluxPrimeWrapperUint8), Capacity);
	Store.AddBuffer(Tags.Id, FFluxPrimeWrapperInt16::StaticStruct(), sizeof(FFluxPrimeWrapperInt16), Capacity);
}

void AddDataStoreEntry(UFluxPrimeDataStoreConfiguration* Config, FGameplayTag Tag, UScriptStruct* Type)
{
	FFluxPrimeDataConfigEditor Entry;
	Entry.DataTag = Tag;
	Entry.StructType = Type;
	Entry.AvailableOnLocalClient = true;
	Config->DataConfigEditors.Add(Entry);
}

UFluxPrimeDataStoreConfiguration* MakeSpawnerDataStoreConfig(UObject* Outer, const FSpawnerTableTagSet& Tags)
{
	UFluxPrimeDataStoreConfiguration* Config = NewObject<UFluxPrimeDataStoreConfiguration>(Outer);
	AddDataStoreEntry(Config, Tags.Location, TBaseStructure<FVector>::Get());
	AddDataStoreEntry(Config, Tags.Rotation, TBaseStructure<FRotator>::Get());
	AddDataStoreEntry(Config, Tags.Waypoint, TBaseStructure<FVector>::Get());
	AddDataStoreEntry(Config, Tags.Health, FFluxPrimeWrapperInt16::StaticStruct());
	AddDataStoreEntry(Config, Tags.State, FFluxPrimeWrapperInt8::StaticStruct());
	AddDataStoreEntry(Config, Tags.MaxSpeed, FFluxPrimeWrapperFloat::StaticStruct());
	AddDataStoreEntry(Config, Tags.Condition, FFluxPrimeWrapperBool::StaticStruct());
	AddDataStoreEntry(Config, Tags.RequestPool, FFluxPrimeWrapperBool::StaticStruct());
	AddDataStoreEntry(Config, Tags.RequestAbility, FFluxPrimeWrapperBool::StaticStruct());
	AddDataStoreEntry(Config, Tags.RequestNotify, FFluxPrimeWrapperInt32::StaticStruct());
	AddDataStoreEntry(Config, Tags.StartTime, FFluxPrimeWrapperFloat::StaticStruct());
	AddDataStoreEntry(Config, Tags.PreviousFrame, FFluxPrimeWrapperFloat::StaticStruct());
	AddDataStoreEntry(Config, Tags.TargetId, FFluxPrimeWrapperInt16::StaticStruct());
	AddDataStoreEntry(Config, Tags.LastOptimize, FFluxPrimeWrapperFloat::StaticStruct());
	AddDataStoreEntry(Config, Tags.LastMove, FFluxPrimeWrapperFloat::StaticStruct());
	AddDataStoreEntry(Config, Tags.CountCorridor, FFluxPrimeWrapperUint8::StaticStruct());
	AddDataStoreEntry(Config, Tags.NeedReplan, FFluxPrimeWrapperBool::StaticStruct());
	AddDataStoreEntry(Config, Tags.CountWaypoints, FFluxPrimeWrapperUint8::StaticStruct());
	AddDataStoreEntry(Config, Tags.Id, FFluxPrimeWrapperInt16::StaticStruct());
	AddDataStoreEntry(Config, Tags.Size, FFluxPrimeWrapperInt16::StaticStruct());
	return Config;
}

struct FSpawnerTableTestManager : UFluxPrimeCrowdsManager
{
public:
	void Configure(UFluxPrimeModuleConfiguration* Configuration, UFluxPrimeEntityCatalogConfiguration* Catalog)
	{
		ManagerConfiguration = Configuration;
		EntityCatalogIdentity = Catalog;
	}
};
} // namespace

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeCrowdsSpawnerTableResolutionTest,
	"FluxPrime.Crowds.SpawnerTable.GlobalStateTagsResolution",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeCrowdsSpawnerTableResolutionTest::RunTest(const FString& Parameters)
{
	const FSpawnerTableTagSet Tags = FSpawnerTableTagSet::Make();
	UObject* Outer = GetTransientPackage();

	UFluxPrimeCrowdsIdentity* Identity = NewObject<UFluxPrimeCrowdsIdentity>(Outer);
	Identity->Identity = TEXT("TableSpawnTest");
	Identity->Speed = 200;
	Identity->Health = 75;

	TArray<FFluxPrimeArchetypeDataStore> Stores;
	Stores.SetNum(1);
	FillSpawnerTableStore(Stores[0], Tags, 8);

	FFluxPrimeCrowdsSpawnerModule Spawner;
	ConfigureSpawnerTags(Spawner, Tags);
	Spawner.Initialized(Stores, true);
	TestTrue(TEXT("Spawner initialized cleanly"), Spawner.IsAllDataValid);

	TMap<FName, int8> Types;
	Types.Add(Identity->Identity, 0);

	FFluxPrimeGlobalStateTable StateTable;
	StateTable.RegisterState(TAG_SpawnerTableStateIdle);   // 0
	StateTable.RegisterState(TAG_SpawnerTableStateWalk);   // 1
	StateTable.RegisterState(TAG_SpawnerTableStateAttack); // 2

	auto* StateBuffer = reinterpret_cast<FFluxPrimeWrapperInt8*>(
		Stores[0].GetRawBufferData(Stores[0].GetDataID(Tags.State)));

	// 1. Valid resolution through GlobalStateTags with getStateID intentionally null.
	FFluxPrimeCrowdsSpawnerComponentContext Context;
	Context.GlobalStateTags = StateTable.View();
	Context.getStateID = nullptr;
	Context.crowdsTypes = &Types;
	Context.identity = Identity;
	Context.location = FVector(100.0, 200.0, 0.0);
	Context.rotation = FRotator(0.0, 90.0, 0.0);
	Context.newState = TAG_SpawnerTableStateIdle;
	Context.dataStores = &Stores;

	TestTrue(TEXT("SpawnCrowd succeeds via GlobalStateTags for id 0"), Spawner.SpawnCrowd(Context));
	TestEqual(TEXT("Row 0 active after id 0 spawn"), Stores[0].GetActiveEntityCount(), 1);
	TestEqual(TEXT("Row 0 stores state id 0"), StateBuffer[0].ValueInt8, static_cast<int8>(0));

	Context.newState = TAG_SpawnerTableStateAttack;
	TestTrue(TEXT("SpawnCrowd succeeds via GlobalStateTags for id 2"), Spawner.SpawnCrowd(Context));
	TestEqual(TEXT("Row 1 active after id 2 spawn"), Stores[0].GetActiveEntityCount(), 2);
	TestEqual(TEXT("Row 1 stores state id 2"), StateBuffer[1].ValueInt8, static_cast<int8>(2));

	Context.newState = TAG_SpawnerTableStateWalk;
	Spawner.SpawnNetCrowd(Context);
	TestEqual(TEXT("SpawnNetCrowd activates row 2 via GlobalStateTags"), Stores[0].GetActiveEntityCount(), 3);
	TestEqual(TEXT("Row 2 stores state id 1"), StateBuffer[2].ValueInt8, static_cast<int8>(1));

	// 2. GlobalStateTags takes precedence over legacy getStateID without invoking it.
	bool bLegacyInvoked = false;
	FFluxPrimeCrowdsSpawnerComponentContext PrecedenceContext = Context;
	PrecedenceContext.newState = TAG_SpawnerTableStateAttack;
	PrecedenceContext.getStateID = [&bLegacyInvoked](FGameplayTag)
	{
		bLegacyInvoked = true;
		return 0;
	};
	TestTrue(TEXT("GlobalStateTags spawn succeeds when legacy callback is also set"), Spawner.SpawnCrowd(PrecedenceContext));
	TestFalse(TEXT("Legacy getStateID is not invoked when GlobalStateTags is non-empty"), bLegacyInvoked);
	TestEqual(TEXT("Row 3 uses GlobalStateTags index 2"), StateBuffer[3].ValueInt8, static_cast<int8>(2));

	// 3. Unregistered tag and invalid tag are rejected without activating a row.
	FFluxPrimeCrowdsSpawnerComponentContext UnregisteredContext = Context;
	UnregisteredContext.newState = TAG_SpawnerTableStateUnregistered;
	AddExpectedError(TEXT("does not resolve to a valid global state id \\(got -1\\)"), EAutomationExpectedErrorFlags::Contains, 1);
	TestFalse(TEXT("Unregistered state tag is rejected"), Spawner.SpawnCrowd(UnregisteredContext));
	TestEqual(TEXT("Unregistered state does not activate row"), Stores[0].GetActiveEntityCount(), 4);

	FFluxPrimeCrowdsSpawnerComponentContext EmptyTagContext = Context;
	EmptyTagContext.newState = FGameplayTag();
	AddExpectedError(TEXT("does not resolve to a valid global state id \\(got -1\\)"), EAutomationExpectedErrorFlags::Contains, 1);
	TestFalse(TEXT("Empty state tag is rejected"), Spawner.SpawnCrowd(EmptyTagContext));
	TestEqual(TEXT("Empty state tag does not activate row"), Stores[0].GetActiveEntityCount(), 4);

	// 4. Boundary: index 127 (int8::Max) succeeds; index 128 (> int8::Max) is rejected.
	TArray<FGameplayTag> OversizedTags;
	OversizedTags.SetNum(129);
	for (int32 Index = 0; Index < 127; ++Index)
	{
		OversizedTags[Index] = TAG_SpawnerTableStateIdle;
	}
	OversizedTags[127] = TAG_SpawnerTableStateAttack;
	OversizedTags[128] = TAG_SpawnerTableStateOverflow;

	FFluxPrimeCrowdsSpawnerComponentContext BoundaryContext = Context;
	BoundaryContext.GlobalStateTags = TConstArrayView<FGameplayTag>(OversizedTags);
	BoundaryContext.newState = TAG_SpawnerTableStateAttack;
	TestTrue(TEXT("Index 127 (int8::Max) succeeds"), Spawner.SpawnCrowd(BoundaryContext));
	TestEqual(TEXT("Row 4 active after boundary spawn"), Stores[0].GetActiveEntityCount(), 5);
	TestEqual(TEXT("Row 4 stores state id 127"), StateBuffer[4].ValueInt8, TNumericLimits<int8>::Max());

	BoundaryContext.newState = TAG_SpawnerTableStateOverflow;
	AddExpectedError(TEXT("does not resolve to a valid global state id \\(got 128\\)"), EAutomationExpectedErrorFlags::Contains, 1);
	TestFalse(TEXT("Index 128 (> int8::Max) is rejected"), Spawner.SpawnCrowd(BoundaryContext));
	TestEqual(TEXT("Overflow state does not activate row"), Stores[0].GetActiveEntityCount(), 5);

	// 5. Neither GlobalStateTags nor getStateID set -> unavailable lookup error.
	FFluxPrimeCrowdsSpawnerComponentContext NoLookupContext = Context;
	NoLookupContext.GlobalStateTags = {};
	NoLookupContext.getStateID = nullptr;
	AddExpectedError(TEXT("state lookup is unavailable"), EAutomationExpectedErrorFlags::Contains, 1);
	TestFalse(TEXT("Missing both GlobalStateTags and getStateID is rejected"), Spawner.SpawnCrowd(NoLookupContext));
	TestEqual(TEXT("Missing state lookup does not activate row"), Stores[0].GetActiveEntityCount(), 5);

	// 6. Legacy fallback remains operational when GlobalStateTags is empty.
	FFluxPrimeCrowdsSpawnerComponentContext LegacyContext = Context;
	LegacyContext.GlobalStateTags = {};
	LegacyContext.getStateID = [](FGameplayTag) { return 7; };
	TestTrue(TEXT("Legacy getStateID fallback succeeds when GlobalStateTags is empty"), Spawner.SpawnCrowd(LegacyContext));
	TestEqual(TEXT("Row 5 active after legacy spawn"), Stores[0].GetActiveEntityCount(), 6);
	TestEqual(TEXT("Row 5 stores legacy state id 7"), StateBuffer[5].ValueInt8, static_cast<int8>(7));

	LegacyContext.getStateID = [](FGameplayTag) { return -5; };
	AddExpectedError(TEXT("does not resolve to a valid global state id \\(got -5\\)"), EAutomationExpectedErrorFlags::Contains, 1);
	TestFalse(TEXT("Negative legacy state id (< -1) is rejected"), Spawner.SpawnCrowd(LegacyContext));
	TestEqual(TEXT("Negative legacy state id does not activate row"), Stores[0].GetActiveEntityCount(), 6);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeCrowdsCompactOrderClassTest,
	"FluxPrime.Crowds.CompactSystem.OrderClass",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeCrowdsCompactOrderClassTest::RunTest(const FString& Parameters)
{
	FFluxPrimeCrowdsCompactSystem CompactSystem;
	const FFluxPrimeBaseSystem& BaseRef = CompactSystem;

	TestTrue(TEXT("FFluxPrimeCrowdsCompactSystem returns EFluxPrimeOrderClass::Compact"),
		CompactSystem.GetOrderClass() == EFluxPrimeOrderClass::Compact);
	TestTrue(TEXT("Base virtual GetOrderClass returns EFluxPrimeOrderClass::Compact"),
		BaseRef.GetOrderClass() == EFluxPrimeOrderClass::Compact);
	TestEqual(TEXT("Compact canonical sort key is 9"),
		FluxPrimeCapabilities::GetOrderClassSortKey(BaseRef.GetOrderClass()), 9);
	TestTrue(TEXT("Compact sorts before Snapshot"),
		FluxPrimeCapabilities::GetOrderClassSortKey(BaseRef.GetOrderClass()) <
		FluxPrimeCapabilities::GetOrderClassSortKey(EFluxPrimeOrderClass::Snapshot));
	TestTrue(TEXT("Compact sorts before Neutral"),
		FluxPrimeCapabilities::GetOrderClassSortKey(BaseRef.GetOrderClass()) <
		FluxPrimeCapabilities::GetOrderClassSortKey(EFluxPrimeOrderClass::Neutral));
	TestTrue(TEXT("Compact must run before Snapshot"),
		FluxPrimeCapabilities::MustRunBeforeSnapshot(BaseRef.GetOrderClass()));
	TestTrue(TEXT("Compact must run before Interpolation"),
		FluxPrimeCapabilities::MustRunBeforeInterpolation(BaseRef.GetOrderClass()));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeCrowdsManagerTableSpawnTest,
	"FluxPrime.Crowds.Manager.TableSpawnWithoutLambdas",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeCrowdsManagerTableSpawnTest::RunTest(const FString& Parameters)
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

	const FSpawnerTableTagSet Tags = FSpawnerTableTagSet::Make();
	AActor* Owner = World->SpawnActor<AActor>();
	USceneComponent* Root = NewObject<USceneComponent>(Owner);
	Root->RegisterComponent();
	Owner->SetRootComponent(Root);

	FSpawnerTableTestManager* Manager = NewObject<FSpawnerTableTestManager>(Owner);
	Manager->RegisterComponent();

	UFluxPrimeStateConfiguration* StateConfig = NewObject<UFluxPrimeStateConfiguration>(Owner);
	{
		FFluxPrimeStateDataEditor IdleEntry;
		IdleEntry.IdentityState = TAG_SpawnerTableStateIdle;
		StateConfig->StateData.Add(IdleEntry);

		FFluxPrimeStateDataEditor WalkEntry;
		WalkEntry.IdentityState = TAG_SpawnerTableStateWalk;
		StateConfig->StateData.Add(WalkEntry);
	}

	UFluxPrimeAnimationData* AnimData = NewObject<UFluxPrimeAnimationData>(Owner);
	{
		FFluxPrimeAnimationDefinition AnimEntry;
		AnimEntry.StateTag = TAG_SpawnerTableStateIdle;
		FFluxPrimeAnimationNotify NotifyEntry;
		NotifyEntry.AnimationNotifyTag = TAG_SpawnerTableNotifyHit;
		NotifyEntry.AnimationNotifyFrame = 4;
		AnimEntry.Notifies.Add(NotifyEntry);
		AnimData->DataAnimations.Add(AnimEntry);
	}

	UStaticMesh* Mesh = NewObject<UStaticMesh>(Owner);

	UFluxPrimeCrowdsIdentity* Identity = NewObject<UFluxPrimeCrowdsIdentity>(Owner);
	Identity->Identity = TEXT("ManagerTableGrunt");
	Identity->Speed = 250;
	Identity->Health = 90;
	Identity->Size = 40;
	Identity->Mesh = Mesh;
	Identity->AnimationData = AnimData;
	Identity->StateIdentity = StateConfig;

	UFluxPrimeEntityCatalogConfiguration* Catalog = NewObject<UFluxPrimeEntityCatalogConfiguration>(Owner);
	{
		FFluxPrimeArchetypeEntityCatalog Entry;
		Entry.EntityIdentity = Identity;
		Entry.TotalEntityOnPool = 6;
		Catalog->ArchetypeEntityCatalog.Add(Entry);
	}

	UFluxPrimeDataStoreConfiguration* DataStoreConfig = MakeSpawnerDataStoreConfig(Owner, Tags);
	UFluxPrimeSystemsConfiguration* SystemsConfig = NewObject<UFluxPrimeSystemsConfiguration>(Owner);
	UFluxPrimeModuleConfiguration* ModuleConfig = NewObject<UFluxPrimeModuleConfiguration>(Owner);

	{
		FFluxPrimeCrowdsDataModule DataModule;
		FObjectProperty* RegistryProp = FindFProperty<FObjectProperty>(
			FFluxPrimeBaseDataModule::StaticStruct(), TEXT("DataStoreIdentity"));
		TestNotNull(TEXT("DataStoreIdentity property exists"), RegistryProp);
		RegistryProp->SetObjectPropertyValue_InContainer(&DataModule, DataStoreConfig);
		DataModule.DataTagConfig.EntityDataLocationConfig.EntityDataTag = Tags.Location;
		DataModule.DataTagConfig.EntityDataLocationConfig.ExpectedStructType = TBaseStructure<FVector>::Get();
		DataModule.DataTagConfig.EntityDataRotationConfig.EntityDataTag = Tags.Rotation;
		DataModule.DataTagConfig.EntityDataRotationConfig.ExpectedStructType = TBaseStructure<FRotator>::Get();
		DataModule.DataTagConfig.EntityDataIdConfig.EntityDataTag = Tags.Id;
		DataModule.DataTagConfig.EntityDataIdConfig.ExpectedStructType = FFluxPrimeWrapperInt16::StaticStruct();
		DataModule.DataTagConfig.EntityDataSizeConfig.EntityDataTag = Tags.Size;
		DataModule.DataTagConfig.EntityDataSizeConfig.ExpectedStructType = FFluxPrimeWrapperInt16::StaticStruct();
		ModuleConfig->ModuleFragments.Add(FInstancedStruct::Make(DataModule));
	}
	{
		FFluxPrimeCrowdsSystemsModule SystemsModule;
		FObjectProperty* SystemsProp = FindFProperty<FObjectProperty>(
			FFluxPrimeCrowdsSystemsModule::StaticStruct(), TEXT("SystemsConfiguration"));
		TestNotNull(TEXT("SystemsConfiguration property exists"), SystemsProp);
		SystemsProp->SetObjectPropertyValue_InContainer(&SystemsModule, SystemsConfig);
		ModuleConfig->ModuleFragments.Add(FInstancedStruct::Make(SystemsModule));
	}
	{
		FFluxPrimeCrowdsSpawnerModule SpawnerModule;
		ConfigureSpawnerTags(SpawnerModule, Tags);
		ModuleConfig->ModuleFragments.Add(FInstancedStruct::Make(SpawnerModule));
	}

	Manager->Configure(ModuleConfig, Catalog);
	Manager->PreLoading();

	TestEqual(TEXT("BaseManager StateTable holds 2 states"), Manager->GetStateTable().Num(), 2);
	TestEqual(TEXT("StateTable resolves Idle to 0"), Manager->GetStateTable().FindStateID(TAG_SpawnerTableStateIdle), 0);
	TestEqual(TEXT("StateTable resolves Walk to 1"), Manager->GetStateTable().FindStateID(TAG_SpawnerTableStateWalk), 1);
	TestEqual(TEXT("BaseManager NotifyTags holds 1 notify"), Manager->GetNotifyTags().Num(), 1);
	TestTrue(TEXT("BaseManager NotifyTags contains Hit"), Manager->GetNotifyTags()[0] == TAG_SpawnerTableNotifyHit);

	// Re-initialization resets both tables cleanly without accumulating stale/duplicate entries.
	Manager->PreLoading();
	TestEqual(TEXT("Re-init keeps StateTable count at 2"), Manager->GetStateTable().Num(), 2);
	TestEqual(TEXT("Re-init keeps NotifyTags count at 1"), Manager->GetNotifyTags().Num(), 1);

	int32 DispatchedCount = 0;
	FFluxPrimeCrowdsSpawnActionPayload LastDispatchedAction;
	Manager->OutboundPayload.BindLambda([&DispatchedCount, &LastDispatchedAction](const FInstancedStruct& Payload)
	{
		if (const FFluxPrimeCrowdsSpawnActionPayload* Action = Payload.GetPtr<FFluxPrimeCrowdsSpawnActionPayload>())
		{
			++DispatchedCount;
			LastDispatchedAction = *Action;
		}
	});

	// Authoritative RequestAction path uses GlobalStateTags directly.
	FFluxPrimeCrowdsSpawnPayload SpawnRequest;
	SpawnRequest.Identity = Identity;
	SpawnRequest.TotalEntityToSpawn = 2;
	SpawnRequest.Location = FVector(10.0, 20.0, 0.0);
	SpawnRequest.RandomBoundingBox = FVector::ZeroVector;
	SpawnRequest.Rotation = FRotator(0.0, 45.0, 0.0);
	SpawnRequest.NewState = TAG_SpawnerTableStateWalk;
	Manager->RequestAction(FInstancedStruct::Make(SpawnRequest));

	const TArray<FFluxPrimeArchetypeDataStore>& Stores = Manager->GetDataStores();
	if (!TestEqual(TEXT("One archetype DataStore initialized"), Stores.Num(), 1))
	{
		return false;
	}
	TestEqual(TEXT("RequestAction spawned 2 rows"), Stores[0].GetActiveEntityCount(), 2);
	TestEqual(TEXT("Outbound SpawnAction dispatched once"), DispatchedCount, 1);
	TestEqual(TEXT("Outbound SpawnAction carries 2 locations"), LastDispatchedAction.Locations.Num(), 2);

	const auto* StateBuffer = reinterpret_cast<const FFluxPrimeWrapperInt8*>(
		Stores[0].GetRawBufferData(Stores[0].GetDataID(Tags.State)));
	TestEqual(TEXT("Row 0 spawned with Walk state id 1"), StateBuffer[0].ValueInt8, static_cast<int8>(1));
	TestEqual(TEXT("Row 1 spawned with Walk state id 1"), StateBuffer[1].ValueInt8, static_cast<int8>(1));

	// Replicated HandleSpawnAction path uses GlobalStateTags directly.
	FFluxPrimeCrowdsSpawnActionPayload NetAction;
	NetAction.Identity = Identity;
	NetAction.Locations.Add(FVector_NetQuantize10(30.0, 40.0, 0.0));
	NetAction.Rotation = FRotator(0.0, 180.0, 0.0);
	NetAction.NewState = TAG_SpawnerTableStateIdle;
	Manager->OnNetPayload(FInstancedStruct::Make(NetAction));

	TestEqual(TEXT("HandleSpawnAction spawned 3rd row"), Stores[0].GetActiveEntityCount(), 3);
	TestEqual(TEXT("Row 2 spawned with Idle state id 0"), StateBuffer[2].ValueInt8, static_cast<int8>(0));

	// Unregistered state tag fails cleanly without spawning or dispatching.
	SpawnRequest.NewState = TAG_SpawnerTableStateUnregistered;
	SpawnRequest.TotalEntityToSpawn = 1;
	AddExpectedError(TEXT("does not resolve to a valid global state id \\(got -1\\)"), EAutomationExpectedErrorFlags::Contains, 1);
	Manager->RequestAction(FInstancedStruct::Make(SpawnRequest));
	TestEqual(TEXT("Unregistered RequestAction spawns no rows"), Stores[0].GetActiveEntityCount(), 3);
	TestEqual(TEXT("Unregistered RequestAction dispatches no outbound payload"), DispatchedCount, 1);

	return true;
}
#endif
