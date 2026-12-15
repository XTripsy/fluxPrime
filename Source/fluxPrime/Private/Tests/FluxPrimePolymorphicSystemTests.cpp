#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Engine/World.h"
#include "Framework/Configurations/FluxPrimeSystemsConfiguration.h"
#include "Framework/Core/FluxPrimeDataStore.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperBool.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperFloat.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperInt.h"
#include "Framework/Modules/FluxPrimeSystemsModule.h"
#include "Framework/Systems/FluxPrimeBaseSystem.h"
#include "Framework/Systems/FluxPrimeSystemInitContext.h"
#include "Generics/Data/FluxPrimeNavigationData.h"
#include "Generics/Systems/FluxPrimeBoidsSystem.h"
#include "Generics/Systems/FluxPrimeHealthSystem.h"
#include "Generics/Systems/FluxPrimeMovementSystem.h"
#include "Generics/Systems/FluxPrimeSpatialGridSystem.h"
#include "Generics/Systems/FluxPrimeVisualInterpolationSystem.h"
#include "Generics/Systems/Navigation/FluxPrimeNavigationSystem.h"
#include "FluxPrimePolymorphicSystemTestTypes.h"
#include "NativeGameplayTags.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"

UE_DEFINE_GAMEPLAY_TAG_STATIC(TagPolyCounter, "FluxPrime.Test.Polymorphic.Counter");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagPolyMissing, "FluxPrime.Test.Polymorphic.Missing");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagPolyStateIdle, "FluxPrime.Test.Polymorphic.State.Idle");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagPolyStateWalk, "FluxPrime.Test.Polymorphic.State.Walk");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagPolyNotifyHit, "FluxPrime.Test.Polymorphic.Notify.Hit");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagPolyAlive, "FluxPrime.Test.Polymorphic.Alive");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagPolyHealth, "FluxPrime.Test.Polymorphic.Health");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagPolyDamage, "FluxPrime.Test.Polymorphic.Damage");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagPolyLoc, "FluxPrime.Test.Polymorphic.Location");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagPolyPrevLoc, "FluxPrime.Test.Polymorphic.PrevLocation");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagPolyRot, "FluxPrime.Test.Polymorphic.Rotation");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagPolyAccel, "FluxPrime.Test.Polymorphic.Acceleration");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagPolyVel, "FluxPrime.Test.Polymorphic.Velocity");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagPolySize, "FluxPrime.Test.Polymorphic.Size");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagPolyCell, "FluxPrime.Test.Polymorphic.CellId");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagPolyTarget, "FluxPrime.Test.Polymorphic.TargetLocation");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagPolyWaypoint, "FluxPrime.Test.Polymorphic.CurrentWaypoint");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagPolyMaxSpeed, "FluxPrime.Test.Polymorphic.MaxSpeed");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagPolyCorridors, "FluxPrime.Test.Polymorphic.Corridors");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagPolyLastReplan, "FluxPrime.Test.Polymorphic.LastReplan");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagPolyLastMove, "FluxPrime.Test.Polymorphic.LastMove");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagPolyWaitTime, "FluxPrime.Test.Polymorphic.WaitTime");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagPolyLastOptTime, "FluxPrime.Test.Polymorphic.LastOptTime");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagPolyLastMoveTargetTime, "FluxPrime.Test.Polymorphic.LastMoveTargetTime");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagPolyCountCorridor, "FluxPrime.Test.Polymorphic.CountCorridor");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagPolyNeedReplan, "FluxPrime.Test.Polymorphic.NeedReplan");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagPolyWaypoints, "FluxPrime.Test.Polymorphic.Waypoints");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TagPolyCountWaypoints, "FluxPrime.Test.Polymorphic.CountWaypoints");

namespace
{
FFluxPrimeDataConfig MakeDataConfig(const FGameplayTag Tag, UScriptStruct* StructType)
{
	FFluxPrimeDataConfig Config;
	Config.EntityDataTag = Tag;
	Config.ExpectedStructType = StructType;
	return Config;
}

template <typename TPropertyValue>
void SetStructField(UScriptStruct* OwnerStruct, void* Instance, const TCHAR* FieldName, const TPropertyValue& Value)
{
	FProperty* Property = FindFProperty<FProperty>(OwnerStruct, FieldName);
	check(Property);
	*Property->ContainerPtrToValuePtr<TPropertyValue>(Instance) = Value;
}

FFluxPrimeSpatialGridSystem* FindGridProp(UScriptStruct* OwnerStruct, void* Instance)
{
	FStructProperty* Prop = FindFProperty<FStructProperty>(OwnerStruct, TEXT("SpatialGridSystem"));
	if (!Prop || Prop->Struct != FFluxPrimeSpatialGridSystem::StaticStruct())
	{
		return nullptr;
	}
	return Prop->ContainerPtrToValuePtr<FFluxPrimeSpatialGridSystem>(Instance);
}

void ConfigureSharedGrid(FFluxPrimeSpatialGridSystem& Grid, const FGameplayTag LocTag, const FGameplayTag CellTag)
{
	FSpatialGridSystemDataTagConfig Config;
	Config.EntityDataLocationConfig.EntityDataTag = LocTag;
	Config.EntityDataLocationConfig.ExpectedStructType = TBaseStructure<FVector>::Get();
	Config.EntityDataCellIdConfig.EntityDataTag = CellTag;
	Config.EntityDataCellIdConfig.ExpectedStructType = FFluxPrimeWrapperInt32::StaticStruct();
	SetStructField(FFluxPrimeSpatialGridSystem::StaticStruct(), &Grid, TEXT("DataTagConfig"), Config);
	SetStructField(FFluxPrimeSpatialGridSystem::StaticStruct(), &Grid, TEXT("CellSize"), 200.0f);
	SetStructField(FFluxPrimeSpatialGridSystem::StaticStruct(), &Grid, TEXT("CellWidth"), 20);
	SetStructField(FFluxPrimeSpatialGridSystem::StaticStruct(), &Grid, TEXT("CellHeight"), 20);
}
} // namespace

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FFluxPrimePolymorphicBaseContractsTest,
	"FluxPrime.Core.PolymorphicSystem.BaseContractsAndGenericRegistration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimePolymorphicBaseContractsTest::RunTest(const FString& Parameters)
{
	// 1. FFluxPrimeBaseModule::GetDataConsumers default no-op vs override.
	{
		FFluxPrimeBaseModule BaseModule;
		TArray<FFluxPrimeDataConsumer> Consumers;
		BaseModule.GetDataConsumers(Consumers);
		TestEqual(TEXT("Base module GetDataConsumers emits nothing by default"), Consumers.Num(), 0);

		FFluxPrimeTestGenericBaseModule DerivedModule;
		DerivedModule.DeclaredConsumerTag = TagPolyCounter;
		DerivedModule.GetDataConsumers(Consumers);
		TestEqual(TEXT("Derived module GetDataConsumers emits declared consumer"), Consumers.Num(), 1);
		TestEqual(TEXT("Consumer tag matches"), Consumers[0].Config.EntityDataTag, TagPolyCounter.GetTag());
	}

	// 2. RegisterSystemGeneric dispatches ExecuteSystem polymorphically via 1 virtual call per frame.
	{
		TArray<FFluxPrimeArchetypeDataStore> Stores;
		Stores.Emplace();
		Stores[0].SetTotalEntityCount(4);
		Stores[0].SetActiveEntityCount(2);
		Stores[0].AddBuffer(TagPolyCounter, FFluxPrimeWrapperInt32::StaticStruct(), sizeof(FFluxPrimeWrapperInt32), 4);

		int16 CounterID = INDEX_NONE;
		TestTrue(TEXT("Counter tag resolves"), Stores[0].TryResolveTag(TagPolyCounter, FFluxPrimeWrapperInt32::StaticStruct(), CounterID));
		auto* CounterBuf = reinterpret_cast<FFluxPrimeWrapperInt32*>(Stores[0].GetRawBufferData(CounterID));
		CounterBuf[0].ValueInt32 = 10;
		CounterBuf[1].ValueInt32 = 20;
		CounterBuf[2].ValueInt32 = 99; // inactive slot must remain untouched

		FInstancedStruct CustomFragment = FInstancedStruct::Make<FFluxPrimeTestTier2CustomSystem>();
		auto& CustomSys = CustomFragment.GetMutable<FFluxPrimeTestTier2CustomSystem>();
		CustomSys.CounterConfig = MakeDataConfig(TagPolyCounter, FFluxPrimeWrapperInt32::StaticStruct());
		CustomSys.IncrementPerTick = 7;

		FFluxPrimeSystemInitContext InitCtx;
		InitCtx.DataStores = &Stores;
		InitCtx.bHasAuthority = true;
		CustomFragment.GetMutable<FFluxPrimeBaseSystem>().InitializeSystem(InitCtx);
		TestTrue(TEXT("Custom system initialized cleanly"), CustomSys.IsAllDataValid);

		FFluxPrimeTestGenericBaseModule Module;
		Module.BeginTestRegistration(2);

		// Non-system and empty structs must be rejected gracefully.
		FInstancedStruct EmptyFragment;
		FInstancedStruct WrongFragment = FInstancedStruct::Make<FFluxPrimeWrapperInt32>();
		AddExpectedError(TEXT("does not derive from FFluxPrimeBaseSystem"), EAutomationExpectedErrorFlags::Contains, 2);
		TestEqual(TEXT("Empty struct rejected by RegisterSystemGeneric"), Module.AddGenericSystem(EmptyFragment), INDEX_NONE);
		TestEqual(TEXT("Non-system struct rejected by RegisterSystemGeneric"), Module.AddGenericSystem(WrongFragment), INDEX_NONE);

		const int32 RegisteredIndex = Module.AddGenericSystem(CustomFragment);
		TestEqual(TEXT("Valid custom system registered at index 0"), RegisteredIndex, 0);
		TestEqual(TEXT("Executor count matches valid registrations"), Module.GetRegisteredExecutorCount(), 1);
		Module.FinishTestRegistration();

		Module.ExecuteModule(0.016f, Stores);
		TestEqual(TEXT("Generic executor invoked ExecuteSystem once"), CustomSys.ExecuteCallCount, 1);
		TestTrue(TEXT("DeltaTime forwarded accurately"), FMath::IsNearlyEqual(CustomSys.LastDeltaTime, 0.016f));
		TestEqual(TEXT("Row 0 incremented"), CounterBuf[0].ValueInt32, 17);
		TestEqual(TEXT("Row 1 incremented"), CounterBuf[1].ValueInt32, 27);
		TestEqual(TEXT("Inactive row 2 untouched"), CounterBuf[2].ValueInt32, 99);
	}

	// 3. Stale UFluxPrimeDataStoreIdentity log string fixed to UFluxPrimeDataStoreConfiguration.
	{
		TArray<FFluxPrimeArchetypeDataStore> Stores;
		Stores.Emplace();
		Stores[0].SetTotalEntityCount(2);

		FFluxPrimeTestTier2CustomSystem MissingTagSystem;
		MissingTagSystem.CounterConfig = MakeDataConfig(TagPolyMissing, FFluxPrimeWrapperInt32::StaticStruct());

		FFluxPrimeSystemInitContext InitCtx;
		InitCtx.DataStores = &Stores;

		AddExpectedError(TEXT("Add the tag and its struct to UFluxPrimeDataStoreConfiguration."), EAutomationExpectedErrorFlags::Contains, 1);
		MissingTagSystem.InitializeSystem(InitCtx);
		TestFalse(TEXT("Missing tag marks IsAllDataValid false"), MissingTagSystem.IsAllDataValid);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FFluxPrimeSystemsModuleCustomTier2LifecycleTest,
	"FluxPrime.Core.PolymorphicSystem.SystemsModuleCustomTier2Lifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeSystemsModuleCustomTier2LifecycleTest::RunTest(const FString& Parameters)
{
	// 1. Domain neutrality and role contract.
	FFluxPrimeSystemsModule SystemsModule;
	TestEqual(TEXT("Generic SystemsModule domain is NAME_None"), SystemsModule.GetDomainName(), NAME_None);
	TestEqual(TEXT("Generic SystemsModule role is Systems"), SystemsModule.GetModuleRole(), EFluxPrimeModuleRole::Systems);

	// 2. Null-config / null-datastore / count-mismatch guards.
	{
		TArray<FFluxPrimeArchetypeDataStore> EmptyStores;
		FFluxPrimeSystemInitContext Ctx;
		Ctx.DataStores = &EmptyStores;

		AddExpectedError(TEXT("SystemsConfiguration is not set"), EAutomationExpectedErrorFlags::Contains, 1);
		SystemsModule.InitializeSystems(Ctx);
		TestFalse(TEXT("Null SystemsConfiguration leaves module invalid"), SystemsModule.IsAllDataValid);
	}

	UFluxPrimeSystemsConfiguration* Config = NewObject<UFluxPrimeSystemsConfiguration>(GetTransientPackage());
	Config->MeshOrientation.ForwardYawOffsetDegrees = -90.0f;
	SystemsModule.SetSystemsConfiguration(Config);
	TestEqual(TEXT("GetSystemsConfiguration returns assigned asset"), SystemsModule.GetSystemsConfiguration(), static_cast<const UFluxPrimeSystemsConfiguration*>(Config));

	{
		FFluxPrimeSystemInitContext NullStoresCtx;
		AddExpectedError(TEXT("DataStores is null"), EAutomationExpectedErrorFlags::Contains, 1);
		SystemsModule.InitializeSystems(NullStoresCtx);
		TestFalse(TEXT("Null DataStores leaves module invalid"), SystemsModule.IsAllDataValid);
	}

	{
		TArray<FFluxPrimeArchetypeDataStore> OneStore;
		OneStore.Emplace();
		TArray<FFluxPrimeArchetypeEntityCatalog> TwoCatalogs;
		TwoCatalogs.SetNum(2);

		FFluxPrimeSystemInitContext MismatchCtx;
		MismatchCtx.DataStores = &OneStore;
		MismatchCtx.EntityCatalog = &TwoCatalogs;
		AddExpectedError(TEXT("EntityCatalog count"), EAutomationExpectedErrorFlags::Contains, 1);
		SystemsModule.InitializeSystems(MismatchCtx);
		TestFalse(TEXT("Mismatched EntityCatalog leaves module invalid"), SystemsModule.IsAllDataValid);
	}

	// 3. Full Tier-2 custom + shipped core system lifecycle on Server authority.
	TArray<FFluxPrimeArchetypeDataStore> Stores;
	Stores.Emplace();
	Stores[0].SetTotalEntityCount(4);
	Stores[0].SetActiveEntityCount(2);
	Stores[0].AddBuffer(TagPolyCounter, FFluxPrimeWrapperInt32::StaticStruct(), sizeof(FFluxPrimeWrapperInt32), 4);
	Stores[0].AddBuffer(TagPolyAlive, FFluxPrimeWrapperBool::StaticStruct(), sizeof(FFluxPrimeWrapperBool), 4);
	Stores[0].AddBuffer(TagPolyHealth, FFluxPrimeWrapperInt16::StaticStruct(), sizeof(FFluxPrimeWrapperInt16), 4);
	Stores[0].AddBuffer(TagPolyDamage, FFluxPrimeWrapperInt16::StaticStruct(), sizeof(FFluxPrimeWrapperInt16), 4);
	Stores[0].AddBuffer(TagPolyLoc, TBaseStructure<FVector>::Get(), sizeof(FVector), 4);
	Stores[0].AddBuffer(TagPolyRot, TBaseStructure<FRotator>::Get(), sizeof(FRotator), 4);
	Stores[0].AddBuffer(TagPolyAccel, TBaseStructure<FVector>::Get(), sizeof(FVector), 4);
	Stores[0].AddBuffer(TagPolyVel, TBaseStructure<FVector>::Get(), sizeof(FVector), 4);
	Stores[0].AddBuffer(TagPolyWaypoint, TBaseStructure<FVector>::Get(), sizeof(FVector), 4);
	Stores[0].AddBuffer(TagPolyMaxSpeed, FFluxPrimeWrapperFloat::StaticStruct(), sizeof(FFluxPrimeWrapperFloat), 4);

	int16 CounterID = INDEX_NONE;
	int16 AliveID = INDEX_NONE;
	int16 HealthID = INDEX_NONE;
	int16 DamageID = INDEX_NONE;
	TestTrue(TEXT("Counter resolves"), Stores[0].TryResolveTag(TagPolyCounter, FFluxPrimeWrapperInt32::StaticStruct(), CounterID));
	TestTrue(TEXT("Alive resolves"), Stores[0].TryResolveTag(TagPolyAlive, FFluxPrimeWrapperBool::StaticStruct(), AliveID));
	TestTrue(TEXT("Health resolves"), Stores[0].TryResolveTag(TagPolyHealth, FFluxPrimeWrapperInt16::StaticStruct(), HealthID));
	TestTrue(TEXT("Damage resolves"), Stores[0].TryResolveTag(TagPolyDamage, FFluxPrimeWrapperInt16::StaticStruct(), DamageID));

	auto* Counters = reinterpret_cast<FFluxPrimeWrapperInt32*>(Stores[0].GetRawBufferData(CounterID));
	auto* Alives = reinterpret_cast<FFluxPrimeWrapperBool*>(Stores[0].GetRawBufferData(AliveID));
	auto* Healths = reinterpret_cast<FFluxPrimeWrapperInt16*>(Stores[0].GetRawBufferData(HealthID));
	auto* Damages = reinterpret_cast<FFluxPrimeWrapperInt16*>(Stores[0].GetRawBufferData(DamageID));
	Counters[0].ValueInt32 = 1;
	Counters[1].ValueInt32 = 2;
	Alives[0].ValueBool = true;
	Alives[1].ValueBool = true;
	Healths[0].ValueInt16 = 100;
	Healths[1].ValueInt16 = 50;
	Damages[0].ValueInt16 = 25;
	Damages[1].ValueInt16 = 60;

	// Build SystemsConfiguration: Custom Server -> Health -> Movement -> Custom Snapshot -> Duplicate Custom -> Client-Only Custom.
	Config->SystemFragments.Reset();

	{
		FInstancedStruct CustomServer = FInstancedStruct::Make<FFluxPrimeTestTier2CustomSystem>();
		auto& Sys = CustomServer.GetMutable<FFluxPrimeTestTier2CustomSystem>();
		Sys.AvailableOnLocalServer = true;
		Sys.AvailableOnLocalClient = false;
		Sys.CustomOrderClass = EFluxPrimeOrderClass::PreSimulation;
		Sys.CounterConfig = MakeDataConfig(TagPolyCounter, FFluxPrimeWrapperInt32::StaticStruct());
		Sys.IncrementPerTick = 5;
		Config->SystemFragments.Add(MoveTemp(CustomServer));
	}

	{
		FInstancedStruct HealthFrag = FInstancedStruct::Make<FFluxPrimeHealthSystem>();
		auto& HealthSys = HealthFrag.GetMutable<FFluxPrimeHealthSystem>();
		HealthSys.AvailableOnLocalServer = true;
		HealthSys.AvailableOnLocalClient = false;
		FHealthSystemDataTagConfig HealthCfg;
		HealthCfg.EntityDataConditionAliveConfig = MakeDataConfig(TagPolyAlive, FFluxPrimeWrapperBool::StaticStruct());
		HealthCfg.EntityDataHealthConfig = MakeDataConfig(TagPolyHealth, FFluxPrimeWrapperInt16::StaticStruct());
		HealthCfg.EntityDataDamageTakenConfig = MakeDataConfig(TagPolyDamage, FFluxPrimeWrapperInt16::StaticStruct());
		SetStructField(FFluxPrimeHealthSystem::StaticStruct(), &HealthSys, TEXT("DataTagConfig"), HealthCfg);
		Config->SystemFragments.Add(MoveTemp(HealthFrag));
	}

	{
		FInstancedStruct MoveFrag = FInstancedStruct::Make<FFluxPrimeMovementSystem>();
		auto& MoveSys = MoveFrag.GetMutable<FFluxPrimeMovementSystem>();
		MoveSys.AvailableOnLocalServer = true;
		MoveSys.AvailableOnLocalClient = false;
		MoveSys.DataTagConfig.EntityDataLocationConfig = MakeDataConfig(TagPolyLoc, TBaseStructure<FVector>::Get());
		MoveSys.DataTagConfig.EntityDataRotationConfig = MakeDataConfig(TagPolyRot, TBaseStructure<FRotator>::Get());
		MoveSys.DataTagConfig.EntityDataAccelerationConfig = MakeDataConfig(TagPolyAccel, TBaseStructure<FVector>::Get());
		MoveSys.DataTagConfig.EntityDataVelocityConfig = MakeDataConfig(TagPolyVel, TBaseStructure<FVector>::Get());
		MoveSys.DataTagConfig.EntityDataCurrentWaypointConfig = MakeDataConfig(TagPolyWaypoint, TBaseStructure<FVector>::Get());
		MoveSys.DataTagConfig.EntityDataMaxSpeedConfig = MakeDataConfig(TagPolyMaxSpeed, FFluxPrimeWrapperFloat::StaticStruct());
		Config->SystemFragments.Add(MoveTemp(MoveFrag));
	}

	{
		FInstancedStruct SnapFrag = FInstancedStruct::Make<FFluxPrimeTestTier2SnapshotSystem>();
		auto& SnapSys = SnapFrag.GetMutable<FFluxPrimeTestTier2SnapshotSystem>();
		SnapSys.AvailableOnLocalServer = true;
		SnapSys.AvailableOnLocalClient = true;
		Config->SystemFragments.Add(MoveTemp(SnapFrag));
	}

	{
		FInstancedStruct CustomSecond = FInstancedStruct::Make<FFluxPrimeTestTier2CustomSystem>();
		auto& Sys = CustomSecond.GetMutable<FFluxPrimeTestTier2CustomSystem>();
		Sys.AvailableOnLocalServer = true;
		Sys.AvailableOnLocalClient = false;
		Sys.CustomOrderClass = EFluxPrimeOrderClass::Neutral;
		Sys.CounterConfig = MakeDataConfig(TagPolyCounter, FFluxPrimeWrapperInt32::StaticStruct());
		Sys.IncrementPerTick = 3;
		Config->SystemFragments.Add(MoveTemp(CustomSecond));
	}

	{
		FInstancedStruct CustomClientOnly = FInstancedStruct::Make<FFluxPrimeTestTier2CustomSystem>();
		auto& Sys = CustomClientOnly.GetMutable<FFluxPrimeTestTier2CustomSystem>();
		Sys.AvailableOnLocalServer = false;
		Sys.AvailableOnLocalClient = true;
		Sys.CustomOrderClass = EFluxPrimeOrderClass::Neutral;
		Sys.CounterConfig = MakeDataConfig(TagPolyCounter, FFluxPrimeWrapperInt32::StaticStruct());
		Sys.IncrementPerTick = 100;
		Config->SystemFragments.Add(MoveTemp(CustomClientOnly));
	}

	TArray<FGameplayTag> StateTags = { TagPolyStateIdle, TagPolyStateWalk };
	TArray<FGameplayTag> NotifyTags = { TagPolyNotifyHit };
	FOnFluxPrimePayload Outbound;

	FFluxPrimeSystemInitContext ServerCtx;
	ServerCtx.DataStores = &Stores;
	ServerCtx.Outbound = &Outbound;
	ServerCtx.GlobalStateTags = StateTags;
	ServerCtx.GlobalNotifyTags = NotifyTags;
	ServerCtx.bHasAuthority = true;

	SystemsModule.InitializeSystems(ServerCtx);
	TestTrue(TEXT("Server init succeeded"), SystemsModule.IsAllDataValid);
	TestEqual(TEXT("Server registered 5 active systems (skipped client-only)"), SystemsModule.GetRegisteredSystemCount(), 5);
	TestFalse(TEXT("Zero child init failures on server"), SystemsModule.HasFailedSystemInit());
	TestFalse(TEXT("Zero order violations on valid server profile"), SystemsModule.HasOrderViolations());

	TArray<FFluxPrimeTestTier2CustomSystem*> CustomSystems;
	SystemsModule.GetSystems(CustomSystems);
	TestEqual(TEXT("GetSystems returns both server custom instances in order"), CustomSystems.Num(), 2);
	if (CustomSystems.Num() == 2)
	{
		TestEqual(TEXT("First custom system initialized once"), CustomSystems[0]->InitCallCount, 1);
		TestEqual(TEXT("First custom system saw 2 GlobalStateTags"), CustomSystems[0]->CapturedStateTagCount, 2);
		TestEqual(TEXT("First custom system saw 1 GlobalNotifyTag"), CustomSystems[0]->CapturedNotifyTagCount, 1);
		TestTrue(TEXT("First custom system saw Outbound"), CustomSystems[0]->bSawOutbound);
		TestTrue(TEXT("First custom system inherited SystemsConfiguration MeshOrientation"), CustomSystems[0]->bSawMeshOrientation);
		TestTrue(TEXT("MeshOrientation yaw offset matches SystemsConfiguration"), FMath::IsNearlyEqual(CustomSystems[0]->CapturedMeshYawOffset, -90.0f));
		TestTrue(TEXT("First custom system captured server authority"), CustomSystems[0]->bCapturedAuthority);
		TestEqual(TEXT("BindPresentationRelocator invoked once on custom system"), CustomSystems[0]->BindRelocatorCallCount, 1);
		TestFalse(TEXT("No animation system -> relocator unbound"), CustomSystems[0]->bHasBoundRelocator);
		TestEqual(TEXT("First custom increment preserved"), CustomSystems[0]->IncrementPerTick, 5);
		TestEqual(TEXT("Second custom increment preserved"), CustomSystems[1]->IncrementPerTick, 3);
	}

	FFluxPrimeMovementSystem* MovePtr = SystemsModule.GetSystem<FFluxPrimeMovementSystem>();
	TestNotNull(TEXT("MovementSystem resolved"), MovePtr);
	if (MovePtr)
	{
		TestTrue(TEXT("MovementSystem MeshOrientation points to SystemsConfiguration"),
			MovePtr->MeshOrientation == &Config->MeshOrientation);
	}

	// Base-class query GetSystem<FFluxPrimeSnapshotSystem>() must find custom snapshot subclass.
	FFluxPrimeSnapshotSystem* BaseSnapPtr = SystemsModule.GetSystem<FFluxPrimeSnapshotSystem>();
	FFluxPrimeTestTier2SnapshotSystem* DerivedSnapPtr = SystemsModule.GetSystem<FFluxPrimeTestTier2SnapshotSystem>();
	TestNotNull(TEXT("Base SnapshotSystem query finds Tier-2 snapshot subclass"), BaseSnapPtr);
	TestTrue(TEXT("Base and derived snapshot pointers match"), BaseSnapPtr == DerivedSnapPtr);
	if (DerivedSnapPtr)
	{
		TestEqual(TEXT("OnSnapshotInitialized fired once"), DerivedSnapPtr->SnapshotHookInitCount, 1);
		TestEqual(TEXT("Polymorphic InitializeSystem also fired on Snapshot subclass"), DerivedSnapPtr->PolymorphicInitCount, 1);
		TestEqual(TEXT("Snapshot subclass received GlobalStateTags"), DerivedSnapPtr->CapturedStateTags, 2);
	}

	// Execute one server frame: both custom systems (+5 and +3 = +8) and HealthSystem (-25, -60) must run.
	SystemsModule.ExecuteModule(0.05f, Stores);
	TestEqual(TEXT("Row 0 counter incremented by both custom systems (+5 +3)"), Counters[0].ValueInt32, 9);
	TestEqual(TEXT("Row 1 counter incremented by both custom systems (+5 +3)"), Counters[1].ValueInt32, 10);
	TestEqual(TEXT("Row 0 health reduced by HealthSystem"), Healths[0].ValueInt16, static_cast<int16>(75));
	TestTrue(TEXT("Row 0 remains alive"), Alives[0].ValueBool);
	TestEqual(TEXT("Row 1 health reduced to -10"), Healths[1].ValueInt16, static_cast<int16>(-10));
	TestFalse(TEXT("Row 1 marked dead"), Alives[1].ValueBool);

	// 4. Re-initialize on Client authority: only Snapshot + Client-Only Custom system should register.
	FFluxPrimeSystemInitContext ClientCtx = ServerCtx;
	ClientCtx.bHasAuthority = false;
	SystemsModule.InitializeSystems(ClientCtx);
	TestTrue(TEXT("Client init succeeded"), SystemsModule.IsAllDataValid);
	TestEqual(TEXT("Client registered exactly 2 systems (Snapshot + Client-Only Custom)"), SystemsModule.GetRegisteredSystemCount(), 2);
	TestNull(TEXT("Server-only HealthSystem not active on client"), SystemsModule.GetSystem<FFluxPrimeHealthSystem>());
	FFluxPrimeTestTier2CustomSystem* ClientCustom = SystemsModule.GetSystem<FFluxPrimeTestTier2CustomSystem>();
	TestNotNull(TEXT("Client-only custom system registered"), ClientCustom);
	if (ClientCustom)
	{
		TestFalse(TEXT("Client custom system captured non-authority"), ClientCustom->bCapturedAuthority);
		TestEqual(TEXT("Client custom system increment is 100"), ClientCustom->IncrementPerTick, 100);
	}

	SystemsModule.ExecuteModule(0.016f, Stores);
	TestEqual(TEXT("Row 0 incremented by client custom system (+100)"), Counters[0].ValueInt32, 109);

	// 5. Child init failure telemetry (missing tag + missing World for Navigation) without crashing check().
	UFluxPrimeSystemsConfiguration* FailingConfig = NewObject<UFluxPrimeSystemsConfiguration>(GetTransientPackage());
	{
		FInstancedStruct BadCustom = FInstancedStruct::Make<FFluxPrimeTestTier2CustomSystem>();
		BadCustom.GetMutable<FFluxPrimeTestTier2CustomSystem>().CounterConfig =
			MakeDataConfig(TagPolyMissing, FFluxPrimeWrapperInt32::StaticStruct());
		FailingConfig->SystemFragments.Add(MoveTemp(BadCustom));

		FInstancedStruct NavNoWorld = FInstancedStruct::Make<FFluxPrimeNavigationSystem>();
		FailingConfig->SystemFragments.Add(MoveTemp(NavNoWorld));

		FInstancedStruct GoodCustom = FInstancedStruct::Make<FFluxPrimeTestTier2CustomSystem>();
		auto& GoodSys = GoodCustom.GetMutable<FFluxPrimeTestTier2CustomSystem>();
		GoodSys.CounterConfig = MakeDataConfig(TagPolyCounter, FFluxPrimeWrapperInt32::StaticStruct());
		GoodSys.IncrementPerTick = 2;
		FailingConfig->SystemFragments.Add(MoveTemp(GoodCustom));
	}

	SystemsModule.SetSystemsConfiguration(FailingConfig);
	AddExpectedError(TEXT("Add the tag and its struct to UFluxPrimeDataStoreConfiguration."), EAutomationExpectedErrorFlags::Contains, 1);
	AddExpectedError(TEXT("cannot initialize FFluxPrimeNavigationSystem: World is null"), EAutomationExpectedErrorFlags::Contains, 1);
	SystemsModule.InitializeSystems(ServerCtx);
	TestEqual(TEXT("FailedSystemInitCount reports both failed child systems"), SystemsModule.GetFailedSystemInitCount(), 2);
	TestTrue(TEXT("HasFailedSystemInit is true"), SystemsModule.HasFailedSystemInit());

	SystemsModule.ExecuteModule(0.016f, Stores);
	TestEqual(TEXT("Valid sibling system still executed (+2)"), Counters[0].ValueInt32, 111);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FFluxPrimeSystemsModuleOrderAndSharedGridTest,
	"FluxPrime.Core.PolymorphicSystem.OrderClassValidationAndSharedSpatialGrid",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeSystemsModuleOrderAndSharedGridTest::RunTest(const FString& Parameters)
{
	TArray<FFluxPrimeArchetypeDataStore> Stores;
	Stores.Emplace();
	Stores[0].SetTotalEntityCount(4);
	Stores[0].SetActiveEntityCount(2);

	// 1. Server order violation: Compact placed AFTER Snapshot, and Render placed BEFORE Snapshot.
	{
		UFluxPrimeSystemsConfiguration* BadServerOrder = NewObject<UFluxPrimeSystemsConfiguration>(GetTransientPackage());
		BadServerOrder->SystemFragments.Add(FInstancedStruct::Make<FFluxPrimeTestOrderRenderSystem>());
		BadServerOrder->SystemFragments.Add(FInstancedStruct::Make<FFluxPrimeTestTier2SnapshotSystem>());
		BadServerOrder->SystemFragments.Add(FInstancedStruct::Make<FFluxPrimeTestOrderCompactSystem>());

		FFluxPrimeSystemsModule Module;
		Module.SetSystemsConfiguration(BadServerOrder);

		FFluxPrimeSystemInitContext Ctx;
		Ctx.DataStores = &Stores;
		Ctx.bHasAuthority = true;

		// Expected:
		//  1) Compact (index 2) must run before Snapshot (index 1)
		//  2) Render (index 0) must run after Snapshot (index 1)
		//  3) Render (index 0) must run after Compact (index 2)
		AddExpectedError(TEXT("Snapshot captures authoritative simulation state."), EAutomationExpectedErrorFlags::Contains, 1);
		AddExpectedError(TEXT("Render must execute after simulation and snapshot systems."), EAutomationExpectedErrorFlags::Contains, 3);
		Module.InitializeSystems(Ctx);
		TestTrue(TEXT("Server order violations detected"), Module.HasOrderViolations());
		TestEqual(TEXT("Exact server violation count == 3"), Module.GetOrderViolationCount(), 3);
		// Authored order must never be mutated at runtime.
		TestEqual(TEXT("Render remained at index 0"), Module.GetSystemOrder<FFluxPrimeTestOrderRenderSystem>(), 0);
		TestEqual(TEXT("Snapshot remained at index 1"), Module.GetSystemOrder<FFluxPrimeTestTier2SnapshotSystem>(), 1);
		TestEqual(TEXT("Compact remained at index 2"), Module.GetSystemOrder<FFluxPrimeTestOrderCompactSystem>(), 2);
	}

	// 2. Client order checks: valid vs invalid (Compact after Interpolation + Render before Interpolation).
	{
		UFluxPrimeSystemsConfiguration* GoodClientOrder = NewObject<UFluxPrimeSystemsConfiguration>(GetTransientPackage());
		{
			FInstancedStruct Snap = FInstancedStruct::Make<FFluxPrimeTestTier2SnapshotSystem>();
			Snap.GetMutable<FFluxPrimeBaseSystem>().AvailableOnLocalClient = true;
			GoodClientOrder->SystemFragments.Add(MoveTemp(Snap));

			FInstancedStruct Interp = FInstancedStruct::Make<FFluxPrimeVisualInterpolationSystem>();
			Interp.GetMutable<FFluxPrimeBaseSystem>().AvailableOnLocalClient = true;
			GoodClientOrder->SystemFragments.Add(MoveTemp(Interp));

			FInstancedStruct NeutralCustom = FInstancedStruct::Make<FFluxPrimeTestTier2CustomSystem>();
			NeutralCustom.GetMutable<FFluxPrimeBaseSystem>().AvailableOnLocalClient = true;
			NeutralCustom.GetMutable<FFluxPrimeTestTier2CustomSystem>().CustomOrderClass = EFluxPrimeOrderClass::Neutral;
			GoodClientOrder->SystemFragments.Add(MoveTemp(NeutralCustom));

			FInstancedStruct Render = FInstancedStruct::Make<FFluxPrimeTestOrderRenderSystem>();
			Render.GetMutable<FFluxPrimeBaseSystem>().AvailableOnLocalClient = true;
			GoodClientOrder->SystemFragments.Add(MoveTemp(Render));
		}

		FFluxPrimeSystemsModule Module;
		Module.SetSystemsConfiguration(GoodClientOrder);
		FFluxPrimeSystemInitContext Ctx;
		Ctx.DataStores = &Stores;
		Ctx.bHasAuthority = false;
		// VisualInterpolation has unconfigured tags in this minimal store so expect its missing-tag log,
		// while verifying ZERO system-order violations.
		AddExpectedError(TEXT("was not found in this archetype's data store"), EAutomationExpectedErrorFlags::Contains, 1);
		Module.InitializeSystems(Ctx);
		TestFalse(TEXT("Valid client order with Neutral after Interpolation has 0 order violations"), Module.HasOrderViolations());
	}

	{
		UFluxPrimeSystemsConfiguration* BadClientOrder = NewObject<UFluxPrimeSystemsConfiguration>(GetTransientPackage());
		{
			FInstancedStruct Render = FInstancedStruct::Make<FFluxPrimeTestOrderRenderSystem>();
			Render.GetMutable<FFluxPrimeBaseSystem>().AvailableOnLocalClient = true;
			BadClientOrder->SystemFragments.Add(MoveTemp(Render));

			FInstancedStruct Interp = FInstancedStruct::Make<FFluxPrimeVisualInterpolationSystem>();
			Interp.GetMutable<FFluxPrimeBaseSystem>().AvailableOnLocalClient = true;
			BadClientOrder->SystemFragments.Add(MoveTemp(Interp));

			FInstancedStruct Compact = FInstancedStruct::Make<FFluxPrimeTestOrderCompactSystem>();
			Compact.GetMutable<FFluxPrimeBaseSystem>().AvailableOnLocalClient = true;
			BadClientOrder->SystemFragments.Add(MoveTemp(Compact));
		}

		FFluxPrimeSystemsModule Module;
		Module.SetSystemsConfiguration(BadClientOrder);
		FFluxPrimeSystemInitContext Ctx;
		Ctx.DataStores = &Stores;
		Ctx.bHasAuthority = false;

		AddExpectedError(TEXT("was not found in this archetype's data store"), EAutomationExpectedErrorFlags::Contains, 1);
		AddExpectedError(TEXT("Otherwise rendering is one frame behind the interpolated position."), EAutomationExpectedErrorFlags::Contains, 1);
		AddExpectedError(TEXT("Interpolation writes the simulation position buffer"), EAutomationExpectedErrorFlags::Contains, 1);
		Module.InitializeSystems(Ctx);
		TestTrue(TEXT("Invalid client order detected"), Module.HasOrderViolations());
		TestEqual(TEXT("Client violations cover Render<Interp, Compact>Interp, Render<Compact"), Module.GetOrderViolationCount(), 3);
	}

	// 3. Shared pre-Movement SpatialGrid binding (Navigation -> Boids -> Movement).
	{
		UWorld* TestWorld = UWorld::CreateWorld(EWorldType::Game, false);
		TestNotNull(TEXT("Temporary UWorld created"), TestWorld);
		if (!TestWorld)
		{
			return false;
		}

		TArray<FFluxPrimeArchetypeDataStore> GridStores;
		GridStores.Emplace();
		GridStores[0].SetTotalEntityCount(4);
		GridStores[0].SetActiveEntityCount(2);

		GridStores[0].AddBuffer(TagPolyLoc, TBaseStructure<FVector>::Get(), sizeof(FVector), 4);
		GridStores[0].AddBuffer(TagPolyPrevLoc, TBaseStructure<FVector>::Get(), sizeof(FVector), 4);
		GridStores[0].AddBuffer(TagPolyRot, TBaseStructure<FRotator>::Get(), sizeof(FRotator), 4);
		GridStores[0].AddBuffer(TagPolyAccel, TBaseStructure<FVector>::Get(), sizeof(FVector), 4);
		GridStores[0].AddBuffer(TagPolyVel, TBaseStructure<FVector>::Get(), sizeof(FVector), 4);
		GridStores[0].AddBuffer(TagPolySize, FFluxPrimeWrapperInt16::StaticStruct(), sizeof(FFluxPrimeWrapperInt16), 4);
		GridStores[0].AddBuffer(TagPolyCell, FFluxPrimeWrapperInt32::StaticStruct(), sizeof(FFluxPrimeWrapperInt32), 4);
		GridStores[0].AddBuffer(TagPolyTarget, TBaseStructure<FVector>::Get(), sizeof(FVector), 4);
		GridStores[0].AddBuffer(TagPolyWaypoint, TBaseStructure<FVector>::Get(), sizeof(FVector), 4);
		GridStores[0].AddBuffer(TagPolyMaxSpeed, FFluxPrimeWrapperFloat::StaticStruct(), sizeof(FFluxPrimeWrapperFloat), 4);
		GridStores[0].AddBuffer(TagPolyCorridors, FFluxPrimeNavigationCorridor::StaticStruct(), sizeof(FFluxPrimeNavigationCorridor), 4);
		GridStores[0].AddBuffer(TagPolyLastReplan, TBaseStructure<FVector>::Get(), sizeof(FVector), 4);
		GridStores[0].AddBuffer(TagPolyLastMove, TBaseStructure<FVector>::Get(), sizeof(FVector), 4);
		GridStores[0].AddBuffer(TagPolyWaitTime, FFluxPrimeWrapperFloat::StaticStruct(), sizeof(FFluxPrimeWrapperFloat), 4);
		GridStores[0].AddBuffer(TagPolyLastOptTime, FFluxPrimeWrapperFloat::StaticStruct(), sizeof(FFluxPrimeWrapperFloat), 4);
		GridStores[0].AddBuffer(TagPolyLastMoveTargetTime, FFluxPrimeWrapperFloat::StaticStruct(), sizeof(FFluxPrimeWrapperFloat), 4);
		GridStores[0].AddBuffer(TagPolyCountCorridor, FFluxPrimeWrapperInt8::StaticStruct(), sizeof(FFluxPrimeWrapperInt8), 4);
		GridStores[0].AddBuffer(TagPolyNeedReplan, FFluxPrimeWrapperBool::StaticStruct(), sizeof(FFluxPrimeWrapperBool), 4);
		GridStores[0].AddBuffer(TagPolyWaypoints, FFluxPrimeNavigationWaypoint::StaticStruct(), sizeof(FFluxPrimeNavigationWaypoint), 4);
		GridStores[0].AddBuffer(TagPolyCountWaypoints, FFluxPrimeWrapperInt8::StaticStruct(), sizeof(FFluxPrimeWrapperInt8), 4);

		int16 LocID = INDEX_NONE;
		TestTrue(TEXT("Loc resolves"), GridStores[0].TryResolveTag(TagPolyLoc, TBaseStructure<FVector>::Get(), LocID));
		auto* Locs = reinterpret_cast<FVector*>(GridStores[0].GetRawBufferData(LocID));
		Locs[0] = FVector(100.0, 100.0, 0.0);
		Locs[1] = FVector(150.0, 100.0, 0.0);

		UFluxPrimeSystemsConfiguration* GridConfig = NewObject<UFluxPrimeSystemsConfiguration>(GetTransientPackage());

		{
			FInstancedStruct NavFrag = FInstancedStruct::Make<FFluxPrimeNavigationSystem>();
			auto& NavSys = NavFrag.GetMutable<FFluxPrimeNavigationSystem>();
			FNavigationSystemDataTagConfig NavCfg;
			NavCfg.EntityDataCurrentLocationConfig = MakeDataConfig(TagPolyLoc, TBaseStructure<FVector>::Get());
			NavCfg.EntityDataPreviousLocationConfig = MakeDataConfig(TagPolyPrevLoc, TBaseStructure<FVector>::Get());
			NavCfg.EntityDataSizeConfig = MakeDataConfig(TagPolySize, FFluxPrimeWrapperInt16::StaticStruct());
			NavCfg.EntityDataCellIdConfig = MakeDataConfig(TagPolyCell, FFluxPrimeWrapperInt32::StaticStruct());
			NavCfg.EntityDataCorridorsConfig = MakeDataConfig(TagPolyCorridors, FFluxPrimeNavigationCorridor::StaticStruct());
			NavCfg.EntityDataTargetLocationConfig = MakeDataConfig(TagPolyTarget, TBaseStructure<FVector>::Get());
			NavCfg.EntityDataCurrentWaypointLocationConfig = MakeDataConfig(TagPolyWaypoint, TBaseStructure<FVector>::Get());
			NavCfg.EntityDataLastReplanLocationConfig = MakeDataConfig(TagPolyLastReplan, TBaseStructure<FVector>::Get());
			NavCfg.EntityDataLastMoveLocationConfig = MakeDataConfig(TagPolyLastMove, TBaseStructure<FVector>::Get());
			NavCfg.EntityDataWaitTimeConfig = MakeDataConfig(TagPolyWaitTime, FFluxPrimeWrapperFloat::StaticStruct());
			NavCfg.EntityDataLastOptimizeTimeConfig = MakeDataConfig(TagPolyLastOptTime, FFluxPrimeWrapperFloat::StaticStruct());
			NavCfg.EntityDataLastMoveTargetTimeConfig = MakeDataConfig(TagPolyLastMoveTargetTime, FFluxPrimeWrapperFloat::StaticStruct());
			NavCfg.EntityDataCountCorridorConfig = MakeDataConfig(TagPolyCountCorridor, FFluxPrimeWrapperInt8::StaticStruct());
			NavCfg.EntityDataNeedReplanConfig = MakeDataConfig(TagPolyNeedReplan, FFluxPrimeWrapperBool::StaticStruct());
			NavCfg.EntityDataWaypointsConfig = MakeDataConfig(TagPolyWaypoints, FFluxPrimeNavigationWaypoint::StaticStruct());
			NavCfg.EntityDataCountWaypointsConfig = MakeDataConfig(TagPolyCountWaypoints, FFluxPrimeWrapperInt8::StaticStruct());
			SetStructField(FFluxPrimeNavigationSystem::StaticStruct(), &NavSys, TEXT("DataTagConfig"), NavCfg);
			FFluxPrimeSpatialGridSystem* NavGrid = FindGridProp(FFluxPrimeNavigationSystem::StaticStruct(), &NavSys);
			TestNotNull(TEXT("Navigation SpatialGridSystem reflected"), NavGrid);
			if (NavGrid)
			{
				ConfigureSharedGrid(*NavGrid, TagPolyLoc, TagPolyCell);
			}
			GridConfig->SystemFragments.Add(MoveTemp(NavFrag));
		}

		{
			FInstancedStruct BoidsFrag = FInstancedStruct::Make<FFluxPrimeBoidsSystem>();
			auto& BoidsSys = BoidsFrag.GetMutable<FFluxPrimeBoidsSystem>();
			FBoidsSystemDataTagConfig BoidsCfg;
			BoidsCfg.EntityDataLocationConfig = MakeDataConfig(TagPolyLoc, TBaseStructure<FVector>::Get());
			BoidsCfg.EntityDataAccelerationConfig = MakeDataConfig(TagPolyAccel, TBaseStructure<FVector>::Get());
			BoidsCfg.EntityDataSizeConfig = MakeDataConfig(TagPolySize, FFluxPrimeWrapperInt16::StaticStruct());
			SetStructField(FFluxPrimeBoidsSystem::StaticStruct(), &BoidsSys, TEXT("DataTagConfig"), BoidsCfg);
			FFluxPrimeSpatialGridSystem* BoidsGrid = FindGridProp(FFluxPrimeBoidsSystem::StaticStruct(), &BoidsSys);
			TestNotNull(TEXT("Boids SpatialGridSystem reflected"), BoidsGrid);
			if (BoidsGrid)
			{
				ConfigureSharedGrid(*BoidsGrid, TagPolyLoc, TagPolyCell);
			}
			GridConfig->SystemFragments.Add(MoveTemp(BoidsFrag));
		}

		{
			FInstancedStruct MoveFrag = FInstancedStruct::Make<FFluxPrimeMovementSystem>();
			auto& MoveSys = MoveFrag.GetMutable<FFluxPrimeMovementSystem>();
			MoveSys.DataTagConfig.EntityDataLocationConfig = MakeDataConfig(TagPolyLoc, TBaseStructure<FVector>::Get());
			MoveSys.DataTagConfig.EntityDataRotationConfig = MakeDataConfig(TagPolyRot, TBaseStructure<FRotator>::Get());
			MoveSys.DataTagConfig.EntityDataAccelerationConfig = MakeDataConfig(TagPolyAccel, TBaseStructure<FVector>::Get());
			MoveSys.DataTagConfig.EntityDataVelocityConfig = MakeDataConfig(TagPolyVel, TBaseStructure<FVector>::Get());
			MoveSys.DataTagConfig.EntityDataCurrentWaypointConfig = MakeDataConfig(TagPolyWaypoint, TBaseStructure<FVector>::Get());
			MoveSys.DataTagConfig.EntityDataMaxSpeedConfig = MakeDataConfig(TagPolyMaxSpeed, FFluxPrimeWrapperFloat::StaticStruct());
			GridConfig->SystemFragments.Add(MoveTemp(MoveFrag));
		}

		FFluxPrimeTestSystemsModule GridModule;
		GridModule.SetSystemsConfiguration(GridConfig);
		FFluxPrimeSystemInitContext GridCtx;
		GridCtx.World = TestWorld;
		GridCtx.DataStores = &GridStores;
		GridCtx.bHasAuthority = true;

		// A bare headless UWorld has no UNavigationSystemV1 / NavData: InitializeSystems must fail
		// Navigation gracefully instead of asserting on check(NavSys) / check(NavData).
		AddExpectedError(TEXT("world has no active NavigationSystem or default NavData"), EAutomationExpectedErrorFlags::Contains, 1);
		GridModule.InitializeSystems(GridCtx);

		TestTrue(TEXT("Shared-grid module initialized cleanly despite missing NavData"), GridModule.IsAllDataValid);
		TestEqual(TEXT("Only Navigation reported init failure in bare headless world"), GridModule.GetFailedSystemInitCount(), 1);
		TestFalse(TEXT("Zero order violations in shared-grid module"), GridModule.HasOrderViolations());

		FFluxPrimeNavigationSystem* NavSys = GridModule.GetSystem<FFluxPrimeNavigationSystem>();
		FFluxPrimeBoidsSystem* BoidsSys = GridModule.GetSystem<FFluxPrimeBoidsSystem>();
		TestNotNull(TEXT("Navigation system active"), NavSys);
		TestNotNull(TEXT("Boids system active"), BoidsSys);
		if (NavSys && BoidsSys)
		{
			TestFalse(TEXT("Navigation marked invalid when NavData absent"), NavSys->IsAllDataValid);
			TestTrue(TEXT("Boids initialized cleanly"), BoidsSys->IsAllDataValid);

			// Simulate a valid Navigation SpatialGrid (as after a baked RecastNavMesh init) and
			// verify BindSharedPreMovementSpatialGrid shares one state from Navigation -> Boids.
			FFluxPrimeSpatialGridSystem* NavGrid = FindGridProp(FFluxPrimeNavigationSystem::StaticStruct(), NavSys);
			FFluxPrimeSpatialGridSystem* BoidsGrid = FindGridProp(FFluxPrimeBoidsSystem::StaticStruct(), BoidsSys);
			TestNotNull(TEXT("NavGrid found"), NavGrid);
			TestNotNull(TEXT("BoidsGrid found"), BoidsGrid);
			if (NavGrid && BoidsGrid)
			{
				NavGrid->Initialized(GridStores);
				NavSys->IsAllDataValid = true;
				GridModule.InvokeBindSharedPreMovementSpatialGrid();

				// NavGrid promotes UpdateCellIds -> full shared build; BoidsGrid skips redundant rebuild.
				NavGrid->UpdateCellIds(GridStores);
				const TArray<FFluxPrimeGridMemberData>& NavMembers = NavGrid->GetGridMembers();
				TestEqual(TEXT("Nav promoted full shared grid build backed by TotalEntity slots"), NavMembers.Num(), 4);
				int32 NavOccupiedMemberTotal = 0;
				for (const int32 CellId : NavGrid->GetOccupiedCells())
				{
					NavOccupiedMemberTotal += NavGrid->GetGridCounts()[CellId];
				}
				TestEqual(TEXT("Nav shared grid accounts for exactly 2 active entities"), NavOccupiedMemberTotal, 2);

				BoidsGrid->UpdateSpatialGridSystem(GridStores);
				TestTrue(TEXT("Boids shares the exact same GridMembers backing array as Navigation"),
					&BoidsGrid->GetGridMembers() == &NavGrid->GetGridMembers());
				TestEqual(TEXT("Boids kept 0 local grid buffer allocations via shared grid"), BoidsGrid->GetLocalGridBufferElementCount(), 0);
			}
		}

		// Negative case: when Boids runs AFTER Movement, BindSharedPreMovementSpatialGrid must NOT share.
		{
			UFluxPrimeSystemsConfiguration* PostMoveConfig = NewObject<UFluxPrimeSystemsConfiguration>(GetTransientPackage());
			PostMoveConfig->SystemFragments.Add(GridConfig->SystemFragments[0]); // Navigation
			PostMoveConfig->SystemFragments.Add(GridConfig->SystemFragments[2]); // Movement
			PostMoveConfig->SystemFragments.Add(GridConfig->SystemFragments[1]); // Boids (after Movement)

			FFluxPrimeTestSystemsModule PostMoveModule;
			PostMoveModule.SetSystemsConfiguration(PostMoveConfig);
			AddExpectedError(TEXT("world has no active NavigationSystem or default NavData"), EAutomationExpectedErrorFlags::Contains, 1);
			PostMoveModule.InitializeSystems(GridCtx);

			FFluxPrimeNavigationSystem* PostNavSys = PostMoveModule.GetSystem<FFluxPrimeNavigationSystem>();
			FFluxPrimeBoidsSystem* PostBoidsSys = PostMoveModule.GetSystem<FFluxPrimeBoidsSystem>();
			if (PostNavSys && PostBoidsSys)
			{
				FFluxPrimeSpatialGridSystem* PostNavGrid = FindGridProp(FFluxPrimeNavigationSystem::StaticStruct(), PostNavSys);
				FFluxPrimeSpatialGridSystem* PostBoidsGrid = FindGridProp(FFluxPrimeBoidsSystem::StaticStruct(), PostBoidsSys);
				if (PostNavGrid && PostBoidsGrid)
				{
					PostNavGrid->Initialized(GridStores);
					PostNavSys->IsAllDataValid = true;
					PostMoveModule.InvokeBindSharedPreMovementSpatialGrid();

					PostNavGrid->UpdateCellIds(GridStores);
					TestEqual(TEXT("Unbound Navigation keeps 0 grid members (cell-id-only)"), PostNavGrid->GetGridMembers().Num(), 0);
					PostBoidsGrid->UpdateSpatialGridSystem(GridStores);
					TestTrue(TEXT("Post-Movement Boids allocates its own local grid buffers"), PostBoidsGrid->GetLocalGridBufferElementCount() > 0);
				}
			}
		}

		TestWorld->DestroyWorld(false);
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
