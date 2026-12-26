#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/InstancedStaticMeshComponent.h"
#include "Framework/Capabilities/FluxPrimeCapabilities.h"
#include "Framework/Configurations/FluxPrimeDataStoreConfiguration.h"
#include "Framework/Configurations/FluxPrimeSystemsConfiguration.h"
#include "Framework/Core/FluxPrimeBaseDataModule.h"
#include "Framework/Core/FluxPrimeDataStore.h"
#include "Framework/Data/FluxPrimeIdentityData.h"
#include "Framework/Data/FluxPrimeStateData.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperBool.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperFloat.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperInt.h"
#include "Framework/Modules/FluxPrimeDataModule.h"
#include "Framework/Modules/FluxPrimeSpawnerModule.h"
#include "Framework/Modules/FluxPrimeSystemsModule.h"
#include "Framework/Systems/FluxPrimeSystemInitContext.h"
#include "Generics/Systems/Animation/FluxPrimeAnimationSystem.h"
#include "Generics/Systems/FluxPrimeCompactSystem.h"
#include "Generics/Systems/FluxPrimeRenderSystem.h"
#include "FluxPrimePolymorphicNotifyAbilityTestTypes.h"
#include "NativeGameplayTags.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_GenericModStateIdle, "FluxPrime.Tests.GenericModules.State.Idle");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_GenericModStateWalk, "FluxPrime.Tests.GenericModules.State.Walk");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_GenericModStateOverflow, "FluxPrime.Tests.GenericModules.State.Overflow");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_GenericModStateUnregistered, "FluxPrime.Tests.GenericModules.State.Unregistered");

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_GenericModLocation, "FluxPrime.Tests.GenericModules.Location");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_GenericModRotation, "FluxPrime.Tests.GenericModules.Rotation");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_GenericModId, "FluxPrime.Tests.GenericModules.Id");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_GenericModSize, "FluxPrime.Tests.GenericModules.Size");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_GenericModState, "FluxPrime.Tests.GenericModules.State");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_GenericModConditionAlive, "FluxPrime.Tests.GenericModules.ConditionAlive");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_GenericModRequestBackToPool, "FluxPrime.Tests.GenericModules.RequestBackToPool");

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_GenericModMaxSpeed, "FluxPrime.Tests.GenericModules.MaxSpeed");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_GenericModHealth, "FluxPrime.Tests.GenericModules.Health");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_GenericModWaypoint, "FluxPrime.Tests.GenericModules.Waypoint");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_GenericModRequestAbility, "FluxPrime.Tests.GenericModules.RequestAbility");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_GenericModRequestNotify, "FluxPrime.Tests.GenericModules.RequestNotify");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_GenericModAnimStartTime, "FluxPrime.Tests.GenericModules.AnimStartTime");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_GenericModAnimPrevFrame, "FluxPrime.Tests.GenericModules.AnimPrevFrame");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_GenericModTargetId, "FluxPrime.Tests.GenericModules.TargetId");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_GenericModLastOptimize, "FluxPrime.Tests.GenericModules.LastOptimize");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_GenericModLastMoveTarget, "FluxPrime.Tests.GenericModules.LastMoveTarget");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_GenericModCountCorridor, "FluxPrime.Tests.GenericModules.CountCorridor");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_GenericModNeedReplan, "FluxPrime.Tests.GenericModules.NeedReplan");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_GenericModCountWaypoints, "FluxPrime.Tests.GenericModules.CountWaypoints");

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_GenericModVelocity, "FluxPrime.Tests.GenericModules.Velocity");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_GenericModAcceleration, "FluxPrime.Tests.GenericModules.Acceleration");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_GenericModDamageTaken, "FluxPrime.Tests.GenericModules.DamageTaken");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_GenericModCellId, "FluxPrime.Tests.GenericModules.CellId");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_GenericModSnapSampleTime, "FluxPrime.Tests.GenericModules.SnapSampleTime");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_GenericModSnapInterval, "FluxPrime.Tests.GenericModules.SnapInterval");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_GenericModSnapConsumedTime, "FluxPrime.Tests.GenericModules.SnapConsumedTime");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_GenericModSnapPrevLocation, "FluxPrime.Tests.GenericModules.SnapPrevLocation");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_GenericModSnapPrevRotation, "FluxPrime.Tests.GenericModules.SnapPrevRotation");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_GenericModSnapTargetRotation, "FluxPrime.Tests.GenericModules.SnapTargetRotation");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_GenericModAnimActiveClip, "FluxPrime.Tests.GenericModules.AnimActiveClip");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_GenericModAnimCycle, "FluxPrime.Tests.GenericModules.AnimCycle");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_GenericModAnimRestartSerial, "FluxPrime.Tests.GenericModules.AnimRestartSerial");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_GenericModAnimPendingSample, "FluxPrime.Tests.GenericModules.AnimPendingSample");

namespace
{
FFluxPrimeDataConfig MakeGenericDataConfig(const FGameplayTag Tag, UScriptStruct* StructType)
{
	FFluxPrimeDataConfig Config;
	Config.EntityDataTag = Tag;
	Config.ExpectedStructType = StructType;
	return Config;
}

void AddGenericSchemaEntry(UFluxPrimeDataStoreConfiguration* Config, const FGameplayTag Tag,
	UScriptStruct* StructType, const bool bAvailableOnClient = true)
{
	FFluxPrimeDataConfigEditor Entry;
	Entry.DataTag = Tag;
	Entry.StructType = StructType;
	Entry.AvailableOnLocalClient = bAvailableOnClient;
	Config->DataConfigEditors.Add(Entry);
}

bool SetDataModuleSchema(FFluxPrimeDataModule& DataModule, UFluxPrimeDataStoreConfiguration* Schema)
{
	FObjectProperty* Prop = FindFProperty<FObjectProperty>(
		FFluxPrimeBaseDataModule::StaticStruct(), TEXT("DataStoreIdentity"));
	if (!Prop)
	{
		return false;
	}
	Prop->SetObjectPropertyValue_InContainer(&DataModule, Schema);
	return true;
}

void ConfigureGenericDataModuleTags(FFluxPrimeDataModule& DataModule)
{
	DataModule.DataTagConfig.EntityDataLocationConfig = MakeGenericDataConfig(TAG_GenericModLocation, TBaseStructure<FVector>::Get());
	DataModule.DataTagConfig.EntityDataRotationConfig = MakeGenericDataConfig(TAG_GenericModRotation, TBaseStructure<FRotator>::Get());
	DataModule.DataTagConfig.EntityDataIdConfig = MakeGenericDataConfig(TAG_GenericModId, FFluxPrimeWrapperInt16::StaticStruct());
	DataModule.DataTagConfig.EntityDataSizeConfig = MakeGenericDataConfig(TAG_GenericModSize, FFluxPrimeWrapperInt16::StaticStruct());
}

void ConfigureMinimalPedestrianSpawnerTags(FFluxPrimeSpawnerModule& Spawner)
{
	Spawner.DataTagConfig.EntityDataLocationConfig = MakeGenericDataConfig(TAG_GenericModLocation, TBaseStructure<FVector>::Get());
	Spawner.DataTagConfig.EntityDataRotationConfig = MakeGenericDataConfig(TAG_GenericModRotation, TBaseStructure<FRotator>::Get());
	Spawner.DataTagConfig.EntityDataIdConfig = MakeGenericDataConfig(TAG_GenericModId, FFluxPrimeWrapperInt16::StaticStruct());
	Spawner.DataTagConfig.EntityDataStateConfig = MakeGenericDataConfig(TAG_GenericModState, FFluxPrimeWrapperInt8::StaticStruct());
	Spawner.DataTagConfig.EntityDataConditionAliveConfig = MakeGenericDataConfig(TAG_GenericModConditionAlive, FFluxPrimeWrapperBool::StaticStruct());
	Spawner.DataTagConfig.EntityDataRequestBackToPoolConfig = MakeGenericDataConfig(TAG_GenericModRequestBackToPool, FFluxPrimeWrapperBool::StaticStruct());
}

void ConfigureFullOptionalSpawnerTags(FFluxPrimeSpawnerModule& Spawner)
{
	ConfigureMinimalPedestrianSpawnerTags(Spawner);
	Spawner.DataTagConfig.EntityDataMaxSpeedConfig = MakeGenericDataConfig(TAG_GenericModMaxSpeed, FFluxPrimeWrapperFloat::StaticStruct());
	Spawner.DataTagConfig.EntityDataHealthConfig = MakeGenericDataConfig(TAG_GenericModHealth, FFluxPrimeWrapperInt16::StaticStruct());
	Spawner.DataTagConfig.EntityDataCurrentWaypointLocationConfig = MakeGenericDataConfig(TAG_GenericModWaypoint, TBaseStructure<FVector>::Get());
	Spawner.DataTagConfig.EntityDataRequestAbilityConfig = MakeGenericDataConfig(TAG_GenericModRequestAbility, FFluxPrimeWrapperBool::StaticStruct());
	Spawner.DataTagConfig.EntityDataRequestAnimationNotifyConfig = MakeGenericDataConfig(TAG_GenericModRequestNotify, FFluxPrimeWrapperInt32::StaticStruct());
	Spawner.DataTagConfig.EntityDataStartTimeAnimationConfig = MakeGenericDataConfig(TAG_GenericModAnimStartTime, FFluxPrimeWrapperFloat::StaticStruct());
	Spawner.DataTagConfig.EntityDataPreviousAnimationFrameConfig = MakeGenericDataConfig(TAG_GenericModAnimPrevFrame, FFluxPrimeWrapperFloat::StaticStruct());
	Spawner.DataTagConfig.EntityDataTargetIdConfig = MakeGenericDataConfig(TAG_GenericModTargetId, FFluxPrimeWrapperInt16::StaticStruct());
	Spawner.DataTagConfig.EntityDataLastOptimizeTimeConfig = MakeGenericDataConfig(TAG_GenericModLastOptimize, FFluxPrimeWrapperFloat::StaticStruct());
	Spawner.DataTagConfig.EntityDataLastMoveTargetTimeConfig = MakeGenericDataConfig(TAG_GenericModLastMoveTarget, FFluxPrimeWrapperFloat::StaticStruct());
	Spawner.DataTagConfig.EntityDataCountCorridorConfig = MakeGenericDataConfig(TAG_GenericModCountCorridor, FFluxPrimeWrapperUint8::StaticStruct());
	Spawner.DataTagConfig.EntityDataRequestNeedReplanConfig = MakeGenericDataConfig(TAG_GenericModNeedReplan, FFluxPrimeWrapperBool::StaticStruct());
	Spawner.DataTagConfig.EntityDataCountWaypointsConfig = MakeGenericDataConfig(TAG_GenericModCountWaypoints, FFluxPrimeWrapperUint8::StaticStruct());
	Spawner.DataTagConfig.EntityDataVelocityConfig = MakeGenericDataConfig(TAG_GenericModVelocity, TBaseStructure<FVector>::Get());
	Spawner.DataTagConfig.EntityDataAccelerationConfig = MakeGenericDataConfig(TAG_GenericModAcceleration, TBaseStructure<FVector>::Get());
	Spawner.DataTagConfig.EntityDataDamageTakenConfig = MakeGenericDataConfig(TAG_GenericModDamageTaken, FFluxPrimeWrapperInt16::StaticStruct());
	Spawner.DataTagConfig.EntityDataCellIdConfig = MakeGenericDataConfig(TAG_GenericModCellId, FFluxPrimeWrapperInt32::StaticStruct());
	Spawner.DataTagConfig.EntityDataSnapshotSampleTimeConfig = MakeGenericDataConfig(TAG_GenericModSnapSampleTime, FFluxPrimeWrapperFloat::StaticStruct());
	Spawner.DataTagConfig.EntityDataSnapshotIntervalConfig = MakeGenericDataConfig(TAG_GenericModSnapInterval, FFluxPrimeWrapperFloat::StaticStruct());
	Spawner.DataTagConfig.EntityDataSnapshotConsumedTimeConfig = MakeGenericDataConfig(TAG_GenericModSnapConsumedTime, FFluxPrimeWrapperFloat::StaticStruct());
	Spawner.DataTagConfig.EntityDataSnapshotPrevLocationConfig = MakeGenericDataConfig(TAG_GenericModSnapPrevLocation, TBaseStructure<FVector>::Get());
	Spawner.DataTagConfig.EntityDataSnapshotPrevRotationConfig = MakeGenericDataConfig(TAG_GenericModSnapPrevRotation, TBaseStructure<FRotator>::Get());
	Spawner.DataTagConfig.EntityDataSnapshotTargetRotationConfig = MakeGenericDataConfig(TAG_GenericModSnapTargetRotation, TBaseStructure<FRotator>::Get());
}

void PopulateMinimalPedestrianStore(FFluxPrimeArchetypeDataStore& Store, const int32 Capacity)
{
	Store.SetTotalEntityCount(Capacity);
	Store.SetActiveEntityCount(0);
	Store.AddBuffer(TAG_GenericModLocation, TBaseStructure<FVector>::Get(), sizeof(FVector), Capacity);
	Store.AddBuffer(TAG_GenericModRotation, TBaseStructure<FRotator>::Get(), sizeof(FRotator), Capacity);
	Store.AddBuffer(TAG_GenericModId, FFluxPrimeWrapperInt16::StaticStruct(), sizeof(FFluxPrimeWrapperInt16), Capacity);
	Store.AddBuffer(TAG_GenericModState, FFluxPrimeWrapperInt8::StaticStruct(), sizeof(FFluxPrimeWrapperInt8), Capacity);
	Store.AddBuffer(TAG_GenericModConditionAlive, FFluxPrimeWrapperBool::StaticStruct(), sizeof(FFluxPrimeWrapperBool), Capacity);
	Store.AddBuffer(TAG_GenericModRequestBackToPool, FFluxPrimeWrapperBool::StaticStruct(), sizeof(FFluxPrimeWrapperBool), Capacity);

	auto* Ids = reinterpret_cast<FFluxPrimeWrapperInt16*>(Store.GetRawBufferData(Store.GetDataID(TAG_GenericModId)));
	for (int32 Row = 0; Row < Capacity; ++Row)
	{
		Ids[Row].ValueInt16 = static_cast<int16>(Row);
	}
}

void PopulateFullOptionalStore(FFluxPrimeArchetypeDataStore& Store, const int32 Capacity)
{
	PopulateMinimalPedestrianStore(Store, Capacity);
	Store.AddBuffer(TAG_GenericModMaxSpeed, FFluxPrimeWrapperFloat::StaticStruct(), sizeof(FFluxPrimeWrapperFloat), Capacity);
	Store.AddBuffer(TAG_GenericModHealth, FFluxPrimeWrapperInt16::StaticStruct(), sizeof(FFluxPrimeWrapperInt16), Capacity);
	Store.AddBuffer(TAG_GenericModWaypoint, TBaseStructure<FVector>::Get(), sizeof(FVector), Capacity);
	Store.AddBuffer(TAG_GenericModRequestAbility, FFluxPrimeWrapperBool::StaticStruct(), sizeof(FFluxPrimeWrapperBool), Capacity);
	Store.AddBuffer(TAG_GenericModRequestNotify, FFluxPrimeWrapperInt32::StaticStruct(), sizeof(FFluxPrimeWrapperInt32), Capacity);
	Store.AddBuffer(TAG_GenericModAnimStartTime, FFluxPrimeWrapperFloat::StaticStruct(), sizeof(FFluxPrimeWrapperFloat), Capacity);
	Store.AddBuffer(TAG_GenericModAnimPrevFrame, FFluxPrimeWrapperFloat::StaticStruct(), sizeof(FFluxPrimeWrapperFloat), Capacity);
	Store.AddBuffer(TAG_GenericModTargetId, FFluxPrimeWrapperInt16::StaticStruct(), sizeof(FFluxPrimeWrapperInt16), Capacity);
	Store.AddBuffer(TAG_GenericModLastOptimize, FFluxPrimeWrapperFloat::StaticStruct(), sizeof(FFluxPrimeWrapperFloat), Capacity);
	Store.AddBuffer(TAG_GenericModLastMoveTarget, FFluxPrimeWrapperFloat::StaticStruct(), sizeof(FFluxPrimeWrapperFloat), Capacity);
	Store.AddBuffer(TAG_GenericModCountCorridor, FFluxPrimeWrapperUint8::StaticStruct(), sizeof(FFluxPrimeWrapperUint8), Capacity);
	Store.AddBuffer(TAG_GenericModNeedReplan, FFluxPrimeWrapperBool::StaticStruct(), sizeof(FFluxPrimeWrapperBool), Capacity);
	Store.AddBuffer(TAG_GenericModCountWaypoints, FFluxPrimeWrapperUint8::StaticStruct(), sizeof(FFluxPrimeWrapperUint8), Capacity);
	Store.AddBuffer(TAG_GenericModVelocity, TBaseStructure<FVector>::Get(), sizeof(FVector), Capacity);
	Store.AddBuffer(TAG_GenericModAcceleration, TBaseStructure<FVector>::Get(), sizeof(FVector), Capacity);
	Store.AddBuffer(TAG_GenericModDamageTaken, FFluxPrimeWrapperInt16::StaticStruct(), sizeof(FFluxPrimeWrapperInt16), Capacity);
	Store.AddBuffer(TAG_GenericModCellId, FFluxPrimeWrapperInt32::StaticStruct(), sizeof(FFluxPrimeWrapperInt32), Capacity);
	Store.AddBuffer(TAG_GenericModSnapSampleTime, FFluxPrimeWrapperFloat::StaticStruct(), sizeof(FFluxPrimeWrapperFloat), Capacity);
	Store.AddBuffer(TAG_GenericModSnapInterval, FFluxPrimeWrapperFloat::StaticStruct(), sizeof(FFluxPrimeWrapperFloat), Capacity);
	Store.AddBuffer(TAG_GenericModSnapConsumedTime, FFluxPrimeWrapperFloat::StaticStruct(), sizeof(FFluxPrimeWrapperFloat), Capacity);
	Store.AddBuffer(TAG_GenericModSnapPrevLocation, TBaseStructure<FVector>::Get(), sizeof(FVector), Capacity);
	Store.AddBuffer(TAG_GenericModSnapPrevRotation, TBaseStructure<FRotator>::Get(), sizeof(FRotator), Capacity);
	Store.AddBuffer(TAG_GenericModSnapTargetRotation, TBaseStructure<FRotator>::Get(), sizeof(FRotator), Capacity);
}

struct FRecordedRelocation
{
	int32 Archetype = INDEX_NONE;
	int32 FromRow = INDEX_NONE;
	int32 ToRow = INDEX_NONE;
};
} // namespace

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FFluxPrimeGenericDataModuleRollbackTest,
	"FluxPrime.Core.GenericModules.DataModuleAndMoveTempRollback",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeGenericDataModuleRollbackTest::RunTest(const FString& Parameters)
{
	FFluxPrimeDataModule DataModule;
	TestEqual(TEXT("Generic DataModule domain is NAME_None"), DataModule.GetDomainName(), NAME_None);
	TestTrue(TEXT("Generic DataModule role is Data"), DataModule.GetModuleRole() == EFluxPrimeModuleRole::Data);
	TestTrue(TEXT("Parked location matches FFluxPrimeRenderSystem"),
		FFluxPrimeDataModule::GetParkedLocation().Equals(FFluxPrimeRenderSystem::GetParkedLocation(), KINDA_SMALL_NUMBER));

	UObject* Outer = GetTransientPackage();
	UFluxPrimeDataStoreConfiguration* ValidSchema = NewObject<UFluxPrimeDataStoreConfiguration>(Outer);
	AddGenericSchemaEntry(ValidSchema, TAG_GenericModLocation, TBaseStructure<FVector>::Get());
	AddGenericSchemaEntry(ValidSchema, TAG_GenericModRotation, TBaseStructure<FRotator>::Get());
	AddGenericSchemaEntry(ValidSchema, TAG_GenericModId, FFluxPrimeWrapperInt16::StaticStruct());
	AddGenericSchemaEntry(ValidSchema, TAG_GenericModSize, FFluxPrimeWrapperInt16::StaticStruct());

	TestTrue(TEXT("DataStoreIdentity property assigned"), SetDataModuleSchema(DataModule, ValidSchema));
	ConfigureGenericDataModuleTags(DataModule);
	TestTrue(TEXT("DataTagConfig reports valid"), DataModule.DataTagConfig.IsValid());

	UFluxPrimeTestAbilityEntityConfig* Identity = NewObject<UFluxPrimeTestAbilityEntityConfig>(Outer);
	Identity->Identity = FName(TEXT("Pedestrian"));
	Identity->Size = FFluxPrimeIntRange(42);

	TArray<FFluxPrimeArchetypeEntityCatalog> Catalog;
	{
		FFluxPrimeArchetypeEntityCatalog Entry;
		Entry.EntityIdentity = Identity;
		Entry.TotalEntityOnPool = 4;
		Catalog.Add(Entry);
	}

	TArray<TObjectPtr<UInstancedStaticMeshComponent>> Components;
	Components.Add(NewObject<UInstancedStaticMeshComponent>(Outer));

	TArray<FFluxPrimeArchetypeDataStore> Stores;

	FFluxPrimeDataModuleContext Context;
	Context.Components = &Components;
	Context.EntityCatalog = &Catalog;
	Context.DataStores = &Stores;
	Context.bHasAuthority = true;

	TestTrue(TEXT("Valid DataModule initialization succeeds"), DataModule.Initialized(Context));
	TestTrue(TEXT("IsAllDataValid is true after valid init"), DataModule.IsAllDataValid);
	if (!TestEqual(TEXT("One DataStore published via MoveTemp"), Stores.Num(), 1))
	{
		return false;
	}

	TestEqual(TEXT("Pool capacity stored"), Stores[0].GetTotalEntityCount(), 4);
	TestEqual(TEXT("Active count starts at 0"), Stores[0].GetActiveEntityCount(), 0);
	TestEqual(TEXT("ISMC holds 4 parked instances"), Components[0]->GetInstanceCount(), 4);

	auto* Locations = reinterpret_cast<FVector*>(Stores[0].GetRawBufferData(DataModule.EntityDataLocationID[0]));
	auto* InstanceIds = reinterpret_cast<FFluxPrimeWrapperInt16*>(Stores[0].GetRawBufferData(DataModule.EntityDataIdID[0]));
	auto* Sizes = reinterpret_cast<FFluxPrimeWrapperInt16*>(Stores[0].GetRawBufferData(DataModule.EntityDataSizeID[0]));
	for (int32 Row = 0; Row < 4; ++Row)
	{
		TestEqual(TEXT("Instance ID matches row"), InstanceIds[Row].ValueInt16, static_cast<int16>(Row));
		TestEqual(TEXT("Size buffer stores entity identity size"), Sizes[Row].ValueInt16, static_cast<int16>(42));

		FTransform InstanceTransform;
		TestTrue(TEXT("ISMC instance transform readable"), Components[0]->GetInstanceTransform(Row, InstanceTransform, false));
		TestTrue(TEXT("ISMC instance parked at -100000"),
			InstanceTransform.GetLocation().Equals(FFluxPrimeRenderSystem::GetParkedLocation(), KINDA_SMALL_NUMBER));
	}

	// Write a sentinel into the live store so every rollback case proves existing DataStores + ISMCs survive untouched.
	const FVector SentinelLocation(777.0, 888.0, 999.0);
	Locations[0] = SentinelLocation;
	Stores[0].SetActiveEntityCount(1);

	auto VerifySentinelPreserved = [&](const TCHAR* CaseLabel)
	{
		TestFalse(FString::Printf(TEXT("%s: IsAllDataValid becomes false"), CaseLabel), DataModule.IsAllDataValid);
		TestEqual(FString::Printf(TEXT("%s: Existing store count preserved"), CaseLabel), Stores.Num(), 1);
		TestEqual(FString::Printf(TEXT("%s: Existing pool total preserved"), CaseLabel), Stores[0].GetTotalEntityCount(), 4);
		TestEqual(FString::Printf(TEXT("%s: Existing active count preserved"), CaseLabel), Stores[0].GetActiveEntityCount(), 1);
		TestEqual(FString::Printf(TEXT("%s: Existing ISMC instance count preserved"), CaseLabel), Components[0]->GetInstanceCount(), 4);
		const int32 LocBufID = Stores[0].GetDataID(TAG_GenericModLocation);
		if (TestTrue(FString::Printf(TEXT("%s: Location buffer still present"), CaseLabel), Stores[0].IsValidBufferIndex(LocBufID)))
		{
			const FVector* LiveLocs = reinterpret_cast<const FVector*>(Stores[0].GetRawBufferData(LocBufID));
			TestTrue(FString::Printf(TEXT("%s: Sentinel location preserved"), CaseLabel),
				LiveLocs[0].Equals(SentinelLocation, KINDA_SMALL_NUMBER));
		}
	};

	// Rollback 1: TotalEntityOnPool > int16::Max (32768).
	Catalog[0].TotalEntityOnPool = static_cast<int32>(TNumericLimits<int16>::Max()) + 1;
	AddExpectedError(TEXT("exceeds the Int16 instance-id range"), EAutomationExpectedErrorFlags::Contains, 1);
	TestFalse(TEXT("Pool > int16::Max rejected"), DataModule.Initialized(Context));
	VerifySentinelPreserved(TEXT("PoolOverflow"));
	Catalog[0].TotalEntityOnPool = 4;

	// Rollback 2: EntityIdentity->Size > int16::Max (32768).
	Identity->Size = FFluxPrimeIntRange(static_cast<int32>(TNumericLimits<int16>::Max()) + 1);
	AddExpectedError(TEXT("outside the valid Int16 range"), EAutomationExpectedErrorFlags::Contains, 1);
	TestFalse(TEXT("Size > int16::Max rejected"), DataModule.Initialized(Context));
	VerifySentinelPreserved(TEXT("SizeOverflow"));

	// Rollback 3: EntityIdentity->Size < 0.
	Identity->Size = FFluxPrimeIntRange(-1);
	AddExpectedError(TEXT("outside the valid Int16 range"), EAutomationExpectedErrorFlags::Contains, 1);
	TestFalse(TEXT("Negative Size rejected"), DataModule.Initialized(Context));
	VerifySentinelPreserved(TEXT("NegativeSize"));
	Identity->Size = FFluxPrimeIntRange(42);

	// Rollback 4: PendingStores partial build failure (missing Size tag in schema) must NOT overwrite live DataStores via MoveTemp.
	UFluxPrimeDataStoreConfiguration* IncompleteSchema = NewObject<UFluxPrimeDataStoreConfiguration>(Outer);
	AddGenericSchemaEntry(IncompleteSchema, TAG_GenericModLocation, TBaseStructure<FVector>::Get());
	AddGenericSchemaEntry(IncompleteSchema, TAG_GenericModRotation, TBaseStructure<FRotator>::Get());
	AddGenericSchemaEntry(IncompleteSchema, TAG_GenericModId, FFluxPrimeWrapperInt16::StaticStruct());
	TestTrue(TEXT("Incomplete schema assigned"), SetDataModuleSchema(DataModule, IncompleteSchema));

	Catalog[0].TotalEntityOnPool = 10; // Distinct from existing 4 so overwrite would be immediately visible.
	AddExpectedError(TEXT("was not found in this archetype's data store"), EAutomationExpectedErrorFlags::Contains, 1);
	TestFalse(TEXT("Missing tag in pendingStores triggers rollback"), DataModule.Initialized(Context));
	VerifySentinelPreserved(TEXT("PendingStoresRollback"));

	// Rollback 5: Null DataStoreIdentity preserves existing DataStores.
	TestTrue(TEXT("Null schema assigned"), SetDataModuleSchema(DataModule, nullptr));
	AddExpectedError(TEXT("DataStoreIdentity is not set"), EAutomationExpectedErrorFlags::Contains, 1);
	TestFalse(TEXT("Null DataStoreIdentity triggers rollback"), DataModule.Initialized(Context));
	VerifySentinelPreserved(TEXT("NullSchemaRollback"));

	// Rollback 6: Mismatched component count preserves existing DataStores.
	TestTrue(TEXT("Valid schema restored"), SetDataModuleSchema(DataModule, ValidSchema));
	TArray<TObjectPtr<UInstancedStaticMeshComponent>> EmptyComponents;
	FFluxPrimeDataModuleContext BadContext = Context;
	BadContext.Components = &EmptyComponents;
	AddExpectedError(TEXT("invalid context or component count"), EAutomationExpectedErrorFlags::Contains, 1);
	TestFalse(TEXT("Mismatched component count rejected"), DataModule.Initialized(BadContext));
	VerifySentinelPreserved(TEXT("ComponentCountMismatch"));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FFluxPrimeGenericSpawnerPedestrianTest,
	"FluxPrime.Core.GenericModules.SpawnerPedestrianWithoutHealthOrAbility",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeGenericSpawnerPedestrianTest::RunTest(const FString& Parameters)
{
	FFluxPrimeSpawnerModule Spawner;
	TestEqual(TEXT("Generic SpawnerModule domain is NAME_None"), Spawner.GetDomainName(), NAME_None);
	TestTrue(TEXT("Generic SpawnerModule role is Spawner"), Spawner.GetModuleRole() == EFluxPrimeModuleRole::Spawner);

	UObject* Outer = GetTransientPackage();
	UFluxPrimeTestAbilityEntityConfig* PedestrianIdentity = NewObject<UFluxPrimeTestAbilityEntityConfig>(Outer);
	PedestrianIdentity->Identity = FName(TEXT("Pedestrian"));
	PedestrianIdentity->Size = FFluxPrimeIntRange(35);

	// Store has ONLY the 6 core columns — intentionally NO Health, NO MaxSpeed, NO Ability, NO Nav, NO Animation.
	TArray<FFluxPrimeArchetypeDataStore> Stores;
	Stores.SetNum(1);
	PopulateMinimalPedestrianStore(Stores[0], 3);

	ConfigureMinimalPedestrianSpawnerTags(Spawner);
	TestTrue(TEXT("Minimal Pedestrian TagConfig is valid"), Spawner.DataTagConfig.IsValid());

	Spawner.Initialized(Stores, true);
	TestTrue(TEXT("Pedestrian spawner initializes cleanly without Health/Ability columns"), Spawner.IsAllDataValid);
	TestTrue(TEXT("Pedestrian spawner reports ready"), Spawner.IsInitializedReady());

	// Even when optional Health and Ability tags ARE authored on DataTagConfig, absent columns must NOT fail IsAllDataValid.
	Spawner.DataTagConfig.EntityDataHealthConfig = MakeGenericDataConfig(TAG_GenericModHealth, FFluxPrimeWrapperInt16::StaticStruct());
	Spawner.DataTagConfig.EntityDataRequestAbilityConfig = MakeGenericDataConfig(TAG_GenericModRequestAbility, FFluxPrimeWrapperBool::StaticStruct());
	Spawner.DataTagConfig.EntityDataMaxSpeedConfig = MakeGenericDataConfig(TAG_GenericModMaxSpeed, FFluxPrimeWrapperFloat::StaticStruct());
	Spawner.Initialized(Stores, true);
	TestTrue(TEXT("Optional Health/Ability/MaxSpeed tags absent in DataStore still keep IsAllDataValid true"), Spawner.IsAllDataValid);

	TMap<FName, int8> EntityTypes;
	EntityTypes.Add(PedestrianIdentity->Identity, 0);

	FFluxPrimeGlobalStateTable StateTable;
	StateTable.RegisterState(TAG_GenericModStateIdle); // 0
	StateTable.RegisterState(TAG_GenericModStateWalk); // 1

	FFluxPrimeSpawnerContext SpawnCtx;
	SpawnCtx.GlobalStateTags = StateTable.View();
	SpawnCtx.EntityTypes = &EntityTypes;
	SpawnCtx.Identity = PedestrianIdentity;
	SpawnCtx.Location = FVector(120.0, 240.0, 10.0);
	SpawnCtx.Rotation = FRotator(15.0, 90.0, 30.0); // Pitch and Roll stripped; Yaw kept.
	SpawnCtx.InitialState = TAG_GenericModStateIdle;
	SpawnCtx.DataStores = &Stores;

	int32 Row0 = INDEX_NONE;
	TestTrue(TEXT("SpawnEntity succeeds for minimal Pedestrian (row 0)"), Spawner.SpawnEntity(SpawnCtx, &Row0));
	TestEqual(TEXT("Row 0 returned"), Row0, 0);
	TestEqual(TEXT("ActiveEntityCount is 1"), Stores[0].GetActiveEntityCount(), 1);

	auto* Locations = reinterpret_cast<FVector*>(Stores[0].GetRawBufferData(Stores[0].GetDataID(TAG_GenericModLocation)));
	auto* Rotations = reinterpret_cast<FRotator*>(Stores[0].GetRawBufferData(Stores[0].GetDataID(TAG_GenericModRotation)));
	auto* Ids = reinterpret_cast<FFluxPrimeWrapperInt16*>(Stores[0].GetRawBufferData(Stores[0].GetDataID(TAG_GenericModId)));
	auto* States = reinterpret_cast<FFluxPrimeWrapperInt8*>(Stores[0].GetRawBufferData(Stores[0].GetDataID(TAG_GenericModState)));
	auto* Alives = reinterpret_cast<FFluxPrimeWrapperBool*>(Stores[0].GetRawBufferData(Stores[0].GetDataID(TAG_GenericModConditionAlive)));
	auto* BackToPools = reinterpret_cast<FFluxPrimeWrapperBool*>(Stores[0].GetRawBufferData(Stores[0].GetDataID(TAG_GenericModRequestBackToPool)));

	TestTrue(TEXT("Row 0 Location written"), Locations[0].Equals(FVector(120.0, 240.0, 10.0), KINDA_SMALL_NUMBER));
	TestTrue(TEXT("Row 0 Rotation keeps Yaw only"), Rotations[0].Equals(FRotator(0.0, 90.0, 0.0), KINDA_SMALL_NUMBER));
	TestEqual(TEXT("Row 0 pre-allocated ISMC Id preserved"), Ids[0].ValueInt16, static_cast<int16>(0));
	TestEqual(TEXT("Row 0 State is Idle (0)"), States[0].ValueInt8, static_cast<int8>(0));
	TestTrue(TEXT("Row 0 ConditionAlive is true"), Alives[0].ValueBool);
	TestFalse(TEXT("Row 0 RequestBackToPool is false"), BackToPools[0].ValueBool);

	// Spawn row 1 with Walk state.
	SpawnCtx.Location = FVector(300.0, 400.0, 0.0);
	SpawnCtx.InitialState = TAG_GenericModStateWalk;
	int32 Row1 = INDEX_NONE;
	TestTrue(TEXT("SpawnEntity succeeds for row 1"), Spawner.SpawnEntity(SpawnCtx, &Row1));
	TestEqual(TEXT("Row 1 returned"), Row1, 1);
	TestEqual(TEXT("Row 1 State is Walk (1)"), States[1].ValueInt8, static_cast<int8>(1));
	TestEqual(TEXT("ActiveEntityCount is 2"), Stores[0].GetActiveEntityCount(), 2);

	// Unregistered state tag rejected without activating a row.
	FFluxPrimeSpawnerContext BadStateCtx = SpawnCtx;
	BadStateCtx.InitialState = TAG_GenericModStateUnregistered;
	AddExpectedError(TEXT("does not resolve to a valid global state id"), EAutomationExpectedErrorFlags::Contains, 1);
	TestFalse(TEXT("Unregistered state rejected"), Spawner.SpawnEntity(BadStateCtx));
	TestEqual(TEXT("ActiveEntityCount unchanged on bad state"), Stores[0].GetActiveEntityCount(), 2);

	// State index > int8::Max (128) rejected cleanly.
	TArray<FGameplayTag> OversizedStates;
	OversizedStates.SetNum(129);
	for (int32 i = 0; i < 128; ++i)
	{
		OversizedStates[i] = TAG_GenericModStateIdle;
	}
	OversizedStates[128] = TAG_GenericModStateOverflow;

	FFluxPrimeSpawnerContext OverflowStateCtx = SpawnCtx;
	OverflowStateCtx.GlobalStateTags = TConstArrayView<FGameplayTag>(OversizedStates);
	OverflowStateCtx.InitialState = TAG_GenericModStateOverflow;
	AddExpectedError(TEXT("does not resolve to a valid global state id"), EAutomationExpectedErrorFlags::Contains, 1);
	TestFalse(TEXT("State index 128 rejected"), Spawner.SpawnEntity(OverflowStateCtx));
	TestEqual(TEXT("ActiveEntityCount unchanged on overflow state"), Stores[0].GetActiveEntityCount(), 2);

	// Empty GlobalStateTags rejected cleanly.
	FFluxPrimeSpawnerContext EmptyStatesCtx = SpawnCtx;
	EmptyStatesCtx.GlobalStateTags = {};
	AddExpectedError(TEXT("GlobalStateTags is unavailable"), EAutomationExpectedErrorFlags::Contains, 1);
	TestFalse(TEXT("Empty GlobalStateTags rejected"), Spawner.SpawnEntity(EmptyStatesCtx));

	// Non-authority spawner rejects authoritative SpawnEntity, allows SpawnNetEntity.
	Spawner.Initialized(Stores, false);
	TestTrue(TEXT("Non-authority Pedestrian spawner initializes cleanly"), Spawner.IsAllDataValid);
	TestFalse(TEXT("Non-authority SpawnEntity returns false"), Spawner.SpawnEntity(SpawnCtx));
	TestEqual(TEXT("ActiveEntityCount unchanged after non-authority SpawnEntity"), Stores[0].GetActiveEntityCount(), 2);

	int32 Row2 = INDEX_NONE;
	TestTrue(TEXT("Non-authority SpawnNetEntity succeeds for row 2"), Spawner.SpawnNetEntity(SpawnCtx, &Row2));
	TestEqual(TEXT("Row 2 returned"), Row2, 2);
	TestEqual(TEXT("ActiveEntityCount reaches pool capacity 3"), Stores[0].GetActiveEntityCount(), 3);

	// Pool full -> rejected without exceeding capacity.
	TestFalse(TEXT("Full pool rejects further spawns"), Spawner.SpawnNetEntity(SpawnCtx));
	TestEqual(TEXT("ActiveEntityCount stays at capacity 3"), Stores[0].GetActiveEntityCount(), 3);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FFluxPrimeGenericSpawnerRespawnWithValuesTest,
	"FluxPrime.Core.GenericModules.SpawnerRespawnWithValues",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeGenericSpawnerRespawnWithValuesTest::RunTest(const FString& Parameters)
{
	UObject* Outer = GetTransientPackage();
	UFluxPrimeTestAbilityEntityConfig* Identity = NewObject<UFluxPrimeTestAbilityEntityConfig>(Outer);
	Identity->Identity = FName(TEXT("HybridUnit"));
	Identity->Size = FFluxPrimeIntRange(50);

	TArray<FFluxPrimeArchetypeDataStore> Stores;
	Stores.SetNum(1);
	PopulateFullOptionalStore(Stores[0], 4);

	FFluxPrimeSpawnerModule Spawner;
	ConfigureFullOptionalSpawnerTags(Spawner);
	Spawner.Initialized(Stores, true);
	TestTrue(TEXT("Full-optional spawner initializes cleanly"), Spawner.IsAllDataValid);

	// Dirty recycled row 0 with stale dead-occupant values across every optional & row-reset buffer.
	auto* MaxSpeeds = reinterpret_cast<FFluxPrimeWrapperFloat*>(Stores[0].GetRawBufferData(Stores[0].GetDataID(TAG_GenericModMaxSpeed)));
	auto* Healths = reinterpret_cast<FFluxPrimeWrapperInt16*>(Stores[0].GetRawBufferData(Stores[0].GetDataID(TAG_GenericModHealth)));
	auto* Waypoints = reinterpret_cast<FVector*>(Stores[0].GetRawBufferData(Stores[0].GetDataID(TAG_GenericModWaypoint)));
	auto* ReqAbilities = reinterpret_cast<FFluxPrimeWrapperBool*>(Stores[0].GetRawBufferData(Stores[0].GetDataID(TAG_GenericModRequestAbility)));
	auto* ReqNotifies = reinterpret_cast<FFluxPrimeWrapperInt32*>(Stores[0].GetRawBufferData(Stores[0].GetDataID(TAG_GenericModRequestNotify)));
	auto* AnimStartTimes = reinterpret_cast<FFluxPrimeWrapperFloat*>(Stores[0].GetRawBufferData(Stores[0].GetDataID(TAG_GenericModAnimStartTime)));
	auto* AnimPrevFrames = reinterpret_cast<FFluxPrimeWrapperFloat*>(Stores[0].GetRawBufferData(Stores[0].GetDataID(TAG_GenericModAnimPrevFrame)));
	auto* TargetIds = reinterpret_cast<FFluxPrimeWrapperInt16*>(Stores[0].GetRawBufferData(Stores[0].GetDataID(TAG_GenericModTargetId)));
	auto* LastOptTimes = reinterpret_cast<FFluxPrimeWrapperFloat*>(Stores[0].GetRawBufferData(Stores[0].GetDataID(TAG_GenericModLastOptimize)));
	auto* LastMoveTimes = reinterpret_cast<FFluxPrimeWrapperFloat*>(Stores[0].GetRawBufferData(Stores[0].GetDataID(TAG_GenericModLastMoveTarget)));
	auto* CorridorCounts = reinterpret_cast<FFluxPrimeWrapperUint8*>(Stores[0].GetRawBufferData(Stores[0].GetDataID(TAG_GenericModCountCorridor)));
	auto* NeedReplans = reinterpret_cast<FFluxPrimeWrapperBool*>(Stores[0].GetRawBufferData(Stores[0].GetDataID(TAG_GenericModNeedReplan)));
	auto* WaypointCounts = reinterpret_cast<FFluxPrimeWrapperUint8*>(Stores[0].GetRawBufferData(Stores[0].GetDataID(TAG_GenericModCountWaypoints)));
	auto* Velocities = reinterpret_cast<FVector*>(Stores[0].GetRawBufferData(Stores[0].GetDataID(TAG_GenericModVelocity)));
	auto* Accelerations = reinterpret_cast<FVector*>(Stores[0].GetRawBufferData(Stores[0].GetDataID(TAG_GenericModAcceleration)));
	auto* Damages = reinterpret_cast<FFluxPrimeWrapperInt16*>(Stores[0].GetRawBufferData(Stores[0].GetDataID(TAG_GenericModDamageTaken)));
	auto* CellIds = reinterpret_cast<FFluxPrimeWrapperInt32*>(Stores[0].GetRawBufferData(Stores[0].GetDataID(TAG_GenericModCellId)));
	auto* SnapSamples = reinterpret_cast<FFluxPrimeWrapperFloat*>(Stores[0].GetRawBufferData(Stores[0].GetDataID(TAG_GenericModSnapSampleTime)));
	auto* SnapIntervals = reinterpret_cast<FFluxPrimeWrapperFloat*>(Stores[0].GetRawBufferData(Stores[0].GetDataID(TAG_GenericModSnapInterval)));
	auto* SnapConsumed = reinterpret_cast<FFluxPrimeWrapperFloat*>(Stores[0].GetRawBufferData(Stores[0].GetDataID(TAG_GenericModSnapConsumedTime)));
	auto* SnapPrevLocs = reinterpret_cast<FVector*>(Stores[0].GetRawBufferData(Stores[0].GetDataID(TAG_GenericModSnapPrevLocation)));
	auto* SnapPrevRots = reinterpret_cast<FRotator*>(Stores[0].GetRawBufferData(Stores[0].GetDataID(TAG_GenericModSnapPrevRotation)));
	auto* SnapTargetRots = reinterpret_cast<FRotator*>(Stores[0].GetRawBufferData(Stores[0].GetDataID(TAG_GenericModSnapTargetRotation)));

	MaxSpeeds[0].ValueFloat = 999.0f;
	Healths[0].ValueInt16 = 1;
	Waypoints[0] = FVector(1.0, 2.0, 3.0);
	ReqAbilities[0].ValueBool = true;
	ReqNotifies[0].ValueInt32 = 9;
	AnimStartTimes[0].ValueFloat = 4.5f;
	AnimPrevFrames[0].ValueFloat = 18.0f;
	TargetIds[0].ValueInt16 = 7;
	LastOptTimes[0].ValueFloat = 2.0f;
	LastMoveTimes[0].ValueFloat = 3.0f;
	CorridorCounts[0].ValueUint8 = 5;
	NeedReplans[0].ValueBool = false;
	WaypointCounts[0].ValueUint8 = 4;
	Velocities[0] = FVector(99.0, 99.0, 99.0);
	Accelerations[0] = FVector(50.0, 50.0, 50.0);
	Damages[0].ValueInt16 = 45;
	CellIds[0].ValueInt32 = 1234;
	SnapSamples[0].ValueFloat = 9.5f;
	SnapIntervals[0].ValueFloat = 0.033f;
	SnapConsumed[0].ValueFloat = 0.015f;
	SnapPrevLocs[0] = FVector(10.0, 20.0, 30.0);
	SnapPrevRots[0] = FRotator(0.0, 45.0, 0.0);
	SnapTargetRots[0] = FRotator(0.0, 120.0, 0.0);

	TMap<FName, int8> EntityTypes;
	EntityTypes.Add(Identity->Identity, 0);

	FFluxPrimeGlobalStateTable StateTable;
	StateTable.RegisterState(TAG_GenericModStateIdle); // 0
	StateTable.RegisterState(TAG_GenericModStateWalk); // 1

	FFluxPrimeSpawnerContext Context;
	Context.GlobalStateTags = StateTable.View();
	Context.EntityTypes = &EntityTypes;
	Context.Identity = Identity;
	Context.Location = FVector(500.0, 600.0, 20.0);
	Context.Rotation = FRotator(10.0, 135.0, 5.0);
	Context.InitialState = TAG_GenericModStateWalk;
	Context.DataStores = &Stores;
	Context.BaseSpeed = 200.0f;
	Context.BaseHealth = 150;

	FFluxPrimeRespawnValues Values;
	Values.bOverrideHealth = true;
	Values.Health = 37;
	Values.bOverrideMaxSpeed = true;
	Values.MaxSpeed = 412.5f;
	Values.bOverrideVelocity = true;
	Values.Velocity = FVector(10.0, 20.0, 0.0);
	Values.bOverrideCurrentWaypoint = true;
	Values.CurrentWaypointLocation = FVector(800.0, 900.0, 20.0);
	Values.bRequestNeedReplan = false;

	int32 ReinjectedRow = INDEX_NONE;
	TestTrue(TEXT("RespawnWithValues succeeds on recycled row 0"), Spawner.RespawnWithValues(Context, Values, &ReinjectedRow));
	TestEqual(TEXT("Reinjected row index is 0"), ReinjectedRow, 0);
	TestEqual(TEXT("ActiveEntityCount is 1"), Stores[0].GetActiveEntityCount(), 1);

	auto* Locations = reinterpret_cast<FVector*>(Stores[0].GetRawBufferData(Stores[0].GetDataID(TAG_GenericModLocation)));
	auto* Rotations = reinterpret_cast<FRotator*>(Stores[0].GetRawBufferData(Stores[0].GetDataID(TAG_GenericModRotation)));
	auto* States = reinterpret_cast<FFluxPrimeWrapperInt8*>(Stores[0].GetRawBufferData(Stores[0].GetDataID(TAG_GenericModState)));
	auto* Alives = reinterpret_cast<FFluxPrimeWrapperBool*>(Stores[0].GetRawBufferData(Stores[0].GetDataID(TAG_GenericModConditionAlive)));
	auto* BackToPools = reinterpret_cast<FFluxPrimeWrapperBool*>(Stores[0].GetRawBufferData(Stores[0].GetDataID(TAG_GenericModRequestBackToPool)));

	// Core fields.
	TestTrue(TEXT("Location restored"), Locations[0].Equals(FVector(500.0, 600.0, 20.0), KINDA_SMALL_NUMBER));
	TestTrue(TEXT("Rotation Yaw restored"), Rotations[0].Equals(FRotator(0.0, 135.0, 0.0), KINDA_SMALL_NUMBER));
	TestEqual(TEXT("State restored to Walk (1)"), States[0].ValueInt8, static_cast<int8>(1));
	TestTrue(TEXT("ConditionAlive defaults to true"), Alives[0].ValueBool);
	TestFalse(TEXT("RequestBackToPool cleared"), BackToPools[0].ValueBool);

	// Custom restored values (exact, zero speed jitter).
	TestEqual(TEXT("Health restored to exact 37"), Healths[0].ValueInt16, static_cast<int16>(37));
	TestTrue(TEXT("MaxSpeed restored to exact 412.5 without jitter"), FMath::IsNearlyEqual(MaxSpeeds[0].ValueFloat, 412.5f));
	TestTrue(TEXT("Velocity restored after row-reset"), Velocities[0].Equals(FVector(10.0, 20.0, 0.0), KINDA_SMALL_NUMBER));
	TestTrue(TEXT("CurrentWaypoint restored"), Waypoints[0].Equals(FVector(800.0, 900.0, 20.0), KINDA_SMALL_NUMBER));
	TestFalse(TEXT("RequestNeedReplan honors explicit false"), NeedReplans[0].ValueBool);

	// Recycled-row stale fields zeroed/reset.
	TestFalse(TEXT("RequestAbility reset to false"), ReqAbilities[0].ValueBool);
	TestEqual(TEXT("RequestAnimationNotify reset to INDEX_NONE"), ReqNotifies[0].ValueInt32, INDEX_NONE);
	TestTrue(TEXT("StartTimeAnimation reset to 0"), FMath::IsNearlyZero(AnimStartTimes[0].ValueFloat));
	TestTrue(TEXT("PreviousAnimationFrame reset to -1"), FMath::IsNearlyEqual(AnimPrevFrames[0].ValueFloat, -1.0f));
	TestEqual(TEXT("TargetId reset to INDEX_NONE"), TargetIds[0].ValueInt16, static_cast<int16>(INDEX_NONE));
	TestTrue(TEXT("LastOptimizeTime reset to 0"), FMath::IsNearlyZero(LastOptTimes[0].ValueFloat));
	TestTrue(TEXT("LastMoveTargetTime reset to 0"), FMath::IsNearlyZero(LastMoveTimes[0].ValueFloat));
	TestEqual(TEXT("CountCorridor reset to 0"), CorridorCounts[0].ValueUint8, static_cast<uint8>(0));
	TestEqual(TEXT("CountWaypoints reset to 0"), WaypointCounts[0].ValueUint8, static_cast<uint8>(0));
	TestTrue(TEXT("Acceleration reset to zero"), Accelerations[0].IsNearlyZero());
	TestEqual(TEXT("DamageTaken reset to 0"), Damages[0].ValueInt16, static_cast<int16>(0));
	TestEqual(TEXT("CellId reset to 0"), CellIds[0].ValueInt32, 0);
	TestTrue(TEXT("SnapshotSampleTime reset to 0"), FMath::IsNearlyZero(SnapSamples[0].ValueFloat));
	TestTrue(TEXT("SnapshotInterval reset to 0"), FMath::IsNearlyZero(SnapIntervals[0].ValueFloat));
	TestTrue(TEXT("SnapshotConsumedTime reset to 0"), FMath::IsNearlyZero(SnapConsumed[0].ValueFloat));
	TestTrue(TEXT("SnapshotPrevLocation reset to zero"), SnapPrevLocs[0].IsNearlyZero());
	TestTrue(TEXT("SnapshotPrevRotation reset to zero"), SnapPrevRots[0].IsNearlyZero());
	TestTrue(TEXT("SnapshotTargetRotation reset to zero"), SnapTargetRots[0].IsNearlyZero());

	// Non-authority (client) RespawnWithValues succeeds against a client-only minimal store for Wave 2 handover demotion.
	TArray<FFluxPrimeArchetypeDataStore> ClientStores;
	ClientStores.SetNum(1);
	PopulateMinimalPedestrianStore(ClientStores[0], 2);
	ClientStores[0].AddBuffer(TAG_GenericModVelocity, TBaseStructure<FVector>::Get(), sizeof(FVector), 2);

	FFluxPrimeSpawnerModule ClientSpawner;
	ConfigureFullOptionalSpawnerTags(ClientSpawner);
	ClientSpawner.Initialized(ClientStores, false);
	TestTrue(TEXT("Client spawner initializes with server-only optional tags absent"), ClientSpawner.IsAllDataValid);

	FFluxPrimeSpawnerContext ClientCtx = Context;
	ClientCtx.DataStores = &ClientStores;
	int32 ClientRow = INDEX_NONE;
	TestTrue(TEXT("Client RespawnWithValues succeeds"), ClientSpawner.RespawnWithValues(ClientCtx, Values, &ClientRow));
	TestEqual(TEXT("Client row index is 0"), ClientRow, 0);
	TestEqual(TEXT("Client ActiveEntityCount is 1"), ClientStores[0].GetActiveEntityCount(), 1);
	const auto* ClientVelocities = reinterpret_cast<const FVector*>(
		ClientStores[0].GetRawBufferData(ClientStores[0].GetDataID(TAG_GenericModVelocity)));
	TestTrue(TEXT("Client Velocity restored"), ClientVelocities[0].Equals(FVector(10.0, 20.0, 0.0), KINDA_SMALL_NUMBER));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FFluxPrimeGenericCompactSystemSwapAndGenerationTest,
	"FluxPrime.Core.GenericModules.CompactSystemSwapPopAndGeneration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeGenericCompactSystemSwapAndGenerationTest::RunTest(const FString& Parameters)
{
	// 1. Order class contract.
	FFluxPrimeCompactSystem CompactSystem;
	const FFluxPrimeBaseSystem& BaseRef = CompactSystem;
	TestTrue(TEXT("FFluxPrimeCompactSystem returns EFluxPrimeOrderClass::Compact"),
		BaseRef.GetOrderClass() == EFluxPrimeOrderClass::Compact);
	TestEqual(TEXT("Compact canonical sort key is 9"),
		FluxPrimeCapabilities::GetOrderClassSortKey(BaseRef.GetOrderClass()), 9);
	TestTrue(TEXT("Compact must run before Snapshot"),
		FluxPrimeCapabilities::MustRunBeforeSnapshot(BaseRef.GetOrderClass()));
	TestTrue(TEXT("Compact must run before Interpolation"),
		FluxPrimeCapabilities::MustRunBeforeInterpolation(BaseRef.GetOrderClass()));

	// 2. Null DataStores guard in polymorphic InitializeSystem.
	{
		FFluxPrimeSystemInitContext NullCtx;
		AddExpectedError(TEXT("Compact system cannot initialize: DataStores is null"), EAutomationExpectedErrorFlags::Contains, 1);
		CompactSystem.InitializeSystem(NullCtx);
		TestFalse(TEXT("Null DataStores leaves CompactSystem invalid"), CompactSystem.IsAllDataValid);
	}

	// 3. Swap-and-pop + CompactionGeneration bump + coalesced FluxPrimeRelocatorBatch.
	TArray<FFluxPrimeArchetypeDataStore> Stores;
	Stores.SetNum(1);
	PopulateMinimalPedestrianStore(Stores[0], 4);
	Stores[0].SetActiveEntityCount(4);

	auto* Locations = reinterpret_cast<FVector*>(Stores[0].GetRawBufferData(Stores[0].GetDataID(TAG_GenericModLocation)));
	auto* Ids = reinterpret_cast<FFluxPrimeWrapperInt16*>(Stores[0].GetRawBufferData(Stores[0].GetDataID(TAG_GenericModId)));
	auto* Alives = reinterpret_cast<FFluxPrimeWrapperBool*>(Stores[0].GetRawBufferData(Stores[0].GetDataID(TAG_GenericModConditionAlive)));
	auto* BackToPools = reinterpret_cast<FFluxPrimeWrapperBool*>(Stores[0].GetRawBufferData(Stores[0].GetDataID(TAG_GenericModRequestBackToPool)));

	for (int32 Row = 0; Row < 4; ++Row)
	{
		Locations[Row] = FVector(static_cast<double>(Row) * 100.0, 0.0, 0.0);
		Ids[Row].ValueInt16 = static_cast<int16>(100 + Row);
		Alives[Row].ValueBool = true;
		BackToPools[Row].ValueBool = false;
	}

	// Row 0: dead + requested back to pool -> MUST be swapped with Row 3 and popped.
	Alives[0].ValueBool = false;
	BackToPools[0].ValueBool = true;
	// Row 1: dead but NOT requested back to pool -> MUST remain active.
	Alives[1].ValueBool = false;
	BackToPools[1].ValueBool = false;
	// Row 2: alive even though requestBackToPool is true -> MUST remain active.
	Alives[2].ValueBool = true;
	BackToPools[2].ValueBool = true;
	// Row 3: alive -> relocated into Row 0.

	CompactSystem.DataTagConfig.EntityDataIdConfig = MakeGenericDataConfig(TAG_GenericModId, FFluxPrimeWrapperInt16::StaticStruct());
	CompactSystem.DataTagConfig.EntityDataConditionAliveConfig = MakeGenericDataConfig(TAG_GenericModConditionAlive, FFluxPrimeWrapperBool::StaticStruct());
	CompactSystem.DataTagConfig.EntityDataRequestBackToPoolConfig = MakeGenericDataConfig(TAG_GenericModRequestBackToPool, FFluxPrimeWrapperBool::StaticStruct());
	TestTrue(TEXT("CompactSystem DataTagConfig is valid"), CompactSystem.DataTagConfig.IsValid());

	FFluxPrimeSystemInitContext InitCtx;
	InitCtx.DataStores = &Stores;
	InitCtx.bHasAuthority = true;
	CompactSystem.InitializeSystem(InitCtx);
	TestTrue(TEXT("CompactSystem initialized polymorphically"), CompactSystem.IsAllDataValid);

	TArray<FRecordedRelocation> Relocations;
	CompactSystem.BindPresentationRelocator([&Relocations](int32 Archetype, int32 From, int32 To)
	{
		Relocations.Add({ Archetype, From, To });
	});

	const uint32 GenBeforeSwap = Stores[0].GetCompactionGeneration();
	CompactSystem.ExecuteSystem(0.016f, Stores);

	TestEqual(TEXT("ActiveEntityCount compacted from 4 to 3"), Stores[0].GetActiveEntityCount(), 3);
	TestTrue(TEXT("CompactionGeneration bumped after swap-and-pop"), Stores[0].GetCompactionGeneration() > GenBeforeSwap);
	TestEqual(TEXT("Row 0 now holds former Row 3 Id (103)"), Ids[0].ValueInt16, static_cast<int16>(103));
	TestTrue(TEXT("Row 0 now holds former Row 3 Location"), Locations[0].Equals(FVector(300.0, 0.0, 0.0), KINDA_SMALL_NUMBER));
	TestTrue(TEXT("Row 0 is alive"), Alives[0].ValueBool);
	TestEqual(TEXT("Row 1 untouched (Id 101)"), Ids[1].ValueInt16, static_cast<int16>(101));
	TestEqual(TEXT("Row 2 untouched (Id 102)"), Ids[2].ValueInt16, static_cast<int16>(102));
	TestEqual(TEXT("Popped Row 0 moved to inactive slot 3 (Id 100)"), Ids[3].ValueInt16, static_cast<int16>(100));

	if (TestEqual(TEXT("Relocator received Begin, 1 row move, and End"), Relocations.Num(), 3))
	{
		TestEqual(TEXT("Call 0 is batch Begin"), Relocations[0].FromRow, FluxPrimeRelocatorBatch::Begin);
		TestEqual(TEXT("Call 1 relocates archetype 0"), Relocations[1].Archetype, 0);
		TestEqual(TEXT("Call 1 relocates from row 3"), Relocations[1].FromRow, 3);
		TestEqual(TEXT("Call 1 relocates to row 0"), Relocations[1].ToRow, 0);
		TestEqual(TEXT("Call 2 is batch End"), Relocations[2].FromRow, FluxPrimeRelocatorBatch::End);
	}

	// 4. No-op tick does NOT bump CompactionGeneration.
	Relocations.Reset();
	const uint32 GenBeforeNoOp = Stores[0].GetCompactionGeneration();
	CompactSystem.ExecuteSystem(0.016f, Stores);
	TestEqual(TEXT("ActiveEntityCount stays 3 on no-op tick"), Stores[0].GetActiveEntityCount(), 3);
	TestEqual(TEXT("CompactionGeneration unchanged on no-op tick"), Stores[0].GetCompactionGeneration(), GenBeforeNoOp);
	TestEqual(TEXT("No-op tick only emits Begin and End batch markers"), Relocations.Num(), 2);

	// 5. Tail-only pop (Row 2 is last active row) still bumps CompactionGeneration without row swap.
	Relocations.Reset();
	Alives[2].ValueBool = false;
	BackToPools[2].ValueBool = true;
	const uint32 GenBeforeTailPop = Stores[0].GetCompactionGeneration();
	CompactSystem.ExecuteSystem(0.016f, Stores);
	TestEqual(TEXT("ActiveEntityCount shrinks from 3 to 2 on tail pop"), Stores[0].GetActiveEntityCount(), 2);
	TestTrue(TEXT("CompactionGeneration bumps even on tail-only pop"), Stores[0].GetCompactionGeneration() > GenBeforeTailPop);
	TestEqual(TEXT("Tail-only pop emits Begin and End with 0 swaps"), Relocations.Num(), 2);

	// 6. End-to-end polymorphic execution inside generic FFluxPrimeSystemsModule.
	UFluxPrimeSystemsConfiguration* SysConfig = NewObject<UFluxPrimeSystemsConfiguration>(GetTransientPackage());
	{
		FInstancedStruct CompactFrag = FInstancedStruct::Make<FFluxPrimeCompactSystem>();
		auto& Sys = CompactFrag.GetMutable<FFluxPrimeCompactSystem>();
		Sys.AvailableOnLocalServer = true;
		Sys.AvailableOnLocalClient = false;
		Sys.DataTagConfig = CompactSystem.DataTagConfig;
		SysConfig->SystemFragments.Add(MoveTemp(CompactFrag));
	}

	FFluxPrimeSystemsModule SystemsModule;
	SystemsModule.SetSystemsConfiguration(SysConfig);
	SystemsModule.InitializeSystems(InitCtx);
	TestTrue(TEXT("FFluxPrimeSystemsModule initialized with generic CompactSystem"), SystemsModule.IsAllDataValid);
	TestFalse(TEXT("Zero child init failures"), SystemsModule.HasFailedSystemInit());
	TestFalse(TEXT("Zero order violations"), SystemsModule.HasOrderViolations());
	TestNotNull(TEXT("CompactSystem queryable via GetSystem<FFluxPrimeCompactSystem>()"),
		SystemsModule.GetSystem<FFluxPrimeCompactSystem>());

	// Mark Row 1 for pool return and execute through SystemsModule.
	BackToPools[1].ValueBool = true;
	const uint32 GenBeforeModuleTick = Stores[0].GetCompactionGeneration();
	SystemsModule.ExecuteModule(0.016f, Stores);
	TestEqual(TEXT("SystemsModule compacted Row 1 -> ActiveEntityCount is 1"), Stores[0].GetActiveEntityCount(), 1);
	TestTrue(TEXT("SystemsModule tick bumped CompactionGeneration"), Stores[0].GetCompactionGeneration() > GenBeforeModuleTick);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FFluxPrimeGenericSpawnerPlaybackResetTest,
	"FluxPrime.Core.GenericModules.SpawnerPlaybackRowResets",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeGenericSpawnerPlaybackResetTest::RunTest(const FString& Parameters)
{
	UFluxPrimeTestAbilityEntityConfig* Identity = NewObject<UFluxPrimeTestAbilityEntityConfig>(GetTransientPackage());
	Identity->Identity = FName(TEXT("RecycledPedestrian"));
	Identity->Size = FFluxPrimeIntRange(32);

	TMap<FName, int8> EntityTypes;
	EntityTypes.Add(Identity->Identity, 0);

	FFluxPrimeGlobalStateTable StateTable;
	StateTable.RegisterState(TAG_GenericModStateIdle);
	StateTable.RegisterState(TAG_GenericModStateWalk);

	auto RunProfileResetCase = [&](const TCHAR* ProfileLabel, const FFluxPrimeAnimationRowConfig& RowConfig,
		bool bHasCycle, bool bHasReplicated)
	{
		TArray<FFluxPrimeArchetypeDataStore> Stores;
		Stores.SetNum(1);
		PopulateFullOptionalStore(Stores[0], 3);
		Stores[0].AddBuffer(TAG_GenericModAnimActiveClip, FFluxPrimeWrapperInt32::StaticStruct(), sizeof(FFluxPrimeWrapperInt32), 3);
		if (bHasCycle)
		{
			Stores[0].AddBuffer(TAG_GenericModAnimCycle, FFluxPrimeWrapperUint32::StaticStruct(), sizeof(FFluxPrimeWrapperUint32), 3);
		}
		if (bHasReplicated)
		{
			Stores[0].AddBuffer(TAG_GenericModAnimRestartSerial, FFluxPrimeWrapperUint32::StaticStruct(), sizeof(FFluxPrimeWrapperUint32), 3);
			Stores[0].AddBuffer(TAG_GenericModAnimPendingSample, FFluxPrimePendingAnimationSample::StaticStruct(), sizeof(FFluxPrimePendingAnimationSample), 3);
		}

		FFluxPrimeSpawnerModule Spawner;
		ConfigureFullOptionalSpawnerTags(Spawner);
		Spawner.DataTagConfig.PlaybackRows.Add(RowConfig);
		TestTrue(FString::Printf(TEXT("%s: Spawner DataTagConfig valid"), ProfileLabel), Spawner.DataTagConfig.IsValid());
		Spawner.Initialized(Stores, true);
		if (!TestTrue(FString::Printf(TEXT("%s: Spawner initialized"), ProfileLabel), Spawner.IsInitializedReady()))
		{
			return;
		}

		auto* States = reinterpret_cast<FFluxPrimeWrapperInt8*>(Stores[0].GetRawBufferData(Stores[0].GetDataID(TAG_GenericModState)));
		auto* ReqNotifies = reinterpret_cast<FFluxPrimeWrapperInt32*>(Stores[0].GetRawBufferData(Stores[0].GetDataID(TAG_GenericModRequestNotify)));
		auto* StartTimes = reinterpret_cast<FFluxPrimeWrapperFloat*>(Stores[0].GetRawBufferData(Stores[0].GetDataID(TAG_GenericModAnimStartTime)));
		auto* PrevFrames = reinterpret_cast<FFluxPrimeWrapperFloat*>(Stores[0].GetRawBufferData(Stores[0].GetDataID(TAG_GenericModAnimPrevFrame)));
		auto* Clips = reinterpret_cast<FFluxPrimeWrapperInt32*>(Stores[0].GetRawBufferData(Stores[0].GetDataID(TAG_GenericModAnimActiveClip)));
		auto* Cycles = bHasCycle
			? reinterpret_cast<FFluxPrimeWrapperUint32*>(Stores[0].GetRawBufferData(Stores[0].GetDataID(TAG_GenericModAnimCycle)))
			: nullptr;
		auto* Serials = bHasReplicated
			? reinterpret_cast<FFluxPrimeWrapperUint32*>(Stores[0].GetRawBufferData(Stores[0].GetDataID(TAG_GenericModAnimRestartSerial)))
			: nullptr;
		auto* Pending = bHasReplicated
			? reinterpret_cast<FFluxPrimePendingAnimationSample*>(Stores[0].GetRawBufferData(Stores[0].GetDataID(TAG_GenericModAnimPendingSample)))
			: nullptr;

		// Poison all 3 rows with same-state stale playback data to prove all 3 spawn paths clear them cleanly.
		for (int32 Row = 0; Row < 3; ++Row)
		{
			States[Row].ValueInt8 = 1; // Same as TAG_GenericModStateWalk!
			ReqNotifies[Row].ValueInt32 = 7;
			StartTimes[Row].ValueFloat = 42.5f;
			PrevFrames[Row].ValueFloat = 15.0f;
			Clips[Row].ValueInt32 = 3 + Row;
			if (Cycles) Cycles[Row].ValueUint32 = 9u + Row;
			if (Serials) Serials[Row].ValueUint32 = 77u + Row;
			if (Pending) Pending[Row] = { 2, 55u, 11.25f };
		}

		FFluxPrimeSpawnerContext Context;
		Context.GlobalStateTags = StateTable.View();
		Context.EntityTypes = &EntityTypes;
		Context.Identity = Identity;
		Context.Location = FVector(100.0, 200.0, 0.0);
		Context.Rotation = FRotator(0.0, 90.0, 0.0);
		Context.InitialState = TAG_GenericModStateWalk;
		Context.DataStores = &Stores;

		int32 Row0 = INDEX_NONE;
		int32 Row1 = INDEX_NONE;
		int32 Row2 = INDEX_NONE;
		TestTrue(FString::Printf(TEXT("%s: SpawnEntity succeeds"), ProfileLabel), Spawner.SpawnEntity(Context, &Row0));
		TestTrue(FString::Printf(TEXT("%s: SpawnNetEntity succeeds"), ProfileLabel), Spawner.SpawnNetEntity(Context, &Row1));
		FFluxPrimeRespawnValues Values;
		TestTrue(FString::Printf(TEXT("%s: RespawnWithValues succeeds"), ProfileLabel), Spawner.RespawnWithValues(Context, Values, &Row2));
		TestEqual(FString::Printf(TEXT("%s: All 3 rows active"), ProfileLabel), Stores[0].GetActiveEntityCount(), 3);

		for (int32 Row : { Row0, Row1, Row2 })
		{
			TestEqual(FString::Printf(TEXT("%s Row %d: RequestNotify reset"), ProfileLabel, Row), ReqNotifies[Row].ValueInt32, static_cast<int32>(INDEX_NONE));
			TestTrue(FString::Printf(TEXT("%s Row %d: StartTime reset"), ProfileLabel, Row), FMath::IsNearlyZero(StartTimes[Row].ValueFloat));
			TestTrue(FString::Printf(TEXT("%s Row %d: PrevFrame reset to -1"), ProfileLabel, Row), FMath::IsNearlyEqual(PrevFrames[Row].ValueFloat, -1.0f));
			TestEqual(FString::Printf(TEXT("%s Row %d: ActiveClipIndex reset to INDEX_NONE"), ProfileLabel, Row), Clips[Row].ValueInt32, static_cast<int32>(INDEX_NONE));
			if (Cycles)
			{
				TestEqual(FString::Printf(TEXT("%s Row %d: Cycle reset to 0"), ProfileLabel, Row), Cycles[Row].ValueUint32, 0u);
			}
			if (Serials)
			{
				TestEqual(FString::Printf(TEXT("%s Row %d: RestartSerial reset to 0"), ProfileLabel, Row), Serials[Row].ValueUint32, 0u);
			}
			if (Pending)
			{
				TestEqual(FString::Printf(TEXT("%s Row %d: PendingSample.ClipIndex reset to INDEX_NONE"), ProfileLabel, Row), Pending[Row].ClipIndex, static_cast<int32>(INDEX_NONE));
				TestEqual(FString::Printf(TEXT("%s Row %d: PendingSample.RestartSerial reset to 0"), ProfileLabel, Row), Pending[Row].RestartSerial, 0u);
				TestTrue(FString::Printf(TEXT("%s Row %d: PendingSample.LocalStartSeconds reset to 0"), ProfileLabel, Row), FMath::IsNearlyZero(Pending[Row].LocalStartSeconds));
			}
		}
	};

	FFluxPrimeAnimationRowConfig ProfileA;
	ProfileA.ActiveClipIndex.EntityDataTag = TAG_GenericModAnimActiveClip;
	RunProfileResetCase(TEXT("ProfileA"), ProfileA, false, false);

	FFluxPrimeAnimationRowConfig ProfileB = ProfileA;
	ProfileB.Cycle.EntityDataTag = TAG_GenericModAnimCycle;
	RunProfileResetCase(TEXT("ProfileB"), ProfileB, true, false);

	FFluxPrimeAnimationRowConfig ProfileC = ProfileB;
	ProfileC.RestartSerial.EntityDataTag = TAG_GenericModAnimRestartSerial;
	ProfileC.PendingSample.EntityDataTag = TAG_GenericModAnimPendingSample;
	RunProfileResetCase(TEXT("ProfileC"), ProfileC, true, true);

	// Invalid partial PlaybackRows fails Initialized cleanly.
	{
		TArray<FFluxPrimeArchetypeDataStore> Stores;
		Stores.SetNum(1);
		PopulateFullOptionalStore(Stores[0], 1);
		FFluxPrimeSpawnerModule BadSpawner;
		ConfigureFullOptionalSpawnerTags(BadSpawner);
		FFluxPrimeAnimationRowConfig Partial = ProfileB;
		Partial.RestartSerial.EntityDataTag = TAG_GenericModAnimRestartSerial; // missing PendingSample
		BadSpawner.DataTagConfig.PlaybackRows.Add(Partial);
		AddExpectedError(TEXT("valid tiered playback profile"), EAutomationExpectedErrorFlags::Contains, 1);
		BadSpawner.Initialized(Stores, true);
		TestFalse(TEXT("Partial PlaybackRows invalidates SpawnerModule"), BadSpawner.IsInitializedReady());
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FFluxPrimeGenericPlaybackCompactionAndSixFloatRelocationTest,
	"FluxPrime.Core.GenericModules.PlaybackCompactionAndSixFloatRelocation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeGenericPlaybackCompactionAndSixFloatRelocationTest::RunTest(const FString& Parameters)
{
	constexpr int32 NumArchetypes = 2;
	constexpr int32 PoolSize = 5;
	constexpr int32 ComponentStride = 7; // 6 core VAT floats + 1 unowned trailing float that core must NOT copy.

	TArray<FFluxPrimeArchetypeDataStore> Stores;
	Stores.SetNum(NumArchetypes);
	TArray<TObjectPtr<UInstancedStaticMeshComponent>> Components;
	Components.Reserve(NumArchetypes);

	for (int32 Arch = 0; Arch < NumArchetypes; ++Arch)
	{
		PopulateFullOptionalStore(Stores[Arch], PoolSize);
		Stores[Arch].SetActiveEntityCount(PoolSize);
		Stores[Arch].AddBuffer(TAG_GenericModAnimActiveClip, FFluxPrimeWrapperInt32::StaticStruct(), sizeof(FFluxPrimeWrapperInt32), PoolSize);
		Stores[Arch].AddBuffer(TAG_GenericModAnimCycle, FFluxPrimeWrapperUint32::StaticStruct(), sizeof(FFluxPrimeWrapperUint32), PoolSize);
		Stores[Arch].AddBuffer(TAG_GenericModAnimRestartSerial, FFluxPrimeWrapperUint32::StaticStruct(), sizeof(FFluxPrimeWrapperUint32), PoolSize);
		Stores[Arch].AddBuffer(TAG_GenericModAnimPendingSample, FFluxPrimePendingAnimationSample::StaticStruct(), sizeof(FFluxPrimePendingAnimationSample), PoolSize);

		UInstancedStaticMeshComponent* Comp = NewObject<UInstancedStaticMeshComponent>(GetTransientPackage());
		Comp->SetNumCustomDataFloats(ComponentStride);
		for (int32 Row = 0; Row < PoolSize; ++Row)
		{
			Comp->AddInstance(FTransform::Identity);
			for (int32 Field = 0; Field < ComponentStride; ++Field)
			{
				Comp->SetCustomDataValue(Row, Field, static_cast<float>(Arch * 10000 + Row * 100 + Field) + 0.5f, false);
			}
		}
		Components.Add(Comp);

		auto* Ids = reinterpret_cast<FFluxPrimeWrapperInt16*>(Stores[Arch].GetRawBufferData(Stores[Arch].GetDataID(TAG_GenericModId)));
		auto* Alives = reinterpret_cast<FFluxPrimeWrapperBool*>(Stores[Arch].GetRawBufferData(Stores[Arch].GetDataID(TAG_GenericModConditionAlive)));
		auto* BackToPools = reinterpret_cast<FFluxPrimeWrapperBool*>(Stores[Arch].GetRawBufferData(Stores[Arch].GetDataID(TAG_GenericModRequestBackToPool)));
		auto* Clips = reinterpret_cast<FFluxPrimeWrapperInt32*>(Stores[Arch].GetRawBufferData(Stores[Arch].GetDataID(TAG_GenericModAnimActiveClip)));
		auto* Cycles = reinterpret_cast<FFluxPrimeWrapperUint32*>(Stores[Arch].GetRawBufferData(Stores[Arch].GetDataID(TAG_GenericModAnimCycle)));
		auto* Serials = reinterpret_cast<FFluxPrimeWrapperUint32*>(Stores[Arch].GetRawBufferData(Stores[Arch].GetDataID(TAG_GenericModAnimRestartSerial)));
		auto* Pending = reinterpret_cast<FFluxPrimePendingAnimationSample*>(Stores[Arch].GetRawBufferData(Stores[Arch].GetDataID(TAG_GenericModAnimPendingSample)));

		for (int32 Row = 0; Row < PoolSize; ++Row)
		{
			Ids[Row].ValueInt16 = static_cast<int16>(Row);
			Alives[Row].ValueBool = true;
			BackToPools[Row].ValueBool = false;
			Clips[Row].ValueInt32 = Arch * 100 + Row;
			Cycles[Row].ValueUint32 = static_cast<uint32>(Arch * 1000 + Row * 10 + 1);
			Serials[Row].ValueUint32 = static_cast<uint32>(Arch * 2000 + Row * 10 + 2);
			Pending[Row] = { Arch * 300 + Row, static_cast<uint32>(Arch * 4000 + Row), 0.25f + Row };
		}
	}

	auto MarkDead = [&Stores](int32 Arch, int32 Row)
	{
		reinterpret_cast<FFluxPrimeWrapperBool*>(Stores[Arch].GetRawBufferData(Stores[Arch].GetDataID(TAG_GenericModConditionAlive)))[Row].ValueBool = false;
		reinterpret_cast<FFluxPrimeWrapperBool*>(Stores[Arch].GetRawBufferData(Stores[Arch].GetDataID(TAG_GenericModRequestBackToPool)))[Row].ValueBool = true;
	};

	FFluxPrimeCompactSystem CompactSystem;
	CompactSystem.DataTagConfig.EntityDataIdConfig = MakeGenericDataConfig(TAG_GenericModId, FFluxPrimeWrapperInt16::StaticStruct());
	CompactSystem.DataTagConfig.EntityDataConditionAliveConfig = MakeGenericDataConfig(TAG_GenericModConditionAlive, FFluxPrimeWrapperBool::StaticStruct());
	CompactSystem.DataTagConfig.EntityDataRequestBackToPoolConfig = MakeGenericDataConfig(TAG_GenericModRequestBackToPool, FFluxPrimeWrapperBool::StaticStruct());
	FFluxPrimeSystemInitContext InitCtx;
	InitCtx.DataStores = &Stores;
	InitCtx.bHasAuthority = true;
	CompactSystem.InitializeSystem(InitCtx);
	TestTrue(TEXT("CompactSystem initialized"), CompactSystem.IsAllDataValid);

	TSharedRef<FFluxPrimePresentationRelocatorStats> Stats = MakeShared<FFluxPrimePresentationRelocatorStats>();
	CompactSystem.BindPresentationRelocator(FFluxPrimeAnimationSystem::CreatePresentationRelocator(&Components, Stats));

	// Multiple swaps + tail removal in Archetype 0 (rows 0, 3, 4 -> survivors: 1, 2) and 1 swap in Archetype 1 (row 1 -> survivors: 0, 4, 2, 3).
	MarkDead(0, 0);
	MarkDead(0, 3);
	MarkDead(0, 4);
	MarkDead(1, 1);

	const uint32 GenArch0Before = Stores[0].GetCompactionGeneration();
	const uint32 GenArch1Before = Stores[1].GetCompactionGeneration();
	CompactSystem.ExecuteSystem(0.016f, Stores);

	TestEqual(TEXT("Archetype 0 compacted to 2 survivors"), Stores[0].GetActiveEntityCount(), 2);
	TestEqual(TEXT("Archetype 1 compacted to 4 survivors"), Stores[1].GetActiveEntityCount(), 4);
	TestTrue(TEXT("Archetype 0 CompactionGeneration incremented"), Stores[0].GetCompactionGeneration() > GenArch0Before);
	TestTrue(TEXT("Archetype 1 CompactionGeneration incremented"), Stores[1].GetCompactionGeneration() > GenArch1Before);
	TestEqual(TEXT("Batched dirty flush invokes MarkRenderStateDirty once per dirty archetype (2 total)"),
		Stats->MarkRenderStateDirtyCallCount, static_cast<int64>(2));
	TestEqual(TEXT("Exactly 1 coalesced batch flush"), Stats->BatchFlushCount, static_cast<int64>(1));

	for (int32 Arch = 0; Arch < NumArchetypes; ++Arch)
	{
		const auto* Ids = reinterpret_cast<const FFluxPrimeWrapperInt16*>(Stores[Arch].GetRawBufferData(Stores[Arch].GetDataID(TAG_GenericModId)));
		const auto* Clips = reinterpret_cast<const FFluxPrimeWrapperInt32*>(Stores[Arch].GetRawBufferData(Stores[Arch].GetDataID(TAG_GenericModAnimActiveClip)));
		const auto* Cycles = reinterpret_cast<const FFluxPrimeWrapperUint32*>(Stores[Arch].GetRawBufferData(Stores[Arch].GetDataID(TAG_GenericModAnimCycle)));
		const auto* Serials = reinterpret_cast<const FFluxPrimeWrapperUint32*>(Stores[Arch].GetRawBufferData(Stores[Arch].GetDataID(TAG_GenericModAnimRestartSerial)));
		const auto* Pending = reinterpret_cast<const FFluxPrimePendingAnimationSample*>(Stores[Arch].GetRawBufferData(Stores[Arch].GetDataID(TAG_GenericModAnimPendingSample)));

		for (int32 Row = 0; Row < Stores[Arch].GetActiveEntityCount(); ++Row)
		{
			const int32 OrigId = Ids[Row].ValueInt16;
			TestEqual(TEXT("Survivor ActiveClipIndex matches original row"), Clips[Row].ValueInt32, Arch * 100 + OrigId);
			TestEqual(TEXT("Survivor Cycle matches original row"), Cycles[Row].ValueUint32, static_cast<uint32>(Arch * 1000 + OrigId * 10 + 1));
			TestEqual(TEXT("Survivor RestartSerial matches original row"), Serials[Row].ValueUint32, static_cast<uint32>(Arch * 2000 + OrigId * 10 + 2));
			TestEqual(TEXT("Survivor PendingSample.ClipIndex matches original row"), Pending[Row].ClipIndex, Arch * 300 + OrigId);
			TestEqual(TEXT("Survivor PendingSample.RestartSerial matches original row"), Pending[Row].RestartSerial, static_cast<uint32>(Arch * 4000 + OrigId));
			TestTrue(TEXT("Survivor PendingSample.LocalStartSeconds matches original row"),
				FMath::IsNearlyEqual(Pending[Row].LocalStartSeconds, 0.25f + OrigId));

			// Core relocator strictly copies 6 VAT floats; float [6] retains the destination row's original value!
			for (int32 Field = 0; Field < FFluxPrimeAnimationSystem::AnimationCustomDataFloatCount; ++Field)
			{
				TestEqual(TEXT("Core 6-float relocator copies VAT float"),
					Components[Arch]->PerInstanceSMCustomData[Row * ComponentStride + Field],
					static_cast<float>(Arch * 10000 + OrigId * 100 + Field) + 0.5f);
			}
			TestEqual(TEXT("Core 6-float relocator leaves trailing unowned float [6] untouched"),
				Components[Arch]->PerInstanceSMCustomData[Row * ComponentStride + 6],
				static_cast<float>(Arch * 10000 + Row * 100 + 6) + 0.5f);
		}
	}

	// Tail-only removal (last active row of Archetype 0) bumps generation with 0 relocations and 0 dirty flushes.
	const int64 RelocatedBeforeTail = Stats->RelocatedRowCount;
	const int64 DirtyBeforeTail = Stats->MarkRenderStateDirtyCallCount;
	const uint32 GenBeforeTail = Stores[0].GetCompactionGeneration();
	MarkDead(0, 1);
	CompactSystem.ExecuteSystem(0.016f, Stores);
	TestEqual(TEXT("Tail removal leaves 1 survivor in Archetype 0"), Stores[0].GetActiveEntityCount(), 1);
	TestTrue(TEXT("Tail removal bumps CompactionGeneration"), Stores[0].GetCompactionGeneration() > GenBeforeTail);
	TestEqual(TEXT("Tail removal relocates 0 rows"), Stats->RelocatedRowCount, RelocatedBeforeTail);
	TestEqual(TEXT("Tail removal triggers 0 dirty flushes"), Stats->MarkRenderStateDirtyCallCount, DirtyBeforeTail);

	// Reuse the vacated slot (row 1 of Archetype 0) via FFluxPrimeSpawnerModule -> playback columns cleared, row 0 survivor preserved.
	UFluxPrimeTestAbilityEntityConfig* Identity = NewObject<UFluxPrimeTestAbilityEntityConfig>(GetTransientPackage());
	Identity->Identity = FName(TEXT("CoreCompactPedestrian"));
	TMap<FName, int8> EntityTypes;
	EntityTypes.Add(Identity->Identity, 0);
	FFluxPrimeGlobalStateTable StateTable;
	StateTable.RegisterState(TAG_GenericModStateWalk);

	FFluxPrimeSpawnerModule Spawner;
	ConfigureFullOptionalSpawnerTags(Spawner);
	FFluxPrimeAnimationRowConfig ProfileC;
	ProfileC.ActiveClipIndex.EntityDataTag = TAG_GenericModAnimActiveClip;
	ProfileC.Cycle.EntityDataTag = TAG_GenericModAnimCycle;
	ProfileC.RestartSerial.EntityDataTag = TAG_GenericModAnimRestartSerial;
	ProfileC.PendingSample.EntityDataTag = TAG_GenericModAnimPendingSample;
	Spawner.DataTagConfig.PlaybackRows.Add(ProfileC);
	Spawner.Initialized(Stores, true);
	TestTrue(TEXT("Spawner initialized for reuse check"), Spawner.IsInitializedReady());

	FFluxPrimeSpawnerContext SpawnCtx;
	SpawnCtx.GlobalStateTags = StateTable.View();
	SpawnCtx.EntityTypes = &EntityTypes;
	SpawnCtx.Identity = Identity;
	SpawnCtx.InitialState = TAG_GenericModStateWalk;
	SpawnCtx.DataStores = &Stores;

	const int32 SurvivorClipBeforeReuse =
		reinterpret_cast<const FFluxPrimeWrapperInt32*>(Stores[0].GetRawBufferData(Stores[0].GetDataID(TAG_GenericModAnimActiveClip)))[0].ValueInt32;
	int32 ReusedRow = INDEX_NONE;
	TestTrue(TEXT("SpawnEntity reuses vacated row 1"), Spawner.SpawnEntity(SpawnCtx, &ReusedRow));
	TestEqual(TEXT("Reused row index is 1"), ReusedRow, 1);

	const auto* Arch0Clips = reinterpret_cast<const FFluxPrimeWrapperInt32*>(Stores[0].GetRawBufferData(Stores[0].GetDataID(TAG_GenericModAnimActiveClip)));
	const auto* Arch0Cycles = reinterpret_cast<const FFluxPrimeWrapperUint32*>(Stores[0].GetRawBufferData(Stores[0].GetDataID(TAG_GenericModAnimCycle)));
	const auto* Arch0Serials = reinterpret_cast<const FFluxPrimeWrapperUint32*>(Stores[0].GetRawBufferData(Stores[0].GetDataID(TAG_GenericModAnimRestartSerial)));
	const auto* Arch0Pending = reinterpret_cast<const FFluxPrimePendingAnimationSample*>(Stores[0].GetRawBufferData(Stores[0].GetDataID(TAG_GenericModAnimPendingSample)));
	const auto* Arch0PrevFrame = reinterpret_cast<const FFluxPrimeWrapperFloat*>(Stores[0].GetRawBufferData(Stores[0].GetDataID(TAG_GenericModAnimPrevFrame)));
	TestEqual(TEXT("Reused row ActiveClipIndex reset to INDEX_NONE"), Arch0Clips[1].ValueInt32, static_cast<int32>(INDEX_NONE));
	TestEqual(TEXT("Reused row Cycle reset to 0"), Arch0Cycles[1].ValueUint32, 0u);
	TestEqual(TEXT("Reused row RestartSerial reset to 0"), Arch0Serials[1].ValueUint32, 0u);
	TestEqual(TEXT("Reused row PendingSample cleared"), Arch0Pending[1].ClipIndex, static_cast<int32>(INDEX_NONE));
	TestTrue(TEXT("Reused row PreviousAnimationFrame reset to -1"), FMath::IsNearlyEqual(Arch0PrevFrame[1].ValueFloat, -1.0f));
	TestEqual(TEXT("Existing survivor row 0 clip preserved across reuse"), Arch0Clips[0].ValueInt32, SurvivorClipBeforeReuse);

	return true;
}

#endif
