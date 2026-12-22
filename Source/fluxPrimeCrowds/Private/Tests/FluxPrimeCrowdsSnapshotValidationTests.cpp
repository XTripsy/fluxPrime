#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Engine/DemoNetConnection.h"
#include "Engine/Engine.h"
#include "Engine/NetDriver.h"
#include "FluxPrimeCrowdsController.h"
#include "FluxPrimeCrowdsVFXSubsystem.h"
#include "Managers/FluxPrimeCrowdsManager.h"
#include "Misc/ScopeExit.h"
#include "Systems/FluxPrimeCrowdsSnapshotSystem.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperBool.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperFloat.h"
#include "Framework/Data/Wrapper/FluxPrimeWrapperInt.h"
#include "NativeGameplayTags.h"
#include "NiagaraDataChannel_Global.h"
#include "NiagaraSystem.h"

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SnapshotValidationId, "FluxPrime.Tests.SnapshotValidation.Id");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SnapshotValidationCell, "FluxPrime.Tests.SnapshotValidation.Cell");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SnapshotValidationState, "FluxPrime.Tests.SnapshotValidation.State");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SnapshotValidationLocation, "FluxPrime.Tests.SnapshotValidation.Location");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SnapshotValidationWaypoint, "FluxPrime.Tests.SnapshotValidation.Waypoint");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SnapshotValidationTarget, "FluxPrime.Tests.SnapshotValidation.Target");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SnapshotValidationAlive, "FluxPrime.Tests.SnapshotValidation.Alive");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SnapshotValidationRotation, "FluxPrime.Tests.SnapshotValidation.Rotation");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SnapshotValidationSampleTime, "FluxPrime.Tests.SnapshotValidation.SampleTime");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SnapshotValidationTargetRotation, "FluxPrime.Tests.SnapshotValidation.TargetRotation");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SnapshotValidationPrevLocation, "FluxPrime.Tests.SnapshotValidation.PrevLocation");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SnapshotValidationPrevRotation, "FluxPrime.Tests.SnapshotValidation.PrevRotation");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SnapshotValidationInterval, "FluxPrime.Tests.SnapshotValidation.Interval");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SnapshotValidationArrivalTime, "FluxPrime.Tests.SnapshotValidation.ArrivalTime");

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SnapshotAnimState, "FluxPrime.Tests.SnapshotValidation.AnimState");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SnapshotStart, "FluxPrime.Tests.SnapshotValidation.Start");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SnapshotCursor, "FluxPrime.Tests.SnapshotValidation.Cursor");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SnapshotRequest, "FluxPrime.Tests.SnapshotValidation.Request");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SnapshotClip, "FluxPrime.Tests.SnapshotValidation.Clip");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SnapshotSerial, "FluxPrime.Tests.SnapshotValidation.Serial");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SnapshotCycle, "FluxPrime.Tests.SnapshotValidation.Cycle");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SnapshotPending, "FluxPrime.Tests.SnapshotValidation.Pending");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SnapshotIdle, "FluxPrime.Tests.SnapshotValidation.Idle");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SnapshotAttack, "FluxPrime.Tests.SnapshotValidation.Attack");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_SnapshotHit, "FluxPrime.Tests.SnapshotValidation.Hit");

namespace
{
struct FSnapshotValidationSystem : FFluxPrimeCrowdsSnapshotSystem
{
	using FFluxPrimeCrowdsSnapshotSystem::FlushBatch;
	using FFluxPrimeCrowdsSnapshotSystem::GetRowStride;
	using FFluxPrimeCrowdsSnapshotSystem::OnSnapshotTick;
	using FFluxPrimeCrowdsSnapshotSystem::WriteRow;
};

struct FSnapshotValidationFixture
{
	UWorld* World = nullptr;
	bool bOwnsWorld = true;
	TArray<FFluxPrimeArchetypeDataStore> Stores;
	FSnapshotValidationSystem System;
	FOnFluxPrimePayload Outbound;
	TArray<FFluxPrimeCrowdsSnapshotDataPayload> Sent;
	int32 NextSequence = 0;

	template<typename T>
	T& Property(UScriptStruct* Type, void* Object, const TCHAR* Name)
	{
		return *FindFProperty<FStructProperty>(Type, Name)->ContainerPtrToValuePtr<T>(Object);
	}

	void AddBuffer(FFluxPrimeArchetypeDataStore& Store, FGameplayTag Tag, UScriptStruct* Type)
	{
		Store.AddBuffer(Tag, Type, Type->GetStructureSize(), 4);
	}

	explicit FSnapshotValidationFixture(const bool bHasAuthority = false, const bool bBindOutbound = true,
		UWorld* ExternalWorld = nullptr, FOnFluxPrimePayload* ExternalOutbound = nullptr)
	{
		if (ExternalWorld)
		{
			World = ExternalWorld;
			bOwnsWorld = false;
		}
		else
		{
			World = UWorld::CreateWorld(EWorldType::Game, false);
			bOwnsWorld = true;
		}

		if (bBindOutbound && !ExternalOutbound)
		{
			Outbound.BindLambda([this](const FInstancedStruct& Payload)
			{
				if (const FFluxPrimeCrowdsSnapshotDataPayload* Data =
					Payload.GetPtr<FFluxPrimeCrowdsSnapshotDataPayload>())
				{
					Sent.Add(*Data);
				}
			});
		}

		Stores.SetNum(2);

		for (FFluxPrimeArchetypeDataStore& Store : Stores)
		{
			Store.SetTotalEntityCount(4);
			Store.SetActiveEntityCount(4);
			AddBuffer(Store, TAG_SnapshotValidationId, FFluxPrimeWrapperInt16::StaticStruct());
			AddBuffer(Store, TAG_SnapshotValidationCell, FFluxPrimeWrapperInt32::StaticStruct());
			AddBuffer(Store, TAG_SnapshotValidationState, FFluxPrimeWrapperInt8::StaticStruct());
			AddBuffer(Store, TAG_SnapshotValidationLocation, TBaseStructure<FVector>::Get());
			AddBuffer(Store, TAG_SnapshotValidationWaypoint, TBaseStructure<FVector>::Get());
			AddBuffer(Store, TAG_SnapshotValidationTarget, TBaseStructure<FVector>::Get());
			AddBuffer(Store, TAG_SnapshotValidationAlive, FFluxPrimeWrapperBool::StaticStruct());
			AddBuffer(Store, TAG_SnapshotValidationRotation, TBaseStructure<FRotator>::Get());
			AddBuffer(Store, TAG_SnapshotValidationSampleTime, FFluxPrimeWrapperFloat::StaticStruct());
			AddBuffer(Store, TAG_SnapshotValidationTargetRotation, TBaseStructure<FRotator>::Get());
			AddBuffer(Store, TAG_SnapshotValidationPrevLocation, TBaseStructure<FVector>::Get());
			AddBuffer(Store, TAG_SnapshotValidationPrevRotation, TBaseStructure<FRotator>::Get());
			AddBuffer(Store, TAG_SnapshotValidationInterval, FFluxPrimeWrapperFloat::StaticStruct());
			AddBuffer(Store, TAG_SnapshotValidationArrivalTime, FFluxPrimeWrapperFloat::StaticStruct());
		}

		auto& Config = Property<FSnapshotSystemDataTagConfig>(System.StaticStruct(), &System, TEXT("DataTagConfig"));
		Config.EntityDataIdConfig = { TAG_SnapshotValidationId, FFluxPrimeWrapperInt16::StaticStruct() };
		Config.EntityDataCellIdConfig = { TAG_SnapshotValidationCell, FFluxPrimeWrapperInt32::StaticStruct() };
		Config.EntityDataStateConfig = { TAG_SnapshotValidationState, FFluxPrimeWrapperInt8::StaticStruct() };
		Config.EntityDataLocationConfig = { TAG_SnapshotValidationLocation, TBaseStructure<FVector>::Get() };
		Config.EntityDataCurrentWaypointLocationConfig = { TAG_SnapshotValidationWaypoint, TBaseStructure<FVector>::Get() };
		Config.EntityDataTargetLocationConfig = { TAG_SnapshotValidationTarget, TBaseStructure<FVector>::Get() };
		Config.EntityDataConditionAliveConfig = { TAG_SnapshotValidationAlive, FFluxPrimeWrapperBool::StaticStruct() };
		Config.EntityDataRotationConfig = { TAG_SnapshotValidationRotation, TBaseStructure<FRotator>::Get() };
		Config.EntityDataSnapshotSampleTimeConfig = { TAG_SnapshotValidationSampleTime, FFluxPrimeWrapperFloat::StaticStruct() };
		Config.EntityDataSnapshotTargetRotationConfig = { TAG_SnapshotValidationTargetRotation, TBaseStructure<FRotator>::Get() };
		Config.EntityDataSnapshotPrevLocationConfig = { TAG_SnapshotValidationPrevLocation, TBaseStructure<FVector>::Get() };
		Config.EntityDataSnapshotPrevRotationConfig = { TAG_SnapshotValidationPrevRotation, TBaseStructure<FRotator>::Get() };
		Config.EntityDataSnapshotIntervalConfig = { TAG_SnapshotValidationInterval, FFluxPrimeWrapperFloat::StaticStruct() };
		Config.EntityDataSnapshotConsumedTimeConfig = { TAG_SnapshotValidationArrivalTime, FFluxPrimeWrapperFloat::StaticStruct() };

		auto& Grid = Property<FFluxPrimeSpatialGridSystem>(System.StaticStruct(), &System, TEXT("SpatialGridSystems"));
		auto& GridConfig = Property<FSpatialGridSystemDataTagConfig>(Grid.StaticStruct(), &Grid, TEXT("DataTagConfig"));
		GridConfig.EntityDataLocationConfig.EntityDataTag = TAG_SnapshotValidationLocation;
		GridConfig.EntityDataLocationConfig.ExpectedStructType = TBaseStructure<FVector>::Get();
		GridConfig.EntityDataCellIdConfig.EntityDataTag = TAG_SnapshotValidationCell;
		GridConfig.EntityDataCellIdConfig.ExpectedStructType = FFluxPrimeWrapperInt32::StaticStruct();

		FFluxPrimeSnapshotSystemContext Context;
		Context.world = World;
		Context.onOutboundPayload = ExternalOutbound ? ExternalOutbound : &Outbound;
		Context.dataStores = &Stores;
		Context.hasAuthority = bHasAuthority;
		System.Initialized(Context);

		for (int32 Type = 0; Type < Stores.Num(); ++Type)
		{
			for (int32 Row = 0; Row < 4; ++Row)
			{
				Waypoint(Type, Row) = FVector(1000 * Type + Row, 2000, 3000);
				State(Type, Row).ValueInt8 = 2;
				Alive(Type, Row).ValueBool = true;
			}
		}
	}

	~FSnapshotValidationFixture()
	{
		if (bOwnsWorld && World)
		{
			World->DestroyWorld(false);
		}
	}

	FFluxPrimeWrapperInt32& CellId(int32 Type, int32 Row)
	{
		return reinterpret_cast<FFluxPrimeWrapperInt32*>(Stores[Type].GetRawBufferData(
			Stores[Type].GetDataID(TAG_SnapshotValidationCell)))[Row];
	}

	FVector& Waypoint(int32 Type, int32 Row)
	{
		return reinterpret_cast<FVector*>(Stores[Type].GetRawBufferData(
			Stores[Type].GetDataID(TAG_SnapshotValidationWaypoint)))[Row];
	}

	FVector& Location(int32 Type, int32 Row)
	{
		return reinterpret_cast<FVector*>(Stores[Type].GetRawBufferData(
			Stores[Type].GetDataID(TAG_SnapshotValidationLocation)))[Row];
	}

	FVector& Target(int32 Type, int32 Row)
	{
		return reinterpret_cast<FVector*>(Stores[Type].GetRawBufferData(
			Stores[Type].GetDataID(TAG_SnapshotValidationTarget)))[Row];
	}

	FFluxPrimeWrapperInt8& State(int32 Type, int32 Row)
	{
		return reinterpret_cast<FFluxPrimeWrapperInt8*>(Stores[Type].GetRawBufferData(
			Stores[Type].GetDataID(TAG_SnapshotValidationState)))[Row];
	}

	FFluxPrimeWrapperBool& Alive(int32 Type, int32 Row)
	{
		return reinterpret_cast<FFluxPrimeWrapperBool*>(Stores[Type].GetRawBufferData(
			Stores[Type].GetDataID(TAG_SnapshotValidationAlive)))[Row];
	}

	FFluxPrimeWrapperFloat& SampleTime(int32 Type, int32 Row)
	{
		return reinterpret_cast<FFluxPrimeWrapperFloat*>(Stores[Type].GetRawBufferData(
			Stores[Type].GetDataID(TAG_SnapshotValidationSampleTime)))[Row];
	}

	FRotator& TargetRotation(int32 Type, int32 Row)
	{
		return reinterpret_cast<FRotator*>(Stores[Type].GetRawBufferData(
			Stores[Type].GetDataID(TAG_SnapshotValidationTargetRotation)))[Row];
	}

	FVector& PrevLocation(int32 Type, int32 Row)
	{
		return reinterpret_cast<FVector*>(Stores[Type].GetRawBufferData(
			Stores[Type].GetDataID(TAG_SnapshotValidationPrevLocation)))[Row];
	}

	FRotator& PrevRotation(int32 Type, int32 Row)
	{
		return reinterpret_cast<FRotator*>(Stores[Type].GetRawBufferData(
			Stores[Type].GetDataID(TAG_SnapshotValidationPrevRotation)))[Row];
	}

	FFluxPrimeWrapperFloat& Interval(int32 Type, int32 Row)
	{
		return reinterpret_cast<FFluxPrimeWrapperFloat*>(Stores[Type].GetRawBufferData(
			Stores[Type].GetDataID(TAG_SnapshotValidationInterval)))[Row];
	}

	TArray<int32> CurrentCounts() const
	{
		TArray<int32> Counts;
		for (const FFluxPrimeArchetypeDataStore& Store : Stores)
		{
			Counts.Add(Store.GetActiveEntityCount());
		}
		return Counts;
	}

	FInstancedStruct MakeEntry(int32 Type, int32 Row)
	{
		FFluxPrimeCrowdsSnapshotDataPayload Payload;
		Payload.Envelope.Sequence = ++NextSequence;
		Payload.Envelope.SampleTime = 12.5f;
		Payload.SnapshotActiveEntityCountDatas = CurrentCounts();

		FFluxPrimeCrowdsSnapshotData Entry;
		Entry.CrowdType = Type;
		Entry.CrowdIndex = Row;
		Entry.CrowdState = 3;
		Entry.CrowdConditionAlive = false;
		Entry.CrowdNewWaypointLocation = FVector(7, 8, 9);
		Entry.CrowdYaw = 90.0f;
		Payload.SnapshotDatas.Add(Entry);

		return FInstancedStruct::Make(Payload);
	}

	FInstancedStruct MakeEntryAtSequence(int32 Type, int32 Row, int32 Sequence, const FVector& LocationValue)
	{
		FFluxPrimeCrowdsSnapshotDataPayload Payload;
		Payload.Envelope.Sequence = Sequence;
		Payload.Envelope.SampleTime = 20.0f;
		Payload.SnapshotActiveEntityCountDatas = CurrentCounts();

		FFluxPrimeCrowdsSnapshotData Entry;
		Entry.CrowdType = Type;
		Entry.CrowdIndex = Row;
		Entry.CrowdState = 1;
		Entry.CrowdConditionAlive = true;
		Entry.CrowdNewWaypointLocation = LocationValue;
		Payload.SnapshotDatas.Add(Entry);

		return FInstancedStruct::Make(Payload);
	}

	FInstancedStruct MakeCounts(const TArray<int32>& Counts)
	{
		FFluxPrimeCrowdsSnapshotDataPayload Payload;
		Payload.Envelope.Sequence = ++NextSequence;
		Payload.Envelope.SampleTime = 12.5f;
		Payload.SnapshotActiveEntityCountDatas = Counts;
		return FInstancedStruct::Make(Payload);
	}
};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeSnapshotValidationTest, "FluxPrime.High.SnapshotValidation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeSnapshotValidationTest::RunTest(const FString& Parameters)
{
	FSnapshotValidationFixture Fixture;

	Fixture.System.ApplyPayload(Fixture.Stores, Fixture.MakeEntry(1, 3));
	TestTrue(TEXT("Valid snapshot entry still applies"), Fixture.Waypoint(1, 3).Equals(FVector(7, 8, 9)));
	TestEqual(TEXT("Valid snapshot state applies"), Fixture.State(1, 3).ValueInt8, 3);
	TestFalse(TEXT("Valid snapshot alive flag applies"), Fixture.Alive(1, 3).ValueBool);
	TestEqual(TEXT("Sample time is published to the interpolation buffer"), Fixture.SampleTime(1, 3).ValueFloat, 12.5f);
	TestEqual(TEXT("Travel yaw is published to the target rotation buffer"), static_cast<float>(Fixture.TargetRotation(1, 3).Yaw), 90.0f);
	TestEqual(TEXT("The first sample opens no interpolation window"), Fixture.Interval(1, 3).ValueFloat, 0.0f);
	TestTrue(TEXT("The spawn position is kept as the next window start"),
		Fixture.PrevLocation(1, 3).Equals(FVector(1003, 2000, 3000)));

	const FVector TypeSentinel = Fixture.Waypoint(0, 0);
	const int8 StateSentinel = Fixture.State(0, 0).ValueInt8;
	const bool AliveSentinel = Fixture.Alive(0, 0).ValueBool;

	AddExpectedError(TEXT("Snapshot system rejected"), EAutomationExpectedErrorFlags::Contains, 1);
	Fixture.System.ApplyPayload(Fixture.Stores, Fixture.MakeEntry(2, 0));
	TestTrue(TEXT("Out-of-range archetype is rejected"), Fixture.Waypoint(0, 0).Equals(TypeSentinel));
	TestEqual(TEXT("Out-of-range archetype leaves state"), Fixture.State(0, 0).ValueInt8, StateSentinel);
	TestEqual(TEXT("Out-of-range archetype leaves alive flag"), Fixture.Alive(0, 0).ValueBool, AliveSentinel);

	AddExpectedError(TEXT("Snapshot system rejected"), EAutomationExpectedErrorFlags::Contains, 2);
	Fixture.System.ApplyPayload(Fixture.Stores, Fixture.MakeEntry(0, 4));
	Fixture.System.ApplyPayload(Fixture.Stores, Fixture.MakeEntry(0, -1));
	TestTrue(TEXT("Out-of-range rows are rejected"), Fixture.Waypoint(0, 0).Equals(TypeSentinel));
	TestEqual(TEXT("Out-of-range rows leave state"), Fixture.State(0, 0).ValueInt8, StateSentinel);

	AddExpectedError(TEXT("Snapshot system rejected"), EAutomationExpectedErrorFlags::Contains, 1);
	Fixture.System.ApplyPayload(Fixture.Stores, Fixture.MakeCounts({ 4, 4, 4 }));
	TestEqual(TEXT("Oversized count payload is rejected"), Fixture.Stores[0].GetActiveEntityCount(), 4);
	TestEqual(TEXT("Oversized count payload leaves later stores untouched"), Fixture.Stores[1].GetActiveEntityCount(), 4);

	AddExpectedError(TEXT("Snapshot system rejected"), EAutomationExpectedErrorFlags::Contains, 1);
	Fixture.System.ApplyPayload(Fixture.Stores, Fixture.MakeCounts({ 4, 5 }));
	TestEqual(TEXT("Count above pool is rejected before any write"), Fixture.Stores[0].GetActiveEntityCount(), 4);
	TestEqual(TEXT("Count above pool leaves later stores untouched"), Fixture.Stores[1].GetActiveEntityCount(), 4);

	AddExpectedError(TEXT("Snapshot system rejected"), EAutomationExpectedErrorFlags::Contains, 1);
	Fixture.System.ApplyPayload(Fixture.Stores, Fixture.MakeCounts({ -1, 4 }));
	TestEqual(TEXT("Negative count is rejected"), Fixture.Stores[0].GetActiveEntityCount(), 4);

	Fixture.System.ApplyPayload(Fixture.Stores, Fixture.MakeCounts({ 1, 4 }));
	TestEqual(TEXT("Valid count payload applies the exact prefix, not active-1"), Fixture.Stores[0].GetActiveEntityCount(), 1);
	TestEqual(TEXT("Valid count payload keeps later stores"), Fixture.Stores[1].GetActiveEntityCount(), 4);

	// The apply hands interpolation two real samples: the previous target and the server spacing.
	Fixture.System.ApplyPayload(Fixture.Stores,
		Fixture.MakeEntryAtSequence(1, 3, Fixture.System.GetLastAppliedSequence() + 1, FVector(11, 11, 11)));

	TestEqual(TEXT("Server spacing becomes the interpolation window"),
		Fixture.Interval(1, 3).ValueFloat, 7.5f);
	TestTrue(TEXT("The previous target becomes the window start"),
		Fixture.PrevLocation(1, 3).Equals(FVector(7, 8, 9)));
	TestEqual(TEXT("The previous wire yaw becomes the window start"),
		static_cast<float>(Fixture.PrevRotation(1, 3).Yaw), 90.0f);

	// Out-of-order delivery: the older payload must not overwrite newer authoritative state.
	Fixture.Stores[0].SetActiveEntityCount(4);
	const int32 SequenceBefore = Fixture.System.GetLastAppliedSequence();
	Fixture.System.ApplyPayload(Fixture.Stores, Fixture.MakeEntryAtSequence(0, 1, SequenceBefore + 2, FVector(11, 11, 11)));
	TestTrue(TEXT("Newer sequence applies"), Fixture.Waypoint(0, 1).Equals(FVector(11, 11, 11)));
	const int32 DroppedBefore = Fixture.System.GetDroppedStalePayloads();
	Fixture.System.ApplyPayload(Fixture.Stores, Fixture.MakeEntryAtSequence(0, 1, SequenceBefore + 1, FVector(22, 22, 22)));
	TestTrue(TEXT("Older sequence is ignored"), Fixture.Waypoint(0, 1).Equals(FVector(11, 11, 11)));
	TestEqual(TEXT("Older sequence is counted as dropped"),
		Fixture.System.GetDroppedStalePayloads(), DroppedBefore + 1);

	// The synthetic stale payload jumped the sequence forward; keep later payloads newer than it.
	Fixture.NextSequence = Fixture.System.GetLastAppliedSequence() + 1;

	// The configured pool can exceed the buffers actually allocated; trust the allocation, not the count.
	Fixture.Stores[0].SetTotalEntityCount(6);
	Fixture.Stores[0].SetActiveEntityCount(4);
	const FVector BufferSentinel = Fixture.Waypoint(0, 3);

	AddExpectedError(TEXT("Snapshot system rejected"), EAutomationExpectedErrorFlags::Contains, 1);
	Fixture.System.ApplyPayload(Fixture.Stores, Fixture.MakeEntry(0, 4));
	TestTrue(TEXT("Row past the allocated buffer is rejected"), Fixture.Waypoint(0, 3).Equals(BufferSentinel));

	AddExpectedError(TEXT("Snapshot system rejected"), EAutomationExpectedErrorFlags::Contains, 1);
	Fixture.System.ApplyPayload(Fixture.Stores, Fixture.MakeCounts({ 5, 4 }));
	TestEqual(TEXT("Count past the allocated buffer is rejected"), Fixture.Stores[0].GetActiveEntityCount(), 4);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeSnapshotSendTest, "FluxPrime.High.SnapshotSend",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeSnapshotSendTest::RunTest(const FString& Parameters)
{
	FSnapshotValidationFixture Fixture(true);

	for (int32 Type = 0; Type < Fixture.Stores.Num(); ++Type)
	{
		for (int32 Row = 0; Row < 4; ++Row)
		{
			Fixture.Location(Type, Row) = FVector::ZeroVector;
			Fixture.Target(Type, Row) = FVector::ZeroVector;
		}
	}

	Fixture.System.ExecuteSystem(0.2f, Fixture.Stores);

	TestTrue(TEXT("A snapshot batch is emitted"), Fixture.Sent.Num() >= 1);
	if (Fixture.Sent.IsEmpty()) return false;

	const FFluxPrimeCrowdsSnapshotDataPayload& First = Fixture.Sent.Last();
	TestEqual(TEXT("Exact active count is sent, not active-1"), First.SnapshotActiveEntityCountDatas[0], 4);
	TestEqual(TEXT("Every active row is serialized (2 archetypes x 4 rows)"), First.SnapshotDatas.Num(), 8);
	TestTrue(TEXT("Sequence starts above zero"), First.Envelope.Sequence > 0);
	for (const FFluxPrimeCrowdsSnapshotData& Row : First.SnapshotDatas)
	{
		TestFalse(TEXT("Unbound playback stays absent"), Row.bHasPlayback);
	}

	const int32 FirstSequence = First.Envelope.Sequence;
	const int32 FirstBatchCount = Fixture.Sent.Num();

	Fixture.System.ExecuteSystem(0.2f, Fixture.Stores);

	TestTrue(TEXT("A later tick emits more batches"), Fixture.Sent.Num() > FirstBatchCount);
	if (Fixture.Sent.Num() > FirstBatchCount)
	{
		TestTrue(TEXT("Sequence is monotonic across ticks"),
			Fixture.Sent.Last().Envelope.Sequence > FirstSequence);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeSnapshotPlaybackPayloadTest, "FluxPrime.High.SnapshotPlaybackPayload",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeSnapshotPlaybackPayloadTest::RunTest(const FString& Parameters)
{
	FSnapshotValidationFixture Server(true);
	FSnapshotValidationFixture Client;
	TestEqual(TEXT("Staging uses the entire crowd row"), Server.System.GetRowStride(),
		static_cast<int32>(sizeof(FFluxPrimeCrowdsSnapshotData)));

	Server.Location(0, 1) = FVector(7, 8, 9);
	Server.System.OnSnapshotTick(Server.Stores);
	FFluxPrimeCrowdsSnapshotData Rows[3];
	Server.System.WriteRow(reinterpret_cast<uint8*>(&Rows[0]), { 0, 0, &Server.Stores[0] });
	Server.System.WriteRow(reinterpret_cast<uint8*>(&Rows[1]), { 0, 1, &Server.Stores[0] });

	// Inject present samples to isolate raw batching from the bound playback tests below.
	Rows[0].bHasPlayback = true;
	Rows[0].VariantOrdinal = 0;
	Rows[1].bHasPlayback = true;
	Rows[1].VariantOrdinal = 255;
	Rows[1].PhaseSeconds = 1.25f;
	Rows[1].RestartSerial = 0x80000001u;

	Rows[2] = Rows[1];
	Server.System.WriteRow(reinterpret_cast<uint8*>(&Rows[2]), { 0, 2, &Server.Stores[0] });
	FFluxPrimeSnapshotEnvelope Envelope;
	Envelope.Sequence = 1;
	Envelope.SampleTime = 12.5f;
	Server.System.FlushBatch(TConstArrayView<uint8>(reinterpret_cast<const uint8*>(Rows), sizeof(Rows)),
		UE_ARRAY_COUNT(Rows), Envelope, Server.Stores);
	if (!TestEqual(TEXT("One full batch"), Server.Sent.Num(), 1)) return false;

	const auto& Batch = Server.Sent[0].SnapshotDatas;
	if (!TestEqual(TEXT("Three complete rows"), Batch.Num(), 3)) return false;
	TestTrue(TEXT("Ordinal zero can be present"), Batch[0].bHasPlayback && Batch[0].VariantOrdinal == 0);
	TestTrue(TEXT("Ordinal 255 can be present"), Batch[1].bHasPlayback && Batch[1].VariantOrdinal == 255);
	TestEqual(TEXT("Phase survives batching"), Batch[1].PhaseSeconds, 1.25f);
	TestEqual(TEXT("Full restart serial survives batching"), Batch[1].RestartSerial, 0x80000001u);
	TestFalse(TEXT("Reused slot is absent"), Batch[2].bHasPlayback);
	TestEqual(TEXT("Reused ordinal cleared"), Batch[2].VariantOrdinal, uint8(0));
	TestEqual(TEXT("Reused phase cleared"), Batch[2].PhaseSeconds, 0.0f);
	TestEqual(TEXT("Reused serial cleared"), Batch[2].RestartSerial, 0u);
	TestTrue(TEXT("Client accepts the batch"),
		Client.System.ApplyPayload(Client.Stores, FInstancedStruct::Make(Server.Sent[0])));
	TestTrue(TEXT("Transform stays independent of playback"), Client.Waypoint(0, 1).Equals(FVector(7, 8, 9)));

	Server.System.WriteRow(reinterpret_cast<uint8*>(&Rows[1]), { INDEX_NONE, 1, nullptr });
	TestFalse(TEXT("Early return clears stale playback"), Rows[1].bHasPlayback);
	TestEqual(TEXT("Early return invalidates the address"), Rows[1].CrowdIndex, int16(INDEX_NONE));

	Server.Stores[0].SetActiveEntityCount(0);
	++Envelope.Sequence;
	Server.System.FlushBatch({}, 0, Envelope, Server.Stores);
	if (!TestEqual(TEXT("Empty batch emitted"), Server.Sent.Num(), 2)) return false;
	TestTrue(TEXT("Empty batch retains no rows"), Server.Sent[1].SnapshotDatas.IsEmpty());
	TestTrue(TEXT("Client accepts counts alone"),
		Client.System.ApplyPayload(Client.Stores, FInstancedStruct::Make(Server.Sent[1])));
	TestEqual(TEXT("Empty batch updates the active prefix"), Client.Stores[0].GetActiveEntityCount(), 0);
	return true;
}

namespace
{
struct FSnapshotPlaybackFixture : FSnapshotValidationFixture
{
	explicit FSnapshotPlaybackFixture(bool bAuthority = false) : FSnapshotValidationFixture(bAuthority)
	{
		auto& Config = Property<FAnimationSystemDataTagConfig>(Animation.StaticStruct(), &Animation, TEXT("DataTagConfig"));
		const auto& Snapshot = Property<FSnapshotSystemDataTagConfig>(System.StaticStruct(), &System, TEXT("DataTagConfig"));
		Config.EntityDataIdConfig = Snapshot.EntityDataIdConfig;
		Config.EntityDataStateConfig = Snapshot.EntityDataStateConfig;
		Config.EntityDataCellIdConfig = Snapshot.EntityDataCellIdConfig;
		Config.EntityDataTargetLocationConfig = Snapshot.EntityDataTargetLocationConfig;
		auto& Grid = Property<FFluxPrimeSpatialGridSystem>(Animation.StaticStruct(), &Animation, TEXT("SpatialGridSystem"));
		auto& GridConfig = Property<FSpatialGridSystemDataTagConfig>(Grid.StaticStruct(), &Grid, TEXT("DataTagConfig"));
		auto& SnapshotGrid = Property<FFluxPrimeSpatialGridSystem>(System.StaticStruct(), &System, TEXT("SpatialGridSystems"));
		GridConfig = Property<FSpatialGridSystemDataTagConfig>(SnapshotGrid.StaticStruct(), &SnapshotGrid, TEXT("DataTagConfig"));

		auto Bind = [this](FFluxPrimeDataConfig& Field, FGameplayTag Tag, UScriptStruct* Type)
		{
			Field = { Tag, Type };
			for (auto& Store : Stores) AddBuffer(Store, Tag, Type);
		};
		Bind(Config.EntityDataAnimStateConfig, TAG_SnapshotAnimState, FFluxPrimeWrapperInt8::StaticStruct());
		Bind(Config.EntityDataStartTimeAnimConfig, TAG_SnapshotStart, FFluxPrimeWrapperFloat::StaticStruct());
		Bind(Config.EntityDataPreviousFrameAnimConfig, TAG_SnapshotCursor, FFluxPrimeWrapperFloat::StaticStruct());
		Bind(Config.EntityDataRequestAnimationNotifyConfig, TAG_SnapshotRequest, FFluxPrimeWrapperInt32::StaticStruct());
		auto& Rows = Config.PlaybackRows.AddDefaulted_GetRef();
		Bind(Rows.ActiveClipIndex, TAG_SnapshotClip, FFluxPrimeWrapperInt32::StaticStruct());
		Bind(Rows.RestartSerial, TAG_SnapshotSerial, FFluxPrimeWrapperUint32::StaticStruct());
		Bind(Rows.Cycle, TAG_SnapshotCycle, FFluxPrimeWrapperUint32::StaticStruct());
		Bind(Rows.PendingSample, TAG_SnapshotPending, FFluxPrimePendingAnimationSample::StaticStruct());

		TArray<TObjectPtr<UFluxPrimeAnimationData>> Assets;
		for (int32 Type = 0; Type < Stores.Num(); ++Type)
		{
			auto* Mesh = NewObject<UInstancedStaticMeshComponent>();
			Mesh->SetNumCustomDataFloats(FluxPrimeCustomDataLayout::TotalCustomDataFloatCount);
			Components.Add(Mesh);
			for (int32 Row = 0; Row < Stores[Type].GetTotalEntityCount(); ++Row)
			{
				Mesh->AddInstance(FTransform::Identity);
				State(Type, Row).ValueInt8 = 1;
				Location(Type, Row) = Target(Type, Row) = FVector::ZeroVector;
			}

			// A cosmetic clip gives each gameplay slice a nonzero offset into the flat table.
			auto* Data = NewObject<UFluxPrimeAnimationData>();
			Assets.Add(Data);
			Data->SampleRate = 30;
			Data->NumFrames = 90;
			Data->DataAnimations.SetNum(2);
			Data->DataAnimations[0].StateTag = TAG_SnapshotIdle;
			Data->DataAnimations[1].StateTag = TAG_SnapshotAttack;
			for (int32 Index = 0; Index < 3; ++Index)
			{
				auto& Bake = Data->Animations.AddDefaulted_GetRef();
				Bake.StartFrame = Index * 30;
				Bake.EndFrame = Bake.StartFrame + 29;
				auto& Variant = Data->DataAnimations[Index == 0 ? 0 : 1].Variants.AddDefaulted_GetRef();
				Variant.AnimationIndex = Index;
				Variant.AnimationStartFrame = Bake.StartFrame;
				Variant.AnimationEndFrame = Bake.EndFrame;
				if (Index > 0)
				{
					auto& Hit = Variant.Notifies.AddDefaulted_GetRef();
					Hit.AnimationNotifyTag = TAG_SnapshotHit;
					Hit.AnimationNotifyFrame = Bake.StartFrame + 12;
				}
			}
			if (Type == 1)
			{
				auto& Variants = Data->DataAnimations[1].Variants;
				const auto Extra = Variants.Last();
				while (Variants.Num() < 256) Variants.Add(Extra);
			}
		}

		FFluxPrimeAnimationSystemsContext Context;
		Context.world = World;
		Context.componentsISMC = &Components;
		Context.resolvedAnimationData = &Assets;
		Context.dataStores = &Stores;
		Context.globalStateCount = 2;
		Context.getStateID = [](FGameplayTag Tag) { return Tag == TAG_SnapshotIdle ? 0 : Tag == TAG_SnapshotAttack ? 1 : INDEX_NONE; };
		Context.getNotifyID = [](FGameplayTag Tag) { return Tag == TAG_SnapshotHit ? 7 : INDEX_NONE; };
		auto& Fact = Context.notifyFacts.GameplayNotifyTags.AddDefaulted_GetRef();
		Fact.Tag = TAG_SnapshotHit;
		Fact.Role = EFluxPrimeConfigRole::Server;
		Context.hasAuthority = bAuthority;
		Context.networked = Context.replicatedPlayback = true;
		Animation.Initialized(Context);
		if (!System.BindPlayback(Animation, Stores)) return;
		for (int32 Type = 0; Type < Stores.Num(); ++Type)
		{
			if (!Animation.BindReplicatedPlayback(Stores[Type], Type, static_cast<int16>(Stores[Type].GetDataID(TAG_SnapshotValidationState)),
				bAuthority, Views[Type])) return;
			for (int32 Row = 0; Row < Stores[Type].GetTotalEntityCount(); ++Row) Views[Type].Invalidate(Row);
		}
		bBound = true;
	}

	void Tick(float Time)
	{
		World->TimeSeconds = Time;
		Animation.ExecuteSystem(0.f, Stores);
	}

	FFluxPrimeCrowdsSnapshotDataPayload Sample(float Phase, uint32 Serial = 10, uint8 Ordinal = 1, int16 Row = 0)
	{
		FFluxPrimeCrowdsSnapshotDataPayload Payload;
		Payload.Envelope.Sequence = ++NextSequence;
		Payload.Envelope.SampleTime = 100.f + NextSequence * 0.25f;
		Payload.Envelope.CompactionGeneration = System.GetLastAppliedCompactionGeneration();
		Payload.SnapshotActiveEntityCountDatas = CurrentCounts();
		auto& Entry = Payload.SnapshotDatas.AddDefaulted_GetRef();
		Entry.CrowdIndex = Row;
		Entry.CrowdType = 0;
		Entry.CrowdState = 1;
		Entry.CrowdConditionAlive = true;
		Entry.bHasPlayback = true;
		Entry.VariantOrdinal = Ordinal;
		Entry.PhaseSeconds = Phase;
		Entry.RestartSerial = Serial;
		Entry.CrowdNewWaypointLocation = FVector(NextSequence, 8, 9);
		Entry.CrowdYaw = 75.f;
		return Payload;
	}

	bool Apply(const FFluxPrimeCrowdsSnapshotDataPayload& Payload)
	{
		return System.ApplyPayload(Stores, FInstancedStruct::Make(Payload));
	}

	FFluxPrimeAnimationSystem Animation;
	TArray<TObjectPtr<UInstancedStaticMeshComponent>> Components;
	FFluxPrimeAnimationSystem::FPlaybackBuffers Views[2];
	bool bBound = false;
};
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeSnapshotPlaybackRecoveryTest, "FluxPrime.High.SnapshotPlaybackRecovery",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeSnapshotPlaybackRecoveryTest::RunTest(const FString& Parameters)
{
	FSnapshotPlaybackFixture Server(true), Client;
	if (!TestTrue(TEXT("Both roles bind playback"), Server.bBound && Client.bBound)) return false;
	auto& View = Client.Views[0];
	Client.Tick(5.f);
	TestEqual(TEXT("Late join waits for gameplay selection"), View.Clips[0].ValueInt32, INDEX_NONE);
	TestEqual(TEXT("Waiting uses a stationary pose"), Client.Components[0]->PerInstanceSMCustomData[5], 0.f);

	Server.State(0, 1).ValueInt8 = 0;
	Server.Tick(100.f);
	// Pin both byte endpoints independently of the random draw.
	Server.Views[0].Clips[0].ValueInt32 = 1;
	Server.Views[1].Clips[0].ValueInt32 = 4 + 255;
	Server.Views[0].Cursors[0].ValueFloat = 30.f;
	Server.Views[1].Cursors[0].ValueFloat = 60.f;
	Server.Tick(100.5f);
	TestEqual(TEXT("Authority crosses the gameplay event"), Server.Views[0].Requests[0].ValueInt32, 7);
	Server.System.ExecuteSystem(0.2f, Server.Stores);
	if (!TestEqual(TEXT("Late join batch sent"), Server.Sent.Num(), 1)) return false;
	const auto& Batch = Server.Sent[0].SnapshotDatas;
	if (!TestEqual(TEXT("Both archetypes are relevant"), Batch.Num(), 8)) return false;
	TestTrue(TEXT("Server captures ordinal zero"), Batch[0].bHasPlayback && Batch[0].VariantOrdinal == 0);
	TestTrue(TEXT("Server captures ordinal 255"), Batch[4].bHasPlayback && Batch[4].VariantOrdinal == 255);
	TestFalse(TEXT("Cosmetic state omits playback"), Batch[1].bHasPlayback);
	TestEqual(TEXT("Phase comes from the server sample clock"), Batch[0].PhaseSeconds, 0.5f);
	const uint32 InitialSerial = Batch[0].RestartSerial;
	TestTrue(TEXT("Late join applies"), Client.Apply(Server.Sent[0]));
	TestEqual(TEXT("Staging preserves the previous selection"), View.Clips[0].ValueInt32, INDEX_NONE);
	TestEqual(TEXT("Rebase uses arrival time"), View.Pending[0].LocalStartSeconds, 4.5f);
	Client.Tick(5.25f);
	TestEqual(TEXT("First sample selects the gameplay slice"), View.Clips[0].ValueInt32, 1);
	TestEqual(TEXT("Ordinal 255 selects the last local clip"), Client.Views[1].Clips[0].ValueInt32, 259);
	TestEqual(TEXT("Cosmetic playback starts locally"), View.Clips[1].ValueInt32, 0);
	TestEqual(TEXT("Delay advances the sampled cursor"), View.Cursors[0].ValueFloat, 52.5f);
	TestEqual(TEXT("No replay on late join"), View.Requests[0].ValueInt32, INDEX_NONE);

	// Lose the restart, then deliver a batch where this row is outside the relevancy window.
	Server.Views[0].Cursors[0].ValueFloat = -1.f;
	Server.Tick(101.f);
	Server.System.ExecuteSystem(0.2f, Server.Stores);
	Server.Target(0, 0) = FVector(1000000, 0, 0);
	Server.Tick(101.25f);
	Server.System.ExecuteSystem(0.2f, Server.Stores);
	if (!TestEqual(TEXT("Two further batches sent"), Server.Sent.Num(), 3)) return false;
	TestFalse(TEXT("Distant row omitted"), Server.Sent[2].SnapshotDatas.ContainsByPredicate(
		[](const auto& Row) { return Row.CrowdType == 0 && Row.CrowdIndex == 0; }));
	TestTrue(TEXT("Other rows still apply"), Client.Apply(Server.Sent[2]));
	Client.Tick(6.f);
	TestEqual(TEXT("Omission preserves playback"), View.Serials[0].ValueUint32, InitialSerial);
	Server.Target(0, 0) = FVector::ZeroVector;
	Server.Tick(101.5f);
	Server.System.ExecuteSystem(0.2f, Server.Stores);
	if (!TestEqual(TEXT("Recovery batch sent"), Server.Sent.Num(), 4)) return false;
	TestTrue(TEXT("Relevant row returns"), Client.Apply(Server.Sent[3]));
	TestFalse(TEXT("Late restart packet dropped"), Client.Apply(Server.Sent[1]));
	TestFalse(TEXT("Duplicate recovery dropped"), Client.Apply(Server.Sent[3]));
	TestEqual(TEXT("Both stale sequences counted"), Client.System.GetDroppedStalePayloads(), 2);
	Client.Tick(6.125f);
	TestEqual(TEXT("First recovery restores selection"), View.Clips[0].ValueInt32, Server.Views[0].Clips[0].ValueInt32);
	TestEqual(TEXT("First recovery restores restart"), View.Serials[0].ValueUint32, Server.Views[0].Serials[0].ValueUint32);
	TestEqual(TEXT("Late packet cannot replace recovered phase"), View.Starts[0].ValueFloat, 5.5f);
	TestEqual(TEXT("No skipped hit on return"), View.Requests[0].ValueInt32, INDEX_NONE);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeSnapshotPlaybackDriftTest, "FluxPrime.High.SnapshotPlaybackDrift",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeSnapshotPlaybackDriftTest::RunTest(const FString& Parameters)
{
	FSnapshotPlaybackFixture Client;
	if (!TestTrue(TEXT("Client binds playback"), Client.bBound)) return false;
	auto& View = Client.Views[0];
	const auto& VAT = Client.Components[0]->PerInstanceSMCustomData;
	Client.Apply(Client.Sample(0.f));
	Client.Tick(0.f);
	TestEqual(TEXT("Second gameplay clip starts at frame 60"), VAT[4], 60.f);

	// Exactly half a frame is inside the tolerance. A larger correction passes frame 72.
	Client.Apply(Client.Sample(0.5f / 30.f));
	Client.Tick(0.f);
	TestEqual(TEXT("Half-frame drift leaves start untouched"), View.Starts[0].ValueFloat, 0.f);
	TestEqual(TEXT("Half-frame drift leaves material untouched"), VAT[3], 0.f);
	Client.Apply(Client.Sample(0.625f));
	Client.Tick(0.f);
	TestEqual(TEXT("Large drift corrects the clock"), View.Starts[0].ValueFloat, -0.625f);
	TestEqual(TEXT("Correction updates current VAT time"), VAT[3], -0.625f);
	TestEqual(TEXT("Correction preserves previous VAT time"), VAT[0], 0.f);
	TestEqual(TEXT("Cursor seeks past the hit"), View.Cursors[0].ValueFloat, 78.75f);
	TestEqual(TEXT("Skipped hit is suppressed"), View.Requests[0].ValueInt32, INDEX_NONE);
	TestEqual(TEXT("Sample consumed once"), View.Pending[0].ClipIndex, INDEX_NONE);

	// A serial change must switch even with the same state, ordinal and sub-frame drift.
	Client.Apply(Client.Sample(0.6328125f, 11));
	Client.Tick(0.f);
	TestEqual(TEXT("Same ordinal retained"), View.Clips[0].ValueInt32, 2);
	TestEqual(TEXT("Restart serial adopted"), View.Serials[0].ValueUint32, 11u);
	TestEqual(TEXT("Restart refreshes playback time"), View.Starts[0].ValueFloat, -0.6328125f);
	TestEqual(TEXT("Restart captures old blend source"), VAT[0], -0.625f);
	TestEqual(TEXT("Restart writes new blend time"), VAT[3], -0.6328125f);
	TestEqual(TEXT("Restart skips past hit"), View.Requests[0].ValueInt32, INDEX_NONE);

	Client.Tick(0.375f); // Wrapped phase 1/128 s, just across the seam from 127/128 s.
	Client.Apply(Client.Sample(0.9921875f, 11));
	Client.Tick(0.375f);
	TestEqual(TEXT("Wrapped drift within half a frame preserves time"), VAT[3], -0.6328125f);
	Client.Apply(Client.Sample(0.984375f, 11));
	Client.Tick(0.375f);
	TestEqual(TEXT("Wrapped drift beyond half a frame corrects time"), VAT[3], -0.609375f);
	Client.Tick(0.875f);
	TestEqual(TEXT("Normal progression crosses the next hit"), View.Cursors[0].ValueFloat, 74.53125f);
	TestEqual(TEXT("No deferred or locally generated gameplay"), View.Requests[0].ValueInt32, INDEX_NONE);
	Client.Apply(Client.Sample(0.25f, 11, 0));
	Client.Tick(0.875f);
	TestEqual(TEXT("Ordinal change alone switches clip"), View.Clips[0].ValueInt32, 1);
	TestEqual(TEXT("Previous clip retained for blending"), VAT[1], 60.f);
	TestEqual(TEXT("New clip bounds reach VAT"), VAT[4], 30.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeSnapshotPlaybackInvalidTest, "FluxPrime.High.SnapshotPlaybackInvalid",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeSnapshotPlaybackInvalidTest::RunTest(const FString& Parameters)
{
	FSnapshotPlaybackFixture Client;
	if (!TestTrue(TEXT("Client binds playback"), Client.bBound)) return false;
	auto& View = Client.Views[0];
	auto Reject = [this, &Client, &View](const FFluxPrimeCrowdsSnapshotDataPayload& Payload)
	{
		TestTrue(TEXT("Malformed playback does not reject the envelope"), Client.Apply(Payload));
		TestTrue(TEXT("Location still applies"), Client.Waypoint(0, 0).Equals(Payload.SnapshotDatas[0].CrowdNewWaypointLocation));
		TestEqual(TEXT("Yaw still applies"), Client.TargetRotation(0, 0).Yaw, 75.0);
		TestEqual(TEXT("No pending correction"), View.Pending[0].ClipIndex, INDEX_NONE);
		Client.Tick(1.f);
		TestEqual(TEXT("No gameplay fallback"), View.Clips[0].ValueInt32, INDEX_NONE);
		TestEqual(TEXT("No gameplay event"), View.Requests[0].ValueInt32, INDEX_NONE);
	};
	for (float Phase : { -0.01f, 1.f, 1.5f, std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity() })
		Reject(Client.Sample(Phase));
	Reject(Client.Sample(0.f, 10, 2)); // In the flat table, but outside this state.
	auto Missing = Client.Sample(0.25f);
	Missing.SnapshotDatas[0].bHasPlayback = false;
	Reject(Missing);
	auto Unknown = Client.Sample(0.25f);
	Unknown.SnapshotDatas[0].CrowdState = 2;
	Reject(Unknown);

	Client.Apply(Client.Sample(0.25f));
	TestEqual(TEXT("Valid pending clip"), View.Pending[0].ClipIndex, 2);
	auto Idle = Client.Sample(0.25f);
	Idle.SnapshotDatas[0].CrowdState = 0;
	Client.Apply(Idle);
	TestEqual(TEXT("Cosmetic state rejects injected gameplay selection"), View.Pending[0].ClipIndex, INDEX_NONE);
	auto Return = Client.Sample(0.25f);
	Return.SnapshotDatas[0].bHasPlayback = false;
	Reject(Return);
	Client.Apply(Client.Sample(0.5f));
	Client.Tick(1.f);
	TestEqual(TEXT("First good sample recovers"), View.Clips[0].ValueInt32, 2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeSnapshotPlaybackLifecycleTest, "FluxPrime.High.SnapshotPlaybackLifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeSnapshotPlaybackLifecycleTest::RunTest(const FString& Parameters)
{
	FSnapshotPlaybackFixture Client;
	if (!TestTrue(TEXT("Client binds playback"), Client.bBound)) return false;
	auto& View = Client.Views[0];
	auto CheckCleared = [this, &View](int32 Row)
	{
		TestEqual(TEXT("Old selection invalidated"), View.Clips[Row].ValueInt32, INDEX_NONE);
		TestEqual(TEXT("Pending sample invalidated"), View.Pending[Row].ClipIndex, INDEX_NONE);
		TestEqual(TEXT("Old serial invalidated"), View.Serials[Row].ValueUint32, 0u);
		TestEqual(TEXT("Old request invalidated"), View.Requests[Row].ValueInt32, INDEX_NONE);
	};
	Client.Apply(Client.Sample(0.25f));
	Client.Apply(Client.Sample(0.5f, 20, 0, 3));
	Client.Tick(2.f);
	TestEqual(TEXT("Tail starts active"), View.Clips[3].ValueInt32, 1);
	Client.Apply(Client.Sample(0.25f, 21, 1, 3));
	View.Requests[3].ValueInt32 = 7;
	auto Counts = Client.Sample(0.f);
	Counts.SnapshotDatas.Reset();
	Counts.SnapshotActiveEntityCountDatas[0] = 3;
	Client.Apply(Counts);
	CheckCleared(3);
	TestEqual(TEXT("Shrink preserves survivor"), View.Clips[0].ValueInt32, 2);
	Counts = Client.Sample(0.f);
	Counts.SnapshotDatas.Reset();
	Counts.SnapshotActiveEntityCountDatas[0] = 4;
	Client.Apply(Counts);
	Client.Tick(2.25f);
	CheckCleared(3);
	Client.Apply(Client.Sample(0.125f, 22, 1, 3));
	Client.Tick(2.25f);
	TestEqual(TEXT("Reused tail adopts its own serial"), View.Serials[3].ValueUint32, 22u);

	Client.Apply(Client.Sample(0.5f, 23, 0, 3));
	View.Requests[3].ValueInt32 = 7;
	auto Relocated = Client.Sample(0.375f, 24, 0);
	++Relocated.Envelope.CompactionGeneration;
	Client.Apply(Relocated);
	TestTrue(TEXT("Generation change observed"), Client.System.DidCompactionGenerationChangeOnApply());
	CheckCleared(3);
	TestEqual(TEXT("Old occupant cleared before presentation"), View.Clips[0].ValueInt32, INDEX_NONE);
	TestEqual(TEXT("Relocated occupant staged in same batch"), View.Pending[0].ClipIndex, 1);
	TestEqual(TEXT("Generation resets transform window"), Client.Interval(0, 0).ValueFloat, 0.f);
	Client.Tick(2.5f);
	TestEqual(TEXT("First relocated sample plays"), View.Serials[0].ValueUint32, 24u);
	TestEqual(TEXT("No cross-occupant blend"), Client.Components[0]->PerInstanceSMCustomData[1], 30.f);
	CheckCleared(3);

	Client.Apply(Client.Sample(0.25f, 25));
	View.Requests[0].ValueInt32 = 7;
	auto Death = Client.Sample(0.5f, 26);
	Death.SnapshotDatas[0].CrowdConditionAlive = false;
	Client.Apply(Death);
	CheckCleared(0);
	Client.Tick(3.f);
	TestEqual(TEXT("Death holds a stationary pose"), Client.Components[0]->PerInstanceSMCustomData[5], 0.f);
	Client.Apply(Client.Sample(0.125f, 27));
	Client.Tick(3.f);
	TestEqual(TEXT("New occupant recovers immediately"), View.Serials[0].ValueUint32, 27u);
	TestEqual(TEXT("No old event on reuse"), View.Requests[0].ValueInt32, INDEX_NONE);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeSnapshotZeroClientSkipTest, "FluxPrime.High.SnapshotZeroClientSkip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeSnapshotZeroClientSkipTest::RunTest(const FString& Parameters)
{
	FBoolProperty* IsReplicatedProp =
		FindFProperty<FBoolProperty>(AFluxPrimeBaseController::StaticClass(), TEXT("IsReplicated"));
	if (!TestNotNull(TEXT("BaseController IsReplicated property exists"), IsReplicatedProp)) return false;

	UClass* IpNetDriverClass = StaticLoadClass(UNetDriver::StaticClass(), nullptr,
		TEXT("/Script/OnlineSubsystemUtils.IpNetDriver"));
	if (!TestNotNull(TEXT("IpNetDriver class loaded for listen-server simulation"), IpNetDriverClass)) return false;

	// (a) Standalone replicated controller leaves OutboundPayload unbound and skips all snapshot work.
	{
		UWorld* StandaloneWorld = UWorld::CreateWorld(EWorldType::Game, false);
		if (!TestNotNull(TEXT("Standalone world created"), StandaloneWorld)) return false;
		TestEqual(TEXT("Standalone world reports NM_Standalone"), StandaloneWorld->GetNetMode(), NM_Standalone);

		AFluxPrimeCrowdsController* Controller = StandaloneWorld->SpawnActorDeferred<AFluxPrimeCrowdsController>(
			AFluxPrimeCrowdsController::StaticClass(), FTransform::Identity);
		if (!TestNotNull(TEXT("Standalone crowds controller spawned"), Controller))
		{
			StandaloneWorld->DestroyWorld(false);
			return false;
		}
		IsReplicatedProp->SetPropertyValue_InContainer(Controller, true);
		Controller->FinishSpawning(FTransform::Identity);

		AddExpectedError(TEXT("ManagerConfiguration is not set"), EAutomationExpectedErrorFlags::Contains, 1);
		if (!Controller->HasActorBegunPlay())
		{
			Controller->DispatchBeginPlay();
		}

		UFluxPrimeCrowdsManager* Manager = Controller->GetCrowdsManager();
		if (TestNotNull(TEXT("Standalone crowds manager exists"), Manager))
		{
			TestFalse(TEXT("Standalone replicated controller does not bind OutboundPayload"),
				Manager->OutboundPayload.IsBound());

			FSnapshotValidationFixture StandaloneFixture(true, false, StandaloneWorld, &Manager->OutboundPayload);
			for (int32 Type = 0; Type < StandaloneFixture.Stores.Num(); ++Type)
			{
				for (int32 Row = 0; Row < 4; ++Row)
				{
					StandaloneFixture.Location(Type, Row) = FVector::ZeroVector;
					StandaloneFixture.Target(Type, Row) = FVector::ZeroVector;
					StandaloneFixture.CellId(Type, Row).ValueInt32 = -999;
				}
			}

			StandaloneFixture.System.ExecuteSystem(0.2f, StandaloneFixture.Stores);
			TestEqual(TEXT("Standalone unbound controller flushes zero payloads"),
				StandaloneFixture.System.GetFlushedPayloadCount(), 0);
			TestEqual(TEXT("Standalone unbound controller skips SpatialGrid rebuild"),
				StandaloneFixture.CellId(0, 0).ValueInt32, -999);
		}

		StandaloneWorld->DestroyWorld(false);
	}

	// Verify listen-server replicated controller still binds OutboundPayload on authority.
	{
		UWorld* ListenControllerWorld = UWorld::CreateWorld(EWorldType::Game, false);
		if (!TestNotNull(TEXT("Listen controller world created"), ListenControllerWorld)) return false;

		UNetDriver* NetDriver = NewObject<UNetDriver>(GetTransientPackage(), IpNetDriverClass);
		ListenControllerWorld->SetNetDriver(NetDriver);
		TestEqual(TEXT("Listen controller world reports NM_ListenServer"),
			ListenControllerWorld->GetNetMode(), NM_ListenServer);

		AFluxPrimeCrowdsController* Controller = ListenControllerWorld->SpawnActorDeferred<AFluxPrimeCrowdsController>(
			AFluxPrimeCrowdsController::StaticClass(), FTransform::Identity);
		if (TestNotNull(TEXT("Listen-server crowds controller spawned"), Controller))
		{
			IsReplicatedProp->SetPropertyValue_InContainer(Controller, true);
			Controller->FinishSpawning(FTransform::Identity);

			AddExpectedError(TEXT("ManagerConfiguration is not set"), EAutomationExpectedErrorFlags::Contains, 1);
			if (!Controller->HasActorBegunPlay())
			{
				Controller->DispatchBeginPlay();
			}

			UFluxPrimeCrowdsManager* Manager = Controller->GetCrowdsManager();
			if (TestNotNull(TEXT("Listen-server crowds manager exists"), Manager))
			{
				TestTrue(TEXT("Listen-server replicated controller binds OutboundPayload"),
					Manager->OutboundPayload.IsBound());
			}
		}

		ListenControllerWorld->SetNetDriver(nullptr);
		ListenControllerWorld->DestroyWorld(false);
	}

	// (c) & (d) Zero-client listen-server syncs CompactionGeneration without flushing or rebuilding the
	// spatial grid, and delivers the updated generation when a late-joining client connects.
	{
		UWorld* ServerWorld = UWorld::CreateWorld(EWorldType::Game, false);
		if (!TestNotNull(TEXT("Listen-server world created"), ServerWorld)) return false;

		UNetDriver* NetDriver = NewObject<UNetDriver>(GetTransientPackage(), IpNetDriverClass);
		ServerWorld->SetNetDriver(NetDriver);
		TestEqual(TEXT("Server world reports NM_ListenServer"), ServerWorld->GetNetMode(), NM_ListenServer);
		TestTrue(TEXT("Server starts with zero client connections"), NetDriver->ClientConnections.IsEmpty());

		FSnapshotValidationFixture ServerFixture(true, true, ServerWorld);
		for (int32 Type = 0; Type < ServerFixture.Stores.Num(); ++Type)
		{
			for (int32 Row = 0; Row < 4; ++Row)
			{
				ServerFixture.Location(Type, Row) = FVector::ZeroVector;
				ServerFixture.Target(Type, Row) = FVector::ZeroVector;
				ServerFixture.CellId(Type, Row).ValueInt32 = -999;
			}
		}

		// Zero clients, no compaction: no payloads flushed, no SpatialGrid rebuild.
		ServerFixture.System.ExecuteSystem(0.2f, ServerFixture.Stores);
		TestEqual(TEXT("Zero-client listen-server flushes zero payloads"),
			ServerFixture.System.GetFlushedPayloadCount(), 0);
		TestEqual(TEXT("Zero-client listen-server emits zero outbound messages"), ServerFixture.Sent.Num(), 0);
		TestEqual(TEXT("Zero-client listen-server keeps generation 0 without compaction"),
			ServerFixture.System.GetCompactionGeneration(), 0);
		TestEqual(TEXT("Zero-client listen-server skips SpatialGrid rebuild"),
			ServerFixture.CellId(0, 0).ValueInt32, -999);

		// Compaction via DataStore swap while zero clients are connected: generation advances without flushing.
		ServerFixture.Stores[0].SwapManualBuffer(0, 3);
		ServerFixture.Stores[0].SetActiveEntityCount(3);
		ServerFixture.System.ExecuteSystem(0.2f, ServerFixture.Stores);
		TestEqual(TEXT("Zero-client listen-server advances CompactionGeneration on store compaction"),
			ServerFixture.System.GetCompactionGeneration(), 1);
		TestEqual(TEXT("Zero-client compaction still flushes zero payloads"),
			ServerFixture.System.GetFlushedPayloadCount(), 0);
		TestEqual(TEXT("Zero-client compaction emits zero outbound messages"), ServerFixture.Sent.Num(), 0);
		TestEqual(TEXT("Zero-client compaction still skips SpatialGrid rebuild"),
			ServerFixture.CellId(0, 0).ValueInt32, -999);
		TestFalse(TEXT("Zero-client compaction clears bCompactionSyncTick on early return"),
			ServerFixture.System.IsCompactionSyncTick());

		// Explicit NotifyCompaction paired with store swap does not double-bump generation.
		ServerFixture.Stores[0].SwapManualBuffer(0, 2);
		ServerFixture.Stores[0].SetActiveEntityCount(2);
		ServerFixture.System.NotifyCompaction(0, 0, 2);
		ServerFixture.System.ExecuteSystem(0.2f, ServerFixture.Stores);
		TestEqual(TEXT("Explicit NotifyCompaction plus store swap bumps generation once"),
			ServerFixture.System.GetCompactionGeneration(), 2);
		TestEqual(TEXT("Zero-client explicit compaction still flushes zero payloads"),
			ServerFixture.System.GetFlushedPayloadCount(), 0);

		// Late-joining client connects: next tick flushes snapshots carrying the updated CompactionGeneration.
		UDemoNetConnection* ClientConn = NewObject<UDemoNetConnection>(GetTransientPackage());
		NetDriver->ClientConnections.Add(ClientConn);

		ServerFixture.System.ExecuteSystem(0.2f, ServerFixture.Stores);
		TestTrue(TEXT("Listen-server flushes payloads once a client connects"),
			ServerFixture.System.GetFlushedPayloadCount() >= 1);
		TestTrue(TEXT("Listen-server emits outbound payload once a client connects"),
			!ServerFixture.Sent.IsEmpty());
		TestNotEqual(TEXT("Listen-server runs SpatialGrid rebuild once a client connects"),
			ServerFixture.CellId(0, 0).ValueInt32, -999);

		if (!ServerFixture.Sent.IsEmpty())
		{
			TestEqual(TEXT("Late-join outbound envelope carries updated CompactionGeneration"),
				ServerFixture.Sent.Last().Envelope.CompactionGeneration, 2);

			FSnapshotValidationFixture ClientFixture(false);
			ClientFixture.SampleTime(0, 0).ValueFloat = 5.0f;
			ClientFixture.Interval(0, 0).ValueFloat = 0.033f;

			bool bObservedGenerationChange = false;
			for (const FFluxPrimeCrowdsSnapshotDataPayload& OutboundPayload : ServerFixture.Sent)
			{
				const bool bApplied = ClientFixture.System.ApplyPayload(
					ClientFixture.Stores, FInstancedStruct::Make(OutboundPayload));
				TestTrue(TEXT("Late-joining client applies flushed payload"), bApplied);
				bObservedGenerationChange |= ClientFixture.System.DidCompactionGenerationChangeOnApply();
			}

			TestTrue(TEXT("Late-joining client detects CompactionGeneration change on apply"),
				bObservedGenerationChange);
			TestEqual(TEXT("Late-joining client records server CompactionGeneration"),
				ClientFixture.System.GetLastAppliedCompactionGeneration(), 2);
			TestEqual(TEXT("Late-joining client receives compacted active entity count"),
				ClientFixture.Stores[0].GetActiveEntityCount(), 2);
		}

		NetDriver->ClientConnections.Reset();
		ServerWorld->SetNetDriver(nullptr);
		ServerWorld->DestroyWorld(false);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFluxPrimeCrowdsCosmeticClientTest, "FluxPrime.Medium.Crowds.CosmeticReaction",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFluxPrimeCrowdsCosmeticClientTest::RunTest(const FString& Parameters)
{
#if WITH_EDITOR
	UWorld* World = UWorld::CreateWorld(EWorldType::PIE, false);
	if (!TestNotNull(TEXT("Reaction world"), World)) return false;
	GEngine->CreateNewWorldContext(EWorldType::PIE).SetCurrentWorld(World);
	ON_SCOPE_EXIT
	{
		World->DestroyWorld(false);
		GEngine->DestroyWorldContext(World);
	};
	World->SetPlayInEditorInitialNetMode(NM_Client);
	auto* Manager = World->SpawnActor<AFluxPrimeCrowdsController>()->GetCrowdsManager();
	Manager->ReactionRenderingOverride = true;

	FSnapshotValidationFixture Fixture(false, false, World);
	const FVector Point(400, 200, 30);
	Fixture.Waypoint(0, 0) = Point;
	Fixture.Waypoint(0, 1) = Point + FVector(500, 0, 0);
	Fixture.Waypoint(0, 2) = Point + FVector(1000, 0, 0);
	Fixture.Waypoint(0, 3) = Point + FVector(1500, 0, 0);
	Manager->DataStores = MoveTemp(Fixture.Stores);
	auto* Component = NewObject<UInstancedStaticMeshComponent>(Manager->GetOwner());
	Component->SetNumCustomDataFloats(8);
	for (int32 Row = 0; Row < 4; ++Row) Component->AddInstance(FTransform::Identity);
	Manager->CrowdsComponents.Add(Component);
	Manager->PendingCustomDataDirtyArchetypes.Init(false, 1);
	for (int32 Row = 0; Row < 4; ++Row) Manager->ResetReactionCustomData(0, Row);
	Manager->FlushPendingCustomDataDirty();

	auto* Configuration = NewObject<UFluxPrimeSystemsConfiguration>();
	Fixture.System.AvailableOnLocalClient = true;
	Configuration->SystemFragments.Add(FInstancedStruct::Make(static_cast<const FFluxPrimeCrowdsSnapshotSystem&>(Fixture.System)));
	TArray<FInstancedStruct> Modules;
	Modules.Add(FInstancedStruct::Make(FFluxPrimeCrowdsSystemsModule{}));
	Manager->ModuleFragments = &Modules;
	Manager->CrowdsSystemModuleIndex = 0;
	auto& Systems = Modules[0].GetMutable<FFluxPrimeCrowdsSystemsModule>();
	FindFieldChecked<FObjectPropertyBase>(Systems.StaticStruct(), TEXT("SystemsConfiguration"))
		->SetObjectPropertyValue_InContainer(&Systems, Configuration);

	TArray<FFluxPrimeArchetypeEntityCatalog> Catalog;
	Catalog.SetNum(Manager->DataStores.Num());
	Manager->ResolvedCrowdIdentities.SetNum(Catalog.Num());
	Manager->ResolvedAnimationData.SetNum(Catalog.Num());
	FFluxPrimeCrowdsSystemsModuleContext Context;
	Context.world = World;
	Context.entityCatalog = &Catalog;
	Context.resolvedIdentities = &Manager->ResolvedCrowdIdentities;
	Context.resolvedAnimationData = &Manager->ResolvedAnimationData;
	Context.dataStores = &Manager->DataStores;
	Context.ResetClientReaction = [Manager](int32 Archetype, int32 Row) { Manager->ResetReactionCustomData(Archetype, Row); };
	Systems.InitializeSystems(Context);
	auto* Snapshot = Systems.GetSystem<FFluxPrimeCrowdsSnapshotSystem>();
	if (!TestNotNull(TEXT("Client snapshot registered"), Snapshot)) return false;

	auto& Store = Manager->DataStores[0];
	auto* Waypoints = reinterpret_cast<FVector*>(Store.GetRawBufferData(Store.GetDataID(TAG_SnapshotValidationWaypoint)));
	auto* Alive = reinterpret_cast<FFluxPrimeWrapperBool*>(Store.GetRawBufferData(Store.GetDataID(TAG_SnapshotValidationAlive)));
	const auto& CustomData = Component->PerInstanceSMCustomData;
	uint16 HitSequence = 0;
	const auto SendHit = [&](const FVector& Position)
	{
		FFluxPrimeCrowdsHitCosmeticBatchPayload Hits;
		Hits.BatchSequence = ++HitSequence;
		auto& Hit = Hits.Records.AddDefaulted_GetRef();
		Hit.Flags = Hit.HitReaction;
		Hit.DirectionYaw = Hit.EncodeYaw(-0.75);
		FFluxPrimeCrowdsCosmeticPosition::TryEncode(Position, Hit.Position);
		Manager->OnNetPayload(FInstancedStruct::Make(Hits));
		return static_cast<float>(Hit.DecodeYaw());
	};

	uint32 SnapshotSequence = 0;
	const auto ApplySnapshot = [&](int32 Count, int32 Generation, float SampleTime, bool bAlive)
	{
		FFluxPrimeCrowdsSnapshotDataPayload Payload;
		Payload.Envelope.Sequence = ++SnapshotSequence;
		Payload.Envelope.CompactionGeneration = Generation;
		Payload.Envelope.SampleTime = SampleTime;
		Payload.SnapshotActiveEntityCountDatas = {Count, 4};
		auto& Row = Payload.SnapshotDatas.AddDefaulted_GetRef();
		Row.CrowdIndex = 0;
		Row.CrowdType = 0;
		Row.CrowdState = 2;
		Row.CrowdConditionAlive = bAlive;
		Row.CrowdNewWaypointLocation = Point;
		TestTrue(TEXT("Snapshot applied"), Snapshot->ApplyPayload(Manager->DataStores, FInstancedStruct::Make(Payload)));
	};

	World->Tick(LEVELTICK_All, 0.05f);
	const float ExpectedYaw = SendHit(Point);
	TestEqual(TEXT("Reaction uses the receiving world clock"), CustomData[6], static_cast<float>(World->GetTimeSeconds()));
	TestEqual(TEXT("Reaction uses reconstructed planar yaw"), CustomData[7], ExpectedYaw);
	SendHit(Waypoints[1]);
	TestEqual(TEXT("Two writes flush one archetype"), Manager->FlushPendingCustomDataDirty(), 1);
	TestEqual(TEXT("An empty flush does no work"), Manager->FlushPendingCustomDataDirty(), 0);
	Manager->ResetReactionCustomData(0, 0);
	Manager->ResetReactionCustomData(0, 1);
	SendHit(Point - FVector(250, 0, 0));
	TestEqual(TEXT("Distant reaction rejected"), CustomData[6], -100.f);
	Waypoints[1] = Point + FVector(10, 0, 0);
	SendHit(Point);
	TestEqual(TEXT("Close second candidate makes the reaction ambiguous"), CustomData[6], -100.f);
	Alive[0].ValueBool = false;
	Waypoints[1] = Point + FVector(500, 0, 0);
	SendHit(Point);
	TestEqual(TEXT("Dead row does not receive a reaction"), CustomData[6], -100.f);

	ApplySnapshot(4, 0, 10.f, true);
	SendHit(Point);
	const float ReactionStart = CustomData[6];
	ApplySnapshot(4, 0, 10.05f, true);
	TestEqual(TEXT("Continuous interpolation preserves the reaction"), CustomData[6], ReactionStart);
	ApplySnapshot(4, 0, 20.f, true);
	TestEqual(TEXT("Discontinuity clears both slots"), FVector2D(CustomData[6], CustomData[7]), FVector2D(-100, 0));
	SendHit(Point);
	ApplySnapshot(4, 0, 20.05f, false);
	TestEqual(TEXT("Death clears both slots"), FVector2D(CustomData[6], CustomData[7]), FVector2D(-100, 0));
	SendHit(Waypoints[3]);
	ApplySnapshot(3, 0, 20.1f, true);
	TestEqual(TEXT("Count shrink clears the inactive tail"), CustomData[3 * 8 + 6], -100.f);
	SendHit(Waypoints[3]);
	TestEqual(TEXT("Inactive tail cannot receive fresh reactions"), CustomData[3 * 8 + 6], -100.f);
	SendHit(Waypoints[1]);
	ApplySnapshot(3, 1, 20.15f, true);
	TestEqual(TEXT("Generation bump clears a reaction on a potentially moved row"), CustomData[8 + 6], -100.f);
	SendHit(Waypoints[1]);
	TestEqual(TEXT("Unrefreshed rows after a generation change are stale"), CustomData[8 + 6], -100.f);
	SendHit(Point);
	TestEqual(TEXT("A refreshed row can react after compaction"), CustomData[6], static_cast<float>(World->GetTimeSeconds()));
	TestEqual(TEXT("Snapshot invalidation and reactions are batched"), Manager->FlushPendingCustomDataDirty(), 1);

	auto* VFX = World->GetSubsystem<UFluxPrimeCrowdsVFXSubsystem>();
	if (!TestNotNull(TEXT("Client VFX subsystem"), VFX)) return false;
	VFX->SpawnRenderingOverride = true;
	Manager->SpawnVFXSystem = NewObject<UNiagaraSystem>();
	Manager->SpawnVFXDataChannel = NewObject<UNiagaraDataChannelAsset>();
	auto* Channel = NewObject<UNiagaraDataChannel_Global>(Manager->SpawnVFXDataChannel.Get());
	FindFieldChecked<FObjectPropertyBase>(UNiagaraDataChannelAsset::StaticClass(), TEXT("DataChannel"))
		->SetObjectPropertyValue_InContainer(Manager->SpawnVFXDataChannel.Get(), Channel);
	auto& Variable = FindFieldChecked<FArrayProperty>(UNiagaraDataChannel::StaticClass(), TEXT("ChannelVariables"))
		->ContainerPtrToValuePtr<TArray<FNiagaraDataChannelVariable>>(Channel)->AddDefaulted_GetRef();
	Variable.SetName(TEXT("Position"));
	Variable.SetType(FNiagaraTypeDefinition::GetPositionDef());
	if (!TestTrue(TEXT("Client has a spawn listener before snapshot arrival"),
		VFX->PreWarmSpawnListener(Manager->SpawnVFXSystem, Manager->SpawnVFXDataChannel))) return false;
	FFluxPrimeCrowdsSnapshotDataPayload Activation;
	Activation.Envelope.Sequence = ++SnapshotSequence;
	Activation.Envelope.CompactionGeneration = 1;
	Activation.Envelope.SampleTime = 20.20f;
	Activation.SnapshotActiveEntityCountDatas = { 4, 4 };
	auto& ActivatedRow = Activation.SnapshotDatas.AddDefaulted_GetRef();
	ActivatedRow.CrowdType = 0;
	ActivatedRow.CrowdIndex = 3;
	ActivatedRow.CrowdState = 2;
	ActivatedRow.CrowdConditionAlive = true;
	ActivatedRow.CrowdNewWaypointLocation = Point;
	Manager->OnNetPayload(FInstancedStruct::Make(Activation));
	TestEqual(TEXT("Snapshot alone activates a client row"), Store.GetActiveEntityCount(), 4);
	TestTrue(TEXT("Snapshot activation queues no spawn effect"),
		VFX->FindListenerEntry(Manager->SpawnVFXDataChannel)->PendingSpawnPositions.IsEmpty());
	VFX->OnWorldPreActorTick(World, LEVELTICK_All, 0.016f);
	TestEqual(TEXT("Snapshot activation writes no spawn effect"), VFX->SpawnWriteAttempts, uint64(0));
	Manager->ModuleFragments = nullptr;
#endif
	return true;
}
#endif
