#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/World.h"
#include "Framework/Configurations/FluxPrimeDataStoreConfiguration.h"
#include "Framework/Configurations/FluxPrimeEntityConfiguration.h"
#include "Framework/Core/FluxPrimeBaseModule.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperFloat.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperInt.h"
#include "Framework/Modules/FluxPrimeDataModule.h"
#include "Generics/Systems/Animation/FluxPrimeAnimationSystem.h"
#include "NativeGameplayTags.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_ModuleValidation, "FluxPrime.Tests.ModuleValidation");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_PlaybackValLoc, "FluxPrime.Tests.PlaybackVal.Location");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_PlaybackValRot, "FluxPrime.Tests.PlaybackVal.Rotation");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_PlaybackValId, "FluxPrime.Tests.PlaybackVal.Id");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_PlaybackValSize, "FluxPrime.Tests.PlaybackVal.Size");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_PlaybackValState, "FluxPrime.Tests.PlaybackVal.State");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_PlaybackValAnimState, "FluxPrime.Tests.PlaybackVal.AnimState");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_PlaybackValStart, "FluxPrime.Tests.PlaybackVal.Start");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_PlaybackValPrevFrame, "FluxPrime.Tests.PlaybackVal.PrevFrame");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_PlaybackValCell, "FluxPrime.Tests.PlaybackVal.Cell");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_PlaybackValReqNotify, "FluxPrime.Tests.PlaybackVal.ReqNotify");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_PlaybackValActiveClip, "FluxPrime.Tests.PlaybackVal.ActiveClipIndex");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_PlaybackValCycle, "FluxPrime.Tests.PlaybackVal.Cycle");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_PlaybackValSerial, "FluxPrime.Tests.PlaybackVal.RestartSerial");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_PlaybackValPending, "FluxPrime.Tests.PlaybackVal.PendingSample");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_PlaybackValWalkState, "FluxPrime.Tests.PlaybackVal.Walk");

namespace
{
struct FModuleValidationFixture : FFluxPrimeBaseModule
{
	using FFluxPrimeBaseModule::TryInitializedData;
};

void AddSchemaColumn(UFluxPrimeDataStoreConfiguration* Schema, FGameplayTag Tag, UScriptStruct* Type, bool bClient = true)
{
	FFluxPrimeDataConfigEditor& Entry = Schema->DataConfigEditors.AddDefaulted_GetRef();
	Entry.DataTag = Tag;
	Entry.StructType = Type;
	Entry.AvailableOnLocalClient = bClient;
}

FFluxPrimeDataModule MakeConfiguredDataModule(UFluxPrimeDataStoreConfiguration* Schema)
{
	FFluxPrimeDataModule Module;
	FObjectProperty* SchemaProp = FindFProperty<FObjectProperty>(
		FFluxPrimeBaseDataModule::StaticStruct(), TEXT("DataStoreIdentity"));
	check(SchemaProp);
	SchemaProp->SetObjectPropertyValue_InContainer(&Module, Schema);

	Module.DataTagConfig.EntityDataLocationConfig.EntityDataTag = TAG_PlaybackValLoc;
	Module.DataTagConfig.EntityDataLocationConfig.ExpectedStructType = TBaseStructure<FVector>::Get();
	Module.DataTagConfig.EntityDataRotationConfig.EntityDataTag = TAG_PlaybackValRot;
	Module.DataTagConfig.EntityDataRotationConfig.ExpectedStructType = TBaseStructure<FRotator>::Get();
	Module.DataTagConfig.EntityDataIdConfig.EntityDataTag = TAG_PlaybackValId;
	Module.DataTagConfig.EntityDataIdConfig.ExpectedStructType = FFluxPrimeWrapperInt16::StaticStruct();
	Module.DataTagConfig.EntityDataSizeConfig.EntityDataTag = TAG_PlaybackValSize;
	Module.DataTagConfig.EntityDataSizeConfig.ExpectedStructType = FFluxPrimeWrapperInt16::StaticStruct();
	return Module;
}

FFluxPrimeAnimationRowConfig MakeProfileA()
{
	FFluxPrimeAnimationRowConfig Config;
	Config.ActiveClipIndex.EntityDataTag = TAG_PlaybackValActiveClip;
	return Config;
}

FFluxPrimeAnimationRowConfig MakeProfileB()
{
	FFluxPrimeAnimationRowConfig Config = MakeProfileA();
	Config.Cycle.EntityDataTag = TAG_PlaybackValCycle;
	return Config;
}

FFluxPrimeAnimationRowConfig MakeProfileC()
{
	FFluxPrimeAnimationRowConfig Config = MakeProfileB();
	Config.RestartSerial.EntityDataTag = TAG_PlaybackValSerial;
	Config.PendingSample.EntityDataTag = TAG_PlaybackValPending;
	return Config;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeModuleDataValidationTest, "FluxPrime.High.ModuleDataValidation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FFluxPrimeModuleDataValidationTest::RunTest(const FString& Parameters)
{
	FFluxPrimeArchetypeDataStore store;
	store.AddBuffer(TAG_ModuleValidation, FFluxPrimeWrapperInt16::StaticStruct(), sizeof(FFluxPrimeWrapperInt16), 1);
	FFluxPrimeDataConfig config;
	config.EntityDataTag = TAG_ModuleValidation;
	config.ExpectedStructType = FFluxPrimeWrapperInt16::StaticStruct();
	FModuleValidationFixture module;
	int16 id = INDEX_NONE;
	module.TryInitializedData(store, config, id);
	TestTrue(TEXT("Valid type resolves"), module.IsAllDataValid && id == 0);
	config.ExpectedStructType = FFluxPrimeWrapperInt8::StaticStruct();
	AddExpectedError(TEXT("owning module"), EAutomationExpectedErrorFlags::Contains, 1);
	module.TryInitializedData(store, config, id);
	TestFalse(TEXT("Wrong type invalidates module"), module.IsAllDataValid);
	TestEqual(TEXT("Failure clears cached index"), id, static_cast<int16>(INDEX_NONE));
	module.IsAllDataValid = true;
	config.ExpectedStructType = nullptr;
	AddExpectedError(TEXT("owning module"), EAutomationExpectedErrorFlags::Contains, 1);
	module.TryInitializedData(store, config, id);
	TestFalse(TEXT("Null expected type rejects resolution"), module.IsAllDataValid);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimePlaybackRowProfilesTest, "FluxPrime.High.PlaybackRowProfiles",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FFluxPrimePlaybackRowProfilesTest::RunTest(const FString& Parameters)
{
	// 1. Static profile validity checks: exact Profiles A, B, C pass; partial/duplicate/wrong-type fail closed.
	{
		TestTrue(TEXT("Profile A valid"), MakeProfileA().IsValid() && MakeProfileA().IsProfileA());
		TestTrue(TEXT("Profile B valid"), MakeProfileB().IsValid() && MakeProfileB().IsProfileB());
		TestTrue(TEXT("Profile C valid"), MakeProfileC().IsValid() && MakeProfileC().IsProfileC());

		FFluxPrimeAnimationRowConfig Empty;
		TestFalse(TEXT("Empty row config invalid"), Empty.IsValid());

		FFluxPrimeAnimationRowConfig CycleWithoutClip;
		CycleWithoutClip.Cycle.EntityDataTag = TAG_PlaybackValCycle;
		TestFalse(TEXT("Cycle without ActiveClipIndex rejected"), CycleWithoutClip.IsValid());

		FFluxPrimeAnimationRowConfig SerialWithoutPending = MakeProfileB();
		SerialWithoutPending.RestartSerial.EntityDataTag = TAG_PlaybackValSerial;
		TestFalse(TEXT("RestartSerial without PendingSample rejected"), SerialWithoutPending.IsValid());

		FFluxPrimeAnimationRowConfig PendingWithoutSerial = MakeProfileB();
		PendingWithoutSerial.PendingSample.EntityDataTag = TAG_PlaybackValPending;
		TestFalse(TEXT("PendingSample without RestartSerial rejected"), PendingWithoutSerial.IsValid());

		FFluxPrimeAnimationRowConfig ReplicatedWithoutCycle = MakeProfileA();
		ReplicatedWithoutCycle.RestartSerial.EntityDataTag = TAG_PlaybackValSerial;
		ReplicatedWithoutCycle.PendingSample.EntityDataTag = TAG_PlaybackValPending;
		TestFalse(TEXT("RestartSerial+PendingSample without Cycle rejected"), ReplicatedWithoutCycle.IsValid());

		FFluxPrimeAnimationRowConfig DuplicateTag = MakeProfileC();
		DuplicateTag.RestartSerial.EntityDataTag = TAG_PlaybackValCycle;
		TestFalse(TEXT("Duplicate tag across playback fields rejected"), DuplicateTag.IsValid());

		FFluxPrimeAnimationRowConfig WrongType = MakeProfileA();
		WrongType.ActiveClipIndex.ExpectedStructType = FFluxPrimeWrapperInt16::StaticStruct();
		TestFalse(TEXT("Mismatched ExpectedStructType rejected"), WrongType.IsValid());
	}

	// 2. DataModule: Legacy (empty), Profile A (4B), Profile B (8B), Profile C (24B) + INDEX_NONE init + client schema gate.
	UFluxPrimeEntityConfiguration* EntityConfig = NewObject<UFluxPrimeEntityConfiguration>(GetTransientPackage());
	EntityConfig->Size = FFluxPrimeIntRange(32);

	TArray<FFluxPrimeArchetypeEntityCatalog> Catalog;
	Catalog.SetNum(1);
	Catalog[0].EntityIdentity = EntityConfig;
	Catalog[0].TotalEntityOnPool = 4;

	TArray<TObjectPtr<UInstancedStaticMeshComponent>> Components;
	Components.Add(NewObject<UInstancedStaticMeshComponent>(GetTransientPackage()));

	auto MakeBaseSchema = []()
	{
		UFluxPrimeDataStoreConfiguration* Schema = NewObject<UFluxPrimeDataStoreConfiguration>(GetTransientPackage());
		AddSchemaColumn(Schema, TAG_PlaybackValLoc, TBaseStructure<FVector>::Get(), true);
		AddSchemaColumn(Schema, TAG_PlaybackValRot, TBaseStructure<FRotator>::Get(), true);
		AddSchemaColumn(Schema, TAG_PlaybackValId, FFluxPrimeWrapperInt16::StaticStruct(), true);
		AddSchemaColumn(Schema, TAG_PlaybackValSize, FFluxPrimeWrapperInt16::StaticStruct(), true);
		return Schema;
	};

	// 2a. Legacy (empty PlaybackRows)
	{
		UFluxPrimeDataStoreConfiguration* Schema = MakeBaseSchema();
		FFluxPrimeDataModule Module = MakeConfiguredDataModule(Schema);
		TArray<FFluxPrimeArchetypeDataStore> Stores;
		FFluxPrimeDataModuleContext Ctx{ &Components, &Catalog, &Stores, true };
		TestTrue(TEXT("Legacy empty PlaybackRows initializes"), Module.Initialized(Ctx));
		TestTrue(TEXT("Legacy leaves PlaybackRowIDs empty"), Module.PlaybackRowIDs.IsEmpty());
	}

	// 2b. Profile A (4 B/row): ActiveClipIndex explicitly initialized to INDEX_NONE across pool.
	{
		UFluxPrimeDataStoreConfiguration* Schema = MakeBaseSchema();
		AddSchemaColumn(Schema, TAG_PlaybackValActiveClip, FFluxPrimeWrapperInt32::StaticStruct(), false);
		FFluxPrimeDataModule Module = MakeConfiguredDataModule(Schema);
		Module.DataTagConfig.PlaybackRows.Add(MakeProfileA());
		TArray<FFluxPrimeArchetypeDataStore> Stores;
		FFluxPrimeDataModuleContext Ctx{ &Components, &Catalog, &Stores, true };
		if (TestTrue(TEXT("Profile A initializes without requiring client schema flag"), Module.Initialized(Ctx)))
		{
			const FFluxPrimeAnimationRowIDs& IDs = Module.PlaybackRowIDs[0];
			TestTrue(TEXT("Profile A binds ActiveClipIndex"), IDs.HasActiveClipIndex());
			TestFalse(TEXT("Profile A omits Cycle"), IDs.HasCycle());
			TestFalse(TEXT("Profile A omits replicated columns"), IDs.HasReplicatedPlayback());
			const auto* Clips = reinterpret_cast<const FFluxPrimeWrapperInt32*>(Stores[0].GetRawBufferData(IDs.ActiveClipIndex));
			for (int32 Row = 0; Row < 4; ++Row)
			{
				TestEqual(*FString::Printf(TEXT("Profile A Row %d ActiveClipIndex == INDEX_NONE"), Row),
					Clips[Row].ValueInt32, static_cast<int32>(INDEX_NONE));
			}
		}
	}

	// 2c. Profile B (8 B/row): ActiveClipIndex == INDEX_NONE, Cycle == 0.
	{
		UFluxPrimeDataStoreConfiguration* Schema = MakeBaseSchema();
		AddSchemaColumn(Schema, TAG_PlaybackValActiveClip, FFluxPrimeWrapperInt32::StaticStruct(), false);
		AddSchemaColumn(Schema, TAG_PlaybackValCycle, FFluxPrimeWrapperUint32::StaticStruct(), false);
		FFluxPrimeDataModule Module = MakeConfiguredDataModule(Schema);
		Module.DataTagConfig.PlaybackRows.Add(MakeProfileB());
		TArray<FFluxPrimeArchetypeDataStore> Stores;
		FFluxPrimeDataModuleContext Ctx{ &Components, &Catalog, &Stores, true };
		if (TestTrue(TEXT("Profile B initializes"), Module.Initialized(Ctx)))
		{
			const FFluxPrimeAnimationRowIDs& IDs = Module.PlaybackRowIDs[0];
			TestTrue(TEXT("Profile B binds ActiveClipIndex + Cycle"), IDs.HasActiveClipIndex() && IDs.HasCycle());
			TestFalse(TEXT("Profile B omits replicated columns"), IDs.HasReplicatedPlayback());
			const auto* Clips = reinterpret_cast<const FFluxPrimeWrapperInt32*>(Stores[0].GetRawBufferData(IDs.ActiveClipIndex));
			const auto* Cycles = reinterpret_cast<const FFluxPrimeWrapperUint32*>(Stores[0].GetRawBufferData(IDs.Cycle));
			for (int32 Row = 0; Row < 4; ++Row)
			{
				TestEqual(TEXT("Profile B ActiveClipIndex == INDEX_NONE"), Clips[Row].ValueInt32, static_cast<int32>(INDEX_NONE));
				TestEqual(TEXT("Profile B Cycle == 0"), Cycles[Row].ValueUint32, 0u);
			}
		}
	}

	// 2d. Profile C (24 B/row): succeeds with AvailableOnLocalClient, fails closed when any column omits client flag.
	{
		UFluxPrimeDataStoreConfiguration* Schema = MakeBaseSchema();
		AddSchemaColumn(Schema, TAG_PlaybackValActiveClip, FFluxPrimeWrapperInt32::StaticStruct(), true);
		AddSchemaColumn(Schema, TAG_PlaybackValCycle, FFluxPrimeWrapperUint32::StaticStruct(), true);
		AddSchemaColumn(Schema, TAG_PlaybackValSerial, FFluxPrimeWrapperUint32::StaticStruct(), true);
		AddSchemaColumn(Schema, TAG_PlaybackValPending, FFluxPrimePendingAnimationSample::StaticStruct(), true);

		FFluxPrimeDataModule Module = MakeConfiguredDataModule(Schema);
		Module.DataTagConfig.PlaybackRows.Add(MakeProfileC());
		TArray<FFluxPrimeArchetypeDataStore> Stores;
		FFluxPrimeDataModuleContext Ctx{ &Components, &Catalog, &Stores, true };
		if (TestTrue(TEXT("Profile C initializes with client schema flags"), Module.Initialized(Ctx)))
		{
			const FFluxPrimeAnimationRowIDs& IDs = Module.PlaybackRowIDs[0];
			TestTrue(TEXT("Profile C binds all 4 columns"), IDs.HasReplicatedPlayback());
			const auto* Clips = reinterpret_cast<const FFluxPrimeWrapperInt32*>(Stores[0].GetRawBufferData(IDs.ActiveClipIndex));
			const auto* Cycles = reinterpret_cast<const FFluxPrimeWrapperUint32*>(Stores[0].GetRawBufferData(IDs.Cycle));
			const auto* Serials = reinterpret_cast<const FFluxPrimeWrapperUint32*>(Stores[0].GetRawBufferData(IDs.RestartSerial));
			const auto* Pending = reinterpret_cast<const FFluxPrimePendingAnimationSample*>(Stores[0].GetRawBufferData(IDs.PendingSample));
			for (int32 Row = 0; Row < 4; ++Row)
			{
				TestEqual(TEXT("Profile C ActiveClipIndex == INDEX_NONE"), Clips[Row].ValueInt32, static_cast<int32>(INDEX_NONE));
				TestEqual(TEXT("Profile C Cycle == 0"), Cycles[Row].ValueUint32, 0u);
				TestEqual(TEXT("Profile C RestartSerial == 0"), Serials[Row].ValueUint32, 0u);
				TestEqual(TEXT("Profile C PendingSample.ClipIndex == INDEX_NONE"), Pending[Row].ClipIndex, static_cast<int32>(INDEX_NONE));
			}
		}

		// Flip PendingSample AvailableOnLocalClient -> false: must fail without mutating published Stores!
		Schema->DataConfigEditors.Last().AvailableOnLocalClient = false;
		AddExpectedError(TEXT("missing AvailableOnLocalClient"), EAutomationExpectedErrorFlags::Contains, 1);
		TestFalse(TEXT("Profile C rejects missing AvailableOnLocalClient"), Module.Initialized(Ctx));
		TestEqual(TEXT("Published Stores preserved on failed Profile C re-init"), Stores.Num(), 1);

		// PlaybackRows.Num() > 1 fails closed.
		Schema->DataConfigEditors.Last().AvailableOnLocalClient = true;
		Module.DataTagConfig.PlaybackRows.Add(MakeProfileA());
		AddExpectedError(TEXT("rejected 2 PlaybackRows"), EAutomationExpectedErrorFlags::Contains, 1);
		TestFalse(TEXT("PlaybackRows.Num() > 1 rejected by DataModule"), Module.Initialized(Ctx));
	}

	// 3. FFluxPrimeAnimationSystem: rejects >1 PlaybackRows and ActiveClipIndex aliasing CellID or RequestNotify.
	{
		UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
		UFluxPrimeAnimationData* AnimData = NewObject<UFluxPrimeAnimationData>(GetTransientPackage());
		AnimData->SampleRate = 30.0f;
		AnimData->NumFrames = 10;
		AnimData->Animations.AddDefaulted_GetRef().EndFrame = 9;
		TArray<TObjectPtr<UFluxPrimeAnimationData>> Animations{ AnimData };

		TArray<FFluxPrimeArchetypeDataStore> Stores;
		Stores.SetNum(1);
		Stores[0].SetTotalEntityCount(2);
		Stores[0].AddBuffer(TAG_PlaybackValId, FFluxPrimeWrapperInt16::StaticStruct(), sizeof(FFluxPrimeWrapperInt16), 2);
		Stores[0].AddBuffer(TAG_PlaybackValState, FFluxPrimeWrapperInt8::StaticStruct(), sizeof(FFluxPrimeWrapperInt8), 2);
		Stores[0].AddBuffer(TAG_PlaybackValAnimState, FFluxPrimeWrapperInt8::StaticStruct(), sizeof(FFluxPrimeWrapperInt8), 2);
		Stores[0].AddBuffer(TAG_PlaybackValStart, FFluxPrimeWrapperFloat::StaticStruct(), sizeof(FFluxPrimeWrapperFloat), 2);
		Stores[0].AddBuffer(TAG_PlaybackValPrevFrame, FFluxPrimeWrapperFloat::StaticStruct(), sizeof(FFluxPrimeWrapperFloat), 2);
		Stores[0].AddBuffer(TAG_PlaybackValCell, FFluxPrimeWrapperInt32::StaticStruct(), sizeof(FFluxPrimeWrapperInt32), 2);
		Stores[0].AddBuffer(TAG_PlaybackValLoc, TBaseStructure<FVector>::Get(), sizeof(FVector), 2);
		Stores[0].AddBuffer(TAG_PlaybackValReqNotify, FFluxPrimeWrapperInt32::StaticStruct(), sizeof(FFluxPrimeWrapperInt32), 2);
		Stores[0].AddBuffer(TAG_PlaybackValActiveClip, FFluxPrimeWrapperInt32::StaticStruct(), sizeof(FFluxPrimeWrapperInt32), 2);

		FFluxPrimeGlobalStateTable StateTable;
		StateTable.RegisterState(TAG_PlaybackValWalkState);
		FFluxPrimeGlobalNotifyTable NotifyTable;

		auto MakeAnimSystem = [&]()
		{
			FFluxPrimeAnimationSystem Sys;
			auto& Config = *FindFProperty<FStructProperty>(FFluxPrimeAnimationSystem::StaticStruct(), TEXT("DataTagConfig"))
				->ContainerPtrToValuePtr<FAnimationSystemDataTagConfig>(&Sys);
			Config.EntityDataIdConfig = { TAG_PlaybackValId, FFluxPrimeWrapperInt16::StaticStruct() };
			Config.EntityDataStateConfig = { TAG_PlaybackValState, FFluxPrimeWrapperInt8::StaticStruct() };
			Config.EntityDataAnimStateConfig = { TAG_PlaybackValAnimState, FFluxPrimeWrapperInt8::StaticStruct() };
			Config.EntityDataStartTimeAnimConfig = { TAG_PlaybackValStart, FFluxPrimeWrapperFloat::StaticStruct() };
			Config.EntityDataPreviousFrameAnimConfig = { TAG_PlaybackValPrevFrame, FFluxPrimeWrapperFloat::StaticStruct() };
			Config.EntityDataCellIdConfig = { TAG_PlaybackValCell, FFluxPrimeWrapperInt32::StaticStruct() };
			Config.EntityDataTargetLocationConfig = { TAG_PlaybackValLoc, TBaseStructure<FVector>::Get() };
			Config.EntityDataRequestAnimationNotifyConfig = { TAG_PlaybackValReqNotify, FFluxPrimeWrapperInt32::StaticStruct() };

			auto& Grid = *FindFProperty<FStructProperty>(FFluxPrimeAnimationSystem::StaticStruct(), TEXT("SpatialGridSystem"))
				->ContainerPtrToValuePtr<FFluxPrimeSpatialGridSystem>(&Sys);
			auto& GridConfig = *FindFProperty<FStructProperty>(FFluxPrimeSpatialGridSystem::StaticStruct(), TEXT("DataTagConfig"))
				->ContainerPtrToValuePtr<FSpatialGridSystemDataTagConfig>(&Grid);
			GridConfig.EntityDataLocationConfig = { TAG_PlaybackValLoc, TBaseStructure<FVector>::Get() };
			GridConfig.EntityDataCellIdConfig = { TAG_PlaybackValCell, FFluxPrimeWrapperInt32::StaticStruct() };
			return Sys;
		};

		FFluxPrimeAnimationSystemsContext Context;
		Context.world = World;
		Context.componentsISMC = &Components;
		Context.resolvedAnimationData = &Animations;
		Context.dataStores = &Stores;
		Context.GlobalStateTags = StateTable.View();
		Context.GlobalNotifyTags = NotifyTable.View();

		// Valid Profile A binds PlaybackRowIDs cleanly.
		{
			FFluxPrimeAnimationSystem Sys = MakeAnimSystem();
			auto& Config = *FindFProperty<FStructProperty>(FFluxPrimeAnimationSystem::StaticStruct(), TEXT("DataTagConfig"))
				->ContainerPtrToValuePtr<FAnimationSystemDataTagConfig>(&Sys);
			Config.PlaybackRows.Add(MakeProfileA());
			TestTrue(TEXT("Animation DataTagConfig valid with Profile A"), Config.IsValid());
			Sys.Initialized(Context);
			TestTrue(TEXT("AnimationSystem initializes Profile A"), Sys.IsAllDataValid);
			TestEqual(TEXT("AnimationSystem resolved 1 archetype row ID set"), Sys.GetPlaybackRowIDs().Num(), 1);
			TestTrue(TEXT("AnimationSystem bound ActiveClipIndex"), Sys.GetPlaybackRowIDs()[0].HasActiveClipIndex());
		}

		// Aliasing CellID fails closed.
		{
			FFluxPrimeAnimationSystem Sys = MakeAnimSystem();
			auto& Config = *FindFProperty<FStructProperty>(FFluxPrimeAnimationSystem::StaticStruct(), TEXT("DataTagConfig"))
				->ContainerPtrToValuePtr<FAnimationSystemDataTagConfig>(&Sys);
			FFluxPrimeAnimationRowConfig AliasCell;
			AliasCell.ActiveClipIndex.EntityDataTag = TAG_PlaybackValCell;
			Config.PlaybackRows.Add(AliasCell);
			TestFalse(TEXT("Aliasing CellID fails DataTagConfig::IsValid"), Config.IsValid());
			AddExpectedError(TEXT("cannot alias CellID or RequestAnimationNotify"), EAutomationExpectedErrorFlags::Contains, 1);
			Sys.Initialized(Context);
			TestFalse(TEXT("Aliasing CellID invalidates AnimationSystem"), Sys.IsAllDataValid);
		}

		// Aliasing RequestAnimationNotify fails closed.
		{
			FFluxPrimeAnimationSystem Sys = MakeAnimSystem();
			auto& Config = *FindFProperty<FStructProperty>(FFluxPrimeAnimationSystem::StaticStruct(), TEXT("DataTagConfig"))
				->ContainerPtrToValuePtr<FAnimationSystemDataTagConfig>(&Sys);
			FFluxPrimeAnimationRowConfig AliasReq;
			AliasReq.ActiveClipIndex.EntityDataTag = TAG_PlaybackValReqNotify;
			Config.PlaybackRows.Add(AliasReq);
			TestFalse(TEXT("Aliasing RequestNotify fails DataTagConfig::IsValid"), Config.IsValid());
			AddExpectedError(TEXT("cannot alias CellID or RequestAnimationNotify"), EAutomationExpectedErrorFlags::Contains, 1);
			Sys.Initialized(Context);
			TestFalse(TEXT("Aliasing RequestNotify invalidates AnimationSystem"), Sys.IsAllDataValid);
		}

		World->DestroyWorld(false);
	}

	return true;
}
#endif
